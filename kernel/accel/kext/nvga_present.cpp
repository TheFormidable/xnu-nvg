// SPDX-License-Identifier: Apache-2.0
// NVGAccelerator A5 (docs/historico/diseno/NVGA-A5-pantalla.md): IOSurfaces on screen through NVGFramebuffer's flips. Mac SDK only.
//
//  - NVGADisplayPipe, one per framebuffer the family finds (newDisplayPipe, slot 329). On NVGFramebuffer it asks the
//    framebuffer for NVGFramebuffer's table (nvgfbExportPointers, nvgfb_export.h); once armed ({"nvga-present": true},
//    root only), performTransaction queues the transaction's IOSurface (plane 0) in the nvga core, which flips it
//    through nvgfb_flip when its writer is done, or at once with the writer's semaphore for the display to wait on.
//    Anywhere else, and before that, the family's own pipe answers.
//  - The core's backend goes through kext/nvga_present_core.c (scan-out memory, free order, semaphore imports); this
//    file gives it NVGFramebuffer, NVKMS KAPI and nvga_rm.
//  - Locks. The family takes its lock (+0x88) inside framebuffer notifications, with IOGraphics' controller gate held
//    (IOAccelDisplayMachine::display_mode_will_change, read in the 25G342 KC), and every NVGFramebuffer call takes that
//    gate. So nothing here calls NVGFramebuffer with the family's lock held: what the core asks for under the lock
//    (a flip, a forget, the RM handles of a scan-out allocation) is handed to NVGA's own work loop, which calls
//    NVGFramebuffer without it. Scan-out allocations come from a small pool the work loop prepares for the current
//    mode. NVGFramebuffer's callbacks (done, invalidate) run on that gate and never take the family's lock.
//    Order: family lock -> kapi_lock -> lock (leaf); the gate is never taken under any of them.
//  - Nothing is published (IOAccelDisplayPipeCapabilities) until armed, and arming waits for `nvga_ctl flip` on the
//    card (D-A8). Nothing here is declared working until it ran there.
#include "nvga_present_internal.h"

namespace nvga_present_shared {
volatile uint32_t g_plane_pick;
struct nvga_ps g_ps;
struct ps_gam g_gam;
}
static IOReturn ps_arm(NVGAccelerator *a, OSBoolean *arm);
static bool ps_setup_loop(NVGAccelerator *a);

uint64_t ps_now(void)
{
    uint64_t ns = 0;
    absolutetime_to_nanoseconds(mach_absolute_time(), &ns);
    return ns;
}

// kick_inflight keeps the event source alive for a kick running while present_stop takes it away (any caller's thread)
void ps_kick(void)
{
    __atomic_add_fetch(&g_ps.kick_inflight, 1u, __ATOMIC_SEQ_CST);
    IOInterruptEventSource *k = __atomic_load_n(&g_ps.kick, __ATOMIC_SEQ_CST);
    if (k && !g_ps.stopping) {
        g_ps.st.kicks++;
        k->interruptOccurred(nullptr, nullptr, 0);
    }
    __atomic_sub_fetch(&g_ps.kick_inflight, 1u, __ATOMIC_SEQ_CST);
}

static struct ps_km *km_of(struct NvKmsKapiMemory *mem)   // under g_ps.lock
{
    for (unsigned i = 0; mem && i < PS_KM; i++)
        if (g_ps.km[i].state != KM_FREE && g_ps.km[i].mem == mem)
            return &g_ps.km[i];
    return nullptr;
}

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

// ---- NVGFramebuffer's callbacks (on its gate): count, queue, kick ----

static void ps_push_done(uint32_t head, int32_t status, uint32_t home)
{
    IOLockLock(g_ps.lock);
    if (g_ps.ring_w - g_ps.ring_r < PS_RING) {
        struct ps_done *d = &g_ps.ring[g_ps.ring_w++ % PS_RING];
        d->head = head, d->status = status, d->home = home;
    }   // full ring: impossible with one flip in flight per head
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

static uint32_t ps_queue(NVGAccelerator *a, OSObject *surf, uint32_t plane, uint32_t vsync, struct ps_rec *rec);

// Pending transactions that cannot be queued (no core, no lock path): completed without a scan-out, never left for good.
static void ps_drop_pending(void)
{
    OSObject *drop[PS_PIPES * PS_RECS];
    unsigned n = 0;
    IOLockLock(g_ps.lock);
    for (unsigned i = 0; i < PS_PIPES; i++) {
        struct nvga_pipe_state *s = g_ps.pipes[i];
        for (unsigned j = 0; s && j < PS_RECS; j++)
            if (s->recs[j].state == REC_PENDING) {
                if (s->recs[j].surf)
                    drop[n++] = s->recs[j].surf;
                const void *txn = s->recs[j].txn;
                bzero(&s->recs[j], sizeof(s->recs[j]));
                s->recs[j].txn = txn;
                s->recs[j].state = REC_DONE;
                s->refused++;
                s->signal = true;
            }
    }
    IOLockUnlock(g_ps.lock);
    for (unsigned i = 0; i < n; i++)
        drop[i]->release();
}

void ps_run(void)
{
    NVGAccelerator *a = g_ps.a;
    if (!a || g_ps.stopping)
        return;
    bool waiting = false, woken = false;
    // a wake-up after this read moves rm->gen: looked at once on_gen is set, so none is lost (see the end)
    const uint32_t gen0 = g_ps.rm ? __atomic_load_n(&g_ps.rm->gen, __ATOMIC_ACQUIRE) : 0;
    __atomic_store_n(&g_ps.on_gen, 0u, __ATOMIC_RELEASE);
    struct nvga_pres_stats &snap = g_run.snap;
    bzero(&snap, sizeof(snap));
    for (unsigned pass = 0; pass < 4; pass++) {
        g_ps.st.passes++;
        bool more = false;
        // the device: the core's side of an invalidate first, then (armed) a new bind
        if (g_ps.need_invalidate && g_ps.attached && nvgak::fam_lock(a)) {
            nvga_pres_invalidate(&g_ps.pres);
            IOLockLock(g_ps.lock);
            bzero(g_ps.km, sizeof(g_ps.km));   // NVKMS freed them with the device
            bzero(g_ps.flight_ns, sizeof(g_ps.flight_ns));   // 0.5.10: and the flips in flight with it
            IOLockUnlock(g_ps.lock);
            g_ps.need_invalidate = false;
            nvgak::fam_unlock(a);
        }
        if (g_ps.armed)
            ps_bind();
        ps_refresh_head();

        // under the family's lock: NVGFramebuffer's answers, retried frees, the queues, finished transactions
        struct ps_done *const dones = g_run.dones;
        unsigned nd = 0;
        IOLockLock(g_ps.lock);
        while (g_ps.ring_r != g_ps.ring_w)
            dones[nd++] = g_ps.ring[g_ps.ring_r++ % PS_RING];
        IOLockUnlock(g_ps.lock);
        struct ps_import *const imp = g_run.imp;
        unsigned ni = 0;
        if (g_ps.attached && nvgak::fam_lock(a)) {
            struct nvga *core = nvgak::a4_core(a);
            if (core) {
                g_ps.pres.enabled = g_ps.alive;
                for (unsigned i = 0; i < nd; i++) {
                    const uint32_t h = dones[i].head;
                    if (h >= NVGA_MAX_HEADS)
                        continue;
                    if (dones[i].home) {
                        g_ps.st.home_dones++;
                        g_ps.flight_ns[h] = 0, g_ps.flight_cancelled[h] = 0;   // 0.5.11: the return home is watched too
                        IOLockLock(g_ps.lock);
                        g_ps.home_pending[h] = 0;
                        IOLockUnlock(g_ps.lock);
                        if (dones[i].status == 0)
                            nvga_present_off(core, h);
                        continue;
                    }
                    g_ps.st.dones++;
                    g_ps.flight_ns[h] = 0, g_ps.flight_cancelled[h] = 0;   // 0.5.10: on screen, refused or cancelled
                    if (nvga_pres_done(&g_ps.pres, h, dones[i].status))
                        nvga_present_vblank(core, h);
                    else
                        nvga_present_flip_failed(core, h);
                }
                nvga_pres_reap(&g_ps.pres);
                for (uint32_t h = 0; h < NVGA_MAX_HEADS; h++)
                    nvga_present_tick(core, h);
                uint32_t *const refs = g_run.refs, *const idx = g_run.idx;
                const uint32_t n = g_ps.alive ? nvga_pres_imports_to_do(&g_ps.pres, refs, idx, PS_IMPORTS) : 0;
                for (uint32_t i = 0; i < n; i++) {
                    const uint32_t slot = refs[i] - 1;   // nvga_rm: sem_ref = slot + 1
                    if (slot >= NVGA_RM_MAX_SEM || !g_ps.rm->sem[slot].h_surface || !g_ps.rm->sem_stride) {
                        nvga_pres_imported(&g_ps.pres, refs[i], nullptr);
                        continue;
                    }
                    struct ps_import *m = &imp[ni++];
                    m->ref = refs[i], m->index = idx[i];
                    m->h_client = g_ps.rm->h_client, m->h_surface = g_ps.rm->sem[slot].h_surface;
                    m->size = ps_round(((uint64_t) idx[i] + 1) * g_ps.rm->sem_stride, 4096);
                    m->ss = nullptr;
                }
                // the transactions performTransaction left (REC_PENDING), queued in the core now, under the family's lock
                for (unsigned i = 0; i < PS_PIPES; i++) {
                    for (unsigned j = 0; j < PS_RECS; j++) {
                        IOLockLock(g_ps.lock);
                        struct nvga_pipe_state *s = g_ps.pipes[i];
                        if (!s || s->recs[j].state != REC_PENDING) {
                            IOLockUnlock(g_ps.lock);
                            continue;
                        }
                        OSObject *surf = s->recs[j].surf;
                        const uint32_t pl = s->recs[j].pplane, tries = s->recs[j].tries;
                        const void *txn = s->recs[j].txn;
                        if (surf)
                            surf->retain();   // this pass's own: displayModeWillChange and ps_pipe_gone release the record's
                        IOLockUnlock(g_ps.lock);
                        struct ps_rec r;
                        bzero(&r, sizeof(r));
                        const uint32_t st = ps_queue(a, surf, pl, 1, &r);
                        bool give_up = false;
                        IOLockLock(g_ps.lock);
                        s = g_ps.pipes[i];   // the pipe may have gone meanwhile (its record with it, the surface released there)
                        if (s && s->recs[j].state == REC_PENDING && s->recs[j].txn == txn && s->recs[j].surf == surf) {
                            if (st == NVGA_ST_OK) {
                                r.txn = txn;
                                r.state = REC_QUEUED;
                                s->recs[j] = r;
                                s->ours++;
                                give_up = true;   // the surface is released below: the core holds what it needs
                            } else if (st == NVGA_ST_LIMIT && tries < 200) {
                                s->recs[j].tries = tries + 1;   // the next pass or tick asks again
                                more = true;
                            } else {
                                s->refused++;
                                s->last_refusal = st;
                                bzero(&s->recs[j], sizeof(s->recs[j]));
                                s->recs[j].txn = txn;
                                s->recs[j].state = REC_DONE;   // completed without a scan-out: the next one carries newer content
                                s->signal = true;
                                give_up = true;
                            }
                        }
                        IOLockUnlock(g_ps.lock);
                        if (surf && give_up)
                            surf->release();   // the record's
                        if (surf)
                            surf->release();   // this pass's
                    }
                }
                IOLockLock(g_ps.lock);
                for (unsigned i = 0; i < PS_PIPES; i++) {
                    struct nvga_pipe_state *s = g_ps.pipes[i];
                    for (unsigned j = 0; s && j < PS_RECS; j++)
                        if (s->recs[j].state == REC_QUEUED && !ps_in_queue(core, &s->recs[j])) {
                            s->recs[j].state = REC_DONE;
                            s->signal = true;
                        }
                }
                IOLockUnlock(g_ps.lock);
                for (uint32_t h = 0; h < NVGA_MAX_HEADS; h++)
                    waiting |= core->heads[h].q[0].state == NVGA_TX_WAITING;
                woken = waiting && g_ps.rm && g_ps.rm->sem_wakeups && nvga_pres_waits_woken(core);
                snap = g_ps.pres.stats;
            } else {
                ps_drop_pending();
            }
            nvgak::fam_unlock(a);
        } else {
            ps_drop_pending();
        }

        // without it: flips, forgets, imports, the pool
        for (uint32_t h = 0; h < NVGA_MAX_HEADS; h++) {
            struct ps_flip f;
            IOLockLock(g_ps.lock);
            f = g_ps.flips[h];
            bzero(&g_ps.flips[h], sizeof(g_ps.flips[h]));
            if (f.want && f.home)
                g_ps.home_pending[h] = 1;
            IOLockUnlock(g_ps.lock);
            if (!f.want)
                continue;
            int rc;
            if (f.home) {
                rc = g_ps.fbt.flip(h, nullptr, 0, 0, 0, 0, NvKmsSurfaceMemoryLayoutPitch, nullptr, 0, 0, ps_fb_home_done, &g_ps);
                g_ps.st.homes++;
            } else {
                rc = g_ps.fbt.flip(h, f.mem, f.w, f.h, f.pitch, f.format, NvKmsSurfaceMemoryLayoutPitch, f.ss, f.index,
                                   f.value, ps_fb_done, &g_ps);
                g_ps.st.flips++;
            }
            if (!rc)   // 0.5.10: watched for its done; 0.5.11: a return home too (16th K1: one waited for ever)
                g_ps.flight_ns[h] = ps_now(), g_ps.flight_cancelled[h] = 0;
            if (rc) {   // refused: done() will not come; the core learns it as abandoned
                g_ps.st.flip_refused++;
                g_ps.st.last_flip_status = (uint32_t) rc;
                ps_push_done(h, -1, f.home);
                more = true;
            }
        }
        // 0.5.10: a flip without done for PS_FLIP_CANCEL_MS is cancelled once (15th K1: none came, NVGFB waited for
        // ever). The done follows from NVGFramebuffer (-2, or -1 after 120 vblanks); nothing is freed on cancel alone.
        for (uint32_t h = 0; h < NVGA_MAX_HEADS; h++) {
            const uint64_t t0 = g_ps.flight_ns[h];
            if (!t0 || g_ps.flight_cancelled[h] || ps_now() - t0 < PS_FLIP_CANCEL_MS * 1000ull * 1000 || !g_ps.fbt.cancel)
                continue;
            g_ps.flight_cancelled[h] = 1;
            if (g_ps.fbt.cancel(h))
                g_ps.st.flip_cancel_failed++;
            else
                g_ps.st.flip_cancels++;
            IOLog("NVGA: A5: flip del head %u sin done tras %u ms: cancelado en NVGFramebuffer\n", h, PS_FLIP_CANCEL_MS);
        }
        struct NvKmsKapiMemory **const fg = g_run.fg;
        unsigned nf = 0;
        // 0.5.9: a parked forget is asked again only after a done (the plane may have left the screen) or every
        // PS_FORGET_RETRY_MS; never from a kick of its own, so a flip whose done never comes cannot spin the loop
        const uint64_t fnow = ps_now();
        const bool unpark = nd || fnow - g_ps.forget_retry_ns >= PS_FORGET_RETRY_MS * 1000ull * 1000;
        IOLockLock(g_ps.lock);
        for (unsigned i = 0; i < PS_KM; i++)
            if (g_ps.km[i].state == KM_TAKEN &&
                (g_ps.km[i].forget == PS_FORGET_ASKED || (unpark && g_ps.km[i].forget == PS_FORGET_PARKED)))
                fg[nf++] = g_ps.km[i].mem;
        IOLockUnlock(g_ps.lock);
        if (unpark)
            g_ps.forget_retry_ns = fnow;
        for (unsigned i = 0; i < nf; i++) {
            g_ps.st.forgets++;
            const int busy = g_ps.fbt.forget(fg[i]);
            IOLockLock(g_ps.lock);
            struct ps_km *k = km_of(fg[i]);
            if (k && busy && k->forget != PS_FORGET_PARKED)
                g_ps.st.forget_parked++;
            if (k)
                k->forget = busy ? PS_FORGET_PARKED : PS_FORGET_DONE;
            IOLockUnlock(g_ps.lock);
            if (busy) {
                g_ps.st.forget_busy++;   // on screen or pending: parked until the next done or the retry timer
                continue;
            }
            more = true;   // the core's retry frees it now
        }
        for (unsigned i = 0; i < ni; i++) {
            struct nvga_kapi_import_ss prm;
            bzero(&prm, sizeof(prm));
            prm.hClient = imp[i].h_client;
            prm.hSemaphoreSurface = imp[i].h_surface;
            prm.semaphoreSurfaceSize = imp[i].size;
            void *sem_map = nullptr, *max_map = nullptr;
            IOLockLock(g_ps.kapi_lock);
            // NVKMS copies the parameters in with nvkms_copyin: from this kernel thread, a kernel address ([H], A5 §4)
            if (g_ps.alive)
                imp[i].ss = g_ps.kapi->importSemaphoreSurface(g_ps.dev, (NvU64) (uintptr_t) &prm, sizeof(prm), &sem_map,
                                                              &max_map);
            IOLockUnlock(g_ps.kapi_lock);
            g_ps.st.imports++;
            if (!imp[i].ss)
                g_ps.st.import_failed++;
            more = true;
        }
        if (ni && g_ps.attached && nvgak::fam_lock(a)) {
            for (unsigned i = 0; i < ni; i++)
                nvga_pres_imported(&g_ps.pres, imp[i].ref, imp[i].ss);
            nvgak::fam_unlock(a);
        } else {
            for (unsigned i = 0; i < ni; i++)
                op_sem_free(nullptr, imp[i].ss);
        }
        ps_pool();

        // the pipes whose transactions finished (signalTransactionInterrupt only wakes their event source)
        IOLockLock(g_ps.lock);
        for (unsigned i = 0; i < PS_PIPES; i++)
            if (g_ps.pipes[i] && g_ps.pipes[i]->signal) {
                g_ps.pipes[i]->signal = false;
                nvga_pipe_signal(g_ps.pipes[i]->pipe, nullptr);
            }
        more |= g_ps.ring_r != g_ps.ring_w;
        for (uint32_t h = 0; h < NVGA_MAX_HEADS; h++)
            more |= g_ps.flips[h].want != 0;
        IOLockUnlock(g_ps.lock);
        if (!more)
            break;
        if (pass == 3)
            ps_kick();
    }
    // without the writer's semaphore in NVKMS, a frame waits for its writer: looked at again each millisecond, or
    // (P8, nvgace=1) when the RM wakes the holds' waiters, with a 16 ms backstop for a wake-up that never comes
    if (waiting && woken && g_ps.timer) {
        g_ps.st.gen_sleeps++;
        __atomic_store_n(&g_ps.on_gen, 1u, __ATOMIC_SEQ_CST);
        g_ps.timer->setTimeoutMS(PS_GEN_BACKSTOP_MS);
        if (__atomic_load_n(&g_ps.rm->gen, __ATOMIC_SEQ_CST) != gen0)
            ps_kick();   // a wake-up came during the pass
    } else if (waiting && g_ps.timer) {
        g_ps.timer->setTimeoutUS(1000);
    }
    const uint64_t now = ps_now();
    if (now - g_ps.published_ns >= 500ull * 1000 * 1000) {   // ioreg "nvga-present", at most twice a second
        g_ps.published_ns = now;
        ps_publish(&snap);
    } else if (!waiting && g_ps.timer) {
        g_ps.timer->setTimeoutMS(500);   // what changed now is published by that pass
    }
    if (!waiting && g_ps.timer) {   // 0.5.9: a parked forget is asked again by the timer, not by kicks
        bool parked = false;
        IOLockLock(g_ps.lock);
        for (unsigned i = 0; i < PS_KM && !parked; i++)
            parked = g_ps.km[i].state == KM_TAKEN && g_ps.km[i].forget == PS_FORGET_PARKED;
        IOLockUnlock(g_ps.lock);
        if (parked)
            g_ps.timer->setTimeoutMS(PS_FORGET_RETRY_MS);
        else
            for (uint32_t h = 0; h < NVGA_MAX_HEADS; h++)
                if (g_ps.flight_ns[h] && !g_ps.flight_cancelled[h]) {   // 0.5.10: looked at for the cancel
                    g_ps.timer->setTimeoutMS(PS_FLIP_CANCEL_MS / 4);
                    break;
                }
    }
}

// P8: from nvga_surf.cpp's sys_wake, in the RM's notification context (a semaphore waiter's callback; the copy
// engine's too): only a kick, and only while the worker sleeps for it.
void nvgak::present_wake(void)
{
    if (!__atomic_load_n(&g_ps.on_gen, __ATOMIC_ACQUIRE))
        return;
    if (__atomic_exchange_n(&g_ps.on_gen, 0u, __ATOMIC_SEQ_CST)) {
        g_ps.st.gen_wakes++;
        ps_kick();
    }
}

static void ps_work(OSObject *owner, IOInterruptEventSource *src, int count)
{
    (void) owner, (void) src, (void) count;
    ps_run();
}

static void ps_timeout(OSObject *owner, IOTimerEventSource *t)
{
    (void) owner, (void) t;
    g_ps.st.timer_ticks++;
    ps_run();
}

// ---- WindowServer's legacy swap (A6's sink: IOAccelLegacySurface::submitSwapCopy, under the family's lock) ----

static uint32_t ps_queue(NVGAccelerator *a, OSObject *surf, uint32_t plane, uint32_t vsync, struct ps_rec *rec);

#if NVGA_HAVE_WSURF
// A resource of type 0xc0 is an IOSurface's: its device cache at +0xe0, the IOSurface at cache+0x10 and the plane at
// cache+0x54 (25G342, docs/historico/diseno/NVGA-A4-superficies.md §7). Which of the two resources holds the new frame is [P] (A5 §6):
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

// ---- the accelerator's side ----

// NVGA's display side without the RM: locks and work loop, from the first pipe, the arming or the RM's open, whichever
// comes first (the family makes its pipes at start; NVGA's RM opens on the first grant). false: no display side.
bool ps_setup(NVGAccelerator *a)
{
    // The callers come from the family, the RM's open and setProperties. One lock, made by whoever comes first
    // (the loser frees its own), and they sleep on it instead of polling with IOSleep(1) (PA10).
    static IOLock *volatile setup_lock;
    if (!a)
        return false;
    if (!__atomic_load_n(&setup_lock, __ATOMIC_ACQUIRE)) {
        IOLock *mine = IOLockAlloc();
        IOLock *none = nullptr;
        if (!mine)
            return false;
        if (!__atomic_compare_exchange_n(&setup_lock, &none, mine, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
            IOLockFree(mine);
    }
    IOLockLock(setup_lock);
    bool ok = true;
    if (!g_ps.lock) {
        g_ps.kapi_lock = IOLockAlloc();
        IOLock *l = IOLockAlloc();
        if (!g_ps.kapi_lock || !l) {
            if (g_ps.kapi_lock)
                IOLockFree(g_ps.kapi_lock);
            if (l)
                IOLockFree(l);
            g_ps.kapi_lock = nullptr;
            ok = false;
        } else {
            __atomic_store_n(&g_ps.lock, l, __ATOMIC_RELEASE);
        }
    }
    if (ok && !g_gam.lock) {   // 0.6.46: gamma by the pipe (never freed: NVGA stays loaded once started)
        g_gam.lock = IOLockAlloc();
        if (g_gam.lock)
            g_gam.call = thread_call_allocate(ps_gamma_apply, nullptr);
    }
    if (ok)
        ok = ps_setup_loop(a);
    IOLockUnlock(setup_lock);
    return ok;
}

static bool ps_setup_loop(NVGAccelerator *a)
{
    g_ps.a = a;
    if (g_ps.wl || g_ps.stopping)
        return true;
    {
        IOWorkLoop *wl = IOWorkLoop::workLoop();
        IOInterruptEventSource *k = wl ? IOInterruptEventSource::interruptEventSource(a, ps_work) : nullptr;
        IOTimerEventSource *t = wl ? IOTimerEventSource::timerEventSource(a, ps_timeout) : nullptr;
        if (k && t && wl->addEventSource(k) == kIOReturnSuccess) {
            if (wl->addEventSource(t) == kIOReturnSuccess) {
                g_ps.wl = wl, g_ps.timer = t;
                __atomic_store_n(&g_ps.kick, k, __ATOMIC_RELEASE);
                k = nullptr, t = nullptr, wl = nullptr;
            } else {
                g_ps.wl = nullptr;
                wl->removeEventSource(k);
            }
        }
        if (k)
            k->release();
        if (t)
            t->release();
        if (wl)
            wl->release();
    }
    return g_ps.wl != nullptr;
}

void nvgak::present_attach(NVGAccelerator *a, struct nvga_rm *rm, struct nvga_backend *be)
{
    g_ps.stopping = false;
    if (!ps_setup(a))
        return;   // the core keeps the RM's own backend: no scan-out, no flips
    g_ps.rm = rm;
    static const struct nvga_pres_ops ops = { &g_ps, op_head_info, op_kalloc, op_kfree, op_memory_rm, op_adopt,
                                              op_forget, op_flip, op_sem_free, op_kick };
    bzero(&g_ps.pres, sizeof(g_ps.pres));
    nvga_pres_attach(&g_ps.pres, &ops, be);
    if (g_ps.alive && g_ps.fbt.gpu_id != rm->gpu_id) {   // bound before the RM opened, to another GPU's device
        IOLockLock(g_ps.kapi_lock);
        g_ps.alive = false;
        IOLockUnlock(g_ps.kapi_lock);
        g_ps.st.last_bind_status = 1;
    }
    g_ps.pres.enabled = g_ps.alive;
    g_ps.attached = true;
    ps_kick();
#if NVGA_HAVE_WSURF
    static bool sink_set;
    if (!sink_set) {
        nvgak::wsurf_set_swap_sink(&g_sink);
        sink_set = true;
    }
#endif
    IOLog("NVGA: A5: pantalla %s\n", g_ps.wl ? "lista (sin armar)" : "sin bucle de trabajo");
}

static IOService *ps_root(void)
{
    if (g_ps.root)
        return g_ps.root;
    OSDictionary *m = IOService::serviceMatching("IOSurfaceRoot");
    if (!m)
        return nullptr;
    IOService *r = IOService::waitForMatchingService(m, 5ull * 1000 * 1000 * 1000);   // retained
    m->release();
    IOService *none = nullptr;
    if (r && !__atomic_compare_exchange_n(&g_ps.root, &none, r, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        r->release();
        r = none;
    }
    return r;
}

static bool ps_sizes(IOExternalMethodArguments *args, uint32_t n)
{
    return args->structureInputSize == n && args->structureOutputSize == n && !args->structureInputDescriptor &&
           !args->structureOutputDescriptor && args->structureInput && args->structureOutput;
}

IOReturn nvgak::present_call(NVGAccelerator *a, task *owner, uint32_t selector, IOExternalMethodArguments *args)
{
    if (selector == NVGA_SEL_PRESENT_STATS) {
        struct nvga_present_stats r;
        if (!ps_sizes(args, sizeof(r)))
            return kIOReturnBadArgument;
        bcopy(args->structureInput, &r, sizeof(r));
        const uint32_t head = r.head;
        bzero(&r, sizeof(r));
        r.head = head;
        r.status = NVGA_ST_NO_SURFACE;   // nothing presented on this boot yet
        if (head >= NVGA_MAX_HEADS) {
            r.status = NVGA_ST_INVALID;
        } else if (nvgak::fam_lock(a)) {
            struct nvga *core = nvgak::a4_core(a);
            if (core) {
                r = core->heads[head].stats;
                r.head = head;
                r.status = NVGA_ST_OK;
            }
            nvgak::fam_unlock(a);
        } else {
            r.status = NVGA_ST_BUSY;
        }
        bcopy(&r, args->structureOutput, sizeof(r));
        return kIOReturnSuccess;
    }
    if (selector != NVGA_SEL_PRESENT_SUBMIT)
        return kIOReturnUnsupported;
    struct nvga_present_submit r;
    if (!ps_sizes(args, sizeof(r)))
        return kIOReturnBadArgument;
    if (IOUserClient::clientHasPrivilege(current_task(), kIOClientPrivilegeAdministrator) != kIOReturnSuccess)
        return kIOReturnNotPrivileged;   // it takes the screen from WindowServer
    bcopy(args->structureInput, &r, sizeof(r));
    r.status = NVGA_ST_OK;
    g_ps.st.submits_root++;
    if (!g_ps.lock || !g_ps.attached) {
        r.status = NVGA_ST_RM;   // NVGA's RM side not open yet: a grant opens it
    } else if (r.head >= NVGA_MAX_HEADS || r.pad) {
        r.status = NVGA_ST_INVALID;
    } else if (!r.surface) {   // back to the framebuffer's own buffer, once no flip is in flight
        if (!nvgak::fam_lock(a)) {
            r.status = NVGA_ST_BUSY;
        } else {
            struct nvga *core = nvgak::a4_core(a);
            for (unsigned k = 0; core && k < NVGA_PRESENT_Q; k++)
                if (core->heads[r.head].q[k].state == NVGA_TX_FLIPPED)
                    r.status = NVGA_ST_BUSY;
            if (r.status == NVGA_ST_OK) {
                IOLockLock(g_ps.lock);
                struct ps_flip *f = &g_ps.flips[r.head];
                if (f->want || g_ps.home_pending[r.head] || !g_ps.alive) {
                    r.status = g_ps.alive ? NVGA_ST_BUSY : NVGA_ST_UNSUPPORTED;
                } else {
                    bzero(f, sizeof(*f));
                    f->want = 1, f->home = 1;
                }
                IOLockUnlock(g_ps.lock);
            }
            nvgak::fam_unlock(a);
            ps_kick();
        }
    } else {
        IOService *root = ps_root();
        OSObject *surf = root ? nvga_ios_lookup2(root, r.surface, owner) : nullptr;   // retained; the task holds it
        if (!surf) {
            r.status = NVGA_ST_NO_SURFACE;
        } else if (!g_ps.alive) {
            r.status = NVGA_ST_UNSUPPORTED;   // NVGFramebuffer's device not bound: `nvga_ctl present on` first
        } else if (!nvgak::fam_lock(a)) {
            r.status = NVGA_ST_BUSY;
        } else {
            uint32_t head = 0;
            IOLockLock(g_ps.lock);
            head = g_ps.head.head;
            IOLockUnlock(g_ps.lock);
            r.status = head == r.head ? ps_queue(a, surf, r.plane, r.vsync ? 1 : 0, nullptr) : NVGA_ST_INVALID;
            nvgak::fam_unlock(a);
            ps_kick();
        }
        if (surf)
            surf->release();
    }
    bcopy(&r, args->structureOutput, sizeof(r));
    return kIOReturnSuccess;
}

// P8: {"nvga-present": {"rgb10a2-fourcc": n, "armed": bool}}: the FourCC of RGB10A2 surfaces (0 forgets it), and
// optionally arming as with a bare bool. n is a number or a four-character string.
static IOReturn ps_set_dict(NVGAccelerator *a, OSDictionary *dict)
{
    OSObject *o = dict->getObject("rgb10a2-fourcc");
    if (o) {
        uint32_t fc = 0;
        if (OSNumber *n = OSDynamicCast(OSNumber, o))
            fc = n->unsigned32BitValue();
        else if (OSString *str = OSDynamicCast(OSString, o)) {
            if (str->getLength() != 4)
                return kIOReturnBadArgument;
            const char *c = str->getCStringNoCopy();
            fc = (uint32_t) (uint8_t) c[0] << 24 | (uint32_t) (uint8_t) c[1] << 16 | (uint32_t) (uint8_t) c[2] << 8 | (uint8_t) c[3];
        } else
            return kIOReturnBadArgument;
        if (nvga_pres_set_rgb10a2(fc) != NVGA_ST_OK)
            return kIOReturnBadArgument;
        IOLog("NVGA: P8: RGB10A2 = FourCC 0x%08x\n", fc);
    }
    if (OSNumber *pick = OSDynamicCast(OSNumber, dict->getObject("plane-pick"))) {   // 0.6.34
        if (pick->unsigned32BitValue() > 1)
            return kIOReturnBadArgument;
        __atomic_store_n(&g_plane_pick, pick->unsigned32BitValue(), __ATOMIC_RELAXED);
        IOLog("NVGA: 0.6.34 plane-pick = %u\n", (unsigned) g_plane_pick);
        g_ps.published_ns = 0;
        ps_kick();
        return kIOReturnSuccess;
    }
    if (OSObject *level = dict->getObject("fbreg"))   // A8 (spec 08 §2): arming level 1..4 (nvga_fam_fbreg.cpp)
        return nvgak::fbreg_set_property(a, level);
    OSBoolean *arm = OSDynamicCast(OSBoolean, dict->getObject("armed"));
    if (arm)
        return nvgak::present_set_property(a, arm);
    g_ps.published_ns = 0;   // the next pass publishes it
    ps_kick();
    return kIOReturnSuccess;
}

IOReturn nvgak::present_set_property(NVGAccelerator *a, OSObject *value)
{
    OSBoolean *arm = OSDynamicCast(OSBoolean, value);
    OSDictionary *dict = arm ? nullptr : OSDynamicCast(OSDictionary, value);
    if (!arm && !dict)
        return kIOReturnBadArgument;
    if (IOUserClient::clientHasPrivilege(current_task(), kIOClientPrivilegeAdministrator) != kIOReturnSuccess)
        return kIOReturnNotPrivileged;
    if (dict)
        return ps_set_dict(a, dict);
    return ps_arm(a, arm);
}

bool nvgak::present_table_ready(NVGAccelerator *a, void *fb)
{
    if (__atomic_load_n(&g_ps.have_table, __ATOMIC_ACQUIRE))
        return true;
    if (!fb || !ps_setup(a))
        return false;
    struct nvga_pipe_state *s = (struct nvga_pipe_state *) IOMalloc(sizeof(*s));   // big (recs): not on the stack
    if (!s)
        return false;
    bzero(s, sizeof(*s));
    s->fb = (IOService *) fb;
    ps_ask_table(s);
    IOFree(s, sizeof(*s));
    return __atomic_load_n(&g_ps.have_table, __ATOMIC_ACQUIRE);
}

// 0.6.4 (nvgadesk=1): armed from the kernel; NVGFramebuffer may open its device after its publication, so its table is
// asked again for up to 30 s (from a thread call: sleeping is allowed)
IOReturn nvgak::present_arm_kernel(NVGAccelerator *a)
{
    const IOReturn r = ps_arm(a, kOSBooleanTrue);
    for (unsigned t = 0; r == kIOReturnSuccess && t < 300 && !__atomic_load_n(&g_ps.have_table, __ATOMIC_ACQUIRE) &&
                         !g_ps.stopping; t++) {
        IOSleep(100);
        IOLockLock(g_ps.lock);
        struct nvga_pipe_state *ask[PS_PIPES];
        unsigned n = 0;
        for (unsigned i = 0; i < PS_PIPES; i++)
            if (g_ps.pipes[i] && !g_ps.pipes[i]->nvgfb)
                ask[n++] = g_ps.pipes[i];
        IOLockUnlock(g_ps.lock);
        for (unsigned i = 0; i < n; i++)
            ps_ask_table(ask[i]);
        if (__atomic_load_n(&g_ps.have_table, __ATOMIC_ACQUIRE)) {
            g_ps.published_ns = 0;
            ps_kick();
        }
    }
    IOLog("NVGA: 0.6.4 nvgadesk: pantalla armada desde el kernel (%#x), tabla de NVGFramebuffer: %s\n", r,
          g_ps.have_table ? "sí" : "no");
    return r;
}

static IOReturn ps_arm(NVGAccelerator *a, OSBoolean *arm)
{
    if (!ps_setup(a))
        return kIOReturnNoMemory;
    if (arm->isTrue()) {
        IOLockLock(g_ps.lock);
        struct nvga_pipe_state *ask[PS_PIPES];
        unsigned n = 0;
        for (unsigned i = 0; i < PS_PIPES; i++)
            if (g_ps.pipes[i] && !g_ps.pipes[i]->nvgfb)
                ask[n++] = g_ps.pipes[i];
        IOLockUnlock(g_ps.lock);
        for (unsigned i = 0; i < n; i++)   // NVGFramebuffer opens its device after the family made the pipes
            ps_ask_table(ask[i]);
        // NVGA's own flips (nvga_ctl flip) need only the table; WindowServer's need the pipes' capabilities, read when
        // WindowServer starts (log out and in after arming)
        OSDictionary *caps = OSDictionary::withCapacity(2);
        if (!caps)
            return kIOReturnNoMemory;
        caps->setObject("DisplayPipeSupported", kOSBooleanTrue);
        caps->setObject("TransactionsSupported", kOSBooleanTrue);
        a->setProperty("IOAccelDisplayPipeCapabilities", caps);
        caps->release();
    } else {
        a->removeProperty("IOAccelDisplayPipeCapabilities");
    }
    g_ps.armed = arm->isTrue();
    a->setProperty("nvga-present-armed", arm);
    // P8: it stays so until the next change or present_stop, whatever happens to the process that set it
    char who[32];
    proc_selfname(who, (int) sizeof(who));
    const int changed = nvga_pres_set_armed(&g_ps.arming, g_ps.armed, proc_selfpid(), who);
    IOLog("NVGA: A5: pantalla %s (tabla de NVGFramebuffer: %s) por %s (pid %d)%s\n", g_ps.armed ? "armada" : "desarmada",
          g_ps.have_table ? "sí" : "no", who, proc_selfpid(), changed ? "" : ", ya lo estaba");
    g_ps.published_ns = 0;   // the next pass publishes who
    ps_kick();
    if (g_ps.armed)   // A8 (spec 08 §2): NVGA's arming is level 3's scan-out gate; registration and mode change follow
        nvgak::fbreg_present_armed(a);
    return kIOReturnSuccess;
}

void nvgak::present_stop(NVGAccelerator *a)
{
    (void) a;
    if (!g_ps.lock)
        return;
    g_ps.armed = false;
    nvga_pres_set_armed(&g_ps.arming, 0, -1, "stop");
    // every head NVGA flipped goes back to the framebuffer's own buffer; done() within 100 ms or not at all
    if (g_ps.alive && g_ps.have_table) {
        uint32_t head = 0;
        int ok;
        IOLockLock(g_ps.lock);
        ok = g_ps.head_ok;
        head = g_ps.head.head;
        IOLockUnlock(g_ps.lock);
        g_ps.stopping = true;
        __atomic_store_n(&g_ps.stop_home_done, 0u, __ATOMIC_RELEASE);
        if (ok && !g_ps.fbt.flip(head, nullptr, 0, 0, 0, 0, NvKmsSurfaceMemoryLayoutPitch, nullptr, 0, 0,
                                 ps_fb_home_done, &g_ps))
            for (unsigned i = 0; i < 20 && !__atomic_load_n(&g_ps.stop_home_done, __ATOMIC_ACQUIRE); i++)
                IOSleep(5);
    }
    g_ps.stopping = true;
    IOInterruptEventSource *k = __atomic_exchange_n(&g_ps.kick, (IOInterruptEventSource *) nullptr, __ATOMIC_SEQ_CST);
    __atomic_store_n(&g_ps.on_gen, 0u, __ATOMIC_SEQ_CST);
    while (__atomic_load_n(&g_ps.kick_inflight, __ATOMIC_SEQ_CST))   // a ps_kick that may still use k
        IODelay(10);
    if (g_ps.wl) {   // removeEventSource takes the work loop's gate: no pass runs after it returns
        if (g_ps.timer) {
            g_ps.timer->cancelTimeout();
            g_ps.wl->removeEventSource(g_ps.timer);
            g_ps.timer->release();
            g_ps.timer = nullptr;
        }
        if (k) {
            g_ps.wl->removeEventSource(k);
            k->release();
        }
        g_ps.wl->release();
        g_ps.wl = nullptr;
    }
    // a4_stop frees the planes next: their forget is then asked directly (op_forget waits for the work loop no more)
}

void nvgak::present_finish(NVGAccelerator *a)
{
    (void) a;
    if (!g_ps.lock)
        return;
    g_ps.attached = false;
    nvga_pres_release_all(&g_ps.pres);   // NVKMS semaphore imports; present_attach would wipe them unfreed
    // what a4_stop's frees left waiting (op_forget said busy) and the pool: forget, then freeMemory
    for (unsigned i = 0; i < NVGA_PRES_SCANS; i++) {
        struct nvga_pres_scan *sc = &g_ps.pres.scans[i];
        if (sc->state == NVGA_PRES_FORGETTING && sc->kmem) {
            if (g_ps.alive && g_ps.fbt.forget((struct NvKmsKapiMemory *) sc->kmem))
                IOLog("NVGA: A5: una memoria de pantalla sigue en pantalla al parar; se deja a NVKMS\n");
            else
                op_kfree(nullptr, sc->kmem);
        }
        bzero(sc, sizeof(*sc));
    }
    for (unsigned i = 0; i < PS_KM; i++) {
        IOLockLock(g_ps.lock);
        struct ps_km k = g_ps.km[i];
        if (k.state == KM_POOL)
            bzero(&g_ps.km[i], sizeof(g_ps.km[i]));
        IOLockUnlock(g_ps.lock);
        if (k.state == KM_POOL)
            kapi_free_memory(k.mem);
    }
    if (g_ps.invalidate_set && g_ps.have_table) {
        g_ps.fbt.set_invalidate(nullptr, nullptr);
        g_ps.invalidate_set = false;
    }
    IOLockLock(g_ps.kapi_lock);
    g_ps.alive = false;
    g_ps.dev = nullptr;
    IOLockUnlock(g_ps.kapi_lock);
    if (g_ps.root) {
        g_ps.root->release();
        g_ps.root = nullptr;
    }
    g_ps.rm = nullptr;
    g_ps.a = nullptr;
}
