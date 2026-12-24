static uint64_t ps_round(uint64_t v, uint64_t a)
{
    return a ? (v + a - 1) / a * a : v;
}

// Without any lock: pooled allocations of the sizes planes of the current mode take (BGRA8/RGBA8 and RGBA16F, page
// rounded, and the exact sizes planes asked for), two of each; pooled ones of other sizes are freed.
__attribute__((noinline)) // 0.5.11: a scan-out plane of the mode, as the core sizes its video memory (src/nvga_core.c ensure_vram)
static uint64_t ps_pool_size(const struct nvga_pres_head *h, uint32_t bpp)
{
    const uint64_t pitch = ps_round((uint64_t) h->width * bpp, h->pitch_align);
    const uint64_t plain = ps_round(pitch * h->height, 4096);
    const uint64_t padded = nvga_vram_min((uint32_t) pitch, h->height);
    return padded > plain ? padded : plain;
}

static void ps_pool(void)
{
    if (!g_ps.alive || !g_ps.armed)
        return;
    // not while a mode change runs (displayModeWillChange to displayModeDidChange): WindowServer waits for this thread's
    // transactions then, and the pool is made for the new mode once it is set (22-dic 17:38)
    if (__atomic_load_n(&g_ps.mode_until, __ATOMIC_ACQUIRE) > ps_now())
        return;
    uint64_t sizes[2 + PS_WANT];
    unsigned n = 0;
    IOLockLock(g_ps.lock);
    if (g_ps.head_ok) {
        const struct nvga_pres_head *h = &g_ps.head;
        // 0.5.11 (16th K1): what the core asks for, max(plane, nvga_vram_min) since 0.5.9 (the ICD's 1152 rows for
        // 1080); sized to the bare mode, every plane missed the pool and fell back to ordinary video memory
        sizes[n++] = ps_pool_size(h, 4);
        if (h->formats & ((1ull << NVGA_NVKMS_RF16GF16BF16AF16) | (1ull << NVGA_NVKMS_RF16GF16BF16XF16)))
            sizes[n++] = ps_pool_size(h, 8);
        for (unsigned i = 0; i < PS_WANT; i++)
            if (g_ps.want[i])
                sizes[n++] = g_ps.want[i];
    }
    static struct NvKmsKapiMemory *drop[PS_KM];   // the work loop only (P8: off its stack)
    unsigned nd = 0;
    for (unsigned i = 0; i < PS_KM; i++) {   // pooled sizes no plane of this mode can take
        struct ps_km *k = &g_ps.km[i];
        bool fits = false;
        for (unsigned j = 0; j < n; j++)
            fits |= k->bytes >= sizes[j] && k->bytes - sizes[j] < PS_SLACK;
        if (k->state == KM_POOL && !fits) {
            drop[nd++] = k->mem;
            bzero(k, sizeof(*k));
        }
    }
    IOLockUnlock(g_ps.lock);
    for (unsigned i = 0; i < nd; i++) {
        kapi_free_memory(drop[i]);
        g_ps.st.pool_dropped++;
    }
    for (unsigned j = 0; j < n; j++) {
        for (;;) {
            unsigned have = 0, pooled = 0, free_slots = 0;
            IOLockLock(g_ps.lock);
            for (unsigned i = 0; i < PS_KM; i++) {
                const struct ps_km *k = &g_ps.km[i];
                if (k->state == KM_POOL) {
                    pooled++;
                    if (k->bytes >= sizes[j] && k->bytes - sizes[j] < PS_SLACK)
                        have++;
                }
                if (k->state == KM_FREE)
                    free_slots++;
            }
            IOLockUnlock(g_ps.lock);
            if (have >= 2 || pooled >= PS_POOL || !free_slots)
                break;
            NvU8 compressible = 0;
            struct NvKmsKapiAllocateMemoryParams prm;
            bzero(&prm, sizeof(prm));
            prm.layout = NvKmsSurfaceMemoryLayoutPitch;
            prm.type = NVKMS_KAPI_ALLOCATION_TYPE_SCANOUT;
            prm.size = sizes[j];
            prm.noDisplayCaching = NV_FALSE;
            prm.useVideoMemory = NV_TRUE;
            prm.compressible = &compressible;
            struct NvKmsKapiMemory *mem = nullptr;
            IOLockLock(g_ps.kapi_lock);
            if (g_ps.alive)
                mem = g_ps.kapi->allocateMemory(g_ps.dev, &prm);
            IOLockUnlock(g_ps.kapi_lock);
            uint32_t hc = 0, hm = 0;
            if (!mem || g_ps.fbt.memory_rm(mem, &hc, &hm) || !hc || !hm) {
                kapi_free_memory(mem);
                const uint64_t nf = ++g_ps.st.pool_failed;
                // the first failure and every 1024th leave a time in the log (19-dic: 8460 with no trace of when)
                if (nf == 1 || !(nf & 1023))
                    IOLog("NVGA: present: scan-out pool allocation of %llu bytes failed (%s), %llu so far\n",
                          (unsigned long long)sizes[j], mem ? "no RM handles" : "allocateMemory", (unsigned long long)nf);
                return;   // tried again on the next miss or mode change, not in a loop
            }
            bool kept = false;
            IOLockLock(g_ps.lock);
            for (unsigned i = 0; !kept && i < PS_KM; i++)
                if (g_ps.km[i].state == KM_FREE) {
                    struct ps_km *k = &g_ps.km[i];
                    k->state = KM_POOL, k->forget = 0, k->mem = mem, k->h_client = hc, k->h_memory = hm;
                    k->bytes = sizes[j];
                    kept = true;
                }
            IOLockUnlock(g_ps.lock);
            if (!kept) {
                kapi_free_memory(mem);
                return;
            }
            g_ps.st.pool_made++;
        }
    }
}

static bool ps_in_queue(const struct nvga *core, const struct ps_rec *r)
{
    const struct nvga_head *h = &core->heads[r->head];
    for (unsigned k = 0; k < NVGA_PRESENT_Q; k++)
        if (h->q[k].state && h->q[k].surface == r->surface && h->q[k].plane == r->plane && h->q[k].t_commit == r->t_commit)
            return true;
    return false;
}

struct ps_import { uint32_t ref, index, h_client, h_surface; uint64_t size; void *ss; };

__attribute__((noinline)) static void ps_publish(const struct nvga_pres_stats *ps)
{
    NVGAccelerator *a = g_ps.a;
    OSDictionary *d = a ? OSDictionary::withCapacity(40) : nullptr;
    if (!d)
        return;
#define PUT(k, v) do { OSNumber *n_ = OSNumber::withNumber((unsigned long long) (v), 64); if (n_) { d->setObject(k, n_); n_->release(); } } while (0)
    PUT("armed", g_ps.armed); PUT("arms", g_ps.arming.arms); PUT("disarms", g_ps.arming.disarms);
    {   // P8: "name (pid n)" of the last arming or disarming; "stop (kernel)" for present_stop
        char by[64];
        if (!g_ps.arming.arms && !g_ps.arming.disarms)
            snprintf(by, sizeof(by), "-");
        else if (g_ps.arming.pid >= 0)
            snprintf(by, sizeof(by), "%s (pid %d)", g_ps.arming.by, g_ps.arming.pid);
        else
            snprintf(by, sizeof(by), "%s (kernel)", g_ps.arming.by[0] ? g_ps.arming.by : "-");
        OSString *str = OSString::withCString(by);
        if (str) { d->setObject("armed-by", str); str->release(); }
    }
    PUT("device", g_ps.alive); PUT("table", g_ps.have_table);
    PUT("head", g_ps.head.head); PUT("width", g_ps.head.width); PUT("height", g_ps.head.height); PUT("head-ok", g_ps.head_ok);
    PUT("pitch-align", g_ps.head.pitch_align); PUT("formats", g_ps.head.formats);
    PUT("rgb10a2-fourcc", nvga_pres_rgb10a2());
    {   // P8: the IOSurface FourCCs this head scans out now
        uint32_t fc[4];
        const uint32_t nfc = nvga_pres_fourccs(g_ps.head.formats, fc, 4);
        OSArray *arr = OSArray::withCapacity(4);
        for (uint32_t i = 0; arr && i < nfc; i++) {
            const char c[5] = { (char) (fc[i] >> 24), (char) (fc[i] >> 16), (char) (fc[i] >> 8), (char) fc[i], 0 };
            OSString *str = OSString::withCString(c);
            if (str) { arr->setObject(str); str->release(); }
        }
        if (arr) { d->setObject("scanout-fourccs", arr); arr->release(); }
    }
    PUT("scan-allocs", ps->scan_allocs); PUT("scan-alloc-failed", ps->scan_alloc_failed); PUT("plain-allocs", ps->plain_allocs); PUT("scan-table-full", ps->scan_table_full);
    PUT("forget-waits", ps->forget_busy); PUT("forget-retried", ps->forget_retried);
    PUT("flips", ps->flips); PUT("flip-waits", ps->flip_waits); PUT("flip-not-scanout", ps->flip_not_scanout);
    PUT("flip-wrong-size", ps->flip_wrong_size); PUT("flip-wait-not-ready", ps->flip_wait_not_ready);
    PUT("sem-imports", ps->sem_imports); PUT("sem-import-failed", ps->sem_import_failed);
    PUT("done-ok", ps->done_ok); PUT("done-abandoned", ps->done_abandoned);
    PUT("wl-passes", g_ps.st.passes); PUT("wl-kicks", g_ps.st.kicks); PUT("wl-timer", g_ps.st.timer_ticks);
    PUT("wl-gen-sleeps", g_ps.st.gen_sleeps); PUT("wl-gen-wakes", g_ps.st.gen_wakes);
    PUT("nvgfb-flips", g_ps.st.flips); PUT("nvgfb-homes", g_ps.st.homes); PUT("nvgfb-flip-refused", g_ps.st.flip_refused);
    PUT("nvgfb-last-flip-status", g_ps.st.last_flip_status); PUT("nvgfb-dones", g_ps.st.dones);
    PUT("nvgfb-forgets", g_ps.st.forgets); PUT("nvgfb-forget-busy", g_ps.st.forget_busy);
    PUT("nvgfb-forget-parked", g_ps.st.forget_parked);
    PUT("nvgfb-flip-cancels", g_ps.st.flip_cancels); PUT("nvgfb-flip-cancel-failed", g_ps.st.flip_cancel_failed);
    PUT("pool-made", g_ps.st.pool_made); PUT("pool-failed", g_ps.st.pool_failed); PUT("pool-dropped", g_ps.st.pool_dropped);
    PUT("pool-misses", g_ps.st.pool_misses); PUT("kapi-imports", g_ps.st.imports); PUT("kapi-import-failed", g_ps.st.import_failed);
    PUT("invalidations", g_ps.st.invalidations); PUT("binds", g_ps.st.binds); PUT("bind-status", g_ps.st.last_bind_status);
    PUT("swap-presented", g_ps.st.sink_presented); PUT("swap-refused", g_ps.st.sink_refused);
    PUT("root-submits", g_ps.st.submits_root);
    uint64_t ours = 0, base = 0, refused = 0, no_surface = 0, full = 0, lock_timeouts = 0;
    uint64_t active = 0, deferred = 0, last_refusal = 0, from_resource = 0, last_mask = 0, last_planes = 0;
    uint64_t txn_p1 = 0, txn_multi = 0, last_slots = 0;
    IOService *fbs[PS_PIPES] = {};
    IOLockLock(g_ps.lock);
    for (unsigned i = 0; i < PS_PIPES; i++)
        if (g_ps.pipes[i]) {
            ours += g_ps.pipes[i]->ours, base += g_ps.pipes[i]->base, refused += g_ps.pipes[i]->refused;
            no_surface += g_ps.pipes[i]->no_surface, full += g_ps.pipes[i]->full;
            lock_timeouts += g_ps.pipes[i]->lock_timeouts;
            // the family's gates before performTransaction (IOAccelDisplayPipeUserClient2::transactionEnd, 24H241)
            const uint8_t *p = (const uint8_t *) g_ps.pipes[i]->pipe;
            active += p[0x298] ? 1 : 0;
            deferred += p[0x282] ? 1 : 0;
            if (g_ps.pipes[i]->last_refusal)
                last_refusal = g_ps.pipes[i]->last_refusal;
            from_resource += g_ps.pipes[i]->from_resource;
            txn_p1 += g_ps.pipes[i]->txn_p1, txn_multi += g_ps.pipes[i]->txn_multi;
            if (g_ps.pipes[i]->last_slots)
                last_slots = g_ps.pipes[i]->last_slots;
            if (g_ps.pipes[i]->no_surface)
                last_mask = g_ps.pipes[i]->last_mask, last_planes = g_ps.pipes[i]->last_planes;
            if ((fbs[i] = g_ps.pipes[i]->fb))
                fbs[i]->retain();   // read below without the lock
        }
    IOLockUnlock(g_ps.lock);
    PUT("pipe-transactions", ours); PUT("pipe-base", base); PUT("pipe-refused", refused);
    PUT("pipe-no-surface", no_surface); PUT("pipe-full", full);
    PUT("pipe-active", active); PUT("pipe-wsaa-deferred", deferred); PUT("pipe-last-refusal", last_refusal);
    PUT("pipe-from-resource", from_resource); PUT("pipe-lock-timeouts", lock_timeouts); PUT("pipe-txn-mask", last_mask); PUT("pipe-txn-planes", last_planes);
    PUT("pipe-txn-p1", txn_p1); PUT("pipe-txn-multi", txn_multi); PUT("pipe-txn-slots", last_slots); PUT("plane-pick", g_plane_pick);
    PUT("gamma-pipe-seen", g_gam.seen); PUT("gamma-pipe-applied", g_gam.applied); PUT("gamma-pipe-failed", g_gam.failed);
    PUT("gamma-pipe-bad", g_gam.bad); PUT("gamma-pipe-count", g_gam.last_count);
#undef PUT
    {   // 0.6.20: ioreg is gone after a reboot and the log is not: the display path in one line, while it changes
        static uint64_t seen_sum;   // the work loop only
        static uint32_t lines;
        const uint64_t sum = ours + base + refused + no_surface + full + ps->flips + ps->flip_waits +
                             ps->flip_not_scanout + ps->flip_wrong_size + ps->flip_refused + ps->scan_allocs +
                             ps->scan_alloc_failed + g_ps.st.dones;
        if (sum != seen_sum && lines < 120) {
            seen_sum = sum, lines++;
            IOLog("NVGA: present: txn %llu base %llu refused %llu (0x%llx) nosurf %llu full %llu | flips %llu waits %llu "
                  "done %llu not-scanout %llu wrong-size %llu flip-refused %llu (0x%x) | scan-allocs %llu failed %llu "
                  "plain %llu\n", ours, base, refused, last_refusal, no_surface, full, ps->flips, ps->flip_waits,
                  (uint64_t) g_ps.st.dones, ps->flip_not_scanout, ps->flip_wrong_size, ps->flip_refused,
                  ps->last_flip_status, ps->scan_allocs, ps->scan_alloc_failed, ps->plain_allocs);
        }
    }
    // 0.6.3 (23.º K1, "Unable to find display pipe for IOFB service"): what the family's IOAccelDisplayPipe::init
    // writes on the framebuffer (IOAccelTypes = the accelerator's path, IOAccelIndex, IOAccelRevision), as it reads
    // now, beside the accelerator's own path and the framebuffer's class and provider. Only read here.
    if (OSArray *arr = OSArray::withCapacity(PS_PIPES)) {
        for (unsigned i = 0; i < PS_PIPES; i++) {
            OSDictionary *pd = fbs[i] ? OSDictionary::withCapacity(8) : nullptr;
            if (!pd)
                continue;
            static const char *const keys[] = { "IOAccelTypes", "IOAccelIndex", "IOAccelRevision", "IOFBDependentIndex",
                                                "IOFBDependentID" };
            for (const char *k : keys)
                if (OSObject *o = fbs[i]->copyProperty(k)) {
                    pd->setObject(k, o);
                    o->release();
                }
            if (const OSString *c = OSString::withCString(fbs[i]->getMetaClass()->getClassName())) {
                pd->setObject("class", c);
                c->release();
            }
            if (IOService *pv = fbs[i]->getProvider())
                if (const OSString *c = OSString::withCString(pv->getMetaClass()->getClassName())) {
                    pd->setObject("provider", c);
                    c->release();
                }
            if (OSNumber *n = OSNumber::withNumber(fbs[i]->getRegistryEntryID(), 64)) {
                pd->setObject("regid", n);
                n->release();
            }
            arr->setObject(pd);
            pd->release();
            fbs[i]->release();
        }
        d->setObject("pipes", arr);
        arr->release();
    } else {
        for (unsigned i = 0; i < PS_PIPES; i++)
            if (fbs[i])
                fbs[i]->release();
    }
    {
        char path[512];
        int len = (int) sizeof(path);
        if (a->getPath(path, &len, gIOServicePlane))
            if (OSString *str = OSString::withCString(path)) {
                d->setObject("accel-path", str);
                str->release();
            }
    }
    a->setProperty("nvga-present", d);
    d->release();
}

// ps_run's working set: only the work loop runs ps_run (ps_work, ps_timeout), one at a time, so it is kept here and
// not on the work loop thread's stack (P8)
static struct {
    struct nvga_pres_stats snap;
    struct ps_done dones[PS_RING];
    struct ps_import imp[PS_IMPORTS];
    uint32_t refs[PS_IMPORTS], idx[PS_IMPORTS];
    struct NvKmsKapiMemory *fg[PS_KM];
} g_run;
