/* SPDX-License-Identifier: Apache-2.0 */
/* nvg-core queues and command buffers (nvg_queue.h).
 *
 * Ordering: Vulkan orders the semaphore signal operations of one VkQueue by submission order (the first
 * synchronization scope of a signal includes every command earlier in submission order), so the physical timeline
 * value N is reached only after every batch up to N finished. Completion therefore runs in FIFO order. Memory
 * dependencies between command buffers are the hazard tracker's barriers (nvg_exec.h), not this file's.
 *
 * Locks: cq->mu before pq->mu, never the other way. Handlers run with no lock held. */
#include "nvg_queue.h"
#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

struct handler { nvg_cb_handler fn; void *ctx; };
struct sem_op { VkSemaphoreSubmitInfo info; };

struct nvg_cb {
    struct nvg_cq *cq;
    VkCommandPool pool;              /* one pool per command buffer: Metal records command buffers of one queue on
                                        any threads at once, and a VkCommandPool is externally synchronized */
    VkCommandBuffer vk;
    _Atomic int status;
    VkResult error;
    uint64_t value;                  /* logical timeline value */
    uint64_t pvalue;                 /* physical timeline value */
    atomic_int refs;
    int committed;
    struct handler *sched, *done;
    uint32_t nsched, ndone, capsched, capdone;
    VkSemaphoreSubmitInfo *waits, *signals;
    uint32_t nwaits, nsignals, capwaits, capsignals;
    struct nvg_cb *next;             /* cq->enq list, pq lists, cq free list */
};

struct nvg_cq {
    struct nvg_pq *pq;
    VkSemaphore timeline;
    pthread_mutex_t mu;
    pthread_cond_t room;
    uint32_t max_alive, alive;
    uint64_t enq_value;
    struct nvg_cb *enq_head, *enq_tail;      /* enqueued, not yet handed to the physical queue, in value order */
    struct nvg_cb *free;
};

struct nvg_pq {
    VkDevice dev;
    struct nvg_vk_fns vk;
    VkQueue queue;
    uint32_t family;
    VkSemaphore timeline;
    pthread_mutex_t mu;
    pthread_cond_t work, state;
    struct nvg_cb *sub_head, *sub_tail;      /* committed, waiting for the submit thread */
    struct nvg_cb *fly_head, *fly_tail;      /* submitted, waiting for the GPU */
    uint64_t submitted, completed;
    int lost, stop;
    pthread_t submit_thr, done_thr;
};

#define WAIT_SLICE_NS 100000000ull           /* the completion thread looks at `stop` every 100 ms */

static void push(struct nvg_cb **h, struct nvg_cb **t, struct nvg_cb *cb)
{
    cb->next = NULL;
    if (*t) (*t)->next = cb; else *h = cb;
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

static void run(struct handler *h, uint32_t n, struct nvg_cb *cb)
{
    for (uint32_t i = 0; i < n; i++) h[i].fn(h[i].ctx, cb);
}

static VkSemaphore timeline_create(VkDevice dev, const struct nvg_vk_fns *vk, VkResult *vr)
{
    VkSemaphoreTypeCreateInfo t = { VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO, NULL, VK_SEMAPHORE_TYPE_TIMELINE, 0 };
    VkSemaphoreCreateInfo ci = { VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, &t, 0 };
    VkSemaphore s = VK_NULL_HANDLE;
    *vr = vk->CreateSemaphore(dev, &ci, NULL, &s);
    return *vr == VK_SUCCESS ? s : VK_NULL_HANDLE;
}

/* ---- completion ---------------------------------------------------------------------------------------------- */
static void cb_unref(struct nvg_cb *cb);

static void finish(struct nvg_pq *pq, struct nvg_cb *cb, VkResult err)
{
    pthread_mutex_lock(&pq->mu);
    cb->error = err;
    atomic_store(&cb->status, err == VK_SUCCESS ? NVG_CB_COMPLETED : NVG_CB_ERROR);
    pthread_cond_broadcast(&pq->state);
    pthread_mutex_unlock(&pq->mu);
    run(cb->done, cb->ndone, cb);
    cb_unref(cb);                    /* the reference commit took */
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
            r = pq->vk.WaitSemaphores(pq->dev, &wi, WAIT_SLICE_NS);
            if (r == VK_TIMEOUT) continue;
            if (r == VK_SUCCESS) r = pq->vk.GetSemaphoreCounterValue(pq->dev, pq->timeline, &now);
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
            pq->fly_head = cb->next;
            if (!pq->fly_head) pq->fly_tail = NULL;
            if (r == VK_SUCCESS) pq->completed = cb->pvalue;
            pthread_mutex_unlock(&pq->mu);
            finish(pq, cb, r);
        }
    }
}

/* ---- submission ---------------------------------------------------------------------------------------------- */
static void *submit_main(void *arg)
{
    struct nvg_pq *pq = arg;
    VkSubmitInfo2 *infos = NULL;
    VkCommandBufferSubmitInfo *cbis = NULL;
    VkSemaphoreSubmitInfo **sigs = NULL;
    uint32_t cap = 0;
    for (;;) {
        pthread_mutex_lock(&pq->mu);
        while (!pq->sub_head && !pq->stop) pthread_cond_wait(&pq->work, &pq->mu);
        struct nvg_cb *batch = pq->sub_head;
        pq->sub_head = pq->sub_tail = NULL;
        int lost = pq->lost;
        uint64_t base = pq->submitted;
        pthread_mutex_unlock(&pq->mu);
        if (!batch) break;           /* stop, and nothing left to submit */

        uint32_t n = 0;
        for (struct nvg_cb *cb = batch; cb; cb = cb->next) n++;
        if (n > cap) {
            VkSubmitInfo2 *ni = realloc(infos, n * sizeof *ni);
            VkCommandBufferSubmitInfo *nc = realloc(cbis, n * sizeof *nc);
            VkSemaphoreSubmitInfo **ns = realloc(sigs, n * sizeof *ns);
            if (ni) infos = ni;
            if (nc) cbis = nc;
            if (ns) sigs = ns;
            if (ni && nc && ns) cap = n; else lost = -1;
        }
        VkResult r = lost ? VK_ERROR_DEVICE_LOST : VK_SUCCESS;
        if (lost < 0) r = VK_ERROR_OUT_OF_HOST_MEMORY;
        uint32_t i = 0;
        for (struct nvg_cb *cb = batch; cb && r == VK_SUCCESS; cb = cb->next, i++) {
            /* its own signals + the logical and physical timelines */
            sigs[i] = malloc((cb->nsignals + 2) * sizeof **sigs);
            if (!sigs[i]) { r = VK_ERROR_OUT_OF_HOST_MEMORY; while (i--) free(sigs[i]); break; }
            if (cb->nsignals) memcpy(sigs[i], cb->signals, cb->nsignals * sizeof **sigs);
            cb->pvalue = base + i + 1;
            VkSemaphoreSubmitInfo lt = { VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO, NULL, cb->cq->timeline, cb->value,
                                         VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, 0 };
            VkSemaphoreSubmitInfo pt = { VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO, NULL, pq->timeline, cb->pvalue,
                                         VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, 0 };
            sigs[i][cb->nsignals] = lt;
            sigs[i][cb->nsignals + 1] = pt;
            cbis[i] = (VkCommandBufferSubmitInfo){ VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO, NULL, cb->vk, 0 };
            infos[i] = (VkSubmitInfo2){ VK_STRUCTURE_TYPE_SUBMIT_INFO_2, NULL, 0, cb->nwaits, cb->waits, 1, &cbis[i],
                                        cb->nsignals + 2, sigs[i] };
        }
        if (r == VK_SUCCESS) {
            r = pq->vk.QueueSubmit2(pq->queue, n, infos, VK_NULL_HANDLE);
            for (uint32_t k = 0; k < n; k++) free(sigs[k]);
        }

        if (r != VK_SUCCESS) {
            /* nothing of this batch reached the GPU: it completes now with the error */
            pthread_mutex_lock(&pq->mu);
            if (r == VK_ERROR_DEVICE_LOST) pq->lost = 1;
            pthread_mutex_unlock(&pq->mu);
            for (struct nvg_cb *cb = batch, *nx; cb; cb = nx) { nx = cb->next; finish(pq, cb, r); }
            continue;
        }
        pthread_mutex_lock(&pq->mu);
        pq->submitted = base + n;
        for (struct nvg_cb *cb = batch; cb; cb = cb->next) atomic_store(&cb->status, NVG_CB_SCHEDULED);
        pthread_cond_broadcast(&pq->state);
        pthread_mutex_unlock(&pq->mu);
        for (struct nvg_cb *cb = batch, *nx; cb; cb = nx) {
            nx = cb->next;
            run(cb->sched, cb->nsched, cb);
            pthread_mutex_lock(&pq->mu);
            push(&pq->fly_head, &pq->fly_tail, cb);
            pthread_cond_broadcast(&pq->work);
            pthread_mutex_unlock(&pq->mu);
        }
    }
    free(infos); free(cbis); free(sigs);
    return NULL;
}

/* ---- physical queue ------------------------------------------------------------------------------------------ */
struct nvg_pq *nvg_pq_create(VkDevice dev, const struct nvg_vk_fns *vk, VkQueue queue, uint32_t family, VkResult *vr)
{
    struct nvg_pq *pq = calloc(1, sizeof *pq);
    *vr = VK_ERROR_OUT_OF_HOST_MEMORY;
    if (!pq) return NULL;
    pq->dev = dev; pq->vk = *vk; pq->queue = queue; pq->family = family;
    pq->timeline = timeline_create(dev, vk, vr);
    if (!pq->timeline) { free(pq); return NULL; }
    pthread_mutex_init(&pq->mu, NULL);
    pthread_cond_init(&pq->work, NULL);
    pthread_cond_init(&pq->state, NULL);
    if (pthread_create(&pq->submit_thr, NULL, submit_main, pq)) goto fail;
    if (pthread_create(&pq->done_thr, NULL, done_main, pq)) {
        pthread_mutex_lock(&pq->mu); pq->stop = 1; pthread_cond_broadcast(&pq->work); pthread_mutex_unlock(&pq->mu);
        pthread_join(pq->submit_thr, NULL);
        goto fail;
    }
    *vr = VK_SUCCESS;
    return pq;
fail:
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
    pthread_cond_broadcast(&pq->work);
    pthread_mutex_unlock(&pq->mu);
    pthread_join(pq->submit_thr, NULL);        /* drains what was committed */
    pthread_mutex_lock(&pq->mu);
    pthread_cond_broadcast(&pq->work);
    pthread_mutex_unlock(&pq->mu);
    pthread_join(pq->done_thr, NULL);          /* waits for the GPU */
    pq->vk.DestroySemaphore(pq->dev, pq->timeline, NULL);
    pthread_mutex_destroy(&pq->mu); pthread_cond_destroy(&pq->work); pthread_cond_destroy(&pq->state);
    free(pq);
}

uint64_t nvg_pq_completed(struct nvg_pq *pq)
{
    pthread_mutex_lock(&pq->mu); uint64_t v = pq->completed; pthread_mutex_unlock(&pq->mu); return v;
}
uint64_t nvg_pq_submitted(struct nvg_pq *pq)
{
    pthread_mutex_lock(&pq->mu); uint64_t v = pq->submitted; pthread_mutex_unlock(&pq->mu); return v;
}
int nvg_pq_lost(struct nvg_pq *pq)
{
    pthread_mutex_lock(&pq->mu); int v = pq->lost; pthread_mutex_unlock(&pq->mu); return v;
}

/* ---- logical queue ------------------------------------------------------------------------------------------- */
struct nvg_cq *nvg_cq_create(struct nvg_pq *pq, uint32_t max_in_flight, VkResult *vr)
{
    struct nvg_cq *cq = calloc(1, sizeof *cq);
    *vr = VK_ERROR_OUT_OF_HOST_MEMORY;
    if (!cq) return NULL;
    cq->pq = pq;
    cq->max_alive = max_in_flight ? max_in_flight : 64;
    cq->timeline = timeline_create(pq->dev, &pq->vk, vr);
    if (!cq->timeline) { free(cq); return NULL; }
    pthread_mutex_init(&cq->mu, NULL);
    pthread_cond_init(&cq->room, NULL);
    return cq;
}

static void cb_free_struct(struct nvg_cb *cb)
{
    free(cb->sched); free(cb->done); free(cb->waits); free(cb->signals); free(cb);
}

void nvg_cq_destroy(struct nvg_cq *cq)
{
    if (!cq) return;
    struct nvg_pq *pq = cq->pq;
    for (struct nvg_cb *cb = cq->free, *nx; cb; cb = nx) {
        nx = cb->next;
        pq->vk.DestroyCommandPool(pq->dev, cb->pool, NULL);
        cb_free_struct(cb);
    }
    pq->vk.DestroySemaphore(pq->dev, cq->timeline, NULL);
    pthread_mutex_destroy(&cq->mu); pthread_cond_destroy(&cq->room);
    free(cq);
}

VkSemaphore nvg_cq_timeline(struct nvg_cq *cq) { return cq->timeline; }

/* ---- command buffers ----------------------------------------------------------------------------------------- */
static void cb_unref(struct nvg_cb *cb)
{
    if (atomic_fetch_sub(&cb->refs, 1) != 1) return;
    struct nvg_cq *cq = cb->cq;
    pthread_mutex_lock(&cq->mu);
    cb->next = cq->free;
    cq->free = cb;
    cq->alive--;
    pthread_cond_signal(&cq->room);
    pthread_mutex_unlock(&cq->mu);
}

struct nvg_cb *nvg_cb_create(struct nvg_cq *cq)
{
    struct nvg_pq *pq = cq->pq;
    if (nvg_pq_lost(pq)) return NULL;
    pthread_mutex_lock(&cq->mu);
    while (cq->alive >= cq->max_alive) pthread_cond_wait(&cq->room, &cq->mu);
    cq->alive++;
    struct nvg_cb *cb = cq->free;
    if (cb) cq->free = cb->next;
    pthread_mutex_unlock(&cq->mu);

    VkResult r;
    if (cb) {
        r = pq->vk.ResetCommandBuffer(cb->vk, 0);
    } else {
        cb = calloc(1, sizeof *cb);
        if (!cb) { r = VK_ERROR_OUT_OF_HOST_MEMORY; goto fail; }
        cb->cq = cq;
        VkCommandPoolCreateInfo pci = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, NULL,
                                        VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, pq->family };
        r = pq->vk.CreateCommandPool(pq->dev, &pci, NULL, &cb->pool);
        if (r == VK_SUCCESS) {
            VkCommandBufferAllocateInfo ai = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, NULL, cb->pool,
                                               VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1 };
            r = pq->vk.AllocateCommandBuffers(pq->dev, &ai, &cb->vk);
            if (r != VK_SUCCESS) { pq->vk.DestroyCommandPool(pq->dev, cb->pool, NULL); cb_free_struct(cb); cb = NULL; }
        } else {
            cb_free_struct(cb); cb = NULL;
        }
    }
    if (r == VK_SUCCESS) {
        VkCommandBufferBeginInfo bi = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, NULL,
                                        VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT, NULL };
        r = pq->vk.BeginCommandBuffer(cb->vk, &bi);
    }
    if (r != VK_SUCCESS) goto fail;
    atomic_store(&cb->status, NVG_CB_NOT_ENQUEUED);
    atomic_store(&cb->refs, 1);
    cb->error = VK_SUCCESS;
    cb->value = cb->pvalue = 0;
    cb->committed = 0;
    cb->nsched = cb->ndone = cb->nwaits = cb->nsignals = 0;
    cb->next = NULL;
    return cb;
fail:
    pthread_mutex_lock(&cq->mu);
    if (cb) { cb->next = cq->free; cq->free = cb; }
    cq->alive--;
    pthread_cond_signal(&cq->room);
    pthread_mutex_unlock(&cq->mu);
    return NULL;
}

VkCommandBuffer nvg_cb_vk(struct nvg_cb *cb) { return cb->vk; }
enum nvg_cb_status nvg_cb_status(struct nvg_cb *cb) { return (enum nvg_cb_status)atomic_load(&cb->status); }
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
int nvg_cb_on_scheduled(struct nvg_cb *cb, nvg_cb_handler fn, void *ctx)
{
    return add_handler(cb, &cb->sched, &cb->nsched, &cb->capsched, fn, ctx);
}
int nvg_cb_on_completed(struct nvg_cb *cb, nvg_cb_handler fn, void *ctx)
{
    return add_handler(cb, &cb->done, &cb->ndone, &cb->capdone, fn, ctx);
}

int nvg_cb_wait_event(struct nvg_cb *cb, VkSemaphore sem, uint64_t value, VkPipelineStageFlags2 stages)
{
    if (cb->committed || !sem || grow((void **)&cb->waits, &cb->capwaits, cb->nwaits, sizeof *cb->waits)) return -1;
    cb->waits[cb->nwaits++] = (VkSemaphoreSubmitInfo){ VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO, NULL, sem, value,
                                                        stages ? stages : VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, 0 };
    return 0;
}

int nvg_cb_signal_event(struct nvg_cb *cb, VkSemaphore sem, uint64_t value)
{
    if (cb->committed || !sem || grow((void **)&cb->signals, &cb->capsignals, cb->nsignals, sizeof *cb->signals))
        return -1;
    cb->signals[cb->nsignals++] = (VkSemaphoreSubmitInfo){ VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO, NULL, sem, value,
                                                            VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, 0 };
    return 0;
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
    if (atomic_load(&cb->status) == NVG_CB_NOT_ENQUEUED && nvg_cb_enqueue(cb)) return -1;
    VkResult r = pq->vk.EndCommandBuffer(cb->vk);
    atomic_fetch_add(&cb->refs, 1);  /* held until completion */
    pthread_mutex_lock(&cq->mu);
    cb->committed = 1;
    if (r != VK_SUCCESS) cb->error = r;
    atomic_store(&cb->status, NVG_CB_COMMITTED);
    /* hand over, in enqueue order, every command buffer at the head that is committed */
    pthread_mutex_lock(&pq->mu);
    while (cq->enq_head && cq->enq_head->committed) {
        struct nvg_cb *h = cq->enq_head;
        cq->enq_head = h->next;
        if (!cq->enq_head) cq->enq_tail = NULL;
        push(&pq->sub_head, &pq->sub_tail, h);
    }
    pthread_cond_broadcast(&pq->work);
    pthread_mutex_unlock(&pq->mu);
    pthread_mutex_unlock(&cq->mu);
    return 0;
}

static void wait_for(struct nvg_cb *cb, int target)
{
    struct nvg_pq *pq = cb->cq->pq;
    pthread_mutex_lock(&pq->mu);
    for (;;) {
        int s = atomic_load(&cb->status);
        if (s >= target) break;      /* NVG_CB_ERROR (5) is past every target */
        pthread_cond_wait(&pq->state, &pq->mu);
    }
    pthread_mutex_unlock(&pq->mu);
}
void nvg_cb_wait_scheduled(struct nvg_cb *cb) { wait_for(cb, NVG_CB_SCHEDULED); }
void nvg_cb_wait_completed(struct nvg_cb *cb) { wait_for(cb, NVG_CB_COMPLETED); }
void nvg_cb_retain(struct nvg_cb *cb) { atomic_fetch_add(&cb->refs, 1); }
void nvg_cb_release(struct nvg_cb *cb) { cb_unref(cb); }
