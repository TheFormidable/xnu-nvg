// SPDX-License-Identifier: GPL-3.0-only
// NVGAccelerator, A6: WindowServer's legacy path, the slots of NVGASurface (IOAccelLegacySurface) and NVGA2DContext
// (IOAccel2DContext2) (nvga_wsurf.cpp, 2508c38b:docs/historico/diseno/NVGA-A6-publicacion.md §4).
//
// P7 (2508c38b:docs/historico/diseno/NVGA-P7-legado.md): with the boot-arg nvgawsurf=1, blitCopy and blitFill write NVGA's video memory when both
// resources are core planes of NVGA's, through the copy engine with BAR1 as fallback (nvga_rm_blit); off by default,
// and every other slot is as A6 left it. copyFromBuffer stays false on purpose: on false the family copies by CPU
// itself (IOAccelSurface::surface_read and IOAccelGLContext2::read_buffer call copyFromBufferWithCPU), and copyToBuffer
// has no caller on 25G342.
//
// What WindowServer does with them on 25G342 has never been seen (NVGA-0 §2.6, pending): under the reference driver's accelerator kext it
// opened 7 surfaces and one 2D context, and on Tahoe the reference driver's 2D context implemented neither blit (they only logged)
// while the desktop worked. So A6 implements no guess. Every slot is counted (nvga-slots) and refuses as before, and the
// arguments that tell what is asked are recorded here, published every 2 s as the ioreg property "nvga-wsurf"
// (nvga_gate.cpp): the first K1 boot with WindowServer on NVGA says which slots it calls, on which resources, and with
// how many rectangles. The one slot whose job is known, submitSwapCopy (a legacy swap: the surface's content to the
// screen), is handed to a sink that A5's display pipe registers (package 3, nvga_present.cpp); without one it is counted
// as not presented, as today.
#pragma once
#include <stdint.h>

class IOAccelResource2;
class IOAccelLegacySurface;

// Lock-free counters and last-seen values; static storage, written by the slots, read by the publisher.
struct nvga_wsurf_stat {
    volatile uint64_t swap, swap_no_resource, swap_presented, swap_refused, swap_no_sink;
    volatile uint64_t blit_copy, blit_copy_rects, blit_fill, blit_fill_rects;
    volatile uint32_t blit_rects_max;
    volatile uint64_t copy_from, copy_to, shape, dirty_bits, slot327, slot333;
    volatile uint64_t slot327_presented;   // slot 327 (scanout swap copy) shown by the sink
    volatile uint32_t slot327_a_type1, slot327_b_type1;
    // the resource type word (+0x14 of IOAccelResource2 on 25G342, NVGA-A4-superficies §7: 0xc0 is an IOSurface) of the
    // last resources seen, +1 so that 0 means "none seen"
    volatile uint32_t swap_a_type1, swap_b_type1, blit_src_type1, blit_dst_type1;
    volatile uint64_t blit_rect0;          // the first 8 bytes of the first rectangle of the last blit (src x, y, dst x, y as int16)
    volatile uint32_t fill_color;          // the colour of the last fill
    volatile uint32_t shape_mask, shape_w, shape_h;   // the last shapeSurface
    // P7 (2508c38b:docs/historico/diseno/NVGA-P7-legado.md), only with the boot-arg nvgawsurf=1: the blits NVGA did in its video memory. A call
    // is done when at least one of its rectangles was written; a rectangle is clipped when it was cut to the planes,
    // empty when nothing of it was inside them. A call is refused, and nothing written, for: a resource that is not a
    // core plane of NVGA's (unbound), no core or RM client open (no-core), the family's lock not held by the caller
    // (unlocked), the plane busy with a writer or a CPU lock (busy), another refusal of nvga_kernel_access (access, its
    // status in last-access), a pixel format P7 does not copy or fill (format), a plane whose pitch and bytes do not
    // hold it (geometry). failed: nvga_rm_blit refused a rectangle (its status in last-rm); the call stops there.
    volatile uint32_t blit_gate;           // 1: nvgawsurf=1 was read at the first blit, 2: it was not (off)
    volatile uint64_t blit_done, blit_done_rects, blit_clipped, blit_empty;
    volatile uint64_t blit_unbound, blit_no_core, blit_unlocked, blit_busy, blit_access, blit_format, blit_geometry;
    volatile uint64_t blit_failed;
    volatile uint32_t blit_last_access, blit_last_rm;
    // set_id_mode (slot 321, the family's answer kept): the mode bits WindowServer asked for (last, all of them OR'd),
    // and those the family refused, with its status (0xe00002c2: bad bits, any of 0xff8073c0 on 26C60)
    volatile uint64_t idmode_calls, idmode_failed;
    volatile uint32_t idmode_last, idmode_or, idmode_failed_last, idmode_failed_status;
    volatile uint64_t idmode_retried;      // 0.6.48: refused for 0x4000 alone, set again without it (the family's MTL rule)
    // 0.6.48 (macOS 27 without IOPresentment): a legacy swap to the screen, submitSwapCopy(framebuffer resource, buffer),
    // copied by the CPU from the buffer's system memory into the framebuffer's front buffer (what the display scans).
    // refused: why of the last one (1 no front buffer, 2 buffer not in system memory, 3 not 4 bytes a pixel, 4 sizes
    // that do not fit, 5 no kernel mapping); us: microseconds of the last copy and the longest
    volatile uint64_t front_copies, front_bytes, front_refused, front_us_last, front_us_max;
    volatile uint32_t front_why, front_geom;   // front_geom: rows << 16 | bytes a row / 4 of the last copy
};

// The legacy swap's consumer: present(ctx, surface, a, b) shows the content of the swap (a and b as the family passes
// them: back and front resource, either may be NULL) and answers true if it did. Called with the family's lock held,
// in the thread of WindowServer's call: it may not wait for the GPU. The sink is a static object of the registering
// kext; set it once (A5's present_attach) and never clear it (the kext stays loaded, nvga_gate.cpp).
struct nvga_swap_sink {
    bool (*present)(void *ctx, IOAccelLegacySurface *surface, IOAccelResource2 *a, IOAccelResource2 *b);
    void *ctx;
};

namespace nvgak {
const struct nvga_wsurf_stat *wsurf_stat();
void wsurf_set_swap_sink(const struct nvga_swap_sink *sink);
}
