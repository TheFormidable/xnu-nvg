/* nvg_queue_fin.inc: trozo de nvg_queue.c, que lo incluye; no se compila solo. */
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

