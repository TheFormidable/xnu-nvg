/* SPDX-License-Identifier: GPL-3.0-only */
/* MTLPixelFormatGBGR422 (240) and MTLPixelFormatBGRG422 (241): two pixels in four bytes, one chroma pair for both
 * (GBGR422: G0 B G1 R; BGRG422: B G0 R G1). The proprietary driver reports no packed 4:2:2 format (formats-620.70.06,
 * n8) and Vulkan's would need a sampler Y'CbCr conversion, which a descriptor heap cannot hold. So the texture is an
 * RGBA8 image at full width holding what Metal's sampler returns for each pixel, (R, G, B, 1) with no colour
 * conversion, and the packed bytes are kept beside it for getBytes.
 *
 * What Metal's sampler returns (measured on an Apple GPU by the reference driver's authors, nearest = linear at texel
 * centres): the pair's chroma sits between its two pixels, so pixel x takes 3/4 of its own pair's R and B and 1/4 of the
 * neighbouring pair on its side (the previous one for an even x, the next one for an odd x; at the row's ends its own),
 * rounded half up; G is the pixel's own byte. */
#ifndef NVG_Y422_H
#define NVG_Y422_H
#include <stddef.h>
#include <stdint.h>

static inline int nvg_y422_format(uint32_t mtl) { return mtl == 240 || mtl == 241; }
/* bytes of a packed row of w pixels (a last odd pixel takes a whole pair) */
static inline uint64_t nvg_y422_row(uint32_t w) { return ((uint64_t)w + 1u) / 2u * 4u; }

/* one row of w pixels from packed bytes to RGBA8 */
static inline void nvg_y422_decode_row(uint32_t mtl, const uint8_t *packed, uint32_t w, uint8_t *rgba)
{
    const unsigned yo0 = mtl == 240 ? 0 : 1, yo1 = mtl == 240 ? 2 : 3, bo = mtl == 240 ? 1 : 0, ro = mtl == 240 ? 3 : 2;
    const uint32_t pairs = (w + 1u) / 2u;
    for (uint32_t x = 0; x < w; x++) {
        const uint32_t k = x / 2u, odd = x & 1u;
        const uint32_t nk = odd ? (k + 1u < pairs ? k + 1u : k) : (k ? k - 1u : k);
        const uint8_t *own = packed + 4u * k, *nb = packed + 4u * nk;
        uint8_t *o = rgba + 4u * (size_t)x;
        o[0] = (uint8_t)((3u * own[ro] + nb[ro] + 2u) >> 2);
        o[1] = own[odd ? yo1 : yo0];
        o[2] = (uint8_t)((3u * own[bo] + nb[bo] + 2u) >> 2);
        o[3] = 255;
    }
}
#endif
