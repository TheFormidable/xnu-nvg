// NVGA A5: the family's display pipe and display machine over NVGA's scan-out (nvga_present.cpp).
#include "nvga_present_internal.h"

// ---- NVGADisplayPipe ----

nvga_ret_t NVGAccelerator::newDisplayPipe()   // slot 329
{
    NVGA_SLOT("NVGAccelerator::newDisplayPipe");
    return (nvga_ret_t) (uintptr_t) OSTypeAlloc(NVGADisplayPipe);
}

void ps_ask_table(struct nvga_pipe_state *s)   // without any lock (callPlatformFunction takes none)
{
    if (!s->fb)
        return;
    struct nvgfb_export_table t;
    const OSSymbol *fn = OSSymbol::withCString(NVGFB_EXPORT_PTRS_FN);
    IOReturn r = kIOReturnNoMemory;
    // 0.5.10: the table with cancel (PR #142) first; an NVGFramebuffer built before it answers only the abi 2 size
    static const uint32_t sizes[2] = { (uint32_t) sizeof(t), (uint32_t) NVGFB_EXPORT_TABLE_SIZE_V2 };
    for (unsigned i = 0; fn && i < 2; i++) {
        bzero(&t, sizeof(t));
        t.abi = NVGFB_EXPORT_TABLE_ABI;
        t.size = sizes[i];
        r = s->fb->callPlatformFunction(fn, false, &t, nullptr, nullptr, nullptr);
        if (r != kIOReturnUnsupported)
            break;
    }
    if (fn)
        fn->release();
    if (r == kIOReturnSuccess && t.size == NVGFB_EXPORT_TABLE_SIZE_V2)
        t.cancel = nullptr;   // not filled by that NVGFramebuffer
    if (r != kIOReturnSuccess || !t.kapi_device || !t.kapi_table || !t.set_invalidate || !t.flip || !t.forget ||
        !t.memory_rm || !t.head_info)
        return;   // not NVGFramebuffer (unsupported), or its device not open yet (not ready): asked again when armed
    s->nvgfb = true;
    IOLockLock(g_ps.lock);
    if (!g_ps.have_table) {
        g_ps.fbt = t;
        __atomic_store_n(&g_ps.have_table, true, __ATOMIC_RELEASE);
    }
    IOLockUnlock(g_ps.lock);
}

nvga_ret_t NVGADisplayPipe::init(IOGraphicsAccelerator2 *accel, IOAccelDisplayMachine *machine, IOFramebuffer *fb,
                                 unsigned int index)   // slot 266
{
    NVGA_SLOT("NVGADisplayPipe::init");
    ps = nullptr;
    const nvga_ret_t ok = IOAccelLegacyDisplayPipe::init(accel, machine, fb, index);
    if (!(ok & 0xff) || !ps_setup(OSDynamicCast(NVGAccelerator, (OSObject *) accel)))
        return ok;   // the family's answer; without NVGA's display side the pipe stays the family's
    struct nvga_pipe_state *s = (struct nvga_pipe_state *) IOMalloc(sizeof(*s));
    if (!s)
        return ok;
    bzero(s, sizeof(*s));
    s->pipe = this;
    s->fb = (IOService *) (void *) fb;   // IOFramebuffer is an IOService (single inheritance)
    ps_ask_table(s);
    IOLockLock(g_ps.lock);
    for (unsigned i = 0; !ps && i < PS_PIPES; i++)
        if (!g_ps.pipes[i]) {
            g_ps.pipes[i] = s;
            ps = s;
        }
    IOLockUnlock(g_ps.lock);
    if (!ps)
        IOFree(s, sizeof(*s));
    else
        ps_kick();
    return ok;
}

// The pipe's framebuffer resource (IOAccelDisplayPipe::init_framebuffer_resource, from displayModeDidChange). The pipe
// is active (+0x298), and takes transactions, only with video memory here that the family can wire and map. Its default
// (IOAccelDisplayMachine::initFramebufferResource) returns none, so every transaction answered kIOReturnNotReady and the
// GPU compositor's frames never reached the screen (K1 12-11). The memory stands for the framebuffer in the family's
// books only; NVGA's frames reach the screen by NVGFramebuffer's flips.
nvga_ret_t NVGADisplayPipe::initFramebufferResource(unsigned int index, IOAccelResource2 *res)   // slot 267
{
    NVGA_SLOT("NVGADisplayPipe::initFramebufferResource");
    struct nvga_pipe_state *s = ps;
    NVGAccelerator *a = g_ps.a;
    if (!s || !s->nvgfb || !g_ps.armed || !a || !res)
        return IOAccelLegacyDisplayPipe::initFramebufferResource(index, res);
    const uint64_t bytes = *(const uint64_t *) ((const uint8_t *) res + 0xc8);   // pitch x height, set by the family
    if (!bytes)
        return 0;
    OSObject *o = (OSObject *) (uintptr_t) a->createVidMemory(nullptr, res, bytes, nullptr);
    NVGAVidMemory *vm = OSDynamicCast(NVGAVidMemory, o);
    if (!vm) {
        NVGA_NOT_YET("NVGADisplayPipe::initFramebufferResource (no video memory object)");
        if (o)
            o->release();
        return 0;
    }
    vm->nv.fbres = 1;
    return (nvga_ret_t) (uintptr_t) vm;
}

static void ps_pipe_gone(NVGADisplayPipe *p)
{
    struct nvga_pipe_state *s = p->ps;
    if (!s)
        return;
    IOLockLock(g_ps.lock);   // after this, the work loop no longer signals the pipe
    for (unsigned i = 0; i < PS_PIPES; i++)
        if (g_ps.pipes[i] == s)
            g_ps.pipes[i] = nullptr;
    p->ps = nullptr;
    IOLockUnlock(g_ps.lock);
    for (unsigned j = 0; j < PS_RECS; j++)
        if (s->recs[j].state == REC_PENDING && s->recs[j].surf)
            s->recs[j].surf->release();
    IOFree(s, sizeof(*s));
}

nvga_ret_t NVGADisplayPipe::framebuffer_terminated()   // slot 305
{
    NVGA_SLOT("NVGADisplayPipe::framebuffer_terminated");
    ps_pipe_gone(this);
    return IOAccelLegacyDisplayPipe::framebuffer_terminated();
}

void NVGADisplayPipe::free()   // slot 18
{
    ps_pipe_gone(this);
    IOAccelLegacyDisplayPipe::free();
}

// The IOSurface a transaction puts on screen (24H241 IOAccelDisplayPipeTransaction2: two planes of 0x70 bytes at +0x38,
// each with two IOSurface slots at +0x20 and two resource slots at +0x30). A plane given as an IOSurface has the former;
// one given as an accelerator surface only its resources, and an IOSurface's resource (type 0xc0) leads back to it.
// 0.6.34: every IOSurface slot is looked at (*slots, bit p*2+j). g_ps.plane_pick ({"nvga-present": {"plane-pick": n}},
// root, at run time): 0 the first one (plane 0 before plane 1, as before), 1 the last one (plane 1 before plane 0).
static OSObject *ps_txn_find(const void *txn, uint32_t *plane, bool *by_resource, uint64_t *seen, uint32_t *slots)
{
    OSObject *first = nullptr, *last = nullptr;
    for (uint32_t p = 0; p < 2; p++)
        for (uint32_t j = 0; j < 2; j++)
            if (OSObject *surf = nvga_txn_surface(txn, p, j)) {
                *slots |= 1u << (p * 2 + j);
                if (!first)
                    first = surf;
                last = surf;
            }
    if (first) {
        *plane = 0;
        return __atomic_load_n(&g_plane_pick, __ATOMIC_RELAXED) == 1 ? last : first;
    }
    const uint8_t *planes = *(const uint8_t *const *) ((const uint8_t *) txn + 0x38);
    OSObject *found = nullptr;
    for (uint32_t p = 0; planes && p < 2; p++)
        for (uint32_t j = 0; j < 2; j++) {
            const uint8_t *r = *(const uint8_t *const *) (planes + p * 0x70 + 0x30 + j * 8);
            if (!r)
                continue;
            const uint8_t type = r[0x14];
            *seen |= (uint64_t) (0x100u | type) << (16 * (p * 2 + j));
            const uint8_t *cache = type == 0xc0 ? *(const uint8_t *const *) (r + 0xe0) : nullptr;
            OSObject *surf = cache ? *(OSObject *const *) (cache + 0x10) : nullptr;
            if (surf && !found) {
                found = surf;
                *plane = *(const uint32_t *) (cache + 0x54);
                *by_resource = true;
            }
        }
    return found;
}

// 0.6.42 (gamma by the pipe): with the AGDC route CoreDisplay sends the LUT in display-pipe transactions, never through
// IOFramebuffer::setGammaTable (K1 15-dic: gamma-commits 0 with nvgfbgamma=1). Where in IOAccelDisplayPipeTransaction2
// (0x1b8 bytes on 24H241, interop/iofam2-24H241.json; IOAccelDisplayPipeGammaTable2 is 0x20) the table hangs is not known:
// the first few transactions of each kind are logged raw, once per boot, so a K1 can find the field. Only the
// transaction's own bytes are read; nothing it points to.
#define PS_TXN_BYTES 0x1b8u
static void ps_txn_dump(const void *txn, bool with_surface)
{
    static uint32_t dumped[2];
    const uint32_t k = with_surface ? 1 : 0;
    const uint32_t n = __atomic_fetch_add(&dumped[k], 1u, __ATOMIC_RELAXED);
    if (n >= (with_surface ? 2u : 6u))
        return;
    const uint64_t *w = (const uint64_t *) txn;
    for (uint32_t i = 0; i < PS_TXN_BYTES / 8; i += 4) {
        uint64_t v[4] = { 0, 0, 0, 0 };
        for (uint32_t j = 0; j < 4 && i + j < PS_TXN_BYTES / 8; j++)
            v[j] = w[i + j];
        IOLog("NVGA: txn-dump %s #%u +0x%03x: %016llx %016llx %016llx %016llx\n", with_surface ? "surface" : "no-surface", n,
              i * 8, (unsigned long long) v[0], (unsigned long long) v[1], (unsigned long long) v[2], (unsigned long long) v[3]);
    }
}

// 0.6.46 (gamma by the pipe): AGDC now answers 0x711 type 2 (nvga_agdc.cpp), so CoreDisplay sends the pipe's post-gamma
// table in its transactions (bit 0x80 of txn+0x48 when it changed). performTransaction runs under the pipe's lock, where
// no NVGFramebuffer call may be made: the table is converted there (CPU only, into a static buffer) and a thread call,
// holding no lock of NVGA's or the family's, hands it to IOFramebuffer::setGammaTable (NVGFramebuffer -> NVKMS output
// LUT, as the reference driver's setGammaTable does). The newest table wins; one still pending is replaced.

void ps_gamma_apply(thread_call_param_t, thread_call_param_t)
{
    const size_t bytes = sizeof g_gam.lut;   // a copy of its own: two runs of the call may overlap
    uint16_t *work = (uint16_t *) IOMalloc(bytes);
    if (!work)
        return;
    IOLockLock(g_gam.lock);
    const bool go = g_gam.pending;
    IOService *fb = g_gam.fb;
    if (go) {
        memcpy(work, g_gam.lut, bytes);
        g_gam.pending = false;
        if (fb)
            fb->retain();
    }
    IOLockUnlock(g_gam.lock);
    // IOFramebuffer is only forward-declared in the family layer this file builds on: the cast and the call live in
    // nvga_gamma_fb.cpp, which sees IOGraphics' own header. kIOReturnUnsupported: fb is not an IOFramebuffer.
    const IOReturn r = go && fb ? nvga_fb_set_gamma(fb, 3, NVGA_GAMMA_ENTRIES, 16, work) : kIOReturnNotReady;
    IOFree(work, bytes);
    if (go && fb)
        fb->release();
    if (!go || !fb || r == kIOReturnUnsupported)
        return;
    IOLockLock(g_gam.lock);
    g_gam.last_rc = r;
    if (r == kIOReturnSuccess)
        g_gam.applied++;
    else
        g_gam.failed++;
    const uint64_t n = g_gam.applied + g_gam.failed;
    IOLockUnlock(g_gam.lock);
    if (n <= 3 || r != kIOReturnSuccess)
        IOLog("NVGA: 0.6.46 gamma by the pipe: %u-entry table -> setGammaTable %#x (%llu applied)\n", g_gam.last_count, r,
              (unsigned long long) g_gam.applied);
}

// Under the pipe's lock (performTransaction): only the family's accessors and NVGA's own lock.
static void ps_gamma_take(struct nvga_pipe_state *s, const void *txn)
{
    if (!g_gam.lock || !g_gam.call || !s->fb || !(*(const uint32_t *) ((const uint8_t *) txn + 0x48) & 0x80u))
        return;
    const void *t = nvga_txn_postgamma(txn);
    if (!t)
        return;
    const uint32_t n = nvga_gamma_count(t);
    // the table's own copy (+0x10 buffer, +0x18 its size = 0x10 + count*16; data: count, -, min, max, entries), checked
    // against the count before any entry is read
    const uint8_t *buf = *(const uint8_t *const *) ((const uint8_t *) t + 0x10);
    const uint64_t size = *(const uint64_t *) ((const uint8_t *) t + 0x18);
    IOLockLock(g_gam.lock);
    g_gam.seen++;
    if (n < 2 || n > NVGA_GAMMA_MAX_IN || !buf || size != 0x10ull + (uint64_t) n * 16u || *(const uint32_t *) buf != n) {
        g_gam.bad++;
        IOLockUnlock(g_gam.lock);
        return;
    }
    const uint32_t m = n < PS_GAMMA_SAMPLES ? n : PS_GAMMA_SAMPLES;
    for (uint32_t i = 0; i < m; i++) {
        const uint32_t k = m == n ? i : (uint32_t) ((uint64_t) i * (n - 1) / (m - 1));
        nvga_gamma_entry(t, k, &g_gam.in[i][0], &g_gam.in[i][1], &g_gam.in[i][2]);
    }
    // min and max of the table's data are never written: IOPresentment's SetPipeGammaData mallocs the block and fills only
    // the count and the entries (K1 reinicio6: 14 of 15 tables with garbage there, one applied with a garbage range).
    // The range is the one AGDC advertises (nvga_gamma_agdc_entry): 0.0 to 1.0.
    const uint32_t lo = 0x00000000u, hi = 0x3f800000u;
    if (nvga_gamma_to_u16(&g_gam.in[0][0], m, lo, hi, g_gam.lut, NVGA_GAMMA_ENTRIES) != 0 ||
        nvga_gamma_peak(g_gam.lut, NVGA_GAMMA_ENTRIES) < NVGA_GAMMA_MIN_PEAK) {   // a dark table leaves the screen black

        g_gam.bad++;
        IOLockUnlock(g_gam.lock);
        return;
    }
    IOService *old = nullptr;
    if (g_gam.fb != s->fb) {   // held: the pipe may go before the thread call runs
        old = g_gam.fb;
        s->fb->retain();
        g_gam.fb = s->fb;
    }
    g_gam.pending = true;
    g_gam.last_count = n;
    IOLockUnlock(g_gam.lock);
    if (old)
        old->release();
    thread_call_enter(g_gam.call);
}

// Under g_ps.lock: a record for a new transaction, zeroed and numbered; PS_RECS when every one is still in flight.
static unsigned ps_take_slot(struct nvga_pipe_state *s)
{
    uint32_t state[PS_RECS];
    uint64_t seq[PS_RECS];
    for (unsigned j = 0; j < PS_RECS; j++)
        state[j] = s->recs[j].state, seq[j] = s->recs[j].seq;
    int stale = 0;
    const unsigned slot = nvga_ps_slot(state, seq, PS_RECS, REC_FREE, REC_DONE, &stale);
    if (stale) {
        const uint64_t n = ++s->full;
        if (!(n & (n - 1)) || !(n & 1023))
            IOLog("NVGA: pipe: present stall: no record free, a finished one the family never asked for is reused (%llu)\n",
                  (unsigned long long) n);
    }
    if (slot != PS_RECS) {
        bzero(&s->recs[slot], sizeof(s->recs[slot]));
        s->recs[slot].seq = ++s->seq;
    }
    return slot;
}

// A transaction NVGA cannot show is completed at once: answered with an error, the family keeps it in flight and the
// pipe, and WindowServer behind it, waits on it for ever (K1 12-11: 8 transactions, then none).
static nvga_ret_t ps_complete_now(struct nvga_pipe_state *s, const void *txn)
{
    IOLockLock(g_ps.lock);
    const unsigned slot = ps_take_slot(s);
    if (slot != PS_RECS) {
        s->recs[slot].txn = txn;
        s->recs[slot].state = REC_DONE;
        s->signal = true;
    }
    IOLockUnlock(g_ps.lock);
    if (slot == PS_RECS)
        return (nvga_ret_t) kIOReturnNotReady;
    ps_kick();
    return kIOReturnSuccess;
}

// On the pipe's work loop, without the family's lock (IOAccelDisplayPipe::event_interrupt_gated, 25G342).
nvga_ret_t NVGADisplayPipe::performTransaction(IOAccelDisplayPipeTransaction2 *txn)   // slot 277
{
    NVGA_SLOT("NVGADisplayPipe::performTransaction");
    struct nvga_pipe_state *s = ps;
    NVGAccelerator *a = g_ps.a;
    if (!s || !s->nvgfb || !g_ps.armed || !a || !txn) {
        if (s)
            s->base++;
        return IOAccelLegacyDisplayPipe::performTransaction(txn);   // the family's: unsupported
    }
    if (__atomic_load_n(&g_ps.mode_until, __ATOMIC_ACQUIRE) > ps_now()) {   // see displayModeWillChange
        s->refused++;
        const nvga_ret_t r = ps_complete_now(s, txn);
        // the wake of the family's wait is sent here too, not left to ps_run alone: during a mode change WindowServer
        // holds the framebuffer's gate, and a ps_run inside a flip, cancel or forget waits for that gate and sends
        // nothing until the mode change ends, which waits for this wake (22-dic 17:38)
        if (r == kIOReturnSuccess)
            nvga_pipe_signal(this, nullptr);
        return r;
    }
    uint32_t plane = 0;
    bool by_resource = false;
    uint64_t seen = 0;
    uint32_t slots = 0;
    OSObject *surf = ps_txn_find(txn, &plane, &by_resource, &seen, &slots);
    if (slots & 0xcu)
        s->txn_p1++;
    if (slots & (slots - 1)) {
        const uint64_t n = ++s->txn_multi;
        if (!(n & (n - 1)) || !(n & 1023))
            IOLog("NVGA: 0.6.34 diag: transaction with IOSurfaces in slots 0x%x (plane*2+slot), plane-pick %u, %llu so far\n",
                  slots, (unsigned) g_plane_pick, (unsigned long long) n);
    }
    s->last_slots = slots;
    ps_txn_dump(txn, surf != nullptr);
    ps_gamma_take(s, txn);   // 0.6.46: with or without a surface (a gamma-only transaction has none)
    if (!surf) {   // nothing to scan out
        s->no_surface++;
        s->last_planes = seen;
        s->last_mask = *(const uint32_t *) ((const uint8_t *) txn + 0x48);
        return ps_complete_now(s, txn);
    }
    s->from_resource += by_resource ? 1 : 0;
    // No lock of the family's here (see REC_PENDING): the transaction is left for the work loop.
    IOLockLock(g_ps.lock);
    const unsigned slot = ps_take_slot(s);
    if (slot != PS_RECS) {
        surf->retain();
        s->recs[slot].txn = txn;
        s->recs[slot].surf = surf;
        s->recs[slot].pplane = plane;
        s->recs[slot].state = REC_PENDING;
    }
    IOLockUnlock(g_ps.lock);
    if (slot == PS_RECS) {   // never seen (pipe-full 0). ps_complete_now needs a slot too: this answers NotReady (open)
        s->full++;
        return ps_complete_now(s, txn);
    }
    ps_kick();
    return kIOReturnSuccess;
}

nvga_ret_t NVGADisplayPipe::isTransactionComplete(IOAccelDisplayPipeTransaction2 *txn)   // slot 278
{
    NVGA_SLOT("NVGADisplayPipe::isTransactionComplete");
    struct nvga_pipe_state *s = ps;
    int found = -1;
    bool done = false;
    if (s && txn) {
        IOLockLock(g_ps.lock);
        for (unsigned j = 0; j < PS_RECS; j++)
            if (s->recs[j].state != REC_FREE && s->recs[j].txn == txn) {
                found = (int) j;
                done = s->recs[j].state == REC_DONE;
                if (done)
                    bzero(&s->recs[j], sizeof(s->recs[j]));
                break;
            }
        IOLockUnlock(g_ps.lock);
    }
    if (found < 0)
        return IOAccelLegacyDisplayPipe::isTransactionComplete(txn);
    return done ? 1 : 0;
}

// ---- the display machine (moved from NVGAccelerator.cpp, A5) ----

// A mode change (a refresh-rate change in Displays) runs display_change_handler -> IOAccelDisplayPipe::displayModeWillChange ->
// finishTransactionQueue -> transaction_queue_idle_gated, which sleeps with the family's lock held until every transaction of the
// pipe reports complete (K1 24H241 18:09, WindowServer's main thread; spin symbolised in the 24H241 KC). The ones NVGA queued
// complete in ps_run, which needs that same lock: ps_run (a thread call), the user client and the family sat for 120 s, and the
// userspace watchdog panicked the Mac. The reference driver never has the problem because performTransaction flips inside the call and
// isTransactionComplete is a plain "not busy". Here the pipe's pending and queued transactions are completed without waiting
// for their scan-out (the mode is about to change: the next frame carries newer content), so there is nothing left to wait for
// and the core's own queue finishes by itself afterwards.
nvga_ret_t NVGADisplayPipe::displayModeWillChange()   // slot 269
{
    NVGA_SLOT("NVGADisplayPipe::displayModeWillChange");
    struct nvga_pipe_state *s = ps;
    OSObject *drop[PS_RECS];
    unsigned n = 0, queued = 0;
    // K1 24H241 22:03 (0.6.28): the drain below was not enough: the family's wait (finishTransactionQueue, family lock held) hears
    // the next transaction too, WindowServer's own reconfiguration frame, which reached performTransaction after it, was left for
    // ps_run (needs that lock) and the wait ran into the 300 ms timeout and the 120 s watchdog. Until displayModeDidChange (5 s at
    // most) performTransaction completes inside the call, as the reference driver's always does.
    __atomic_store_n(&g_ps.mode_until, ps_now() + 5000000000ull, __ATOMIC_RELEASE);
    if (s) {
        IOLockLock(g_ps.lock);
        for (unsigned j = 0; j < PS_RECS; j++) {
            if (s->recs[j].state == REC_PENDING) {
                if (s->recs[j].surf)
                    drop[n++] = s->recs[j].surf;
                s->recs[j].surf = nullptr;
                s->recs[j].state = REC_DONE;
                s->refused++;
            } else if (s->recs[j].state == REC_QUEUED) {
                s->recs[j].state = REC_DONE;
                queued++;
            } else {
                continue;
            }
            s->signal = true;
        }
        IOLockUnlock(g_ps.lock);
        for (unsigned i = 0; i < n; i++)
            drop[i]->release();
        // ps_run sends this signal after it completes a record; nothing else wakes the family's queue, which sleeps
        // in finishTransactionQueue until it hears one (the base call below), so it is sent here. Always (22-dic 17:38):
        // ps_run may itself be waiting for the framebuffer's gate, which WindowServer holds through this call, and then
        // it sends nothing
        nvga_pipe_signal(this, nullptr);
        IOLockLock(g_ps.lock);
        s->signal = false;
        IOLockUnlock(g_ps.lock);
        if (n || queued)
            IOLog("NVGA: pipe: mode change, %u pending and %u queued transactions completed without waiting\n", n, queued);
    }
    return IOAccelLegacyDisplayPipe::displayModeWillChange();
}

nvga_ret_t NVGADisplayMachine::displayModeWillChange()   // slot 269
{
    NVGA_SLOT("NVGADisplayMachine::displayModeWillChange");
    return 1;
}

nvga_ret_t NVGADisplayMachine::displayModeDidChange()   // slot 270: the head's mode, the pool's sizes
{
    NVGA_SLOT("NVGADisplayMachine::displayModeDidChange");
    __atomic_store_n(&g_ps.mode_until, 0ull, __ATOMIC_RELEASE);
    ps_kick();
    nvgak::fbreg_enable("displayModeDidChange");   // A8 (spec 08 §3): enableAccelerator on every mode change
    return 1;
}
