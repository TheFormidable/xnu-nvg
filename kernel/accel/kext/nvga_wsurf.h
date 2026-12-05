// SPDX-License-Identifier: Apache-2.0
// NVGAccelerator, A6: WindowServer's legacy path, the slots of NVGASurface (IOAccelLegacySurface) and NVGA2DContext
// (IOAccel2DContext2) (nvga_wsurf.cpp, docs/NVGA-A6-publicacion.md §4).
//
// What WindowServer does with them on 25G342 has never been seen (NVGA-0 §2.6, pending): under the fork's NVAccel it
// opened 7 surfaces and one 2D context, and on Tahoe the fork's 2D context implemented neither blit (they only logged)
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
    // the resource type word (+0x14 of IOAccelResource2 on 25G342, NVGA-A4-superficies §7: 0xc0 is an IOSurface) of the
    // last resources seen, +1 so that 0 means "none seen"
    volatile uint32_t swap_a_type1, swap_b_type1, blit_src_type1, blit_dst_type1;
    volatile uint64_t blit_rect0;          // the first 8 bytes of the first rectangle of the last blit (layout unknown)
    volatile uint32_t fill_color;          // the colour of the last fill
    volatile uint32_t shape_mask, shape_w, shape_h;   // the last shapeSurface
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
