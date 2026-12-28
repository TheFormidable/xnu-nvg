/* SPDX-License-Identifier: GPL-3.0-only
 * Provenance: NVGA A8 (2508c38b:docs/historico/diseno/NVGA-A8-sala-limpia.md), written from the clean-room specification (spec 08 §10) and NVGA's own code only.
 *
 * The shape of a legacy surface's buffers (nvga_fam_geom.h).
 */
#include "nvga_fam_geom.h"

int nvga_geom_shape(uint32_t mode, uint16_t width, uint16_t height, struct nvga_geom_shape *out)
{
    uint32_t bpp = ((mode >> 16) & 0xfu) + 1;
    if (bpp < 4 || bpp > 16)
        bpp = 4;
    /* width * bpp <= 65535 * 16 < 2^20: pitch fits 32 bits after rounding */
    const uint32_t pitch = ((uint32_t) width * bpp + (NVGA_GEOM_PITCH_ALIGN - 1)) & ~(NVGA_GEOM_PITCH_ALIGN - 1);
    const uint64_t size = (uint64_t) pitch * height;
    if (out) {
        out->bpp = bpp;
        out->pitch = pitch;
        out->size = size;
    }
    return size <= 0xffffffffull;
}

uint32_t nvga_geom_next_buffer(uint32_t mask, uint32_t from)
{
    for (uint32_t i = from; i < 32; i++)
        if (mask & (1u << i))
            return i;
    return 32;
}
