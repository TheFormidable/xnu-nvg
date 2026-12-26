/* SPDX-License-Identifier: GPL-3.0-only
 * NVGAccelerator, P7 (2508c38b:docs/historico/diseno/NVGA-P7-legado.md): the pure part of WindowServer's legacy blits, what a rectangle of
 * IOAccel2DContext2::blitCopy/blitFill means in a core plane's bytes. No IOKit, no RM: the kext (nvga_wsurf.cpp) and
 * the host test (host/test_nvga_wsurf_plan.c) include it; it compiles as C and as C++.
 *
 * The rectangle, IOAccel2DBlitRectStruc, is 12 bytes: six int16 {src_x, src_y, dst_x, dst_y, width, height}. Read from
 * the 25G342 SystemKC: the family's IOAccel2DContext2::blit passes cmd+0x10 as the array and cmd[+4] as the count;
 * the vendors' fills (Intel, AMD) take words 2 and 3 as the destination; AMD's isCopyOfSourceNecessary tests the
 * overlap of x (words 0 and 2, width word 4) and of y (words 1 and 3, height word 5). A fill uses only the destination.
 *
 * Clipping is the one rule here: a rectangle is cut to what lies inside both planes (a negative origin moves the other
 * side's origin with it, as a copy of the visible part would); what is left empty is skipped, not refused. */
#ifndef NVGA_WSURF_PLAN_H
#define NVGA_WSURF_PLAN_H
#include <stdint.h>

/* A core plane as the blit sees it (struct nvga_plane_desc's geometry, and the bytes of its video memory). */
struct nvga_ws_plane {
    uint32_t width, height, pitch, format;
    uint64_t bytes;
};

/* One blit in plane bytes: `lines` lines of `width_bytes`, from src_off (copy) to dst_off. */
struct nvga_ws_op {
    uint64_t dst_off, src_off;
    uint32_t width_bytes, lines;
};

enum nvga_ws_plan {
    NVGA_WS_OK = 0,      /* *op is the blit                                                                 */
    NVGA_WS_EMPTY,       /* nothing of the rectangle is inside the planes: skip it                           */
    NVGA_WS_FORMAT,      /* a pixel format P7 does not know, or two different formats in a copy              */
    NVGA_WS_GEOMETRY,    /* the plane's pitch or bytes do not hold its width and height                      */
};

#define NVGA_WS_FOURCC(a, b, c, d) (((uint32_t) (a) << 24) | ((uint32_t) (b) << 16) | ((uint32_t) (c) << 8) | (uint32_t) (d))

/* Bytes per pixel of the formats a raw copy may move (the bytes are copied as they are, so only the size matters);
 * 0: not one of them. */
static inline uint32_t nvga_ws_bpp(uint32_t format)
{
    switch (format) {
    case NVGA_WS_FOURCC('B', 'G', 'R', 'A'):   /* 8-bit B G R A, WindowServer's usual surface              */
    case NVGA_WS_FOURCC('R', 'G', 'B', 'A'):
    case NVGA_WS_FOURCC('l', '1', '0', 'r'):   /* ARGB2101010                                              */
    case NVGA_WS_FOURCC('w', '3', '0', 'r'):   /* 30-bit wide gamut, packed in 32                          */
    case 0x00000020u:                          /* k32ARGBPixelFormat                                       */
        return 4;
    case NVGA_WS_FOURCC('R', 'G', 'h', 'A'):   /* half float R G B A                                       */
        return 8;
    default:
        return 0;
    }
}

/* A fill writes the context's colour word as one 32-bit pixel. Only for 'BGRA', where the word as the family passes it
 * (0xAARRGGBB, as the vendors' 2D engines take it) is that pixel's little-endian bytes B G R A; any other format would
 * need a conversion nobody has measured, so it is refused (counted), not guessed. */
static inline int nvga_ws_fill_format(uint32_t format) { return format == NVGA_WS_FOURCC('B', 'G', 'R', 'A'); }

static inline int nvga_ws_plane_ok(const struct nvga_ws_plane *p, uint32_t bpp)
{
    if (!p->width || !p->height || p->width > INT32_MAX || p->height > INT32_MAX ||
        (uint64_t) p->pitch < (uint64_t) p->width * bpp)
        return 0;
    return (uint64_t) p->pitch * (p->height - 1u) + (uint64_t) p->width * bpp <= p->bytes;
}

/* Cut [*a, *a + *w) to [0, limit) on one side and move *b, the other side's origin, by the same amount. */
static inline void nvga_ws_clip1(int32_t *a, int32_t *b, int32_t *w, int32_t limit)
{
    if (*a < 0) {
        *w += *a;
        *b -= *a;
        *a = 0;
    }
    if (*w > limit - *a)
        *w = limit - *a;
}

/* A copy rectangle r (the six int16 words) from s to d. *clipped is set when the rectangle was cut. */
static inline enum nvga_ws_plan nvga_ws_copy(const int16_t r[6], const struct nvga_ws_plane *s,
                                             const struct nvga_ws_plane *d, struct nvga_ws_op *op, int *clipped)
{
    const uint32_t bpp = nvga_ws_bpp(s->format);
    if (!bpp || s->format != d->format)
        return NVGA_WS_FORMAT;
    if (!nvga_ws_plane_ok(s, bpp) || !nvga_ws_plane_ok(d, bpp))
        return NVGA_WS_GEOMETRY;
    int32_t sx = r[0], sy = r[1], dx = r[2], dy = r[3], w = r[4], h = r[5];
    const int32_t w0 = w, h0 = h;
    nvga_ws_clip1(&sx, &dx, &w, (int32_t) s->width);
    nvga_ws_clip1(&dx, &sx, &w, (int32_t) d->width);
    nvga_ws_clip1(&sy, &dy, &h, (int32_t) s->height);
    nvga_ws_clip1(&dy, &sy, &h, (int32_t) d->height);
    if (w <= 0 || h <= 0 || w0 <= 0 || h0 <= 0)
        return NVGA_WS_EMPTY;
    *clipped = w != w0 || h != h0;
    op->src_off = (uint64_t) sy * s->pitch + (uint64_t) sx * bpp;
    op->dst_off = (uint64_t) dy * d->pitch + (uint64_t) dx * bpp;
    op->width_bytes = (uint32_t) w * bpp;
    op->lines = (uint32_t) h;
    return NVGA_WS_OK;
}

/* A fill rectangle r (words 2 to 5: destination and size) in d, as 32-bit 'BGRA' pixels. */
static inline enum nvga_ws_plan nvga_ws_fill(const int16_t r[6], const struct nvga_ws_plane *d, struct nvga_ws_op *op,
                                             int *clipped)
{
    if (!nvga_ws_fill_format(d->format))
        return NVGA_WS_FORMAT;
    if (!nvga_ws_plane_ok(d, 4))
        return NVGA_WS_GEOMETRY;
    int32_t dx = r[2], dy = r[3], w = r[4], h = r[5], ux = 0, uy = 0;
    const int32_t w0 = w, h0 = h;
    nvga_ws_clip1(&dx, &ux, &w, (int32_t) d->width);
    nvga_ws_clip1(&dy, &uy, &h, (int32_t) d->height);
    if (w <= 0 || h <= 0 || w0 <= 0 || h0 <= 0)
        return NVGA_WS_EMPTY;
    *clipped = w != w0 || h != h0;
    op->src_off = 0;
    op->dst_off = (uint64_t) dy * d->pitch + (uint64_t) dx * 4u;
    op->width_bytes = (uint32_t) w * 4u;
    op->lines = (uint32_t) h;
    return NVGA_WS_OK;
}
#endif
