// ---- what nvga_present_core.c calls (under the family's lock): no NVGFramebuffer call from here ----

static int op_head_info(void *ctx, struct nvga_pres_head *out)
{
    (void) ctx;
    IOLockLock(g_ps.lock);
    const int ok = g_ps.head_ok;
    if (ok)
        *out = g_ps.head;
    IOLockUnlock(g_ps.lock);
    return ok ? 0 : 1;
}

static void *op_kalloc(void *ctx, uint64_t bytes)
{
    (void) ctx;
    struct ps_km *best = nullptr;
    IOLockLock(g_ps.lock);
    for (unsigned i = 0; i < PS_KM; i++) {
        struct ps_km *k = &g_ps.km[i];
        if (k->state == KM_POOL && k->bytes >= bytes && k->bytes - bytes < PS_SLACK && (!best || k->bytes < best->bytes))
            best = k;
    }
    if (best) {
        best->state = KM_TAKEN;
        best->forget = 0;
    } else {
        g_ps.st.pool_misses++;
        bool known = false;
        for (unsigned i = 0; i < PS_WANT; i++)
            known |= g_ps.want[i] == bytes;
        for (unsigned i = 0; !known && i < PS_WANT; i++)
            if (!g_ps.want[i]) {
                g_ps.want[i] = bytes;
                known = true;
            }
    }
    IOLockUnlock(g_ps.lock);
    // a miss: the pool makes one for the next plane of that size. A hit (0.5.12, 19th K1): the pool refills, and the
    // pass publishes scan-allocs (the grant runs on the caller's thread; without a pass ioreg kept the old count)
    ps_kick();
    return best ? best->mem : nullptr;
}

static void kapi_free_memory(struct NvKmsKapiMemory *mem)
{
    IOLockLock(g_ps.kapi_lock);
    if (g_ps.alive && mem)
        g_ps.kapi->freeMemory(g_ps.dev, mem);
    IOLockUnlock(g_ps.kapi_lock);
}

static void op_kfree(void *ctx, void *kmem)
{
    (void) ctx;
    IOLockLock(g_ps.lock);
    struct ps_km *k = km_of((struct NvKmsKapiMemory *) kmem);
    if (k)
        bzero(k, sizeof(*k));
    IOLockUnlock(g_ps.lock);
    kapi_free_memory((struct NvKmsKapiMemory *) kmem);
}

static int op_memory_rm(void *ctx, void *kmem, uint32_t *h_client, uint32_t *h_memory)
{
    (void) ctx;
    IOLockLock(g_ps.lock);
    struct ps_km *k = km_of((struct NvKmsKapiMemory *) kmem);
    const bool ok = k && k->state == KM_TAKEN && k->h_client && k->h_memory;
    if (ok)
        *h_client = k->h_client, *h_memory = k->h_memory;
    IOLockUnlock(g_ps.lock);
    return ok ? 0 : 1;
}

static uint32_t op_adopt(void *ctx, uint32_t h_client, uint32_t h_memory, uint64_t bytes, uint32_t *handle)
{
    (void) ctx;
    return g_ps.rm ? nvga_rm_adopt(g_ps.rm, h_client, h_memory, bytes, handle) : 1;
}

// nvgfb_forget takes the gate: the first ask always waits (busy), the work loop asks NVGFramebuffer, and the core's
// retry (nvga_pres_reap) then finds the answer here.
static int op_forget(void *ctx, void *kmem)
{
    (void) ctx;
    int busy = 1, first = 0;
    IOLockLock(g_ps.lock);
    struct ps_km *k = km_of((struct NvKmsKapiMemory *) kmem);
    if (!k || k->forget == PS_FORGET_DONE)
        busy = 0;            // forgotten, or not NVGA's any more (the device went away with it)
    else if (!k->forget)
        k->forget = PS_FORGET_ASKED, first = 1;
    IOLockUnlock(g_ps.lock);
    // 0.5.9: only the first ask kicks. The core's retry (nvga_pres_reap) runs on every pass; kicking from it again
    // while NVGFramebuffer still says busy spun the work loop without end (15th K1: a flip that never gave its done)
    if (first)
        ps_kick();
    return busy;
}

static int op_flip(void *ctx, uint32_t head, void *kmem, uint32_t w, uint32_t h, uint32_t pitch, uint32_t format,
                   void *ss, uint64_t index, uint64_t value)
{
    (void) ctx;
    if (head >= NVGA_MAX_HEADS || !g_ps.alive)
        return 1;
    int rc = 0;
    IOLockLock(g_ps.lock);
    struct ps_flip *f = &g_ps.flips[head];
    if (f->want || g_ps.home_pending[head]) {
        rc = (int) NVGA_NVGFB_FLIP_BUSY;
    } else {
        f->want = 1, f->home = 0;
        f->mem = (struct NvKmsKapiMemory *) kmem;
        f->w = w, f->h = h, f->pitch = pitch, f->format = format;
        f->ss = (struct NvKmsKapiSemaphoreSurface *) ss;
        f->index = index, f->value = value;
    }
    IOLockUnlock(g_ps.lock);
    if (!rc)
        ps_kick();
    return rc;
}

static void op_sem_free(void *ctx, void *ss)
{
    (void) ctx;
    IOLockLock(g_ps.kapi_lock);
    if (g_ps.alive && ss)
        g_ps.kapi->freeSemaphoreSurface(g_ps.dev, (struct NvKmsKapiSemaphoreSurface *) ss);
    IOLockUnlock(g_ps.kapi_lock);
}

static void op_kick(void *ctx)
{
    (void) ctx;
    ps_kick();
}
