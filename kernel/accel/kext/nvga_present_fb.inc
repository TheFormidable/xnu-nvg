// ---- NVGFramebuffer's callbacks (on its gate): count, queue, kick ----

static void ps_push_done(uint32_t head, int32_t status, uint32_t home)
{
    IOLockLock(g_ps.lock);
    if (g_ps.ring_w - g_ps.ring_r < PS_RING) {
        struct ps_done *d = &g_ps.ring[g_ps.ring_w++ % PS_RING];
        d->head = head, d->status = status, d->home = home;
    } else {   // impossible with one flip in flight per head; if it happens, that head never completes: say it
        IOLog("NVGA: completion ring full, head %u lost\n", head);
    }
    IOLockUnlock(g_ps.lock);
    ps_kick();
}

static void ps_fb_done(void *ctx, uint32_t head, uint64_t vblank_ns, int status)
{
    (void) ctx, (void) vblank_ns;
    ps_push_done(head, status, 0);
}

static void ps_fb_home_done(void *ctx, uint32_t head, uint64_t vblank_ns, int status)
{
    (void) ctx, (void) vblank_ns;
    if (g_ps.stopping)
        __atomic_store_n(&g_ps.stop_home_done, 1u, __ATOMIC_RELEASE);
    ps_push_done(head, status, 1);
}

// The device and every NVKMS object made on it go when this returns: no direct KAPI call after it (alive), and the
// core forgets its side on the work loop (need_invalidate) before the device may be bound again.
static void ps_fb_invalidate(void *ctx, uint32_t gpu_id)
{
    (void) ctx, (void) gpu_id;
    IOLockLock(g_ps.kapi_lock);
    g_ps.alive = false;
    g_ps.need_invalidate = true;
    g_ps.dev = nullptr;
    IOLockUnlock(g_ps.kapi_lock);
    IOLockLock(g_ps.lock);
    g_ps.head_ok = 0;
    for (unsigned h = 0; h < NVGA_MAX_HEADS; h++)
        if (g_ps.flips[h].want) {   // never handed to NVGFramebuffer: abandoned
            bzero(&g_ps.flips[h], sizeof(g_ps.flips[h]));
            if (g_ps.ring_w - g_ps.ring_r < PS_RING) {
                struct ps_done *d = &g_ps.ring[g_ps.ring_w++ % PS_RING];
                d->head = h, d->status = -1, d->home = 0;
            }
        }
    IOLockUnlock(g_ps.lock);
    g_ps.st.invalidations++;
    ps_kick();
}

// ---- the work loop ----

// Without any lock. The table, once NVGFramebuffer opened its device; the device of NVGA's GPU.
__attribute__((noinline)) static void ps_bind(void)
{
    if (g_ps.alive || g_ps.need_invalidate || !g_ps.have_table)
        return;
    if (g_ps.rm && g_ps.fbt.gpu_id != g_ps.rm->gpu_id) {
        g_ps.st.last_bind_status = 1;   // NVGFramebuffer drives another GPU
        return;
    }
    struct NvKmsKapiDevice *dev = g_ps.fbt.kapi_device(g_ps.fbt.gpu_id);
    const struct NvKmsKapiFunctionsTable *kapi = g_ps.fbt.kapi_table();
    if (!dev || !kapi || !kapi->allocateMemory || !kapi->freeMemory || !kapi->importSemaphoreSurface ||
        !kapi->freeSemaphoreSurface) {
        g_ps.st.last_bind_status = 2;
        return;
    }
    if (!g_ps.invalidate_set) {
        if (g_ps.fbt.set_invalidate(ps_fb_invalidate, &g_ps)) {
            g_ps.st.last_bind_status = 3;   // another client registered: NVGA must not use a device it cannot follow
            return;
        }
        g_ps.invalidate_set = true;
    }
    IOLockLock(g_ps.kapi_lock);
    if (g_ps.need_invalidate) {   // invalidated after the check above: dev is gone, the next pass binds again
        IOLockUnlock(g_ps.kapi_lock);
        return;
    }
    g_ps.dev = dev, g_ps.kapi = kapi;
    g_ps.alive = true;
    IOLockUnlock(g_ps.kapi_lock);
    g_ps.st.binds++;
    g_ps.st.last_bind_status = 0;
}

__attribute__((noinline)) static void ps_refresh_head(void)
{
    struct nvga_pres_head hd;
    bzero(&hd, sizeof(hd));
    const int r = g_ps.alive ? g_ps.fbt.head_info(&hd.head, &hd.width, &hd.height, &hd.pitch_align, &hd.formats) : 1;
    const bool ok = !r && hd.head < NVGA_MAX_HEADS && hd.pitch_align;
    IOLockLock(g_ps.lock);
    const bool changed = ok != (g_ps.head_ok != 0) ||
                         (ok && (hd.width != g_ps.head.width || hd.height != g_ps.head.height || hd.head != g_ps.head.head));
    g_ps.head_ok = ok;
    if (ok)
        g_ps.head = hd;
    if (changed)
        bzero(g_ps.want, sizeof(g_ps.want));   // the sizes planes asked for belong to the old mode
    IOLockUnlock(g_ps.lock);
}
