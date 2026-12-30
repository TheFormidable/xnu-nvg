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

#include "nvg_queue_fin.inc"
#include "nvg_queue_envio.inc"
#include "nvg_queue_colas.inc"
