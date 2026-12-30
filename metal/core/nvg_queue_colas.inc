/* nvg_queue_colas.inc: trozo de nvg_queue.c, que lo incluye; no se compila solo. */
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
