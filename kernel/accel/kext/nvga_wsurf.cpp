// SPDX-License-Identifier: GPL-3.0-only
// NVGAccelerator, A6: the slots of the legacy surface (NVGASurface, IOAccelLegacySurface) and of the 2D context
// (NVGA2DContext, IOAccel2DContext2) that WindowServer opens (NVGA-0 §2.6: 7 surfaces and one 2D context under the
// reference driver's accelerator kext). Their metaclasses and counted externalMethod stay in NVGAccelerator.cpp. What this file does and does
// not do, and why: nvga_wsurf.h. Compiles on the cloud's host stubs as well as with the Mac SDK.
//
// Nothing here pretends to have done work: a slot that refuses returns what it returned in A3m (0: false, no bits, no
// work), counted in nvga-slots and logged once. The recording never changes what a slot answers.
#include "NVGAccelerator.h"
#include "nvga_wsurf.h"
#include "nvga_wsurf_plan.h"
#include "nvga_fam_geom.h"
#if !NVGA_HOST_STUBS
#include "nvga_cache.h"
extern "C" {
#include "nvga_abi.h"
#include "nvga_core.h"
#include "nvga_rm.h"
}
extern "C" boolean_t PE_parse_boot_argn(const char *arg_string, void *arg_ptr, int max_arg);
#endif

static struct nvga_wsurf_stat g_wsurf;
static const struct nvga_swap_sink *volatile g_swap_sink;

const struct nvga_wsurf_stat *nvgak::wsurf_stat() { return &g_wsurf; }

void nvgak::wsurf_set_swap_sink(const struct nvga_swap_sink *sink)
{
    __atomic_store_n(&g_swap_sink, sink, __ATOMIC_RELEASE);
}

static inline void bump(volatile uint64_t *c, uint64_t n = 1) { __atomic_fetch_add(c, n, __ATOMIC_RELAXED); }
static inline void put32(volatile uint32_t *w, uint32_t v) { __atomic_store_n(w, v, __ATOMIC_RELAXED); }

// The family's resource type word, +1 (0: no resource). +0x14 of IOAccelResource2 on 25G342, read from the KC by A4
// (NVGA-A4-superficies.md §7); the object is 0x180 bytes, so the read stays inside it.
static inline uint32_t resource_type1(IOAccelResource2 *r)
{
    return r ? *(const volatile uint32_t *) ((const uint8_t *) r + 0x14) + 1u : 0u;
}

static void note_rects(IOAccel2DBlitRectStruc *rects, unsigned int n, volatile uint64_t *total)
{
    bump(total, n);
    uint32_t max = __atomic_load_n(&g_wsurf.blit_rects_max, __ATOMIC_RELAXED);
    while (n > max && !__atomic_compare_exchange_n(&g_wsurf.blit_rects_max, &max, n, true, __ATOMIC_RELAXED,
                                                   __ATOMIC_RELAXED)) {
    }
    // A rectangle has at least four 16-bit coordinates, so its first 8 bytes are inside it whatever its layout; they are
    // recorded to learn that layout, never interpreted.
    if (rects && n)
        __atomic_store_n(&g_wsurf.blit_rect0, *(const volatile uint64_t *) rects, __ATOMIC_RELAXED);
}

// ---- P7 (2508c38b:docs/historico/diseno/NVGA-P7-legado.md): the legacy blits in NVGA's video memory, behind nvgawsurf=1 ----
// The family calls blitCopy and blitFill from IOAccel2DContext2::blit with its lock held (lock_busy, acceleratorDidLock),
// on resources it found for the command: a legacy surface's resource or the display machine's framebuffer resource.
// Only those that are NVGA resources bound to a core plane (an IOSurface's device cache, NVGA-A4 §6) are NVGA's to
// write; any other is refused and counted, which is what every blit did before P7 (and what AppleParavirtGPU does). The
// slots return void to the family: the IOAccelEvent is not signalled by NVGA, and the copy is finished when the slot
// returns (nvga_rm_blit waits for the copy engine), so nothing after it can see the old content.
static bool wsurf_on()
{
    uint32_t g = __atomic_load_n(&g_wsurf.blit_gate, __ATOMIC_RELAXED);
#if !NVGA_HOST_STUBS
    if (!g) {
        uint32_t v = 0;
        g = PE_parse_boot_argn("nvgawsurf", &v, sizeof v) && v == 1 ? 1u : 2u;
        put32(&g_wsurf.blit_gate, g);
        if (g == 1)
            IOLog("NVGA: P7: blits heredados de WindowServer activos (nvgawsurf=1)\n");
    }
#endif
    return g == 1;
}

#if !NVGA_HOST_STUBS
// The core plane of a family resource: an NVGA resource bound to the core, else NULL.
static NVGAResource *bound(IOAccelResource2 *r)
{
    NVGAResource *n = OSDynamicCast(NVGAResource, r);
    return n && n->nv.id ? n : nullptr;
}

struct ws_side {
    NVGAResource *res;
    uint32_t rm_memory;
    struct nvga_ws_plane p;
};

// nvga_kernel_access for one side; false (counted) when the call may not go on.
static bool ws_access(struct nvga *g, struct ws_side *x, int write)
{
    struct nvga_plane_desc d = {};
    const uint32_t st = nvga_kernel_access(g, x->res->nv.id, x->res->nv.plane, write, &x->rm_memory, &d);
    if (st == NVGA_ST_BUSY) {
        bump(&g_wsurf.blit_busy);
        return false;
    }
    if (st != NVGA_ST_OK) {
        bump(&g_wsurf.blit_access);
        put32(&g_wsurf.blit_last_access, st);
        return false;
    }
    // 0.6.43: the blits address the video memory, whose rows may be the driver's (desc.vram_pitch), not the IOSurface's
    x->p.width = d.width, x->p.height = d.height, x->p.pitch = nvga_vram_pitch(&d), x->p.format = d.format;
    x->p.bytes = d.vram_pitch ? (uint64_t) d.vram_pitch * d.height : d.bytes;
    return true;
}

// One blitCopy or blitFill (fill: no source, color is the pixel): the contract of nvga_kernel_access (nvga_core.h) under the family's hold
// the caller already has: access, the blits, then wrote only if something was written.
static void ws_blit(bool fill, IOAccelResource2 *src_r, IOAccelResource2 *dst_r, const IOAccel2DBlitRectStruc *rects,
                    unsigned int n, uint32_t color)
{
    struct ws_side s = { fill ? nullptr : bound(src_r), 0, {} }, d = { bound(dst_r), 0, {} };
    if (!d.res || (!fill && !s.res)) {
        bump(&g_wsurf.blit_unbound);
        return;
    }
    if (!rects || !n)
        return;
    if (!nvgak::owner_held()) {
        bump(&g_wsurf.blit_unlocked);
        return;
    }
    NVGAccelerator *a = nvgak::accelerator();
    struct nvga *g = nvgak::a4_core(a);
    struct nvga_rm *rm = nvgak::a4_rm(a);
    if (!g || !rm) {
        bump(&g_wsurf.blit_no_core);
        return;
    }
    nvgak::owner_pin();   // a page-on that access causes may not let the family's lock go under this call
    const bool same = !fill && s.res->nv.id == d.res->nv.id && s.res->nv.plane == d.res->nv.plane;
    bool ok = ws_access(g, &d, 1);
    const bool pinned = ok && nvga_kernel_pin(g, d.res->nv.id, d.res->nv.plane, d.rm_memory) == NVGA_ST_OK;
    ok = pinned;
    if (ok && !fill) {
        if (same)
            s.rm_memory = d.rm_memory, s.p = d.p;
        else
            ok = ws_access(g, &s, 0);
    }
    uint64_t done = 0;
    if (ok) {
        const int16_t *r = (const int16_t *) (const void *) rects;   // six int16 per rectangle (nvga_wsurf_plan.h)
        for (unsigned int i = 0; i < n; i++, r += 6) {
            struct nvga_ws_op op = {};
            int clipped = 0;
            const enum nvga_ws_plan pl = fill ? nvga_ws_fill(r, &d.p, &op, &clipped) : nvga_ws_copy(r, &s.p, &d.p, &op, &clipped);
            if (pl == NVGA_WS_EMPTY) {
                bump(&g_wsurf.blit_empty);
                continue;
            }
            if (pl != NVGA_WS_OK) {   // a property of the planes: every rectangle would be refused the same way
                bump(pl == NVGA_WS_FORMAT ? &g_wsurf.blit_format : &g_wsurf.blit_geometry);
                break;
            }
            if (clipped)
                bump(&g_wsurf.blit_clipped);
            struct nvga_rm_blit b = {};
            b.dst = d.rm_memory, b.dst_off = op.dst_off, b.dst_pitch = d.p.pitch;
            b.src = fill ? 0 : s.rm_memory, b.src_off = op.src_off, b.src_pitch = fill ? 0 : s.p.pitch;
            b.width_bytes = op.width_bytes, b.lines = op.lines;
            b.fill = color, b.bpp = fill ? 4 : 0;
            const uint32_t st = nvga_rm_blit(rm, &b);
            if (st) {
                bump(&g_wsurf.blit_failed);
                put32(&g_wsurf.blit_last_rm, st);
                break;
            }
            done++;
        }
    }
    // Video memory written: the newest copy of the destination is there now. A rectangle that failed after others were
    // written leaves them written, so they are marked too; one that failed alone marks nothing (contract of
    // nvga_kernel_wrote).
    if (done) {
        nvga_kernel_wrote(g, d.res->nv.id, d.res->nv.plane);
        bump(&g_wsurf.blit_done);
        bump(&g_wsurf.blit_done_rects, done);
    }
    if (pinned)
        nvga_kernel_unpin(g, d.res->nv.id, d.res->nv.plane, d.rm_memory);
    // access may have paged either side on: the family's validity words follow the core
    nvgak::cache_words(a, d.res);
    if (s.res && !same)
        nvgak::cache_words(a, s.res);
    nvgak::owner_unpin();
}
#else
static void ws_blit(bool, IOAccelResource2 *, IOAccelResource2 *, const IOAccel2DBlitRectStruc *, unsigned int, uint32_t) {}
#endif

nvga_ret_t NVGASurface::copyFromBuffer(int, int, int, int, unsigned int, unsigned int, IOAccelEvent*, IOAccelResource2*, IOAccelSysMemory*, unsigned int, unsigned long long, unsigned int)   // slot 300
{
    NVGA_NOT_YET("NVGASurface::copyFromBuffer");
    bump(&g_wsurf.copy_from);
    return 0;   // false: no copy made
}

nvga_ret_t NVGASurface::copyToBuffer(int, int, int, int, unsigned int, unsigned int, IOAccelEvent*, IOAccelResource2*, IOAccelSysMemory*, unsigned int, unsigned long long, unsigned int)   // slot 301
{
    NVGA_NOT_YET("NVGASurface::copyToBuffer");
    bump(&g_wsurf.copy_to);
    return 0;   // false: no copy made
}

// A legacy swap: the surface's content to the screen. NVGA has no display pipe of its own until A5; the sink A5
// registers (nvga_wsurf.h) presents it. Without a sink, or if the sink cannot, nothing is shown, as in A3m, and it is
// counted as such.
nvga_ret_t NVGASurface::submitSwapCopy(IOAccelEvent*, IOAccelResource2 *a, IOAccelResource2 *b)   // slot 302
{
    NVGA_SLOT("NVGASurface::submitSwapCopy");
    bump(&g_wsurf.swap);
    put32(&g_wsurf.swap_a_type1, resource_type1(a));
    put32(&g_wsurf.swap_b_type1, resource_type1(b));
    if (!a && !b) {
        bump(&g_wsurf.swap_no_resource);
        return 0;
    }
    const struct nvga_swap_sink *sink = __atomic_load_n(&g_swap_sink, __ATOMIC_ACQUIRE);
    if (!sink || !sink->present) {
        static volatile int said;
        if (!__atomic_exchange_n(&said, 1, __ATOMIC_RELAXED))
            IOLog("NVGA: NVGASurface::submitSwapCopy sin display pipe (A5): no se presenta\n");
        bump(&g_wsurf.swap_no_sink);
        return 0;
    }
    bump(sink->present(sink->ctx, this, a, b) ? &g_wsurf.swap_presented : &g_wsurf.swap_refused);
    return 0;
}

// 0.6.1 (21st K1: WindowServer asked for a legacy surface). Spec 08 §10, through nvga_fam_geom (A8 §6.2). The caller
// is IOAccelLegacySurface::update_shape (25G342 0x17cf4): it has just detached the old buffers of `mask` and attached
// a new, empty resource for each (this+0x11c0, 13 of them), then calls this slot with the surface's new size; the new
// private mode is the qword at this+0x11b0 (bits 16-19: bytes per pixel - 1; update_shape tests 0x11b2 & 0x70 on it).
// Each buffer then gets its storage from the family: IOAccelResource2::initSurfaceBuffer (slot 35). The answer is not
// read by update_shape.
#define WSURF_PRIVATE_MODE 0x11b0
#define WSURF_BUFFERS      0x11c0
#define WSURF_BUFFER_COUNT 13u
nvga_ret_t NVGASurface::shapeSurface(unsigned int mask, unsigned short w, unsigned short h)   // slot 306
{
    bump(&g_wsurf.shape);
    put32(&g_wsurf.shape_mask, mask);
    put32(&g_wsurf.shape_w, w);
    put32(&g_wsurf.shape_h, h);
    const uint64_t mode = *(volatile uint64_t *) ((uint8_t *) this + WSURF_PRIVATE_MODE);
    struct nvga_geom_shape g;
    if (!nvga_geom_shape((uint32_t) mode, w, h, &g)) {   // pitch * h >= 2^32: never truncated (A8 §6.2, H2)
        NVGA_NOT_YET("NVGASurface::shapeSurface: size does not fit 32 bits, buffers left unshaped");
        return 0;
    }
    uint32_t shaped = 0;
#if !NVGA_HOST_STUBS   // the cloud's host stubs only declare IOAccelResource2 (kext/host_check.sh)
    for (uint32_t i = nvga_geom_next_buffer(mask, 0); i < WSURF_BUFFER_COUNT; i = nvga_geom_next_buffer(mask, i + 1)) {
        OSObject *o = *(OSObject *volatile *) ((uint8_t *) this + WSURF_BUFFERS + 8u * i);
        IOAccelResource2 *r = OSDynamicCast(IOAccelResource2, o);
        if (!r)
            continue;
        r->initSurfaceBuffer(this, w, h, (unsigned int) g.size, g.pitch, 0);
        shaped++;
    }
#endif
    if (shaped)
        NVGA_SLOT("NVGASurface::shapeSurface (spec 08 s10)");   // ASCII: ioreg shows no name otherwise
    return 0;
}

// 0.6.47 (K1 macOS 27, 2-ene: "IOAccelLegacySurface::set_id_mode: Surface mode contains bad bits" 54 times, four for
// each WindowServer). The family's own slot decides, unchanged: it refuses any mode with a bit of 0xff8073c0 (KDK
// 26C60, 0x13fbb) with kIOReturnBadArgument. What WindowServer asked for is recorded, to learn which bits those are;
// the answer is the family's.
nvga_ret_t NVGASurface::set_id_mode(unsigned int id, unsigned int mode)   // slot 321
{
    bump(&g_wsurf.idmode_calls);
    put32(&g_wsurf.idmode_last, mode);
    __atomic_fetch_or(&g_wsurf.idmode_or, mode, __ATOMIC_RELAXED);
    const nvga_ret_t r = IOAccelLegacySurface::set_id_mode(id, mode);
    if ((uint32_t) r) {
        bump(&g_wsurf.idmode_failed);
        put32(&g_wsurf.idmode_failed_last, mode);
        put32(&g_wsurf.idmode_failed_status, (uint32_t) r);
    }
    return r;
}

nvga_ret_t NVGASurface::getDirtyBufferBitsFromPrivateModeBits(unsigned long long)   // slot 307
{
    // spec 08 §10: no buffer is dirtied by a private mode change beyond what update_shape already takes (0x1190)
    NVGA_SLOT("NVGASurface::getDirtyBufferBitsFromPrivateModeBits (0, spec 08 s10)");
    bump(&g_wsurf.dirty_bits);
    return 0;
}

// Slot 327 (unnamed in the 25G342 KDK). IOAccelLegacySurface::submit_swap (0x1586f) calls it when the swap's back
// resource (+0x11c0 path, r15) differs from the framebuffer's (r12): (this, IOAccelEvent* at this+0x10e8, back
// resource, front resource, ...), then marks both resources with that event, and ignores the answer. It is the swap
// copy of the scanout path, so it goes to the same sink as submitSwapCopy (slot 302), which shows the first IOSurface
// resource of the two and refuses anything else. Not validated on the card: nvga-wsurf counts slot327 and its outcome.
nvga_ret_t NVGASurface::nvga_unnamed_slot327(void *, void *a, void *b, void *, uint64_t, uint64_t, uint64_t, uint64_t)   // slot 327
{
    NVGA_SLOT("NVGASurface::nvga_unnamed_slot327 (swap copy to the scanout)");
    bump(&g_wsurf.slot327);
    IOAccelResource2 *ra = (IOAccelResource2 *) a, *rb = (IOAccelResource2 *) b;
    put32(&g_wsurf.slot327_a_type1, resource_type1(ra));
    put32(&g_wsurf.slot327_b_type1, resource_type1(rb));
    const struct nvga_swap_sink *sink = __atomic_load_n(&g_swap_sink, __ATOMIC_ACQUIRE);
    if (!ra && !rb)
        bump(&g_wsurf.swap_no_resource);
    else if (!sink || !sink->present)
        bump(&g_wsurf.swap_no_sink);
    else
        bump(sink->present(sink->ctx, this, ra, rb) ? &g_wsurf.slot327_presented : &g_wsurf.swap_refused);
    return 0;
}

nvga_ret_t NVGASurface::nvga_unnamed_slot333(void *, void *, void *, void *, uint64_t, uint64_t, uint64_t, uint64_t)   // slot 333
{
    NVGA_NOT_YET("NVGASurface::nvga_unnamed_slot333");
    bump(&g_wsurf.slot333);
    return 0;
}

nvga_ret_t NVGA2DContext::blitCopy(IOAccelEvent*, IOAccelResource2 *src, IOAccelResource2 *dst, IOAccel2DBlitRectStruc *rects, unsigned int n)   // slot 360
{
    // one record per boot: the gate does not change once read (refused, and logged once, while it is off)
    const bool on = wsurf_on();
    if (on)
        NVGA_SLOT("NVGA2DContext::blitCopy");
    else
        NVGA_NOT_YET("NVGA2DContext::blitCopy");
    bump(&g_wsurf.blit_copy);
    put32(&g_wsurf.blit_src_type1, resource_type1(src));
    put32(&g_wsurf.blit_dst_type1, resource_type1(dst));
    note_rects(rects, n, &g_wsurf.blit_copy_rects);
    if (on)
        ws_blit(false, src, dst, rects, n, 0);
    return 0;
}

nvga_ret_t NVGA2DContext::blitFill(IOAccelEvent*, unsigned int color, IOAccelResource2 *dst, IOAccel2DBlitRectStruc *rects, unsigned int n)   // slot 361
{
    // one record per boot: the gate does not change once read (refused, and logged once, while it is off)
    const bool on = wsurf_on();
    if (on)
        NVGA_SLOT("NVGA2DContext::blitFill");
    else
        NVGA_NOT_YET("NVGA2DContext::blitFill");
    bump(&g_wsurf.blit_fill);
    put32(&g_wsurf.fill_color, color);
    put32(&g_wsurf.blit_dst_type1, resource_type1(dst));
    note_rects(rects, n, &g_wsurf.blit_fill_rects);
    if (on)
        ws_blit(true, nullptr, dst, rects, n, color);
    return 0;
}
