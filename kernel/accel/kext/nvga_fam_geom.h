/* SPDX-License-Identifier: GPL-3.0-only
 * Provenance: NVGA A8 (2508c38b:docs/historico/diseno/NVGA-A8-sala-limpia.md), written from the clean-room specification (spec 08 §10) and NVGA's own code only.
 *
 * The shape of a legacy surface's buffers (IOAccelSurface slot 306 shapeSurface, spec 08 §10) as pure functions, so
 * that the host test (host/test_nvga_fam_geom.c) runs them. Not wired yet: nvga_wsurf.cpp (slot 306) belongs to P7.
 * What it reads from the family's objects and passes in is in 2508c38b:docs/historico/diseno/NVGA-A8-sala-limpia.md §6. The level offsets of
 * spec 04 §3 (slots 60/61) are P6's nvga_level_offset (nvga_cache_model.h). Plain C, valid C++, no header but
 * <stdint.h>, no libc.
 */
#ifndef NVGA_FAM_GEOM_H
#define NVGA_FAM_GEOM_H
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Spec 08 §10, slot 306: the geometry every buffer of the mask gets. */
struct nvga_geom_shape {
    uint32_t bpp;     /* bytes per pixel: bits 16-19 of the surface's private mode, plus 1; outside 4..16, 4 */
    uint32_t pitch;   /* width * bpp rounded up to 256 */
    uint64_t size;    /* pitch * height */
};
#define NVGA_GEOM_PITCH_ALIGN 256u

/* The shape of a w x h surface whose private mode is `mode`. Returns 1 when `size` fits the 32-bit size argument of
 * IOAccelResource2::initSurfaceBuffer, 0 when it does not (pitch * height >= 2^32, e.g. 65535 x 65535 at 4 bytes per
 * pixel): the specification does not say what to do then, and the caller must not truncate (see
 * TODO(spec 08 §10) in 2508c38b:docs/historico/diseno/NVGA-A8-sala-limpia.md §6.2). */
int nvga_geom_shape(uint32_t mode, uint16_t width, uint16_t height, struct nvga_geom_shape *out);

/* The buffers shapeSurface visits: bit i of `mask` (0..31) set means buffer i. Returns the index of the lowest set bit
 * at or above `from`, or 32 when there is none; loop with i = nvga_geom_next_buffer(mask, i + 1). */
uint32_t nvga_geom_next_buffer(uint32_t mask, uint32_t from);

#ifdef __cplusplus
}
#endif
#endif
