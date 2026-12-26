/* SPDX-License-Identifier: GPL-3.0-only
 * Provenance: NVGA A8 (2508c38b:docs/historico/diseno/NVGA-A8-sala-limpia.md), written from the clean-room specification only.
 *
 * Host test of kext/nvga_fam_pixconv.c, the copy path's checks and pixel rules (spec 08 §4.3 and §8): every half float,
 * every 10-bit and 8-bit channel value against an independent reference; each source format into both scan-out
 * layouts, with R != B so that a swapped order shows; the limits of every check, one past each and the order in which
 * they are made; pitches with padding (never read, never written), unaligned mappings, and the blank-frame sampling.
 * Exit 0 when every check passed.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nvga_fam_pixconv.h"

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

/* ---- references, written from the definitions rather than from the code under test ---- */

/* the half float's value as a double, then the rule of spec 08 §8 on that value */
static uint32_t ref_half_to_unorm10(uint16_t h)
{
    const unsigned s = h >> 15, e = (h >> 10) & 31u, m = h & 1023u;
    if (s)
        return 0;
    if (e == 31)
        return m ? 0 : 1023;
    if (e == 0)
        return 0;
    double v = 1.0 + m / 1024.0;
    for (int k = (int) e - 15; k < 0; k++)
        v /= 2.0;
    for (int k = 0; k < (int) e - 15; k++)
        v *= 2.0;
    if (v >= 1.0)
        return 1023;
    return (uint32_t) (v * 1023.0 + 0.5);
}

static uint32_t ref_unorm10_to_8(uint32_t c) { return (uint32_t) (c * 255.0 / 1023.0 + 0.5); }

static void put32le(uint8_t *p, uint32_t v) { p[0] = (uint8_t) v; p[1] = (uint8_t) (v >> 8); p[2] = (uint8_t) (v >> 16); p[3] = (uint8_t) (v >> 24); }
static uint32_t get32le(const uint8_t *p) { return (uint32_t) p[0] | (uint32_t) p[1] << 8 | (uint32_t) p[2] << 16 | (uint32_t) p[3] << 24; }
static void put16le(uint8_t *p, uint16_t v) { p[0] = (uint8_t) v; p[1] = (uint8_t) (v >> 8); }

static uint32_t rng = 0x12345678u;
static uint32_t rnd(void) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }

/* ---- channel rules ---- */

static void test_half(void)
{
    int mismatches = 0;
    for (uint32_t h = 0; h <= 0xffffu; h++)
        if (nvga_px_half_to_unorm10((uint16_t) h) != ref_half_to_unorm10((uint16_t) h))
            mismatches++;
    CHECK(mismatches == 0);
    CHECK(nvga_px_half_to_unorm10(0x0000) == 0);       /* +0 */
    CHECK(nvga_px_half_to_unorm10(0x8000) == 0);       /* -0 */
    CHECK(nvga_px_half_to_unorm10(0x0001) == 0);       /* smallest denormal */
    CHECK(nvga_px_half_to_unorm10(0x03ff) == 0);       /* largest denormal */
    CHECK(nvga_px_half_to_unorm10(0x0400) == 0);       /* smallest normal, 6.1e-5: rounds to 0 */
    CHECK(nvga_px_half_to_unorm10(0x3c00) == 1023);    /* 1.0 */
    CHECK(nvga_px_half_to_unorm10(0x4000) == 1023);    /* 2.0: HDR saturates to white */
    CHECK(nvga_px_half_to_unorm10(0x7bff) == 1023);    /* 65504, the largest finite */
    CHECK(nvga_px_half_to_unorm10(0x7c00) == 1023);    /* +infinity */
    CHECK(nvga_px_half_to_unorm10(0xfc00) == 0);       /* -infinity */
    CHECK(nvga_px_half_to_unorm10(0x7e00) == 0);       /* NaN */
    CHECK(nvga_px_half_to_unorm10(0x7c01) == 0);       /* NaN with the lowest payload */
    CHECK(nvga_px_half_to_unorm10(0xbc00) == 0);       /* -1.0: negatives to black */
    CHECK(nvga_px_half_to_unorm10(0x3800) == 512);     /* 0.5 -> 511.5, the half rounded up */
    CHECK(nvga_px_half_to_unorm10(0x3bff) == 1023);    /* 0.99951 -> 1022.5005 */
    CHECK(nvga_px_half_to_unorm10(0x3bfe) == 1022);    /* 0.99902 -> 1022.0 */
    CHECK(nvga_px_half_to_unorm10(0x1400) == 1);       /* 2^-10 -> 0.999 */
    CHECK(nvga_px_half_to_unorm10(0x1000) == 0);       /* 2^-11 -> 0.4995 */
    /* monotonic over the positive finite values */
    int mono = 1;
    for (uint32_t h = 1; h <= 0x7c00u; h++)
        if (nvga_px_half_to_unorm10((uint16_t) h) < nvga_px_half_to_unorm10((uint16_t) (h - 1)))
            mono = 0;
    CHECK(mono);
}

static void test_channels(void)
{
    int bad = 0, mono = 1;
    for (uint32_t c = 0; c < 1024; c++) {
        if (nvga_px_unorm10_to_8(c) != ref_unorm10_to_8(c))
            bad++;
        if (c && nvga_px_unorm10_to_8(c) < nvga_px_unorm10_to_8(c - 1))
            mono = 0;
    }
    CHECK(bad == 0);
    CHECK(mono);
    CHECK(nvga_px_unorm10_to_8(0) == 0);
    CHECK(nvga_px_unorm10_to_8(1023) == 255);
    CHECK(nvga_px_unorm10_to_8(2) == 0 && nvga_px_unorm10_to_8(3) == 1);   /* 0.498 down, 0.748 up */
    CHECK(nvga_px_unorm10_to_8(512) == 128);

    bad = 0;
    mono = 1;
    for (uint32_t c = 0; c < 256; c++) {
        const uint32_t t = nvga_px_unorm8_to_10(c);
        if (t != ((c << 2) | (c >> 6)) || t > 1023)
            bad++;
        double err = t - c * 1023.0 / 255.0;
        if (err < -0.75 || err > 0.75)   /* replication stays within 0.75 of a 10-bit step of the exact value */
            bad++;
        if (c && t <= nvga_px_unorm8_to_10(c - 1))
            mono = 0;
        if (nvga_px_unorm10_to_8(t) != c)   /* and comes back to the same 8-bit value */
            bad++;
    }
    CHECK(bad == 0);
    CHECK(mono);
    CHECK(nvga_px_unorm8_to_10(0) == 0);
    CHECK(nvga_px_unorm8_to_10(255) == 1023);
    CHECK(nvga_px_unorm8_to_10(128) == 514);
}

/* ---- one pixel ---- */

static uint32_t l10r(uint32_t a, uint32_t r, uint32_t g, uint32_t b) { return a << 30 | r << 20 | g << 10 | b; }
static uint32_t x2b10(uint32_t r, uint32_t g, uint32_t b) { return 3u << 30 | b << 20 | g << 10 | r; }

static void test_pixels(void)
{
    uint8_t px[8];
    /* BGRA: B 0x00, G 0x40, R 0xff, A 0x80 */
    put32le(px, 0x80ff4000u);
    CHECK(nvga_px_pixel(NVGA_FOURCC_BGRA, px, 0) == 0x80ff4000u);              /* as it is, alpha included */
    CHECK(nvga_px_pixel(NVGA_FOURCC_BGRA, px, 1) == x2b10(1023, 257, 0));      /* replicated, R in the low bits */
    put32le(px, 0x00000001u);
    CHECK(nvga_px_pixel(NVGA_FOURCC_BGRA, px, 1) == x2b10(0, 0, 4));

    /* l10r: A 2, R 0x3ff, G 0x155, B 0x001 */
    put32le(px, l10r(2, 0x3ff, 0x155, 0x001));
    CHECK(nvga_px_pixel(NVGA_FOURCC_L10R, px, 0) == 0xffff5500u);              /* high 8 bits, opaque */
    CHECK(nvga_px_pixel(NVGA_FOURCC_L10R, px, 1) == x2b10(0x3ff, 0x155, 0x001));   /* R and B swapped, top bits 11 */
    put32le(px, l10r(0, 0x003, 0x004, 0x3fc));
    CHECK(nvga_px_pixel(NVGA_FOURCC_L10R, px, 0) == 0xff0001ffu);
    /* every l10r word: R and B change places, G stays, the alpha never shows, the top bits are always 11 */
    int bad = 0;
    for (int k = 0; k < 200000; k++) {
        const uint32_t w = rnd();
        const uint32_t r = (w >> 20) & 0x3ff, g = (w >> 10) & 0x3ff, b = w & 0x3ff;
        put32le(px, w);
        if (nvga_px_pixel(NVGA_FOURCC_L10R, px, 1) != x2b10(r, g, b))
            bad++;
        if (nvga_px_pixel(NVGA_FOURCC_L10R, px, 0) != (0xff000000u | (r >> 2) << 16 | (g >> 2) << 8 | (b >> 2)))
            bad++;
    }
    CHECK(bad == 0);

    /* RGhA: R 1.0, G 0.5, B -1.0, A NaN (alpha is not shown) */
    put16le(px, 0x3c00); put16le(px + 2, 0x3800); put16le(px + 4, 0xbc00); put16le(px + 6, 0x7e00);
    CHECK(nvga_px_pixel(NVGA_FOURCC_RGHA, px, 0) == 0xffff8000u);              /* 255, 128, 0 */
    CHECK(nvga_px_pixel(NVGA_FOURCC_RGHA, px, 1) == x2b10(1023, 512, 0));
    /* R and B apart: R 0, B 1.0 */
    put16le(px, 0x0000); put16le(px + 2, 0x0000); put16le(px + 4, 0x3c00); put16le(px + 6, 0x3c00);
    CHECK(nvga_px_pixel(NVGA_FOURCC_RGHA, px, 0) == 0xff0000ffu);
    CHECK(nvga_px_pixel(NVGA_FOURCC_RGHA, px, 1) == x2b10(0, 0, 1023));
    /* HDR above 1.0 and +infinity saturate, NaN is black */
    put16le(px, 0x4400); put16le(px + 2, 0x7c00); put16le(px + 4, 0x7e00); put16le(px + 6, 0);
    CHECK(nvga_px_pixel(NVGA_FOURCC_RGHA, px, 0) == 0xffffff00u);
    /* every channel of random RGhA pixels follows the channel rules */
    bad = 0;
    for (int k = 0; k < 200000; k++) {
        const uint16_t r = (uint16_t) rnd(), g = (uint16_t) rnd(), b = (uint16_t) rnd(), a = (uint16_t) rnd();
        put16le(px, r); put16le(px + 2, g); put16le(px + 4, b); put16le(px + 6, a);
        const uint32_t r10 = ref_half_to_unorm10(r), g10 = ref_half_to_unorm10(g), b10 = ref_half_to_unorm10(b);
        if (nvga_px_pixel(NVGA_FOURCC_RGHA, px, 1) != x2b10(r10, g10, b10))
            bad++;
        if (nvga_px_pixel(NVGA_FOURCC_RGHA, px, 0) !=
            (0xff000000u | ref_unorm10_to_8(r10) << 16 | ref_unorm10_to_8(g10) << 8 | ref_unorm10_to_8(b10)))
            bad++;
    }
    CHECK(bad == 0);

    /* formats the copy path does not take */
    put32le(px, 0x12345678u);
    CHECK(nvga_px_pixel(NVGA_FOURCC_RGBA, px, 0) == 0 && nvga_px_pixel(NVGA_FOURCC_RGBA, px, 1) == 0);
    CHECK(nvga_px_pixel(0, px, 0) == 0);
}

/* ---- the checks of performTransaction ---- */

static void test_surface_checks(void)
{
    uint32_t bpp = 99;
    CHECK(nvga_px_bpp(NVGA_FOURCC_BGRA) == 4 && nvga_px_bpp(NVGA_FOURCC_L10R) == 4 && nvga_px_bpp(NVGA_FOURCC_RGHA) == 8);
    CHECK(nvga_px_bpp(NVGA_FOURCC_RGBA) == 0 && nvga_px_bpp(0x34323076u /* '420v' */) == 0);
    CHECK(nvga_px_check_surface(NVGA_FOURCC_BGRA, 1920, 1080, 7680, &bpp) == NVGA_IOR_SUCCESS && bpp == 4);
    CHECK(nvga_px_check_surface(NVGA_FOURCC_L10R, 1920, 1080, 7680, &bpp) == NVGA_IOR_SUCCESS && bpp == 4);
    CHECK(nvga_px_check_surface(NVGA_FOURCC_RGHA, 1920, 1080, 15360, &bpp) == NVGA_IOR_SUCCESS && bpp == 8);
    CHECK(nvga_px_check_surface(NVGA_FOURCC_BGRA, 1, 1, 4, NULL) == NVGA_IOR_SUCCESS);
    /* the format first: a bad format with a bad geometry is Unsupported */
    CHECK(nvga_px_check_surface(NVGA_FOURCC_RGBA, 1920, 1080, 7680, &bpp) == NVGA_IOR_UNSUPPORTED);
    CHECK(nvga_px_check_surface(NVGA_FOURCC_RGBA, 0, 0, 0, &bpp) == NVGA_IOR_UNSUPPORTED);
    /* W and H: > 0 and <= 16384 */
    CHECK(nvga_px_check_surface(NVGA_FOURCC_BGRA, 0, 1080, 7680, NULL) == NVGA_IOR_BAD_ARGUMENT);
    CHECK(nvga_px_check_surface(NVGA_FOURCC_BGRA, 1920, 0, 7680, NULL) == NVGA_IOR_BAD_ARGUMENT);
    CHECK(nvga_px_check_surface(NVGA_FOURCC_BGRA, 16384, 16384, 65536, NULL) == NVGA_IOR_SUCCESS);
    CHECK(nvga_px_check_surface(NVGA_FOURCC_BGRA, 16385, 1, 65540, NULL) == NVGA_IOR_BAD_ARGUMENT);
    CHECK(nvga_px_check_surface(NVGA_FOURCC_BGRA, 1, 16385, 4, NULL) == NVGA_IOR_BAD_ARGUMENT);
    /* P: >= 4, <= 16384 * 8, >= bpp * W, a multiple of 4 */
    CHECK(nvga_px_check_surface(NVGA_FOURCC_BGRA, 1, 1, 0, NULL) == NVGA_IOR_BAD_ARGUMENT);
    CHECK(nvga_px_check_surface(NVGA_FOURCC_BGRA, 1, 1, 3, NULL) == NVGA_IOR_BAD_ARGUMENT);
    CHECK(nvga_px_check_surface(NVGA_FOURCC_RGHA, 16384, 1, 131072, NULL) == NVGA_IOR_SUCCESS);
    CHECK(nvga_px_check_surface(NVGA_FOURCC_RGHA, 16384, 1, 131076, NULL) == NVGA_IOR_BAD_ARGUMENT);
    CHECK(nvga_px_check_surface(NVGA_FOURCC_BGRA, 10, 1, 131076, NULL) == NVGA_IOR_BAD_ARGUMENT);
    CHECK(nvga_px_check_surface(NVGA_FOURCC_BGRA, 1920, 1080, 7676, NULL) == NVGA_IOR_BAD_ARGUMENT);
    CHECK(nvga_px_check_surface(NVGA_FOURCC_RGHA, 1, 1, 4, NULL) == NVGA_IOR_BAD_ARGUMENT);      /* 4 < 8 * 1 */
    CHECK(nvga_px_check_surface(NVGA_FOURCC_RGHA, 1920, 1, 7680, NULL) == NVGA_IOR_BAD_ARGUMENT);
    CHECK(nvga_px_check_surface(NVGA_FOURCC_BGRA, 1920, 1080, 7682, NULL) == NVGA_IOR_BAD_ARGUMENT);   /* odd */
    CHECK(nvga_px_check_surface(NVGA_FOURCC_BGRA, 1920, 1080, 7681, NULL) == NVGA_IOR_BAD_ARGUMENT);
    CHECK(nvga_px_check_surface(NVGA_FOURCC_BGRA, 1920, 1080, 7684, NULL) == NVGA_IOR_SUCCESS);
    CHECK(nvga_px_check_surface(NVGA_FOURCC_BGRA, 1, 1, 1ull << 40, NULL) == NVGA_IOR_BAD_ARGUMENT);
    bpp = 99;
    CHECK(nvga_px_check_surface(NVGA_FOURCC_BGRA, 0, 1, 4, &bpp) == NVGA_IOR_BAD_ARGUMENT && bpp == 99);
    CHECK(nvga_px_map_bytes(1080, 7680) == 8294400u);
    CHECK(nvga_px_map_bytes(16384, 131072) == 2147483648ull);
}

static void test_resource_checks(void)
{
    CHECK(nvga_px_check_resource(1920, 1080, 7680, 8294400) == NVGA_IOR_SUCCESS);
    CHECK(nvga_px_check_resource(1920, 1080, 7680, 8294399) == NVGA_IOR_OVERRUN);
    CHECK(nvga_px_check_resource(1920, 1080, 7676, 1ull << 30) == NVGA_IOR_BAD_ARGUMENT);
    CHECK(nvga_px_check_resource(1920, 1080, 7676, 0) == NVGA_IOR_BAD_ARGUMENT);   /* pitch before size */
    CHECK(nvga_px_check_resource(1, 2, 1ull << 63, 1ull << 62) == NVGA_IOR_OVERRUN);   /* no wrap of H * P */
    CHECK(nvga_px_check_resource(1, 3, 0x5555555555555556ull, ~0ull) == NVGA_IOR_OVERRUN);
    CHECK(nvga_px_check_resource(1, 1, 4, 4) == NVGA_IOR_SUCCESS);
}

static void test_target_checks(void)
{
    uint32_t fb[4];
    struct nvga_px_scanout so = { fb, 1920, 1080, 7680, 0 };
    CHECK(nvga_px_check_target(1920, 1080, 7680, &so) == NVGA_IOR_SUCCESS);
    /* step 8 before step 9: a bad source with no scan-out is BadArgument */
    CHECK(nvga_px_check_target(0, 1080, 7680, NULL) == NVGA_IOR_BAD_ARGUMENT);
    CHECK(nvga_px_check_target(1920, 0, 7680, &so) == NVGA_IOR_BAD_ARGUMENT);
    CHECK(nvga_px_check_target(1920, 1080, 3, &so) == NVGA_IOR_BAD_ARGUMENT);
    /* step 9: the scan-out's description */
    CHECK(nvga_px_check_target(1920, 1080, 7680, NULL) == NVGA_IOR_NOT_READY);
    so.kva = NULL;
    CHECK(nvga_px_check_target(1920, 1080, 7680, &so) == NVGA_IOR_NOT_READY);
    so.kva = fb; so.pitch = 3;
    CHECK(nvga_px_check_target(1920, 1080, 7680, &so) == NVGA_IOR_NOT_READY);
    so.pitch = 7680; so.height = 0;
    CHECK(nvga_px_check_target(1920, 1080, 7680, &so) == NVGA_IOR_NOT_READY);
    /* step 10: the sizes */
    so.height = 1080; so.width = 1921;
    CHECK(nvga_px_check_target(1920, 1080, 7680, &so) == NVGA_IOR_BAD_ARGUMENT);
    so.width = 1920; so.height = 1200;
    CHECK(nvga_px_check_target(1920, 1080, 7680, &so) == NVGA_IOR_BAD_ARGUMENT);
    /* step 12 is the conversion's: a scan-out pitch of 4 passes here */
    so.height = 1080; so.pitch = 4;
    CHECK(nvga_px_check_target(1920, 1080, 7680, &so) == NVGA_IOR_SUCCESS);
}

/* ---- whole frames ---- */

#define SENT 0xa5u

/* w x h source of `fourcc` with random pixels, `pad` bytes of padding after each row, at byte offset `mis` */
static uint8_t *make_src(uint32_t fourcc, uint32_t w, uint32_t h, uint32_t pad, uint32_t mis, struct nvga_px_source *s)
{
    const uint32_t bpp = nvga_px_bpp(fourcc);
    const uint64_t pitch = (uint64_t) bpp * w + pad;
    uint8_t *mem = malloc(pitch * h + mis + 16);
    memset(mem, SENT, pitch * h + mis + 16);
    for (uint32_t y = 0; y < h; y++)
        for (uint32_t x = 0; x < bpp * w; x++)
            mem[mis + y * pitch + x] = (uint8_t) rnd();
    s->base = mem + mis;
    s->fourcc = fourcc;
    s->width = w;
    s->height = h;
    s->pitch = pitch;
    return mem;
}

static void test_frames(void)
{
    const uint32_t fmts[3] = { NVGA_FOURCC_BGRA, NVGA_FOURCC_L10R, NVGA_FOURCC_RGHA };
    for (int f = 0; f < 3; f++)
        for (int bits30 = 0; bits30 < 2; bits30++)
            for (uint32_t mis = 0; mis < 4; mis += 3) {
                const uint32_t w = 37, h = 23, spad = 12 + mis, dpad = 20 + 4 * mis;
                struct nvga_px_source s;
                uint8_t *smem = make_src(fmts[f], w, h, spad, mis, &s);
                uint8_t *copy = malloc(s.pitch * h);
                memcpy(copy, s.base, s.pitch * h);
                const uint64_t dp = 4ull * w + dpad;
                uint8_t *dmem = malloc(dp * h + mis + 64);
                memset(dmem, SENT, dp * h + mis + 64);
                struct nvga_px_scanout so = { dmem + mis, w, h, dp, bits30 };
                CHECK(nvga_px_convert(&s, &so) == NVGA_IOR_SUCCESS);
                int bad = 0, pad_bad = 0;
                for (uint32_t y = 0; y < h; y++) {
                    const uint8_t *srow = (const uint8_t *) s.base + y * s.pitch;
                    const uint8_t *drow = dmem + mis + y * dp;
                    for (uint32_t x = 0; x < w; x++)
                        if (get32le(drow + 4 * x) != nvga_px_pixel(fmts[f], srow + nvga_px_bpp(fmts[f]) * x, bits30))
                            bad++;
                    for (uint32_t x = 4 * w; x < dp; x++)
                        if (drow[x] != SENT)
                            pad_bad++;
                }
                for (uint32_t k = 0; k < mis; k++)
                    if (dmem[k] != SENT)
                        pad_bad++;
                for (uint64_t k = dp * h + mis; k < dp * h + mis + 64; k++)
                    if (dmem[k] != SENT)
                        pad_bad++;
                CHECK(bad == 0);
                CHECK(pad_bad == 0);
                CHECK(memcmp(copy, s.base, s.pitch * h) == 0);   /* the source is only read */
                free(copy);
                free(dmem);
                free(smem);
            }

    /* a known 2x2 l10r frame into an 8-bit and a 30-bit scan-out */
    uint8_t src[2 * 12];   /* pitch 12: 8 bytes of pixels, 4 of padding */
    memset(src, 0x77, sizeof src);
    put32le(src + 0, l10r(3, 0x3ff, 0, 0));
    put32le(src + 4, l10r(3, 0, 0x3ff, 0));
    put32le(src + 12, l10r(3, 0, 0, 0x3ff));
    put32le(src + 16, l10r(0, 0x200, 0x100, 0x080));
    struct nvga_px_source s = { src, NVGA_FOURCC_L10R, 2, 2, 12 };
    uint32_t out[4];
    struct nvga_px_scanout so = { out, 2, 2, 8, 0 };
    CHECK(nvga_px_convert(&s, &so) == NVGA_IOR_SUCCESS);
    CHECK(out[0] == 0xffff0000u && out[1] == 0xff00ff00u && out[2] == 0xff0000ffu && out[3] == 0xff804020u);
    so.bits30 = 1;
    CHECK(nvga_px_convert(&s, &so) == NVGA_IOR_SUCCESS);
    CHECK(out[0] == x2b10(0x3ff, 0, 0) && out[1] == x2b10(0, 0x3ff, 0) && out[2] == x2b10(0, 0, 0x3ff) &&
          out[3] == x2b10(0x200, 0x100, 0x080));
    CHECK((out[0] & 0x3ffu) == 0x3ffu && (out[2] >> 20 & 0x3ffu) == 0x3ffu);   /* red low, blue high */

    /* refusals, with the scan-out untouched */
    memset(out, SENT, sizeof out);
    so.bits30 = 0;
    so.pitch = 7;   /* step 12: < 4 * W */
    CHECK(nvga_px_convert(&s, &so) == NVGA_IOR_BAD_ARGUMENT);
    so.pitch = 8;
    s.pitch = 7;    /* source pitch < bpp * W */
    CHECK(nvga_px_convert(&s, &so) == NVGA_IOR_BAD_ARGUMENT);
    s.pitch = 12;
    so.width = 3;
    CHECK(nvga_px_convert(&s, &so) == NVGA_IOR_BAD_ARGUMENT);
    so.width = 2;
    so.height = 1;
    CHECK(nvga_px_convert(&s, &so) == NVGA_IOR_BAD_ARGUMENT);
    so.height = 2;
    so.kva = NULL;
    CHECK(nvga_px_convert(&s, &so) == NVGA_IOR_BAD_ARGUMENT);
    so.kva = out;
    s.base = NULL;
    CHECK(nvga_px_convert(&s, &so) == NVGA_IOR_BAD_ARGUMENT);
    s.base = src;
    s.fourcc = NVGA_FOURCC_RGBA;
    CHECK(nvga_px_convert(&s, &so) == NVGA_IOR_UNSUPPORTED);
    s.fourcc = NVGA_FOURCC_L10R;
    s.width = so.width = 0;
    CHECK(nvga_px_convert(&s, &so) == NVGA_IOR_BAD_ARGUMENT);
    CHECK(nvga_px_convert(NULL, &so) == NVGA_IOR_BAD_ARGUMENT && nvga_px_convert(&s, NULL) == NVGA_IOR_BAD_ARGUMENT);
    int untouched = 1;
    for (int k = 0; k < 4; k++)
        if (out[k] != 0xa5a5a5a5u)
            untouched = 0;
    CHECK(untouched);
}

static void test_uniform(void)
{
    enum { W = 16, H = 16, P = 4 * W + 8 };
    uint8_t img[P * H];
    for (int k = 0; k < P * H; k += 4)
        put32le(img + k, 0x00336699u);
    CHECK(nvga_px_uniform(img, P, W, H) == 1);
    put32le(img + 0, 0x00ffffffu);                     /* (0, 0) is not sampled: W*(2j+1)/16 starts at 1 */
    CHECK(nvga_px_uniform(img, P, W, H) == 1);
    put32le(img + 1 * P + 4 * 1, 0xff336699u);         /* sampled (1, 1): only the alpha byte differs */
    CHECK(nvga_px_uniform(img, P, W, H) == 1);
    put32le(img + 15 * P + 4 * 15, 0x00336698u);       /* sampled (15, 15): another colour */
    CHECK(nvga_px_uniform(img, P, W, H) == 0);
    put32le(img + 15 * P + 4 * 15, 0x00336699u);
    put32le(img + 7 * P + 4 * 9, 0x00000000u);         /* sampled (x 9, y 7) */
    CHECK(nvga_px_uniform(img, P, W, H) == 0);
    put32le(img + 7 * P + 4 * 9, 0x00336699u);
    put32le(img + 8 * P + 4 * 8, 0x00000000u);         /* (8, 8): between samples */
    CHECK(nvga_px_uniform(img, P, W, H) == 1);
    CHECK(nvga_px_uniform(img, P, 1, 1) == 1);         /* a 1x1 image samples its only pixel 64 times */
    CHECK(nvga_px_uniform(img, P, 0, H) == 0 && nvga_px_uniform(img, P, W, 0) == 0);
    CHECK(nvga_px_uniform(NULL, P, W, H) == 0);
    CHECK(nvga_px_uniform(img, 4 * W - 4, W, H) == 0);
}

int main(void)
{
    test_half();
    test_channels();
    test_pixels();
    test_surface_checks();
    test_resource_checks();
    test_target_checks();
    test_frames();
    test_uniform();
    printf("test_nvga_fam_pixconv: %d/%d\n", checks - failures, checks);
    return failures != 0;
}
