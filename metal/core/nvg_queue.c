/* SPDX-License-Identifier: GPL-3.0-only */
/* nvg-core queues and command buffers (nvg_queue.h).
 *
 * Ordering: Vulkan orders the semaphore signal operations of one VkQueue by submission order (the first
 * synchronization scope of a signal includes every command earlier in submission order), so the physical timeline
 * value N is reached only after every batch up to N finished. Completion therefore runs in FIFO order. Memory
 * dependencies between command buffers are the hazard tracker's barriers (nvg_exec.h), not this file's.
 *
 * Parts and holds (nvg_queue.h, "Events"): the submit thread keeps every committed command buffer that still has
 * parts to hand over in its private `held` list, in arrival order. Each pass walks it: a command buffer whose logical
 * queue has an earlier one still held is skipped (Metal's order inside a queue); otherwise its next parts go into the
 * batch while their waits can be met. Parts added in a pass can meet the waits of others, so passes repeat until one
 * adds nothing. Deciding and submitting happen under sig_mu, the lock of every vkQueueSubmit2 and host signal, so the
 * pending values the decisions read are the ones the driver sees.
 *
 * Locks: cq->mu before pq->mu, never the other way; sig_mu before hz_mu and before pq->mu; wmu alone. Handlers and
 * notifications run with no lock held. */
#include "nvg_queue.h"
#include <syslog.h>
#include <pthread.h>
#include <sys/time.h>
#include <stdio.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

struct handler { nvg_cb_handler fn; void *ctx; };
struct op { struct nvg_timeline *tl; uint64_t value; VkPipelineStageFlags2 stages; int skip; };

struct part {
    VkCommandBuffer vk;
    struct op *waits, *signals;
    uint32_t nwaits, nsignals, capwaits, capsignals;
    int touched;                     /* something was recorded into vk through nvg_cb_vk / nvg_cb_barrier */
};

struct cbpin { void *a, *b; nvg_cb_unpin_fn fn; };
struct nvg_cb {
    struct nvg_cq *cq;
    VkCommandPool pool;              /* one pool per command buffer: Metal records command buffers of one queue on
                                        any threads at once, and a VkCommandPool is externally synchronized */
    VkCommandBuffer vk;              /* part 0 */
    VkCommandBuffer *xvk;            /* parts 1.. (kept with the struct for reuse) */
    uint32_t nxvk, capxvk;
    struct part *parts;
    uint32_t nparts, capparts;
    uint32_t next;                   /* first part not handed to the driver (submit thread) */
    uint32_t inbatch;                /* parts of this command buffer in the batch being built (submit thread) */
    int split;                       /* a signal was added: the next recording starts a new part */
    int ready0;                      /* part 0 prepared (hazards resolved) */
    _Atomic int status;
    _Atomic int submit_attempted;   /* even a failed Vulkan submission may have uncertain device state */
    VkResult error;
    uint64_t value;                  /* logical timeline value */
    uint64_t pvalue;                 /* physical timeline value */
    atomic_int refs;
    int committed;                   /* written once by -commit (the caller's thread); read by it and under cq->mu */
    int run_prologue;                /* the submit thread's: run the prologue first */
    int settled;                     /* under pq->mu: completed handlers ran and the commit reference is dropped */
    int slot;                        /* under cq->mu: holds one of the queue's maxCommandBufferCount slots */
    int taken;                       /* under pq->mu: the submit thread has it (its place in the queue is fixed) */
    int placed;                      /* under pq->mu: on the submit list, behind everything before it (order fixed) */
    struct handler *sched, *done;
    uint32_t nsched, ndone, capsched, capdone;
    struct nvg_hz *hz;               /* local tracker, created on first use */
    struct cbpin *pins;              /* resources this command buffer keeps from being moved (nvg_cb_pin) */
    uint32_t npins, cappins;
    uint32_t *pinht, pinhtcap;       /* open-addressing index of pins (entry + 1; 0 empty) */
    VkCommandBuffer prologue;        /* barriers resolved at submit time; allocated on first need */
    VkResult prep;                   /* submit-time preparation result */
    /* times */
    VkQueryPool qpool;               /* two timestamps (start, end) at qidx, kept with the struct */
    uint32_t qidx;
    int timed;                       /* this use writes them */
    int ticks_ok;
    uint64_t ticks[2];
    uint64_t k0, k1;                 /* host ns around the submits of the first and last part */
    uint64_t t_commit, t_seen;       /* NVG_CB_TRACE=1: host ns at commit and when the completion thread saw it done */
    struct nvg_cb *next_cb;          /* cq->enq list, pq lists, cq free list, held list */
    uint64_t seq;                    /* under pq->mu: commit order on the physical queue (nvg_pq_committed) */
    struct nvg_cb *next_all;         /* under cq->mu: every struct of the queue (B5 rebuild: their pools) */
    struct nvg_cb *pend_prev, *pend_next;   /* under pq->mu: pq's committed-and-not-finished list, in commit order */
};

struct nvg_cq {
    struct nvg_pq *pq;
    VkSemaphore timeline;
    pthread_mutex_t mu;
    pthread_cond_t room;
    /* slots: command buffers that are not completed (Metal's maxCommandBufferCount counts only these: a completed
     * command buffer the app still holds, an autoreleased one waiting for its pool, takes no slot); alive: structs
     * not yet recycled, which keep the queue itself alive */
    uint32_t max_alive, alive, slots;
    int dead;                                /* nvg_cq_destroy was called: the last command buffer frees the queue */
    uint64_t enq_value;
    struct nvg_cb *enq_head, *enq_tail;      /* enqueued, not yet handed to the physical queue, in value order */
    struct nvg_cb *free;
    struct nvg_cb *all;                      /* every struct (next_all) */
    struct nvg_cq *next_cq;                  /* under pq->mu: pq->cqs */
};

#define QPOOL_PAIRS 128u
struct qpool { VkQueryPool pool; struct qpool *next; };
struct qslot { VkQueryPool pool; uint32_t idx; };

struct notify { struct nvg_timeline *tl; uint64_t value; nvg_notify_fn fn; void *ctx; };
struct wsem { VkSemaphore sem; uint64_t value; };

struct nvg_pq {
    VkDevice dev;
    struct nvg_vk_fns vk;
    struct nvg_vk_sync_fns sf;
    int has_sync;
    uint32_t ts_bits;
    VkQueue queue;
    uint32_t family;
    VkSemaphore timeline;
    pthread_mutex_t mu;
    pthread_cond_t work, state;
    struct nvg_cb *sub_head, *sub_tail;      /* committed, waiting for the submit thread */
    struct nvg_cb *fly_head, *fly_tail;      /* submitted, waiting for the GPU */
    uint64_t submitted, completed;
    uint64_t commit_seq;                     /* command buffers committed (nvg_pq_committed) */
    struct nvg_cb *pend_head, *pend_tail;    /* committed and not finished, in commit order (nvg_pq_retired) */
    int lost, stop, exportable, kicked;
    pthread_mutex_t sig_mu;                  /* every vkQueueSubmit2 and host signal, and the decisions before them */
    /* sparse binds (nvg_pq_bind_sparse, under sig_mu): a timeline of their own, which the next submit waits for */
    PFN_vkQueueBindSparse bind_sparse;
    VkSemaphore sparse_sem;
    uint64_t sparse_val, sparse_waited;
    pthread_mutex_t hz_mu;
    struct nvg_hz *hz;
    nvg_image_lookup_fn image_lookup;
    void *image_ctx;
    struct nvg_hz_image_barrier *ib;  /* submit thread's scratch */
    size_t ib_cap;
    /* timestamp query slots (mu) */
    struct qpool *qpools;
    struct qslot *qfree; size_t nqfree, capqfree;
    /* watcher (wmu) */
    pthread_mutex_t wmu;
    pthread_cond_t wcv;
    VkSemaphore wake;
    uint64_t wake_val;
    struct notify *notes; size_t nnotes, capnotes;
    struct wsem *blocked; size_t nblocked, capblocked;   /* foreign waits of held parts (published by the submit thread) */
    VkSemaphore *dead; size_t ndead, capdead;           /* timelines retired while the watcher waits on a copy */
    int wstop, wlost, wstarted, wwaiting;
    pthread_t submit_thr, done_thr, watch_thr;
    uint32_t spin_us;                        /* the completion thread polls the timeline this long before it sleeps (NVG_DONE_SPIN_US) */
    atomic_uint work_seq;                    /* WORK_WAKE */
    uint32_t sub_spin_us, sub_spin_skip;     /* the submit thread polls work_seq this long after a batch (NVG_SUBMIT_SPIN_US); the skip is the done one's */
    uint32_t spin_skip;                      /* waits left that do not spin after one that ran out the time (long GPU work) */
    struct nvg_cq *cqs;                      /* under mu: the logical queues (B5 rebuild) */
};

/* every wake-up of the submit and completion threads also bumps a counter, which the submit thread polls for a moment
 * after a batch before it sleeps (NVG_SUBMIT_SPIN_US): the next commit of a burst then reaches it without a futex wake-up */
#define WORK_WAKE(pq) do { atomic_fetch_add_explicit(&(pq)->work_seq, 1, memory_order_release); pthread_cond_broadcast(&(pq)->work); } while (0)
#define WAIT_SLICE_NS 100000000ull           /* the completion thread looks at `stop` every 100 ms */

static void push(struct nvg_cb **h, struct nvg_cb **t, struct nvg_cb *cb)
{
    cb->next_cb = NULL;
    if (*t) (*t)->next_cb = cb; else *h = cb;
    *t = cb;
}

static int grow(void **arr, uint32_t *cap, uint32_t n, size_t elem)
{
    if (n < *cap) return 0;
    uint32_t nc = *cap ? *cap * 2 : 4;
    void *p = realloc(*arr, nc * elem);
    if (!p) return -1;
    *arr = p; *cap = nc;
    return 0;
}
static int growz(void **arr, size_t *cap, size_t n, size_t elem)
{
    if (n < *cap) return 0;
    size_t nc = *cap ? *cap * 2 : 8;
    void *p = realloc(*arr, nc * elem);
    if (!p) return -1;
    *arr = p; *cap = nc;
    return 0;
}

static void run(struct handler *h, uint32_t n, struct nvg_cb *cb)
{
    for (uint32_t i = 0; i < n; i++) h[i].fn(h[i].ctx, cb);
}

static VkSemaphore timeline_create_at(VkDevice dev, const struct nvg_vk_fns *vk, int exportable, uint64_t initial, VkResult *vr)
{
    VkExportSemaphoreCreateInfo ex = { VK_STRUCTURE_TYPE_EXPORT_SEMAPHORE_CREATE_INFO, NULL,
                                       VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_OPAQUE_FD_BIT };
    VkSemaphoreTypeCreateInfo t = { VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO, exportable ? &ex : NULL,
                                    VK_SEMAPHORE_TYPE_TIMELINE, initial };
    VkSemaphoreCreateInfo ci = { VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, &t, 0 };
    VkSemaphore s = VK_NULL_HANDLE;
    *vr = vk->CreateSemaphore(dev, &ci, NULL, &s);
    return *vr == VK_SUCCESS ? s : VK_NULL_HANDLE;
}

static VkSemaphore timeline_create(VkDevice dev, const struct nvg_vk_fns *vk, int exportable, VkResult *vr)
{
    return timeline_create_at(dev, vk, exportable, 0, vr);
}

static uint64_t counter(struct nvg_pq *pq, VkSemaphore s)
{
    uint64_t v = 0;
    if (pq->vk.GetSemaphoreCounterValue(pq->dev, s, &v) != VK_SUCCESS) return 0;
    return v;
}
static void amax(_Atomic uint64_t *a, uint64_t v)
{
    uint64_t o = atomic_load(a);
    while (o < v && !atomic_compare_exchange_weak(a, &o, v)) {}
}

/* ---- completion ---------------------------------------------------------------------------------------------- */
static void cb_unref(struct nvg_cb *cb);
static void cb_recycle(struct nvg_cb *cb);
static void cb_release_slot(struct nvg_cb *cb);
/* the command buffer whose completed handlers this thread is running (a handler may wait for its own buffer) */
static _Thread_local struct nvg_cb *finishing;

static void read_ticks(struct nvg_pq *pq, struct nvg_cb *cb)
{
    uint64_t t[2];
    cb->ticks_ok = 0;
    if (!cb->timed || pq->sf.GetQueryPoolResults(pq->dev, cb->qpool, cb->qidx, 2, sizeof t, t, sizeof t[0],
                                                 VK_QUERY_RESULT_64_BIT) != VK_SUCCESS)
        return;
    uint64_t mask = pq->ts_bits >= 64 ? ~0ull : (1ull << pq->ts_bits) - 1;
    cb->ticks[0] = t[0] & mask; cb->ticks[1] = t[1] & mask;
    cb->ticks_ok = 1;
}

/* ---- pins ------------------------------------------------------------------------------------------------------ */
/* A command buffer pins what it has recorded a handle of (nvg_cb_pin) until it completes, fails or is dropped; the
 * unpin runs before the command buffer leaves the pending list, so nothing deferred on nvg_pq_retired can be freed
 * under it. */
static void cb_unpin_all(struct nvg_cb *cb)
{
    for (uint32_t i = 0; i < cb->npins; i++) cb->pins[i].fn(cb->pins[i].a, cb->pins[i].b);
    cb->npins = 0;
    if (cb->pinht) memset(cb->pinht, 0, cb->pinhtcap * sizeof *cb->pinht);
}
static uint32_t pin_hash(const void *a, const void *b, uint32_t cap)
{
    uint64_t x = ((uint64_t)(uintptr_t)a * 0x9e3779b97f4a7c15ull) ^ ((uint64_t)(uintptr_t)b * 0xc2b2ae3d27d4eb4full);
    return (uint32_t)(x >> 29) & (cap - 1);
}
int nvg_cb_pin(struct nvg_cb *cb, void *a, void *b, nvg_cb_unpin_fn fn)
{
    if (!cb || !fn || cb->committed) return -1;
    if (cb->pinhtcap) {
        for (uint32_t i = pin_hash(a, b, cb->pinhtcap), k = 0; k < cb->pinhtcap; i = (i + 1) & (cb->pinhtcap - 1), k++) {
            uint32_t e = cb->pinht[i];
            if (!e) break;
            if (cb->pins[e - 1].a == a && cb->pins[e - 1].b == b) return 1;
        }
    }
    if (cb->npins * 2 >= cb->pinhtcap) {   /* load factor 1/2: rebuild the index at twice the size */
        uint32_t nc = cb->pinhtcap ? cb->pinhtcap * 2 : 64;
        uint32_t *n = calloc(nc, sizeof *n);
        if (!n) return -1;
        for (uint32_t j = 0; j < cb->npins; j++) {
            uint32_t i = pin_hash(cb->pins[j].a, cb->pins[j].b, nc);
            while (n[i]) i = (i + 1) & (nc - 1);
            n[i] = j + 1;
        }
        free(cb->pinht); cb->pinht = n; cb->pinhtcap = nc;
    }
    if (grow((void **)&cb->pins, &cb->cappins, cb->npins, sizeof *cb->pins)) return -1;
    cb->pins[cb->npins] = (struct cbpin){ a, b, fn };
    uint32_t i = pin_hash(a, b, cb->pinhtcap);
    while (cb->pinht[i]) i = (i + 1) & (cb->pinhtcap - 1);
    cb->pinht[i] = ++cb->npins;
    return 0;
}

/* D5: where a command buffer's time goes, by phase (NVG_CB_TRACE=1; printed at exit to stderr as p50/p90 in us):
 * commit -> the submit thread's vkQueueSubmit2 (handoff), the submit call itself, submitted -> the completion thread sees it
 * done (GPU and the wake-up), and the completion handlers. A ring of the last 8192 command buffers. */
#define TRACE_N 8192
static int trace_on = -1;
static pthread_mutex_t trace_mu = PTHREAD_MUTEX_INITIALIZER;
static uint32_t trace_ph[4][TRACE_N];   /* ns, clamped to 4 s */
static uint64_t trace_count;
static int trace_cmp(const void *a, const void *b) { uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b; return x < y ? -1 : x > y; }
/* to stderr and syslog: a sandboxed GPU process leaves by _exit (no atexit) and its stderr is not kept */
/* D5b (Brave's tab burst, 22-dic: rAF stalls of 100-300 ms that no phase above explains): what happens between command
 * buffers, with NVG_CB_TRACE=1 too. Kinds (nvg_queue.h): the gap from one commit to the next in the process, each
 * waitUntilScheduled/Completed, the gap from one present to the next and the delay from a command buffer's scheduling to
 * its drawable's present. Rings of TRACE_N each, in the same line. Any phase or event of NVG_CB_TRACE_SLOW_MS (50) or
 * more is also logged on its own ("nvg: slow ..."), so the log's timestamps line up with the app's stalls. */
static uint32_t trace_ev[NVG_TRACE_EV_N][TRACE_N];
static uint64_t trace_ev_count[NVG_TRACE_EV_N];
static uint64_t trace_slow_ns;
static void trace_slow(const char *what, uint64_t ns)
{
    if (ns < trace_slow_ns) return;
    char t[160];
    snprintf(t, sizeof t, "nvg: slow %s %.1f ms", what, ns / 1e6);
    fprintf(stderr, "%s\n", t);
    syslog(LOG_NOTICE, "%s", t);
}
static void trace_print_locked(void)
{
    static const char *name[4] = { "commit->submit", "vkQueueSubmit2", "submitted->seen done", "completion handlers" };
    static uint32_t sorted[TRACE_N];
    size_t n = trace_count < TRACE_N ? (size_t)trace_count : TRACE_N;
    if (!n) return;
    char t[1200];
    int at = snprintf(t, sizeof t, "nvg: command buffer phases over the last %zu of %llu (us p50/p90/p99):", n, (unsigned long long)trace_count);
    for (int k = 0; k < 4; k++) {
        memcpy(sorted, trace_ph[k], n * sizeof *sorted);   /* the ring keeps its order for later samples */
        qsort(sorted, n, sizeof *sorted, trace_cmp);
        at += snprintf(t + at, sizeof t - (size_t)at, " %s %.1f/%.1f/%.1f;", name[k], sorted[n / 2] / 1e3, sorted[n * 9 / 10] / 1e3, sorted[n * 99 / 100] / 1e3);
    }
    static const char *ev_name[NVG_TRACE_EV_N] = { "commit gap", "waits", "present gap", "scheduled->present" };
    for (int k = 0; k < NVG_TRACE_EV_N && at < (int)sizeof t - 80; k++) {
        size_t m = trace_ev_count[k] < TRACE_N ? (size_t)trace_ev_count[k] : TRACE_N;
        if (!m) continue;
        memcpy(sorted, trace_ev[k], m * sizeof *sorted);
        qsort(sorted, m, sizeof *sorted, trace_cmp);
        at += snprintf(t + at, sizeof t - (size_t)at, " %s %.1f/%.1f/%.1f max %.1f (%llu);", ev_name[k], sorted[m / 2] / 1e3,
                       sorted[m * 9 / 10] / 1e3, sorted[m * 99 / 100] / 1e3, sorted[m - 1] / 1e3, (unsigned long long)trace_ev_count[k]);
    }
    fprintf(stderr, "%s\n", t);
    syslog(LOG_NOTICE, "%s", t);
}
static void trace_print(void)
{
    pthread_mutex_lock(&trace_mu);
    trace_print_locked();
    pthread_mutex_unlock(&trace_mu);
}
static int trace_enabled(void)
{
    if (trace_on < 0) {
        const char *e = getenv("NVG_CB_TRACE");
        trace_on = e && e[0] == '1';
        const char *ms = getenv("NVG_CB_TRACE_SLOW_MS");
        trace_slow_ns = (ms && atoi(ms) > 0 ? (uint64_t)atoi(ms) : 50u) * 1000000ull;
        if (trace_on) atexit(trace_print);
    }
    return trace_on;
}
static void trace_add(const struct nvg_cb *cb, uint64_t t_done)
{
    if (!cb->t_commit || !cb->k0 || !cb->k1 || !cb->t_seen) return;
    const uint64_t d[4] = { cb->k0 - cb->t_commit, cb->k1 - cb->k0, cb->t_seen - cb->k1, t_done - cb->t_seen };
    pthread_mutex_lock(&trace_mu);
    size_t i = (size_t)(trace_count++ % TRACE_N);
    for (int k = 0; k < 4; k++) trace_ph[k][i] = d[k] > 4000000000ull ? 4000000000u : (uint32_t)d[k];
    static const char *name[4] = { "commit->submit", "vkQueueSubmit2", "submitted->seen done", "completion handlers" };
    for (int k = 0; k < 4; k++) trace_slow(name[k], d[k]);
    if (!(trace_count % 256)) trace_print_locked();
    pthread_mutex_unlock(&trace_mu);
}

int nvg_trace_on(void) { return trace_enabled(); }
void nvg_trace_event(int kind, uint64_t ns)
{
    static const char *name[NVG_TRACE_EV_N] = { "commit gap", "wait", "present gap", "scheduled->present" };
    if (kind < 0 || kind >= NVG_TRACE_EV_N || !trace_enabled()) return;
    pthread_mutex_lock(&trace_mu);
    trace_ev[kind][trace_ev_count[kind]++ % TRACE_N] = ns > 4000000000ull ? 4000000000u : (uint32_t)ns;
    trace_slow(name[kind], ns);
    pthread_mutex_unlock(&trace_mu);
}

static void finish(struct nvg_pq *pq, struct nvg_cb *cb, VkResult err)
{
    if (cb->t_commit) cb->t_seen = nvg_host_ns();
    cb_unpin_all(cb);
    if (err == VK_SUCCESS) read_ticks(pq, cb);
    pthread_mutex_lock(&pq->mu);
    cb->error = err;
    atomic_store(&cb->status, err == VK_SUCCESS ? NVG_CB_COMPLETED : NVG_CB_ERROR);
    /* out of the pending list: what was deferred while it was pending may go once everything before it is gone too */
    if (cb->seq) {
        if (cb->pend_prev) cb->pend_prev->pend_next = cb->pend_next; else pq->pend_head = cb->pend_next;
        if (cb->pend_next) cb->pend_next->pend_prev = cb->pend_prev; else pq->pend_tail = cb->pend_prev;
        cb->pend_prev = cb->pend_next = NULL;
        cb->seq = 0;
    }
    pthread_cond_broadcast(&pq->state);
    pthread_mutex_unlock(&pq->mu);
    /* completed (or failed): its slot goes back now, not when the app lets go of the object (Metal's rule) */
    cb_release_slot(cb);
    struct nvg_cb *outer = finishing;
    finishing = cb;
    run(cb->done, cb->ndone, cb);
    finishing = outer;
    if (cb->t_commit && err == VK_SUCCESS) trace_add(cb, nvg_host_ns());
    /* waitUntilCompleted returns once the handlers ran and the reference commit took is gone (so the buffer's slot is
     * free again when the waiter releases it). settled is written before the drop, under pq->mu, where waiters read
     * it: a waiter holds its own reference, so the buffer is still alive here unless this drop is the last. */
    pthread_mutex_lock(&pq->mu);
    cb->settled = 1;
    int last = atomic_fetch_sub(&cb->refs, 1) == 1;
    pthread_cond_broadcast(&pq->state);
    pthread_mutex_unlock(&pq->mu);
    if (last) cb_recycle(cb);
}

static void *done_main(void *arg)
{
    struct nvg_pq *pq = arg;
    for (;;) {
        pthread_mutex_lock(&pq->mu);
        while (!pq->fly_head && !pq->stop) pthread_cond_wait(&pq->work, &pq->mu);
        if (!pq->fly_head) { pthread_mutex_unlock(&pq->mu); return NULL; }   /* stop with nothing in flight */
        uint64_t want = pq->fly_head->pvalue;
        int lost = pq->lost;
        pthread_mutex_unlock(&pq->mu);

        VkResult r = VK_SUCCESS;
        uint64_t now = 0;
        if (!lost) {
            VkSemaphoreWaitInfo wi = { VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO, NULL, 0, 1, &pq->timeline, &want };
            if (pq->spin_us) {
                if (pq->spin_skip) pq->spin_skip--;
                else {
                    struct timespec t0, t1;
                    uint64_t cur = 0;
                    clock_gettime(CLOCK_MONOTONIC, &t0);
                    int reached = 0;
                    for (;;) {
                        if (pq->vk.GetSemaphoreCounterValue(pq->dev, pq->timeline, &cur) != VK_SUCCESS) break;
                        if (cur >= want) { reached = 1; break; }
                        clock_gettime(CLOCK_MONOTONIC, &t1);
                        if ((t1.tv_sec - t0.tv_sec) * 1000000000ll + (t1.tv_nsec - t0.tv_nsec) >= (long long)pq->spin_us * 1000ll) break;
                    }
                    if (!reached) pq->spin_skip = 16;
                }
            }
            r = pq->vk.WaitSemaphores(pq->dev, &wi, WAIT_SLICE_NS);   /* returns at once when the spin saw the value */
            if (r == VK_TIMEOUT) continue;
            if (r == VK_SUCCESS) r = pq->vk.GetSemaphoreCounterValue(pq->dev, pq->timeline, &now);
            if (r == VK_SUCCESS && now > want) {
                /* the counter went past what was waited for: a wait for the value read (already reached, so it returns
                 * at once) makes the later work's completion a host synchronization too, not only a counter read */
                wi.pValues = &now;
                VkResult r2 = pq->vk.WaitSemaphores(pq->dev, &wi, 0);
                if (r2 == VK_TIMEOUT) now = want; else if (r2 != VK_SUCCESS) r = r2;
            }
        } else {
            r = VK_ERROR_DEVICE_LOST;
        }
        for (;;) {
            pthread_mutex_lock(&pq->mu);
            struct nvg_cb *cb = pq->fly_head;
            if (r != VK_SUCCESS) pq->lost = 1;
            if (!cb || (r == VK_SUCCESS && cb->pvalue > now)) {
                if (r == VK_SUCCESS && now > pq->completed) pq->completed = now;
                pthread_mutex_unlock(&pq->mu);
                break;
            }
            pq->fly_head = cb->next_cb;
            if (!pq->fly_head) pq->fly_tail = NULL;
            if (r == VK_SUCCESS) pq->completed = cb->pvalue;
            pthread_mutex_unlock(&pq->mu);
            finish(pq, cb, r);
        }
    }
}

/* ---- barriers ------------------------------------------------------------------------------------------------ */
static int record_barrier(struct nvg_pq *pq, VkCommandBuffer vk, const struct nvg_hz_barriers *b)
{
    if (!b->src_stages && !b->src_access && !b->image_count) return 0;
    VkImageMemoryBarrier2 stack[16], *im = stack;
    if (b->image_count > 16 && !(im = malloc(b->image_count * sizeof *im))) return -1;
    for (size_t i = 0; i < b->image_count; i++) {
        const struct nvg_hz_image_barrier *x = &b->image[i];
        VkImage image = VK_NULL_HANDLE;
        VkImageAspectFlags aspect = 0;
        if (!pq->image_lookup || pq->image_lookup(pq->image_ctx, x->rid, &image, &aspect) || !image) {
            if (im != stack) free(im);
            return -1;
        }
        im[i] = (VkImageMemoryBarrier2){ VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2, NULL,
            x->src_stages ? x->src_stages : VK_PIPELINE_STAGE_2_NONE, x->src_access,
            x->dst_stages, x->dst_access, (VkImageLayout)x->old_layout, (VkImageLayout)x->new_layout,
            VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, image,
            { aspect, x->base_mip, x->mip_count, x->base_layer, x->layer_count } };
    }
    VkMemoryBarrier2 mb = { VK_STRUCTURE_TYPE_MEMORY_BARRIER_2, NULL, b->src_stages, b->src_access,
                            b->dst_stages, b->dst_access };
    int has_mb = b->src_stages || b->src_access;
    VkDependencyInfo di = { VK_STRUCTURE_TYPE_DEPENDENCY_INFO, NULL, 0, has_mb ? 1u : 0u, has_mb ? &mb : NULL,
                            0, NULL, (uint32_t)b->image_count, b->image_count ? im : NULL };
    pq->vk.CmdPipelineBarrier2(vk, &di);
    if (im != stack) free(im);
    return 0;
}

/* Submit thread, in submission order: resolve the command buffer's first uses against the queue and record them into
 * its prologue. Returns 1 when a prologue must run before it, 0 when none, and sets cb->prep on failure. */
static int prepare(struct nvg_pq *pq, struct nvg_cb *cb)
{
    cb->prep = cb->error;
    if (cb->prep != VK_SUCCESS || !cb->hz) return 0;
    struct nvg_hz_barriers b = { 0 };
    int rc;
    pthread_mutex_lock(&pq->hz_mu);
    for (;;) {
        b.image = pq->ib; b.image_cap = pq->ib_cap;
        rc = nvg_hz_resolve(pq->hz, cb->hz, &b);
        if (rc != 1) break;
        size_t nc = b.image_needed + 16;
        struct nvg_hz_image_barrier *n = realloc(pq->ib, nc * sizeof *n);
        if (!n) { rc = -2; break; }
        pq->ib = n; pq->ib_cap = nc;
    }
    pthread_mutex_unlock(&pq->hz_mu);
    if (rc) { cb->prep = rc == -2 ? VK_ERROR_OUT_OF_HOST_MEMORY : VK_ERROR_UNKNOWN; return 0; }
    if (!b.src_stages && !b.src_access && !b.image_count) return 0;
    VkResult r;
    if (!cb->prologue) {
        VkCommandBufferAllocateInfo ai = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, NULL, cb->pool,
                                           VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1 };
        r = pq->vk.AllocateCommandBuffers(pq->dev, &ai, &cb->prologue);
    } else {
        r = pq->vk.ResetCommandBuffer(cb->prologue, 0);
    }
    VkCommandBufferBeginInfo bi = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, NULL,
                                    VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT, NULL };
    if (r == VK_SUCCESS) r = pq->vk.BeginCommandBuffer(cb->prologue, &bi);
    if (r == VK_SUCCESS && record_barrier(pq, cb->prologue, &b)) r = VK_ERROR_UNKNOWN;
    if (r == VK_SUCCESS) r = pq->vk.EndCommandBuffer(cb->prologue);
    cb->prep = r;
    return r == VK_SUCCESS;
}

/* ---- watcher --------------------------------------------------------------------------------------------------- */
/* under wmu: make the watcher look at its lists again */
static void wake_locked(struct nvg_pq *pq)
{
    if (!pq->wstarted) return;
    VkSemaphoreSignalInfo si = { VK_STRUCTURE_TYPE_SEMAPHORE_SIGNAL_INFO, NULL, pq->wake, pq->wake_val + 1 };
    if (pq->sf.SignalSemaphore(pq->dev, &si) == VK_SUCCESS) pq->wake_val++;
    pthread_cond_broadcast(&pq->wcv);
}

static void *watch_main(void *arg)
{
    struct nvg_pq *pq = arg;
    VkSemaphore *sems = NULL; uint64_t *vals = NULL; size_t cap = 0;
    struct notify *fire = NULL; size_t capfire = 0;
    for (;;) {
        pthread_mutex_lock(&pq->wmu);
        while (!pq->wstop && pq->wlost && !pq->nnotes) pthread_cond_wait(&pq->wcv, &pq->wmu);
        if (pq->wstop) { pthread_mutex_unlock(&pq->wmu); break; }
        size_t n = 1 + pq->nnotes + pq->nblocked, nf = 0;
        if (n > cap) {
            VkSemaphore *ns = realloc(sems, n * sizeof *ns);
            uint64_t *nv = realloc(vals, n * sizeof *nv);
            if (ns) sems = ns;
            if (nv) vals = nv;
            if (!ns || !nv) { pthread_mutex_unlock(&pq->wmu); continue; }
            cap = n;
        }
        size_t k = 0;
        sems[k] = pq->wake; vals[k++] = pq->wake_val + 1;
        for (size_t i = 0; i < pq->nnotes; i++) { sems[k] = pq->notes[i].tl->sem; vals[k++] = pq->notes[i].value; }
        for (size_t i = 0; i < pq->nblocked; i++) { sems[k] = pq->blocked[i].sem; vals[k++] = pq->blocked[i].value; }
        int lost = pq->wlost;
        pq->wwaiting = 1;
        pthread_mutex_unlock(&pq->wmu);

        VkResult r = VK_SUCCESS;
        if (!lost) {
            VkSemaphoreWaitInfo wi = { VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO, NULL, VK_SEMAPHORE_WAIT_ANY_BIT,
                                       (uint32_t)k, sems, vals };
            r = pq->vk.WaitSemaphores(pq->dev, &wi, WAIT_SLICE_NS);
            if (r == VK_TIMEOUT) continue;
        }
        int kick = 0;
        pthread_mutex_lock(&pq->wmu);
        pq->wwaiting = 0;
        for (size_t i = 0; i < pq->ndead; i++) pq->vk.DestroySemaphore(pq->dev, pq->dead[i], NULL);
        pq->ndead = 0;
        if (r != VK_SUCCESS) pq->wlost = 1;
        for (size_t i = 0; i < pq->nnotes;) {
            struct notify *x = &pq->notes[i];
            int reached = !pq->wlost && counter(pq, x->tl->sem) >= x->value;
            if (!reached && !pq->wlost) { i++; continue; }
            if (growz((void **)&fire, &capfire, nf, sizeof *fire)) break;
            fire[nf] = *x; fire[nf++].value = reached ? 0 : (uint64_t)-1;   /* status, carried in value */
            pq->notes[i] = pq->notes[--pq->nnotes];
        }
        for (size_t i = 0; i < pq->nblocked && !kick; i++)
            if (pq->wlost || counter(pq, pq->blocked[i].sem) >= pq->blocked[i].value) kick = 1;
        if (kick) pq->nblocked = 0;       /* the submit thread publishes what is still blocked */
        pthread_mutex_unlock(&pq->wmu);
        for (size_t i = 0; i < nf; i++) fire[i].fn(fire[i].ctx, fire[i].value ? -1 : 0);
        if (kick) nvg_pq_kick(pq);
    }
    free(sems); free(vals); free(fire);
    return NULL;
}

int nvg_pq_set_sync(struct nvg_pq *pq, const struct nvg_vk_sync_fns *f, uint32_t timestamp_bits)
{
    if (!f || !f->SignalSemaphore) return -1;
    pthread_mutex_lock(&pq->wmu);
    if (pq->has_sync) { pthread_mutex_unlock(&pq->wmu); return 0; }
    pq->sf = *f;
    pq->ts_bits = (f->CreateQueryPool && f->DestroyQueryPool && f->CmdResetQueryPool && f->CmdWriteTimestamp2 &&
                   f->GetQueryPoolResults) ? timestamp_bits : 0;
    VkResult r;
    pq->wake = timeline_create(pq->dev, &pq->vk, 0, &r);
    if (!pq->wake) { pthread_mutex_unlock(&pq->wmu); return r; }
    if (pthread_create(&pq->watch_thr, NULL, watch_main, pq)) {
        pq->vk.DestroySemaphore(pq->dev, pq->wake, NULL); pq->wake = VK_NULL_HANDLE;
        pthread_mutex_unlock(&pq->wmu);
        return VK_ERROR_INITIALIZATION_FAILED;
    }
    pq->wstarted = 1;
    pthread_mutex_unlock(&pq->wmu);
    pthread_mutex_lock(&pq->mu);
    pq->has_sync = 1;               /* read by nvg_cb_create and the submit thread under mu */
    pthread_mutex_unlock(&pq->mu);
    return 0;
}

int nvg_pq_notify(struct nvg_pq *pq, struct nvg_timeline *tl, uint64_t value, nvg_notify_fn fn, void *ctx)
{
    if (!fn || !tl) return -1;
    pthread_mutex_lock(&pq->wmu);
    if (!pq->wstarted) { pthread_mutex_unlock(&pq->wmu); return -1; }
    if (pq->wlost || pq->wstop) { pthread_mutex_unlock(&pq->wmu); fn(ctx, -1); return 0; }
    if (counter(pq, tl->sem) >= value) { pthread_mutex_unlock(&pq->wmu); fn(ctx, 0); return 0; }
    if (growz((void **)&pq->notes, &pq->capnotes, pq->nnotes, sizeof *pq->notes)) { pthread_mutex_unlock(&pq->wmu); return -1; }
    pq->notes[pq->nnotes++] = (struct notify){ tl, value, fn, ctx };
    wake_locked(pq);
    pthread_mutex_unlock(&pq->wmu);
    return 0;
}

void nvg_pq_destroy_timeline(struct nvg_pq *pq, VkSemaphore sem)
{
    if (!sem) return;
    pthread_mutex_lock(&pq->wmu);
    for (size_t i = 0; i < pq->nblocked;) {
        if (pq->blocked[i].sem == sem) pq->blocked[i] = pq->blocked[--pq->nblocked]; else i++;
    }
    if (pq->wwaiting && !growz((void **)&pq->dead, &pq->capdead, pq->ndead, sizeof *pq->dead)) {
        pq->dead[pq->ndead++] = sem;
        wake_locked(pq);
    } else {
        pq->vk.DestroySemaphore(pq->dev, sem, NULL);
    }
    pthread_mutex_unlock(&pq->wmu);
}

void nvg_pq_kick(struct nvg_pq *pq)
{
    pthread_mutex_lock(&pq->mu);
    pq->kicked = 1;
    WORK_WAKE(pq);
    pthread_mutex_unlock(&pq->mu);
}

int nvg_pq_signal(struct nvg_pq *pq, struct nvg_timeline *tl, uint64_t value)
{
    if (!pq->has_sync || !tl) return -1;
    pthread_mutex_lock(&pq->sig_mu);
    uint64_t cur = counter(pq, tl->sem), pend = atomic_load(&tl->pending);
    if (value <= cur || value <= pend) { pthread_mutex_unlock(&pq->sig_mu); return 1; }
    VkResult r;
    if (pend > cur && !tl->foreign) {
        /* GPU signals of this timeline are still pending: Vulkan wants this one after them, so it goes in the queue */
        VkSemaphoreSubmitInfo s = { VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO, NULL, tl->sem, value,
                                    VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, 0 };
        VkSubmitInfo2 si = { VK_STRUCTURE_TYPE_SUBMIT_INFO_2, NULL, 0, 0, NULL, 0, NULL, 1, &s };
        r = pq->vk.QueueSubmit2(pq->queue, 1, &si, VK_NULL_HANDLE);
    } else {
        VkSemaphoreSignalInfo si = { VK_STRUCTURE_TYPE_SEMAPHORE_SIGNAL_INFO, NULL, tl->sem, value };
        r = pq->sf.SignalSemaphore(pq->dev, &si);
    }
    if (r == VK_SUCCESS) amax(&tl->pending, value);
    pthread_mutex_unlock(&pq->sig_mu);
    if (r != VK_SUCCESS) {
        if (r == VK_ERROR_DEVICE_LOST) { pthread_mutex_lock(&pq->mu); pq->lost = 1; pthread_mutex_unlock(&pq->mu); }
        return r;
    }
    nvg_pq_kick(pq);
    return 0;
}

/* ---- sparse binds ---------------------------------------------------------------------------------------------- */
int nvg_pq_set_sparse(struct nvg_pq *pq, PFN_vkQueueBindSparse bind)
{
    VkResult r;
    if (!bind) return -1;
    pthread_mutex_lock(&pq->sig_mu);
    pq->sparse_val = pq->sparse_waited = 0;
    pq->sparse_sem = timeline_create(pq->dev, &pq->vk, 0, &r);
    pq->bind_sparse = pq->sparse_sem ? bind : NULL;
    pthread_mutex_unlock(&pq->sig_mu);
    return pq->bind_sparse ? 0 : -1;
}
/* The binds execute after every submission already made to the queue and before every later one. */
int nvg_pq_bind_sparse(struct nvg_pq *pq, const VkBindSparseInfo *binds)
{
    pthread_mutex_lock(&pq->sig_mu);
    if (!pq->bind_sparse) { pthread_mutex_unlock(&pq->sig_mu); return -1; }
    pthread_mutex_lock(&pq->mu);
    const uint64_t done = pq->submitted;
    pthread_mutex_unlock(&pq->mu);
    VkSemaphore waits[2] = { pq->timeline, pq->sparse_sem };
    const uint64_t wv[2] = { done, pq->sparse_val }, sv = pq->sparse_val + 1;   /* after the earlier binds too */
    VkTimelineSemaphoreSubmitInfo tl = { VK_STRUCTURE_TYPE_TIMELINE_SEMAPHORE_SUBMIT_INFO, NULL, 2, wv, 1, &sv };
    VkBindSparseInfo bi = *binds;
    bi.pNext = &tl;
    bi.waitSemaphoreCount = 2; bi.pWaitSemaphores = waits;
    bi.signalSemaphoreCount = 1; bi.pSignalSemaphores = &pq->sparse_sem;
    VkResult r = pq->bind_sparse(pq->queue, 1, &bi, VK_NULL_HANDLE);
    if (r == VK_SUCCESS) pq->sparse_val = sv;
    pthread_mutex_unlock(&pq->sig_mu);
    if (r == VK_ERROR_DEVICE_LOST) { pthread_mutex_lock(&pq->mu); pq->lost = 1; pthread_mutex_unlock(&pq->mu); }
    return r;
}

/* ---- submission ---------------------------------------------------------------------------------------------- */
/* Whether a wait can be met by what is already handed to the queue, set by the host, or reached. */
static int wait_ok(struct nvg_pq *pq, const struct op *w)
{
    return atomic_load(&w->tl->pending) >= w->value || counter(pq, w->tl->sem) >= w->value;
}
static int part_ok(struct nvg_pq *pq, const struct part *p)
{
    for (uint32_t i = 0; i < p->nwaits; i++) if (!wait_ok(pq, &p->waits[i])) return 0;
    return 1;
}
/* Adds a part to the batch: its signals that would not raise the value are left out (Metal: no change; Vulkan: a
 * signal must be larger than the previous one), the others become the timeline's pending value. */
static void take_signals(struct nvg_pq *pq, struct part *p)
{
    for (uint32_t i = 0; i < p->nsignals; i++) {
        struct op *s = &p->signals[i];
        uint64_t have = atomic_load(&s->tl->pending);
        if (s->tl->foreign) { uint64_t c = counter(pq, s->tl->sem); if (c > have) have = c; }
        s->skip = s->value <= have;
        if (!s->skip) amax(&s->tl->pending, s->value);
    }
}

struct ent { struct nvg_cb *cb; uint32_t part; };
struct scratch {
    struct ent *e; size_t ne, cape;
    VkSubmitInfo2 *infos; size_t capinfos;
    VkCommandBufferSubmitInfo *cbis; size_t capcbis;
    VkSemaphoreSubmitInfo *sems; size_t capsems;
    struct nvg_cq **blocked; size_t nblocked, capblocked;
    struct wsem *fw; size_t nfw, capfw;
};

static int cq_blocked(const struct scratch *s, const struct nvg_cq *cq)
{
    for (size_t i = 0; i < s->nblocked; i++) if (s->blocked[i] == cq) return 1;
    return 0;
}

static void held_remove(struct nvg_cb **head, struct nvg_cb **tail, struct nvg_cb *cb)
{
    struct nvg_cb *prev = NULL;
    for (struct nvg_cb *x = *head; x; prev = x, x = x->next_cb) {
        if (x != cb) continue;
        if (prev) prev->next_cb = x->next_cb; else *head = x->next_cb;
        if (*tail == x) *tail = prev;
        x->next_cb = NULL;
        return;
    }
}

static void *submit_main(void *arg)
{
    struct nvg_pq *pq = arg;
    struct nvg_cb *held = NULL, *held_tail = NULL;
    struct scratch s = { 0 };
    int idle_stop = 0, did = 0;
    for (;;) {
        if (did && pq->sub_spin_us) {
            /* after a batch: poll for the next commit before sleeping; a poll that runs out makes the next 16 sleep at once */
            if (pq->sub_spin_skip) pq->sub_spin_skip--;
            else {
                const unsigned seq0 = atomic_load_explicit(&pq->work_seq, memory_order_acquire);
                struct timespec t0, t1;
                int seen = 0;
                clock_gettime(CLOCK_MONOTONIC, &t0);
                for (;;) {
                    if (atomic_load_explicit(&pq->work_seq, memory_order_acquire) != seq0) { seen = 1; break; }
                    clock_gettime(CLOCK_MONOTONIC, &t1);
                    if ((t1.tv_sec - t0.tv_sec) * 1000000000ll + (t1.tv_nsec - t0.tv_nsec) >= (long long)pq->sub_spin_us * 1000ll) break;
                }
                if (!seen) pq->sub_spin_skip = 16;
            }
        }
        did = 1;
        pthread_mutex_lock(&pq->mu);
        while (!pq->sub_head && !pq->kicked && !pq->stop) pthread_cond_wait(&pq->work, &pq->mu);
        struct nvg_cb *nw = pq->sub_head;
        pq->sub_head = pq->sub_tail = NULL;
        pq->kicked = 0;
        int lost = pq->lost, stop = pq->stop;
        uint64_t base = pq->submitted;
        for (struct nvg_cb *t = nw; t; t = t->next_cb) t->taken = 1;
        if (nw) pthread_cond_broadcast(&pq->state);
        pthread_mutex_unlock(&pq->mu);
        while (nw) { struct nvg_cb *nx = nw->next_cb; push(&held, &held_tail, nw); nw = nx; }
        if (!held) { if (stop) break; continue; }
        if (lost || idle_stop) {
            /* nothing more reaches the GPU: what is held ends now (on a stop, what could never go) */
            while (held) {
                struct nvg_cb *cb = held; held = cb->next_cb; cb->next_cb = NULL;
                finish(pq, cb, lost ? VK_ERROR_DEVICE_LOST : VK_ERROR_UNKNOWN);
            }
            held_tail = NULL;
            if (stop) break;
            continue;
        }

        /* ---- build the batch (under sig_mu: the pending values are the driver's) ---- */
        struct nvg_cb *failed = NULL;
        s.ne = 0;
        pthread_mutex_lock(&pq->sig_mu);
        for (int added = 1; added;) {
            added = 0;
            s.nblocked = 0;
            for (struct nvg_cb *cb = held, *nx; cb; cb = nx) {
                nx = cb->next_cb;
                if (cq_blocked(&s, cb->cq)) continue;
                uint32_t p = cb->next + cb->inbatch;
                if (p == 0 && cb->error != VK_SUCCESS) {   /* recording failed: it never reaches the driver */
                    cb->prep = cb->error;
                    held_remove(&held, &held_tail, cb);
                    cb->next_cb = failed; failed = cb;
                    continue;
                }
                while (p < cb->nparts && part_ok(pq, &cb->parts[p])) {
                    if (p == 0 && !cb->ready0) {
                        int pro = prepare(pq, cb);
                        if (cb->prep != VK_SUCCESS) break;
                        cb->run_prologue = pro;
                        cb->ready0 = 1;
                    }
                    if (growz((void **)&s.e, &s.cape, s.ne, sizeof *s.e)) break;
                    take_signals(pq, &cb->parts[p]);
                    s.e[s.ne++] = (struct ent){ cb, p };
                    cb->inbatch++; p++; added = 1;
                }
                if (p == 0 && cb->prep != VK_SUCCESS) {
                    /* its hazards cannot be resolved: it ends with the error, not submitted */
                    held_remove(&held, &held_tail, cb);
                    cb->next_cb = failed; failed = cb;
                    continue;
                }
                if (p < cb->nparts && !growz((void **)&s.blocked, &s.capblocked, s.nblocked, sizeof *s.blocked))
                    s.blocked[s.nblocked++] = cb->cq;
            }
        }

        VkResult r = VK_SUCCESS;
        uint32_t nlast = 0;
        uint64_t k0 = 0, k1 = 0;
        if (s.ne) {
            size_t nsem = 0;
            for (size_t i = 0; i < s.ne; i++) {
                const struct part *pt = &s.e[i].cb->parts[s.e[i].part];
                nsem += pt->nwaits + pt->nsignals + 2;
            }
            nsem++;   /* the wait for sparse binds */
            if (growz((void **)&s.infos, &s.capinfos, s.ne, sizeof *s.infos) ||
                growz((void **)&s.cbis, &s.capcbis, 2 * s.ne, sizeof *s.cbis) ||
                growz((void **)&s.sems, &s.capsems, nsem, sizeof *s.sems)) {
                r = VK_ERROR_OUT_OF_HOST_MEMORY;
            } else {
                size_t ks = 0, kc = 0;
                for (size_t i = 0; i < s.ne; i++) {
                    struct nvg_cb *cb = s.e[i].cb;
                    const struct part *pt = &cb->parts[s.e[i].part];
                    VkSemaphoreSubmitInfo *w = &s.sems[ks];
                    uint32_t nw = pt->nwaits;
                    if (!i && pq->sparse_val > pq->sparse_waited) {   /* covers everything later in submission order */
                        s.sems[ks++] = (VkSemaphoreSubmitInfo){ VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO, NULL, pq->sparse_sem,
                                                                pq->sparse_val, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, 0 };
                        pq->sparse_waited = pq->sparse_val;
                        nw++;
                    }
                    for (uint32_t j = 0; j < pt->nwaits; j++)
                        s.sems[ks++] = (VkSemaphoreSubmitInfo){ VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO, NULL,
                            pt->waits[j].tl->sem, pt->waits[j].value, pt->waits[j].stages, 0 };
                    VkSemaphoreSubmitInfo *sg = &s.sems[ks];
                    for (uint32_t j = 0; j < pt->nsignals; j++)
                        if (!pt->signals[j].skip)
                            s.sems[ks++] = (VkSemaphoreSubmitInfo){ VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO, NULL,
                                pt->signals[j].tl->sem, pt->signals[j].value, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, 0 };
                    if (s.e[i].part + 1 == cb->nparts) {
                        /* the last part: the logical and physical timelines */
                        cb->pvalue = base + ++nlast;
                        s.sems[ks++] = (VkSemaphoreSubmitInfo){ VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO, NULL,
                            cb->cq->timeline, cb->value, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, 0 };
                        s.sems[ks++] = (VkSemaphoreSubmitInfo){ VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO, NULL,
                            pq->timeline, cb->pvalue, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, 0 };
                    }
                    VkCommandBufferSubmitInfo *c = &s.cbis[kc];
                    if (s.e[i].part == 0 && cb->run_prologue)
                        s.cbis[kc++] = (VkCommandBufferSubmitInfo){ VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO, NULL,
                                                                    cb->prologue, 0 };
                    s.cbis[kc++] = (VkCommandBufferSubmitInfo){ VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO, NULL, pt->vk, 0 };
                    s.infos[i] = (VkSubmitInfo2){ VK_STRUCTURE_TYPE_SUBMIT_INFO_2, NULL, 0, nw, nw ? w : NULL,
                                                  (uint32_t)(&s.cbis[kc] - c), c, (uint32_t)(&s.sems[ks] - sg), sg };
                }
                for (size_t i = 0; i < s.ne; i++)
                    atomic_store(&s.e[i].cb->submit_attempted, 1);
                k0 = nvg_host_ns();
                r = pq->vk.QueueSubmit2(pq->queue, (uint32_t)s.ne, s.infos, VK_NULL_HANDLE);
                k1 = nvg_host_ns();
            }
        }
        pthread_mutex_unlock(&pq->sig_mu);
        for (struct nvg_cb *cb = failed, *nx; cb; cb = nx) { nx = cb->next_cb; cb->next_cb = NULL; finish(pq, cb, cb->prep); }

        if (r != VK_SUCCESS) {
            /* nothing of this batch reached the GPU, and parts of it may have waited on each other: the queue is lost */
            pthread_mutex_lock(&pq->mu);
            pq->lost = 1;
            pthread_mutex_unlock(&pq->mu);
            for (size_t i = 0; i < s.ne; i++) s.e[i].cb->inbatch = 0;
            while (held) {
                struct nvg_cb *cb = held; held = cb->next_cb; cb->next_cb = NULL;
                finish(pq, cb, r);
            }
            held_tail = NULL;
            continue;
        }

        /* ---- after the submit: states, handlers, the in-flight list ---- */
        struct nvg_cb *sched = NULL, *sched_tail = NULL;
        pthread_mutex_lock(&pq->mu);
        pq->submitted = base + nlast;
        for (size_t i = 0; i < s.ne; i++) {
            struct nvg_cb *cb = s.e[i].cb;
            if (s.e[i].part == 0) cb->k0 = k0;
            if (!cb->inbatch) continue;          /* already done for this command buffer */
            cb->next += cb->inbatch;
            cb->inbatch = 0;
            if (cb->next < cb->nparts) continue;
            cb->k1 = k1;
            atomic_store(&cb->status, NVG_CB_SCHEDULED);
            held_remove(&held, &held_tail, cb);
            push(&sched, &sched_tail, cb);
        }
        pthread_cond_broadcast(&pq->state);
        pthread_mutex_unlock(&pq->mu);
        /* pvalue order = order of the last parts in the batch = order of sched (built in entry order) */
        /* every scheduled handler of the batch runs before any of it can complete */
        for (struct nvg_cb *cb = sched; cb; cb = cb->next_cb) run(cb->sched, cb->nsched, cb);
        if (sched) {
            pthread_mutex_lock(&pq->mu);
            for (struct nvg_cb *cb = sched, *nx; cb; cb = nx) { nx = cb->next_cb; push(&pq->fly_head, &pq->fly_tail, cb); }
            WORK_WAKE(pq);
            pthread_mutex_unlock(&pq->mu);
        }

        /* ---- what stays held: its foreign waits go to the watcher (the others move with this queue's work) ---- */
        s.nfw = 0;
        for (struct nvg_cb *cb = held; cb; cb = cb->next_cb) {
            if (cb->next >= cb->nparts) continue;
            const struct part *pt = &cb->parts[cb->next];
            for (uint32_t j = 0; j < pt->nwaits; j++)
                if (pt->waits[j].tl->foreign && !growz((void **)&s.fw, &s.capfw, s.nfw, sizeof *s.fw))
                    s.fw[s.nfw++] = (struct wsem){ pt->waits[j].tl->sem, pt->waits[j].value };
        }
        pthread_mutex_lock(&pq->wmu);
        if (pq->wstarted && (s.nfw || pq->nblocked)) {
            if (!growz((void **)&pq->blocked, &pq->capblocked, s.nfw, sizeof *pq->blocked)) {
                if (s.nfw) memcpy(pq->blocked, s.fw, s.nfw * sizeof *s.fw);
                pq->nblocked = s.nfw;
            }
            wake_locked(pq);
        }
        pthread_mutex_unlock(&pq->wmu);
        /* a stop with held work that this pass could not move: it can never go */
        if (stop && !s.ne && held) idle_stop = 1, nvg_pq_kick(pq);
        else if (stop && held) nvg_pq_kick(pq);
    }
    free(s.e); free(s.infos); free(s.cbis); free(s.sems); free(s.blocked); free(s.fw);
    return NULL;
}

/* ---- physical queue ------------------------------------------------------------------------------------------ */
struct nvg_pq *nvg_pq_create(VkDevice dev, const struct nvg_vk_fns *vk, VkQueue queue, uint32_t family, uint32_t flags,
                             VkResult *vr)
{
    struct nvg_pq *pq = calloc(1, sizeof *pq);
    *vr = VK_ERROR_OUT_OF_HOST_MEMORY;
    if (!pq) return NULL;
    pq->dev = dev; pq->vk = *vk; pq->queue = queue; pq->family = family;
    pq->exportable = (flags & NVG_PQ_EXPORTABLE) != 0;
    {   /* A command buffer's completion reaches the app through a sleep in the driver's event wait (an IOConnect call in
         * the kernel and a thread wake-up: ~50 us of the ~94 us round trip of an empty command buffer, K1 12-12). The
         * completion thread first polls the timeline for up to NVG_DONE_SPIN_US, which reads memory, so short work is
         * seen as it ends; work that outlasts it makes the next 16 waits sleep at once (a frame of milliseconds costs
         * one spin, not one per command buffer). K1 12-12, MetalTest on the RTX 5050 (2 rounds): 50 and 100 us take ~20 us
         * off a command buffer with one dispatch, the empty one and the 3D scene do not change, no more CPU; 100 is the
         * default. NVG_DONE_SPIN_US=0 always sleeps. */
        const char *e = getenv("NVG_DONE_SPIN_US");
        long v = e ? strtol(e, NULL, 10) : 100;
        pq->spin_us = v > 0 ? (uint32_t)(v > 1000 ? 1000 : v) : 0;
        /* the same for the submit thread's hand-off (commit -> submit_main), opt-in until measured */
        e = getenv("NVG_SUBMIT_SPIN_US");
        v = e ? strtol(e, NULL, 10) : 0;
        pq->sub_spin_us = v > 0 ? (uint32_t)(v > 1000 ? 1000 : v) : 0;
    }
    pq->timeline = timeline_create(dev, vk, pq->exportable, vr);
    if (!pq->timeline) { free(pq); return NULL; }
    pthread_mutex_init(&pq->mu, NULL);
    pthread_cond_init(&pq->work, NULL);
    pthread_cond_init(&pq->state, NULL);
    pthread_mutex_init(&pq->hz_mu, NULL);
    pthread_mutex_init(&pq->sig_mu, NULL);
    pthread_mutex_init(&pq->wmu, NULL);
    pthread_cond_init(&pq->wcv, NULL);
    if (!(pq->hz = nvg_hz_create())) goto fail;
    if (pthread_create(&pq->submit_thr, NULL, submit_main, pq)) goto fail;
    if (pthread_create(&pq->done_thr, NULL, done_main, pq)) {
        pthread_mutex_lock(&pq->mu); pq->stop = 1; WORK_WAKE(pq); pthread_mutex_unlock(&pq->mu);
        pthread_join(pq->submit_thr, NULL);
        goto fail;
    }
    *vr = VK_SUCCESS;
    return pq;
fail:
    nvg_hz_destroy(pq->hz);
    pthread_mutex_destroy(&pq->hz_mu);
    pthread_mutex_destroy(&pq->sig_mu);
    pthread_mutex_destroy(&pq->wmu); pthread_cond_destroy(&pq->wcv);
    vk->DestroySemaphore(dev, pq->timeline, NULL);
    pthread_mutex_destroy(&pq->mu); pthread_cond_destroy(&pq->work); pthread_cond_destroy(&pq->state);
    free(pq);
    *vr = VK_ERROR_INITIALIZATION_FAILED;
    return NULL;
}

void nvg_pq_destroy(struct nvg_pq *pq)
{
    if (!pq) return;
    pthread_mutex_lock(&pq->mu);
    pq->stop = 1;
    WORK_WAKE(pq);
    pthread_mutex_unlock(&pq->mu);
    pthread_join(pq->submit_thr, NULL);        /* drains what was committed (held work that cannot go ends in error) */
    pthread_mutex_lock(&pq->mu);
    WORK_WAKE(pq);
    pthread_mutex_unlock(&pq->mu);
    pthread_join(pq->done_thr, NULL);          /* waits for the GPU */
    if (pq->wstarted) {
        pthread_mutex_lock(&pq->wmu);
        pq->wstop = 1;
        wake_locked(pq);
        pthread_mutex_unlock(&pq->wmu);
        pthread_join(pq->watch_thr, NULL);
        for (size_t i = 0; i < pq->nnotes; i++) pq->notes[i].fn(pq->notes[i].ctx, -1);   /* never reached */
        for (size_t i = 0; i < pq->ndead; i++) pq->vk.DestroySemaphore(pq->dev, pq->dead[i], NULL);
        pq->vk.DestroySemaphore(pq->dev, pq->wake, NULL);
    }
    for (struct qpool *q = pq->qpools, *nx; q; q = nx) { nx = q->next; pq->sf.DestroyQueryPool(pq->dev, q->pool, NULL); free(q); }
    pq->vk.DestroySemaphore(pq->dev, pq->timeline, NULL);
    if (pq->sparse_sem) pq->vk.DestroySemaphore(pq->dev, pq->sparse_sem, NULL);
    pthread_mutex_destroy(&pq->mu); pthread_cond_destroy(&pq->work); pthread_cond_destroy(&pq->state);
    nvg_hz_destroy(pq->hz);
    pthread_mutex_destroy(&pq->hz_mu);
    pthread_mutex_destroy(&pq->sig_mu);
    pthread_mutex_destroy(&pq->wmu); pthread_cond_destroy(&pq->wcv);
    free(pq->ib); free(pq->qfree); free(pq->notes); free(pq->blocked); free(pq->dead);
    free(pq);
}

/* B5 (device rebuild): the queue's objects on a lost device end, the structs stay (nvg_queue.h) */
void nvg_pq_wait_idle_lost(struct nvg_pq *pq, PFN_vkDeviceWaitIdle wait_idle)
{
    pthread_mutex_lock(&pq->sig_mu);
    (void)wait_idle(pq->dev);
    pthread_mutex_unlock(&pq->sig_mu);
}
int nvg_pq_detach(struct nvg_pq *pq)
{
    pthread_mutex_lock(&pq->mu);
    int lost = pq->lost;
    if (lost) { pq->stop = 1; WORK_WAKE(pq); }
    pthread_mutex_unlock(&pq->mu);
    if (!lost) return -1;
    pthread_join(pq->submit_thr, NULL);        /* everything committed ends in error (lost) */
    pthread_mutex_lock(&pq->mu); WORK_WAKE(pq); pthread_mutex_unlock(&pq->mu);
    pthread_join(pq->done_thr, NULL);
    if (pq->wstarted) {
        pthread_mutex_lock(&pq->wmu);
        pq->wstop = 1;
        wake_locked(pq);
        pthread_mutex_unlock(&pq->wmu);
        pthread_join(pq->watch_thr, NULL);
        for (size_t i = 0; i < pq->nnotes; i++) pq->notes[i].fn(pq->notes[i].ctx, -1);   /* the lost device never reaches them */
        for (size_t i = 0; i < pq->ndead; i++) pq->vk.DestroySemaphore(pq->dev, pq->dead[i], NULL);
        pq->vk.DestroySemaphore(pq->dev, pq->wake, NULL);
        pq->wake = VK_NULL_HANDLE;
        pq->nnotes = pq->ndead = pq->nblocked = 0;
        pq->wstarted = pq->wstop = pq->wlost = pq->wwaiting = 0;
    }
    pq->has_sync = 0;                          /* nvg_pq_set_sync again on the new device (the sync package) */
    for (struct qpool *q = pq->qpools, *nx; q; q = nx) { nx = q->next; pq->sf.DestroyQueryPool(pq->dev, q->pool, NULL); free(q); }
    pq->qpools = NULL; pq->nqfree = 0;
    /* the caller's gate keeps queues from being made or freed meanwhile; cq->mu is taken without pq->mu (lock order) */
    for (struct nvg_cq *cq = pq->cqs; cq; cq = cq->next_cq) {
        pthread_mutex_lock(&cq->mu);
        for (struct nvg_cb *cb = cq->all; cb; cb = cb->next_all) {
            if (cb->pool) pq->vk.DestroyCommandPool(pq->dev, cb->pool, NULL);   /* frees part 0, the parts and the prologue */
            cb->pool = VK_NULL_HANDLE; cb->vk = cb->prologue = VK_NULL_HANDLE; cb->nxvk = 0;
            cb->qpool = VK_NULL_HANDLE; cb->qidx = 0;
        }
        pq->vk.DestroySemaphore(pq->dev, cq->timeline, NULL);
        cq->timeline = VK_NULL_HANDLE;
        pthread_mutex_unlock(&cq->mu);
    }
    pq->vk.DestroySemaphore(pq->dev, pq->timeline, NULL);
    pq->timeline = VK_NULL_HANDLE;
    if (pq->sparse_sem) pq->vk.DestroySemaphore(pq->dev, pq->sparse_sem, NULL);
    pq->sparse_sem = VK_NULL_HANDLE; pq->bind_sparse = NULL;   /* nvg_pq_set_sparse again on the new device */
    return 0;
}
VkResult nvg_pq_attach(struct nvg_pq *pq, VkDevice dev, const struct nvg_vk_fns *vk, VkQueue queue)
{
    VkResult r;
    pq->dev = dev; pq->vk = *vk; pq->queue = queue;
    pthread_mutex_lock(&pq->mu);
    pq->completed = pq->submitted;             /* values go on from where the lost device stopped */
    pthread_mutex_unlock(&pq->mu);
    if (!(pq->timeline = timeline_create_at(dev, vk, pq->exportable, pq->submitted, &r))) return r;
    for (struct nvg_cq *cq = pq->cqs; cq; cq = cq->next_cq) {
        pthread_mutex_lock(&cq->mu);
        cq->timeline = timeline_create_at(dev, vk, 0, cq->enq_value, &r);
        pthread_mutex_unlock(&cq->mu);
        if (!cq->timeline) return r;
    }
    pthread_mutex_lock(&pq->mu);
    pq->lost = pq->stop = pq->kicked = 0;
    pthread_mutex_unlock(&pq->mu);
    if (pthread_create(&pq->submit_thr, NULL, submit_main, pq)) return VK_ERROR_INITIALIZATION_FAILED;
    if (pthread_create(&pq->done_thr, NULL, done_main, pq)) {
        pthread_mutex_lock(&pq->mu); pq->stop = 1; pq->lost = 1; WORK_WAKE(pq); pthread_mutex_unlock(&pq->mu);
        pthread_join(pq->submit_thr, NULL);
        return VK_ERROR_INITIALIZATION_FAILED;
    }
    return VK_SUCCESS;
}

uint32_t nvg_pq_family(const struct nvg_pq *pq) { return pq->family; }

VkResult nvg_pq_export_timeline(struct nvg_pq *pq, PFN_vkGetSemaphoreFdKHR get_fd, int *fd)
{
    if (!pq->exportable || !get_fd) return VK_ERROR_FEATURE_NOT_PRESENT;
    VkSemaphoreGetFdInfoKHR gi = { VK_STRUCTURE_TYPE_SEMAPHORE_GET_FD_INFO_KHR, NULL, pq->timeline,
                                   VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_OPAQUE_FD_BIT };
    return get_fd(pq->dev, &gi, fd);
}

uint64_t nvg_cb_physical_value(struct nvg_cb *cb)
{
    struct nvg_pq *pq = cb->cq->pq;
    pthread_mutex_lock(&pq->mu);
    uint64_t v = atomic_load(&cb->status) >= NVG_CB_SCHEDULED ? cb->pvalue : 0;
    pthread_mutex_unlock(&pq->mu);
    return v;
}

void nvg_pq_set_image_lookup(struct nvg_pq *pq, nvg_image_lookup_fn fn, void *ctx)
{
    pthread_mutex_lock(&pq->hz_mu); pq->image_lookup = fn; pq->image_ctx = ctx; pthread_mutex_unlock(&pq->hz_mu);
}
struct nvg_hz *nvg_pq_hazards_lock(struct nvg_pq *pq) { pthread_mutex_lock(&pq->hz_mu); return pq->hz; }
void nvg_pq_hazards_unlock(struct nvg_pq *pq) { pthread_mutex_unlock(&pq->hz_mu); }

static int pq_shape(void *ctx, nvg_rid rid, uint32_t *mips, uint32_t *layers)
{
    struct nvg_pq *pq = ctx;
    pthread_mutex_lock(&pq->hz_mu);
    int rc = nvg_hz_shape(pq->hz, rid, mips, layers);
    pthread_mutex_unlock(&pq->hz_mu);
    return rc;
}

uint64_t nvg_pq_completed(struct nvg_pq *pq)
{
    pthread_mutex_lock(&pq->mu); uint64_t v = pq->completed; pthread_mutex_unlock(&pq->mu); return v;
}
uint64_t nvg_pq_submitted(struct nvg_pq *pq)
{
    pthread_mutex_lock(&pq->mu); uint64_t v = pq->submitted; pthread_mutex_unlock(&pq->mu); return v;
}
uint64_t nvg_pq_committed(struct nvg_pq *pq)
{
    pthread_mutex_lock(&pq->mu); uint64_t v = pq->commit_seq; pthread_mutex_unlock(&pq->mu); return v;
}
uint64_t nvg_pq_retired(struct nvg_pq *pq)
{
    pthread_mutex_lock(&pq->mu);
    uint64_t v = pq->pend_head ? pq->pend_head->seq - 1 : pq->commit_seq;
    pthread_mutex_unlock(&pq->mu);
    return v;
}
/* every finish broadcasts pq->state after leaving the pending list: the waiter wakes on the completion that matters,
 * never polls; the timed wait only bounds how late a lost queue is noticed (lost is set without a finish at times) */
int nvg_pq_wait_retired(struct nvg_pq *pq, uint64_t want, uint64_t limit_ns)
{
    struct timespec now, end;
    clock_gettime(CLOCK_MONOTONIC, &now);
    const uint64_t t_end = (uint64_t)now.tv_sec * 1000000000ull + (uint64_t)now.tv_nsec + limit_ns;
    int r = 0;
    pthread_mutex_lock(&pq->mu);
    for (;;) {
        const uint64_t v = pq->pend_head ? pq->pend_head->seq - 1 : pq->commit_seq;
        if (v >= want || pq->lost) break;
        clock_gettime(CLOCK_MONOTONIC, &now);
        const uint64_t t = (uint64_t)now.tv_sec * 1000000000ull + (uint64_t)now.tv_nsec;
        if (t >= t_end) { r = -1; break; }
        const uint64_t step = t_end - t < 100000000ull ? t_end - t : 100000000ull;
        struct timeval tv;
        gettimeofday(&tv, NULL);   /* pq->state uses the default (realtime) clock */
        uint64_t abs_ns = (uint64_t)tv.tv_sec * 1000000000ull + (uint64_t)tv.tv_usec * 1000ull + step;
        end.tv_sec = (time_t)(abs_ns / 1000000000ull), end.tv_nsec = (long)(abs_ns % 1000000000ull);
        pthread_cond_timedwait(&pq->state, &pq->mu, &end);
    }
    pthread_mutex_unlock(&pq->mu);
    return r;
}
void nvg_pq_test_lose(struct nvg_pq *pq)
{
    pthread_mutex_lock(&pq->mu); pq->lost = 1; WORK_WAKE(pq); pthread_mutex_unlock(&pq->mu);
}
int nvg_pq_lost(struct nvg_pq *pq)
{
    pthread_mutex_lock(&pq->mu); int v = pq->lost; pthread_mutex_unlock(&pq->mu); return v;
}

/* a pair of timestamp queries for a new command buffer struct (pq->mu held) */
static int qslot_get(struct nvg_pq *pq, struct qslot *out)
{
    if (!pq->nqfree) {
        struct qpool *q = calloc(1, sizeof *q);
        while (q && pq->capqfree < QPOOL_PAIRS)
            if (growz((void **)&pq->qfree, &pq->capqfree, pq->capqfree, sizeof *pq->qfree)) { free(q); q = NULL; }
        if (!q) return -1;
        VkQueryPoolCreateInfo ci = { VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO, NULL, 0, VK_QUERY_TYPE_TIMESTAMP,
                                     2 * QPOOL_PAIRS, 0 };
        if (pq->sf.CreateQueryPool(pq->dev, &ci, NULL, &q->pool) != VK_SUCCESS) { free(q); return -1; }
        q->next = pq->qpools; pq->qpools = q;
        for (uint32_t i = 0; i < QPOOL_PAIRS; i++) pq->qfree[pq->nqfree++] = (struct qslot){ q->pool, 2 * (QPOOL_PAIRS - 1 - i) };
    }
    *out = pq->qfree[--pq->nqfree];
    return 0;
}
static void qslot_put(struct nvg_pq *pq, VkQueryPool pool, uint32_t idx)
{
    if (!pool) return;
    pthread_mutex_lock(&pq->mu);
    if (!growz((void **)&pq->qfree, &pq->capqfree, pq->nqfree, sizeof *pq->qfree))
        pq->qfree[pq->nqfree++] = (struct qslot){ pool, idx };
    pthread_mutex_unlock(&pq->mu);
}

/* ---- logical queue ------------------------------------------------------------------------------------------- */
struct nvg_cq *nvg_cq_create(struct nvg_pq *pq, uint32_t max_in_flight, VkResult *vr)
{
    struct nvg_cq *cq = calloc(1, sizeof *cq);
    *vr = VK_ERROR_OUT_OF_HOST_MEMORY;
    if (!cq) return NULL;
    cq->pq = pq;
    cq->max_alive = max_in_flight ? max_in_flight : 64;
    cq->timeline = timeline_create(pq->dev, &pq->vk, 0, vr);
    if (!cq->timeline) { free(cq); return NULL; }
    pthread_mutex_init(&cq->mu, NULL);
    pthread_cond_init(&cq->room, NULL);
    pthread_mutex_lock(&pq->mu); cq->next_cq = pq->cqs; pq->cqs = cq; pthread_mutex_unlock(&pq->mu);
    return cq;
}

static void cb_free_struct(struct nvg_cb *cb)
{
    cb_unpin_all(cb);
    free(cb->pins); free(cb->pinht);
    nvg_hz_destroy(cb->hz);
    for (uint32_t i = 0; i < cb->capparts; i++) { free(cb->parts[i].waits); free(cb->parts[i].signals); }
    free(cb->parts); free(cb->xvk);
    free(cb->sched); free(cb->done); free(cb);
}

static void cq_free(struct nvg_cq *cq)
{
    struct nvg_pq *pq = cq->pq;
    pthread_mutex_lock(&pq->mu);
    for (struct nvg_cq **p = &pq->cqs; *p; p = &(*p)->next_cq) if (*p == cq) { *p = cq->next_cq; break; }
    pthread_mutex_unlock(&pq->mu);
    for (struct nvg_cb *cb = cq->free, *nx; cb; cb = nx) {
        nx = cb->next_cb;
        if (cb->pool) pq->vk.DestroyCommandPool(pq->dev, cb->pool, NULL);
        qslot_put(pq, cb->qpool, cb->qidx);
        cb_free_struct(cb);
    }
    pq->vk.DestroySemaphore(pq->dev, cq->timeline, NULL);
    pthread_mutex_destroy(&cq->mu); pthread_cond_destroy(&cq->room);
    free(cq);
}

/* A command buffer may still be alive (a completion handler that drops the last reference to the queue runs before
 * the queue's own bookkeeping of that command buffer ends): the queue is then freed by its last command buffer. */
void nvg_cq_destroy(struct nvg_cq *cq)
{
    if (!cq) return;
    pthread_mutex_lock(&cq->mu);
    cq->dead = 1;
    int now = cq->alive == 0;
    pthread_mutex_unlock(&cq->mu);
    if (now) cq_free(cq);
}

VkSemaphore nvg_cq_timeline(struct nvg_cq *cq) { return cq->timeline; }

/* ---- command buffers ----------------------------------------------------------------------------------------- */
static void cb_unref(struct nvg_cb *cb)
{
    if (atomic_fetch_sub(&cb->refs, 1) == 1) cb_recycle(cb);
}
static void cb_release_slot(struct nvg_cb *cb)
{
    struct nvg_cq *cq = cb->cq;
    pthread_mutex_lock(&cq->mu);
    if (cb->slot) { cb->slot = 0; cq->slots--; pthread_cond_signal(&cq->room); }
    pthread_mutex_unlock(&cq->mu);
}
static void cb_recycle(struct nvg_cb *cb)
{
    cb_unpin_all(cb);   /* dropped before it completed (never committed, or failed on submit) */
    struct nvg_cq *cq = cb->cq;
    pthread_mutex_lock(&cq->mu);
    if (cb->slot) { cb->slot = 0; cq->slots--; }   /* never completed: the slot goes with the object */
    cb->next_cb = cq->free;
    cq->free = cb;
    cq->alive--;
    int last = cq->dead && cq->alive == 0;
    pthread_cond_signal(&cq->room);
    pthread_mutex_unlock(&cq->mu);
    if (last) cq_free(cq);
}

static const VkCommandBufferBeginInfo begin_info = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, NULL,
                                                     VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT, NULL };

/* room for part n (new entries zeroed; their arrays are kept across uses of the struct) */
static int parts_room(struct nvg_cb *cb, uint32_t n)
{
    if (n < cb->capparts) return 0;
    uint32_t nc = cb->capparts ? cb->capparts * 2 : 4;
    struct part *p = realloc(cb->parts, nc * sizeof *p);
    if (!p) return -1;
    memset(p + cb->capparts, 0, (nc - cb->capparts) * sizeof *p);
    cb->parts = p; cb->capparts = nc;
    return 0;
}
/* part 0 of a fresh use */
static int parts_reset(struct nvg_cb *cb)
{
    if (parts_room(cb, 0)) return -1;
    cb->parts[0].vk = cb->vk;
    cb->parts[0].nwaits = cb->parts[0].nsignals = 0;
    cb->parts[0].touched = 0;
    cb->nparts = 1;
    return 0;
}

struct nvg_cb *nvg_cb_create(struct nvg_cq *cq)
{
    struct nvg_pq *pq = cq->pq;
    /* A lost device still makes command buffers (Vulkan allows recording after a loss): each one completes with
     * VK_ERROR_DEVICE_LOST at commit without reaching the GPU, so Metal's caller gets a command buffer whose error says
     * the device was removed instead of nil, which WindowServer and apps did not expect (they aborted). */
    pthread_mutex_lock(&cq->mu);
    while (cq->slots >= cq->max_alive) pthread_cond_wait(&cq->room, &cq->mu);
    cq->slots++;
    cq->alive++;
    struct nvg_cb *cb = cq->free;
    if (cb) cq->free = cb->next_cb;
    if (cb) cb->slot = 1;
    pthread_mutex_unlock(&cq->mu);

    VkResult r;
    if (cb && cb->pool) {
        /* the whole pool (part 0, the parts, the prologue) back to initial at once, letting the driver keep its memory
         * (NVIDIA advises resetting pools, not command buffers). With ResetCommandBuffer, Brave's GPU process (22-dic)
         * showed per command buffer a 1.25 MiB heap alloc and free, a map and unmap and an RM event alloc and free;
         * whether the pool reset removes them is still to be measured */
        r = pq->vk.ResetCommandPool(pq->dev, cb->pool, 0);
    } else {
        const int fresh = !cb;   /* else a struct whose pool went with a lost device (nvg_pq_detach) */
        if (fresh) {
            cb = calloc(1, sizeof *cb);
            if (!cb) { r = VK_ERROR_OUT_OF_HOST_MEMORY; goto fail; }
            cb->cq = cq;
            cb->slot = 1;   /* written before any other thread can see the struct */
        }
        VkCommandPoolCreateInfo pci = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, NULL,
                                        VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, pq->family };
        r = pq->vk.CreateCommandPool(pq->dev, &pci, NULL, &cb->pool);
        if (r == VK_SUCCESS) {
            VkCommandBufferAllocateInfo ai = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, NULL, cb->pool,
                                               VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1 };
            r = pq->vk.AllocateCommandBuffers(pq->dev, &ai, &cb->vk);
            if (r != VK_SUCCESS) { pq->vk.DestroyCommandPool(pq->dev, cb->pool, NULL); cb->pool = VK_NULL_HANDLE; }
        } else cb->pool = VK_NULL_HANDLE;
        if (r != VK_SUCCESS && fresh) { cb_free_struct(cb); cb = NULL; }
        else if (r == VK_SUCCESS && fresh) {
            pthread_mutex_lock(&cq->mu); cb->next_all = cq->all; cq->all = cb; pthread_mutex_unlock(&cq->mu);
        }
    }
    if (r == VK_SUCCESS && parts_reset(cb)) r = VK_ERROR_OUT_OF_HOST_MEMORY;
    if (r == VK_SUCCESS) r = pq->vk.BeginCommandBuffer(cb->vk, &begin_info);
    if (r != VK_SUCCESS) goto fail;
    /* GPU start time: the first thing of part 0 (after its waits) */
    cb->timed = 0;
    pthread_mutex_lock(&pq->mu);
    int timing = pq->has_sync && pq->ts_bits;
    if (timing && !cb->qpool) {
        struct qslot q;
        if (!qslot_get(pq, &q)) { cb->qpool = q.pool; cb->qidx = q.idx; }
    }
    pthread_mutex_unlock(&pq->mu);
    if (timing && cb->qpool) {
        pq->sf.CmdResetQueryPool(cb->vk, cb->qpool, cb->qidx, 2);
        pq->sf.CmdWriteTimestamp2(cb->vk, VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, cb->qpool, cb->qidx);
        cb->timed = 1;
    }
    atomic_store(&cb->status, NVG_CB_NOT_ENQUEUED);
    atomic_store(&cb->submit_attempted, 0);
    atomic_store(&cb->refs, 1);
    cb->error = VK_SUCCESS;
    cb->value = cb->pvalue = 0;
    cb->committed = cb->run_prologue = cb->settled = cb->taken = cb->placed = 0;
    cb->next = cb->inbatch = 0;
    cb->split = cb->ready0 = 0;
    cb->ticks_ok = 0;
    cb->k0 = cb->k1 = 0;
    cb->nsched = cb->ndone = 0;
    nvg_hz_destroy(cb->hz);
    cb->hz = NULL;
    cb->prep = VK_SUCCESS;
    cb->next_cb = NULL;
    return cb;
fail:
    pthread_mutex_lock(&cq->mu);
    if (cb) { cb->slot = 0; cb->next_cb = cq->free; cq->free = cb; }
    cq->slots--;
    cq->alive--;
    pthread_cond_signal(&cq->room);
    pthread_mutex_unlock(&cq->mu);
    return NULL;
}

/* ends the current part and starts the next one (between encoders) */
static int new_part(struct nvg_cb *cb)
{
    struct nvg_pq *pq = cb->cq->pq;
    uint32_t x = cb->nparts - 1;              /* index in xvk of the next part's VkCommandBuffer */
    if (parts_room(cb, cb->nparts)) return -1;
    struct part *cur = &cb->parts[cb->nparts - 1];
    if (x >= cb->nxvk) {
        if (grow((void **)&cb->xvk, &cb->capxvk, cb->nxvk, sizeof *cb->xvk)) return -1;
        VkCommandBufferAllocateInfo ai = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, NULL, cb->pool,
                                           VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1 };
        VkResult r = pq->vk.AllocateCommandBuffers(pq->dev, &ai, &cb->xvk[cb->nxvk]);
        if (r != VK_SUCCESS) { cb->error = r; return -1; }
        cb->nxvk++;
    } else {
        VkResult r = pq->vk.ResetCommandBuffer(cb->xvk[x], 0);
        if (r != VK_SUCCESS) { cb->error = r; return -1; }
    }
    VkResult r = pq->vk.EndCommandBuffer(cur->vk);
    if (r == VK_SUCCESS) r = pq->vk.BeginCommandBuffer(cb->xvk[x], &begin_info);
    if (r != VK_SUCCESS) { cb->error = r; return -1; }
    struct part *np = &cb->parts[cb->nparts++];
    np->vk = cb->xvk[x];
    np->nwaits = np->nsignals = 0;
    np->touched = 0;
    cb->split = 0;
    return 0;
}

static struct part *recording_part(struct nvg_cb *cb)
{
    if (!cb->committed && cb->split && new_part(cb)) return NULL;
    struct part *p = &cb->parts[cb->nparts - 1];
    if (!cb->committed) p->touched = 1;
    return p;
}

void nvg_cb_split_next(struct nvg_cb *cb)
{
    if (!cb->committed) cb->split = 1;
}

VkCommandBuffer nvg_cb_vk(struct nvg_cb *cb)
{
    struct part *p = recording_part(cb);
    return p ? p->vk : cb->parts[cb->nparts - 1].vk;
}
uint32_t nvg_cb_parts(const struct nvg_cb *cb) { return cb->nparts; }
enum nvg_cb_status nvg_cb_status(struct nvg_cb *cb) { return (enum nvg_cb_status)atomic_load(&cb->status); }
int nvg_cb_submit_attempted(struct nvg_cb *cb) { return atomic_load(&cb->submit_attempted); }
VkResult nvg_cb_error(struct nvg_cb *cb)
{
    struct nvg_pq *pq = cb->cq->pq;
    pthread_mutex_lock(&pq->mu); VkResult r = cb->error; pthread_mutex_unlock(&pq->mu); return r;
}
uint64_t nvg_cb_value(struct nvg_cb *cb)
{
    pthread_mutex_lock(&cb->cq->mu); uint64_t v = cb->value; pthread_mutex_unlock(&cb->cq->mu); return v;
}

static int add_handler(struct nvg_cb *cb, struct handler **arr, uint32_t *n, uint32_t *cap, nvg_cb_handler fn, void *ctx)
{
    if (!fn || cb->committed) return -1;
    if (grow((void **)arr, cap, *n, sizeof **arr)) return -1;
    (*arr)[(*n)++] = (struct handler){ fn, ctx };
    return 0;
}
struct nvg_hz *nvg_cb_hazards(struct nvg_cb *cb)
{
    if (!cb->hz && !cb->committed) cb->hz = nvg_hz_create_local(pq_shape, cb->cq->pq);
    return cb->committed ? NULL : cb->hz;
}

int nvg_cb_barrier(struct nvg_cb *cb, const struct nvg_hz_barriers *b)
{
    if (cb->committed) return -1;
    if (!b->src_stages && !b->src_access && !b->image_count) return 0;
    struct part *p = recording_part(cb);
    if (!p) return -1;
    return record_barrier(cb->cq->pq, p->vk, b);
}

int nvg_cb_on_scheduled(struct nvg_cb *cb, nvg_cb_handler fn, void *ctx)
{
    return add_handler(cb, &cb->sched, &cb->nsched, &cb->capsched, fn, ctx);
}
int nvg_cb_on_completed(struct nvg_cb *cb, nvg_cb_handler fn, void *ctx)
{
    return add_handler(cb, &cb->done, &cb->ndone, &cb->capdone, fn, ctx);
}

int nvg_cb_wait_event(struct nvg_cb *cb, struct nvg_timeline *tl, uint64_t value, VkPipelineStageFlags2 stages)
{
    if (cb->committed || !tl || !tl->sem) return -1;
    if (!value) return 0;                    /* every event starts at 0 */
    struct part *p = &cb->parts[cb->nparts - 1];
    if ((p->touched || p->nsignals || cb->split) && new_part(cb)) return -1;
    p = &cb->parts[cb->nparts - 1];
    if (grow((void **)&p->waits, &p->capwaits, p->nwaits, sizeof *p->waits)) return -1;
    p->waits[p->nwaits++] = (struct op){ tl, value, stages ? stages : VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, 0 };
    return 0;
}

int nvg_cb_signal_event(struct nvg_cb *cb, struct nvg_timeline *tl, uint64_t value)
{
    if (cb->committed || !tl || !tl->sem) return -1;
    struct part *p = &cb->parts[cb->nparts - 1];
    if (grow((void **)&p->signals, &p->capsignals, p->nsignals, sizeof *p->signals)) return -1;
    p->signals[p->nsignals++] = (struct op){ tl, value, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, 0 };
    cb->split = 1;                           /* what is recorded next does not hold this signal back */
    return 0;
}

int nvg_cb_gpu_ticks(struct nvg_cb *cb, uint64_t *start, uint64_t *end)
{
    struct nvg_pq *pq = cb->cq->pq;
    pthread_mutex_lock(&pq->mu);
    int ok = atomic_load(&cb->status) == NVG_CB_COMPLETED && cb->ticks_ok;
    if (ok) { if (start) *start = cb->ticks[0]; if (end) *end = cb->ticks[1]; }
    pthread_mutex_unlock(&pq->mu);
    return ok ? 0 : -1;
}

void nvg_cb_kernel_ns(struct nvg_cb *cb, uint64_t *start, uint64_t *end)
{
    struct nvg_pq *pq = cb->cq->pq;
    pthread_mutex_lock(&pq->mu);
    if (start) *start = cb->k0;
    if (end) *end = atomic_load(&cb->status) >= NVG_CB_SCHEDULED ? cb->k1 : 0;
    pthread_mutex_unlock(&pq->mu);
}

int nvg_cb_enqueue(struct nvg_cb *cb)
{
    struct nvg_cq *cq = cb->cq;
    pthread_mutex_lock(&cq->mu);
    if (atomic_load(&cb->status) != NVG_CB_NOT_ENQUEUED) { pthread_mutex_unlock(&cq->mu); return -1; }
    cb->value = ++cq->enq_value;
    push(&cq->enq_head, &cq->enq_tail, cb);
    atomic_store(&cb->status, NVG_CB_ENQUEUED);
    pthread_mutex_unlock(&cq->mu);
    return 0;
}

int nvg_cb_commit(struct nvg_cb *cb)
{
    struct nvg_cq *cq = cb->cq;
    struct nvg_pq *pq = cq->pq;
    if (cb->committed) return -1;
    cb->t_commit = trace_enabled() ? nvg_host_ns() : 0;
    cb->t_seen = 0;
    if (cb->t_commit) {
        static _Atomic uint64_t last_commit;
        const uint64_t prev = atomic_exchange(&last_commit, cb->t_commit);
        if (prev && cb->t_commit > prev) nvg_trace_event(NVG_TRACE_COMMIT_GAP, cb->t_commit - prev);
    }
    if (atomic_load(&cb->status) == NVG_CB_NOT_ENQUEUED && nvg_cb_enqueue(cb)) return -1;
    VkCommandBuffer last = cb->parts[cb->nparts - 1].vk;
    if (cb->timed) pq->sf.CmdWriteTimestamp2(last, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, cb->qpool, cb->qidx + 1);
    VkResult r = pq->vk.EndCommandBuffer(last);
    atomic_fetch_add(&cb->refs, 1);  /* held until completion */
    pthread_mutex_lock(&cq->mu);
    cb->committed = 1;
    if (r != VK_SUCCESS) cb->error = r;
    atomic_store(&cb->status, NVG_CB_COMMITTED);
    /* hand over, in enqueue order, every command buffer at the head that is committed */
    pthread_mutex_lock(&pq->mu);
    /* its commit number, before any physical value exists: a release deferred after this commit waits for it
     * (nvg_pq_committed / nvg_pq_retired), even while it is still held in cq's enqueue order or the submit list */
    cb->seq = ++pq->commit_seq;
    cb->pend_next = NULL; cb->pend_prev = pq->pend_tail;
    if (pq->pend_tail) pq->pend_tail->pend_next = cb; else pq->pend_head = cb;
    pq->pend_tail = cb;
    int placed = 0;
    while (cq->enq_head && cq->enq_head->committed) {
        struct nvg_cb *h = cq->enq_head;
        cq->enq_head = h->next_cb;
        if (!cq->enq_head) cq->enq_tail = NULL;
        h->placed = 1, placed = 1;
        push(&pq->sub_head, &pq->sub_tail, h);
    }
    if (placed) pthread_cond_broadcast(&pq->state);   /* nvg_cb_wait_placed */
    WORK_WAKE(pq);
    pthread_mutex_unlock(&pq->mu);
    pthread_mutex_unlock(&cq->mu);
    return 0;
}

static void wait_for(struct nvg_cb *cb, int target)
{
    struct nvg_pq *pq = cb->cq->pq;
    const uint64_t t0 = trace_enabled() ? nvg_host_ns() : 0;
    pthread_mutex_lock(&pq->mu);
    for (;;) {
        int s = atomic_load(&cb->status);
        /* NVG_CB_ERROR (5) is past every target; completion also waits for the handlers (not from inside one) */
        if (s >= target && (target < NVG_CB_COMPLETED || cb->settled || finishing == cb)) break;
        pthread_cond_wait(&pq->state, &pq->mu);
    }
    pthread_mutex_unlock(&pq->mu);
    if (t0) nvg_trace_event(NVG_TRACE_WAIT, nvg_host_ns() - t0);
}
void nvg_cb_wait_scheduled(struct nvg_cb *cb) { wait_for(cb, NVG_CB_SCHEDULED); }
void nvg_cb_wait_submitted(struct nvg_cb *cb)
{
    struct nvg_pq *pq = cb->cq->pq;
    pthread_mutex_lock(&pq->mu);
    while (!cb->taken && atomic_load(&cb->status) < NVG_CB_SCHEDULED) pthread_cond_wait(&pq->state, &pq->mu);
    pthread_mutex_unlock(&pq->mu);
}
void nvg_cb_wait_placed(struct nvg_cb *cb)
{
    struct nvg_pq *pq = cb->cq->pq;
    pthread_mutex_lock(&pq->mu);
    while (!cb->placed && !cb->taken && atomic_load(&cb->status) < NVG_CB_SCHEDULED) pthread_cond_wait(&pq->state, &pq->mu);
    pthread_mutex_unlock(&pq->mu);
}
void nvg_cb_wait_completed(struct nvg_cb *cb) { wait_for(cb, NVG_CB_COMPLETED); }
void nvg_cb_retain(struct nvg_cb *cb) { atomic_fetch_add(&cb->refs, 1); }
void nvg_cb_release(struct nvg_cb *cb) { cb_unref(cb); }
