/* nvg_queue_envio.inc: trozo de nvg_queue.c, que lo incluye; no se compila solo. */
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

