/* SPDX-License-Identifier: Apache-2.0
 * Provenance: NVGA A8 (docs/NVGA-A8-sala-limpia.md), written from the clean-room specification (spec 04 §3 and
 * 08 §10) and NVGA's own code only.
 *
 * Two pieces of the family's geometry as pure functions, so that the host test (host/test_nvga_fam_geom.c) runs them:
 *  - a resource's level offset (IOAccelResource2 slots 60 getLevelOffset and 61 getBackingLevelOffset, spec 04 §3);
 *  - the shape of a legacy surface's buffers (IOAccelSurface slot 306 shapeSurface, spec 08 §10).
 * Neither is wired yet: nvga_cache.cpp (slots 60/61) and nvga_wsurf.cpp (slot 306) belong to other owners. What they
 * read from the family's objects and pass in is in docs/NVGA-A8-sala-limpia.md §6. Plain C, valid C++, no header but
 * <stdint.h>, no libc.
 */
#ifndef NVGA_FAM_GEOM_H
#define NVGA_FAM_GEOM_H
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Spec 04 §3, slots 60 and 61. `pitch` is the resource's pitch for getLevelOffset and its backing pitch for
 * getBackingLevelOffset; `base_level` its base mipmap level; `face_bytes` its face size. When pitch_out is not NULL,
 * *pitch_out = pitch >> (level - base_level) if level >= base_level (0 once the shift reaches 32), else the pitch
 * unshifted. Returns face * face_bytes. */
uint64_t nvga_geom_level_offset(uint32_t face, uint32_t level, uint32_t base_level, uint32_t pitch,
                                uint64_t face_bytes, int32_t *pitch_out);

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
 * TODO(spec 08 §10) in docs/NVGA-A8-sala-limpia.md §6.2). */
int nvga_geom_shape(uint32_t mode, uint16_t width, uint16_t height, struct nvga_geom_shape *out);

/* The buffers shapeSurface visits: bit i of `mask` (0..31) set means buffer i. Returns the index of the lowest set bit
 * at or above `from`, or 32 when there is none; loop with i = nvga_geom_next_buffer(mask, i + 1). */
uint32_t nvga_geom_next_buffer(uint32_t mask, uint32_t from);

#ifdef __cplusplus
}
#endif
#endif
