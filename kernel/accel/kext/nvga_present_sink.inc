// ---- WindowServer's legacy swap (A6's sink: IOAccelLegacySurface::submitSwapCopy, under the family's lock) ----

static uint32_t ps_queue(NVGAccelerator *a, OSObject *surf, uint32_t plane, uint32_t vsync, struct ps_rec *rec);

#if NVGA_HAVE_WSURF
// A resource of type 0xc0 is an IOSurface's: its device cache at +0xe0, the IOSurface at cache+0x10 and the plane at
// cache+0x54 (25G342, 2508c38b:docs/historico/diseno/NVGA-A4-superficies.md §7). Which of the two resources holds the new frame is [P] (A5 §6):
// the first IOSurface one is shown, and the choice is counted.
static bool ps_sink_present(void *ctx, IOAccelLegacySurface *surface, IOAccelResource2 *ra, IOAccelResource2 *rb)
{
    (void) ctx, (void) surface;
    NVGAccelerator *a = g_ps.a;
    if (!a || !g_ps.armed || !g_ps.alive) {
        g_ps.st.sink_refused++;
        return false;
    }
    IOAccelResource2 *r[2] = { ra, rb };
    for (unsigned i = 0; i < 2; i++) {
        const uint8_t *b = (const uint8_t *) r[i];
        if (!b || *(const uint32_t *) (b + 0x14) != 0xc0)
            continue;
        const uint8_t *cache = *(const uint8_t *const *) (b + 0xe0);
        OSObject *surf = cache ? *(OSObject *const *) (cache + 0x10) : nullptr;
        if (!surf)
            continue;
        const uint32_t st = ps_queue(a, surf, *(const uint32_t *) (cache + 0x54), 1, nullptr);
        if (st == NVGA_ST_OK) {
            g_ps.st.sink_presented++;
            ps_kick();
            return true;
        }
        break;
    }
    g_ps.st.sink_refused++;
    return false;
}
static const struct nvga_swap_sink g_sink = { ps_sink_present, &g_ps };
#endif

// Under the family's lock: the plane of surf on the driven head, and the record of what was queued.
static uint32_t ps_queue(NVGAccelerator *a, OSObject *surf, uint32_t plane, uint32_t vsync, struct ps_rec *rec)
{
    struct nvga *core;
    uint32_t id = 0, head = 0;
    IOLockLock(g_ps.lock);
    const int ok = g_ps.head_ok;
    head = g_ps.head.head;
    IOLockUnlock(g_ps.lock);
    if (!ok)
        return NVGA_ST_UNSUPPORTED;
    uint32_t st = nvgak::a4_plane_of(a, surf, plane, &id);
    if (st != NVGA_ST_OK)
        return st;
    core = nvgak::a4_core(a);   // a4_plane_of opens the RM on first use
    if (!core)
        return NVGA_ST_RM;
    st = nvga_present_submit(core, head, id, plane, (int) vsync);
    if (st != NVGA_ST_OK || !rec)
        return st;
    // the transaction just queued: the newest entry of that plane
    const struct nvga_head *h = &core->heads[head];
    rec->head = head, rec->surface = id, rec->plane = plane & 0xffffu, rec->t_commit = 0;
    for (unsigned k = 0; k < NVGA_PRESENT_Q; k++)
        if (h->q[k].state && h->q[k].surface == id && h->q[k].plane == rec->plane && h->q[k].t_commit >= rec->t_commit)
            rec->t_commit = h->q[k].t_commit;
    return NVGA_ST_OK;
}
