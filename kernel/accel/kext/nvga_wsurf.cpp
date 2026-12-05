// SPDX-License-Identifier: Apache-2.0
// NVGAccelerator, A6: the slots of the legacy surface (NVGASurface, IOAccelLegacySurface) and of the 2D context
// (NVGA2DContext, IOAccel2DContext2) that WindowServer opens (NVGA-0 §2.6: 7 surfaces and one 2D context under the
// fork's NVAccel). Their metaclasses and counted externalMethod stay in NVGAccelerator.cpp. What this file does and does
// not do, and why: nvga_wsurf.h. Compiles on the cloud's host stubs as well as with the Mac SDK.
//
// Nothing here pretends to have done work: a slot that refuses returns what it returned in A3m (0: false, no bits, no
// work), counted in nvga-slots and logged once. The recording never changes what a slot answers.
#include "NVGAccelerator.h"
#include "nvga_wsurf.h"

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

nvga_ret_t NVGASurface::shapeSurface(unsigned int mask, unsigned short w, unsigned short h)   // slot 306
{
    NVGA_NOT_YET("NVGASurface::shapeSurface");
    bump(&g_wsurf.shape);
    put32(&g_wsurf.shape_mask, mask);
    put32(&g_wsurf.shape_w, w);
    put32(&g_wsurf.shape_h, h);
    return 0;
}

nvga_ret_t NVGASurface::getDirtyBufferBitsFromPrivateModeBits(unsigned long long)   // slot 307
{
    NVGA_NOT_YET("NVGASurface::getDirtyBufferBitsFromPrivateModeBits");
    bump(&g_wsurf.dirty_bits);
    return 0;   // no bits
}

nvga_ret_t NVGASurface::nvga_unnamed_slot327(void *, void *, void *, void *, uint64_t, uint64_t, uint64_t, uint64_t)   // slot 327
{
    NVGA_NOT_YET("NVGASurface::nvga_unnamed_slot327");
    bump(&g_wsurf.slot327);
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
    NVGA_NOT_YET("NVGA2DContext::blitCopy");
    bump(&g_wsurf.blit_copy);
    put32(&g_wsurf.blit_src_type1, resource_type1(src));
    put32(&g_wsurf.blit_dst_type1, resource_type1(dst));
    note_rects(rects, n, &g_wsurf.blit_copy_rects);
    return 0;
}

nvga_ret_t NVGA2DContext::blitFill(IOAccelEvent*, unsigned int color, IOAccelResource2 *dst, IOAccel2DBlitRectStruc *rects, unsigned int n)   // slot 361
{
    NVGA_NOT_YET("NVGA2DContext::blitFill");
    bump(&g_wsurf.blit_fill);
    put32(&g_wsurf.fill_color, color);
    put32(&g_wsurf.blit_dst_type1, resource_type1(dst));
    note_rects(rects, n, &g_wsurf.blit_fill_rects);
    return 0;
}
