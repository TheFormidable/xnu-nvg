/* SPDX-License-Identifier: GPL-3.0-only
 * Provenance: NVGA A8 (2508c38b:docs/historico/diseno/NVGA-A8-sala-limpia.md), written from the clean-room specification (spec 08 §4.3 and §8)
 * and NVGA's own code only.
 *
 * The copy path's checks and pixel rules (nvga_fam_pixconv.h). Integer arithmetic only (the kext has no FPU state to
 * use), 32-bit loads and stores at any alignment (none is assumed of either mapping), no libc.
 */
#include "nvga_fam_pixconv.h"

/* The kext is x86_64 only, and the host tests run on x86_64: little-endian, and a 32-bit access at any byte address
 * is one instruction. __builtin_memcpy of a constant 4 or 2 bytes is that one load or store, also under
 * -ffreestanding -fno-builtin (the kernel's flags), and is defined at any alignment. */
#if !defined(__BYTE_ORDER__) || __BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__
#error "nvga_fam_pixconv.c reads and writes little-endian words in host order"
#endif

static inline uint32_t ld32(const uint8_t *p)
{
    uint32_t v;
    __builtin_memcpy(&v, p, sizeof v);
    return v;
}

static inline uint16_t ld16(const uint8_t *p)
{
    uint16_t v;
    __builtin_memcpy(&v, p, sizeof v);
    return v;
}

static inline void st32(uint8_t *p, uint32_t v)
{
    __builtin_memcpy(p, &v, sizeof v);
}

uint32_t nvga_px_bpp(uint32_t fourcc)
{
    switch (fourcc) {
    case NVGA_FOURCC_BGRA:
    case NVGA_FOURCC_L10R:
        return 4;
    case NVGA_FOURCC_RGHA:
        return 8;
    default:
        return 0;
    }
}

uint32_t nvga_px_check_surface(uint32_t fourcc, uint32_t width, uint32_t height, uint64_t pitch, uint32_t *bpp)
{
    const uint32_t b = nvga_px_bpp(fourcc);
    if (!b)
        return NVGA_IOR_UNSUPPORTED;
    if (!width || !height || width > NVGA_PX_MAX_DIM || height > NVGA_PX_MAX_DIM)
        return NVGA_IOR_BAD_ARGUMENT;
    if (pitch < 4 || pitch > NVGA_PX_MAX_PITCH || pitch < (uint64_t) b * width || (pitch & 3))
        return NVGA_IOR_BAD_ARGUMENT;
    if (bpp)
        *bpp = b;
    return NVGA_IOR_SUCCESS;
}

uint64_t nvga_px_map_bytes(uint32_t height, uint64_t pitch)
{
    return (uint64_t) height * pitch;   /* <= 16384 * 16384 * 8 for an accepted surface: no overflow */
}

uint32_t nvga_px_check_resource(uint32_t width, uint32_t height, uint64_t pitch, uint64_t vid_bytes)
{
    if (pitch < 4ull * width)
        return NVGA_IOR_BAD_ARGUMENT;
    /* H*P compared without the product: pitch is any 64-bit value here */
    if (height && pitch > vid_bytes / height)
        return NVGA_IOR_OVERRUN;
    return NVGA_IOR_SUCCESS;
}

uint32_t nvga_px_check_target(uint32_t src_width, uint32_t src_height, uint64_t src_pitch,
                              const struct nvga_px_scanout *so)
{
    if (!src_width || !src_height || src_pitch < 4)
        return NVGA_IOR_BAD_ARGUMENT;                           /* step 8 */
    if (!so || !so->kva || so->pitch < 4 || !so->height)
        return NVGA_IOR_NOT_READY;                              /* step 9 */
    if (src_width != so->width || src_height != so->height)
        return NVGA_IOR_BAD_ARGUMENT;                           /* step 10 */
    return NVGA_IOR_SUCCESS;
}

uint32_t nvga_px_half_to_unorm10(uint16_t h)
{
    const uint32_t e = (h >> 10) & 0x1fu, m = h & 0x3ffu;
    if (h & 0x8000u)
        return 0;                                   /* negative (and -0, -inf, negative NaN) */
    if (e == 31)
        return m ? 0 : 1023;                        /* NaN -> 0, +infinity -> 1023 */
    if (e == 0)
        return 0;                                   /* zero and denormals */
    if (e >= 15)
        return 1023;                                /* >= 1.0 */
    /* value = (1024 + m) / 2^(25 - e); times 1023, rounded: add half of the divisor, then shift (e in 1..14: shift
     * 11..24; (1024 + m) * 1023 < 2^21, no overflow) */
    const uint32_t s = 25 - e;
    return ((1024 + m) * 1023u + (1u << (s - 1))) >> s;
}

uint32_t nvga_px_unorm10_to_8(uint32_t c)
{
    return (c * 255u + 511u) / 1023u;
}

uint32_t nvga_px_unorm8_to_10(uint32_t c)
{
    return (c << 2) | (c >> 6);
}

static inline uint32_t pack30(uint32_t r, uint32_t g, uint32_t b)
{
    return 0xc0000000u | b << 20 | g << 10 | r;
}

/* 'BGRA': as it is for X8R8G8B8, alpha byte included; each channel replicated to 10 bits for the 30-bit scan-out */
static inline uint32_t from_bgra(uint32_t w, int bits30)
{
    if (!bits30)
        return w;
    return pack30(nvga_px_unorm8_to_10((w >> 16) & 0xff), nvga_px_unorm8_to_10((w >> 8) & 0xff),
                  nvga_px_unorm8_to_10(w & 0xff));
}

/* 'l10r': the 8 high bits of each channel, opaque; or R and B change places for the 30-bit scan-out */
static inline uint32_t from_l10r(uint32_t w, int bits30)
{
    const uint32_t r = (w >> 20) & 0x3ff, g = (w >> 10) & 0x3ff, b = w & 0x3ff;
    if (!bits30)
        return 0xff000000u | (r >> 2) << 16 | (g >> 2) << 8 | (b >> 2);
    return pack30(r, g, b);
}

/* 'RGhA': each channel to unorm10, then to 8 bits for X8R8G8B8, opaque; alpha (src + 6) is not shown */
static inline uint32_t from_rgha(const uint8_t *src, int bits30)
{
    const uint32_t r = nvga_px_half_to_unorm10(ld16(src));
    const uint32_t g = nvga_px_half_to_unorm10(ld16(src + 2));
    const uint32_t b = nvga_px_half_to_unorm10(ld16(src + 4));
    if (!bits30)
        return 0xff000000u | nvga_px_unorm10_to_8(r) << 16 | nvga_px_unorm10_to_8(g) << 8 | nvga_px_unorm10_to_8(b);
    return pack30(r, g, b);
}

uint32_t nvga_px_pixel(uint32_t fourcc, const uint8_t *src, int bits30)
{
    switch (fourcc) {
    case NVGA_FOURCC_BGRA:
        return from_bgra(ld32(src), bits30 != 0);
    case NVGA_FOURCC_L10R:
        return from_l10r(ld32(src), bits30 != 0);
    case NVGA_FOURCC_RGHA:
        return from_rgha(src, bits30 != 0);
    default:
        return 0;
    }
}

/* One loop per format and layout, so that the choice is made once per frame, not per pixel. */
#define NVGA_PX_ROWS(expr, bpp) \
    for (uint32_t y = 0; y < h; y++, s += src->pitch, d += so->pitch) \
        for (uint32_t x = 0; x < w; x++) { \
            const uint8_t *p = s + (uint64_t) (bpp) * x; \
            st32(d + 4 * (uint64_t) x, (expr)); \
        }

uint32_t nvga_px_convert(const struct nvga_px_source *src, const struct nvga_px_scanout *so)
{
    if (!src || !so)
        return NVGA_IOR_BAD_ARGUMENT;
    const uint32_t bpp = nvga_px_bpp(src->fourcc);
    if (!bpp)
        return NVGA_IOR_UNSUPPORTED;
    const uint32_t w = src->width, h = src->height;
    if (!src->base || !so->kva || !w || !h || w != so->width || h != so->height)
        return NVGA_IOR_BAD_ARGUMENT;
    if (src->pitch < (uint64_t) bpp * w || so->pitch < 4ull * w)   /* the second is step 12 */
        return NVGA_IOR_BAD_ARGUMENT;
    const uint8_t *s = (const uint8_t *) src->base;
    uint8_t *d = (uint8_t *) so->kva;
    switch (src->fourcc) {
    case NVGA_FOURCC_BGRA:
        if (so->bits30)
            NVGA_PX_ROWS(from_bgra(ld32(p), 1), 4)
        else
            NVGA_PX_ROWS(ld32(p), 4)
        break;
    case NVGA_FOURCC_L10R:
        if (so->bits30)
            NVGA_PX_ROWS(from_l10r(ld32(p), 1), 4)
        else
            NVGA_PX_ROWS(from_l10r(ld32(p), 0), 4)
        break;
    default:   /* NVGA_FOURCC_RGHA */
        if (so->bits30)
            NVGA_PX_ROWS(from_rgha(p, 1), 8)
        else
            NVGA_PX_ROWS(from_rgha(p, 0), 8)
        break;
    }
    return NVGA_IOR_SUCCESS;
}

int nvga_px_uniform(const void *base, uint64_t pitch, uint32_t width, uint32_t height)
{
    if (!base || !width || !height || pitch < 4ull * width)
        return 0;
    const uint8_t *p = (const uint8_t *) base;
    uint32_t first = 0;
    for (uint32_t i = 0; i < 8; i++) {
        const uint64_t y = (uint64_t) height * (2 * i + 1) / 16;
        for (uint32_t j = 0; j < 8; j++) {
            const uint64_t x = (uint64_t) width * (2 * j + 1) / 16;
            const uint32_t c = ld32(p + y * pitch + 4 * x) & 0xffffffu;
            if (i == 0 && j == 0)
                first = c;
            else if (c != first)
                return 0;
        }
    }
    return 1;
}
