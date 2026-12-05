/* SPDX-License-Identifier: Apache-2.0
 * Provenance: NVGA A8 (docs/NVGA-A8-sala-limpia.md), written from the clean-room specification only.
 *
 * Host test of kext/nvga_fam_geom.c: a resource's level offsets (spec 04 §3, with its acceptance tests 2 and 3) and a
 * legacy surface's buffer shape (spec 08 §10, acceptance test 12), at their limits. Exit 0 when every check passed.
 */
#include <stdio.h>
#include "nvga_fam_geom.h"

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static void test_level_offset(void)
{
    const uint32_t bpr = 7680, backing = 8192;
    const uint64_t face = 8294400;
    int32_t p = -1;
    /* spec 04, acceptance 2: base level -> offset 0, pitch = bytes per row; base + 2 -> a quarter; face 1 -> face size */
    CHECK(nvga_geom_level_offset(0, 0, 0, bpr, face, &p) == 0 && p == 7680);
    CHECK(nvga_geom_level_offset(0, 2, 0, bpr, face, &p) == 0 && p == 1920);
    CHECK(nvga_geom_level_offset(1, 0, 0, bpr, face, &p) == face && p == 7680);
    CHECK(nvga_geom_level_offset(0, 3, 1, bpr, face, &p) == 0 && p == 1920);   /* relative to the base level */
    CHECK(nvga_geom_level_offset(0, 1, 1, bpr, face, &p) == 0 && p == 7680);
    /* below the base level: the pitch unshifted */
    CHECK(nvga_geom_level_offset(0, 0, 2, bpr, face, &p) == 0 && p == 7680);
    CHECK(nvga_geom_level_offset(2, 1, 5, bpr, face, &p) == 2 * face && p == 7680);
    /* spec 04, acceptance 3: the backing pitch is what the caller passes for slot 61 */
    CHECK(nvga_geom_level_offset(0, 0, 0, backing, face, &p) == 0 && p == 8192);
    CHECK(nvga_geom_level_offset(0, 1, 0, backing, face, &p) == 0 && p == 4096);
    /* shifts that empty the pitch, and one past what a 32-bit shift allows */
    CHECK(nvga_geom_level_offset(0, 13, 0, bpr, face, &p) == 0 && p == 0);      /* 7680 >> 13 = 0 */
    CHECK(nvga_geom_level_offset(0, 31, 0, 0x7fffffffu, face, &p) == 0 && p == 0);
    CHECK(nvga_geom_level_offset(0, 30, 0, 0x7fffffffu, face, &p) == 0 && p == 1);
    CHECK(nvga_geom_level_offset(0, 32, 0, 0x7fffffffu, face, &p) == 0 && p == 0);
    CHECK(nvga_geom_level_offset(0, 255, 0, 0x7fffffffu, face, &p) == 0 && p == 0);
    /* no pitch pointer: only the offset */
    CHECK(nvga_geom_level_offset(3, 9, 0, bpr, face, NULL) == 3 * face);
    /* the largest face index and a large face: 64-bit offset */
    CHECK(nvga_geom_level_offset(255, 0, 0, bpr, 1ull << 40, &p) == 255ull << 40);
    CHECK(nvga_geom_level_offset(0, 0, 0, bpr, 0, &p) == 0 && p == 7680);
}

static uint32_t mode_bpp(uint32_t field) { return (field & 0xfu) << 16; }

static void test_shape(void)
{
    struct nvga_geom_shape s = { 0, 0, 0 };
    /* spec 08, acceptance 12: shapeSurface(0x3, 1920, 1080) with a 4-byte mode */
    CHECK(nvga_geom_shape(mode_bpp(3), 1920, 1080, &s) == 1 && s.bpp == 4 && s.pitch == 7680 && s.size == 8294400u);
    /* bits 16-19 + 1, and 4 when that is outside 4..16 */
    for (uint32_t f = 0; f < 16; f++) {
        CHECK(nvga_geom_shape(mode_bpp(f), 1, 1, &s) == 1);
        CHECK(s.bpp == (f + 1 < 4 ? 4 : f + 1));
    }
    /* only bits 16-19 count */
    CHECK(nvga_geom_shape(0xfff0ffffu | mode_bpp(7), 10, 10, &s) == 1 && s.bpp == 8);
    CHECK(nvga_geom_shape(0xfff0ffffu, 10, 10, &s) == 1 && s.bpp == 4);
    /* pitch rounded up to 256 */
    CHECK(nvga_geom_shape(mode_bpp(3), 1, 1, &s) == 1 && s.pitch == 256 && s.size == 256);
    CHECK(nvga_geom_shape(mode_bpp(3), 64, 2, &s) == 1 && s.pitch == 256 && s.size == 512);
    CHECK(nvga_geom_shape(mode_bpp(3), 65, 2, &s) == 1 && s.pitch == 512 && s.size == 1024);
    CHECK(nvga_geom_shape(mode_bpp(7), 2560, 1440, &s) == 1 && s.pitch == 20480 && s.size == 29491200u);
    CHECK(nvga_geom_shape(mode_bpp(15), 3, 1, &s) == 1 && s.bpp == 16 && s.pitch == 256);
    CHECK(nvga_geom_shape(mode_bpp(5), 100, 1, &s) == 1 && s.bpp == 6 && s.pitch == 768);   /* 600 -> 768 */
    CHECK(nvga_geom_shape(mode_bpp(3), 0, 1080, &s) == 1 && s.pitch == 0 && s.size == 0);
    CHECK(nvga_geom_shape(mode_bpp(3), 1920, 0, &s) == 1 && s.pitch == 7680 && s.size == 0);
    /* the largest: the 64-bit size is right, and the result says it does not fit initSurfaceBuffer's 32 bits */
    CHECK(nvga_geom_shape(mode_bpp(15), 65535, 65535, &s) == 0 && s.pitch == 1048576 && s.size == 1048576ull * 65535);
    CHECK(nvga_geom_shape(mode_bpp(3), 65535, 65535, &s) == 0 && s.pitch == 262144);
    CHECK(nvga_geom_shape(mode_bpp(3), 16384, 16383, &s) == 1 && s.size == 65536ull * 16383);   /* < 2^32 */
    CHECK(nvga_geom_shape(mode_bpp(15), 4096, 65535, &s) == 1 && s.size == 65536ull * 65535);     /* 2^32 - 2^16 */
    CHECK(nvga_geom_shape(mode_bpp(15), 4097, 65535, &s) == 0 && s.pitch == 65792);               /* past 2^32 */
    CHECK(nvga_geom_shape(mode_bpp(3), 1920, 1080, NULL) == 1);
}

static void test_buffers(void)
{
    CHECK(nvga_geom_next_buffer(0, 0) == 32);
    CHECK(nvga_geom_next_buffer(0x3, 0) == 0 && nvga_geom_next_buffer(0x3, 1) == 1 && nvga_geom_next_buffer(0x3, 2) == 32);
    CHECK(nvga_geom_next_buffer(0x80000001u, 1) == 31 && nvga_geom_next_buffer(0x80000001u, 32) == 32);
    CHECK(nvga_geom_next_buffer(~0u, 40) == 32);
    /* the loop the caller writes visits each set bit once, in order */
    const uint32_t mask = 0x80a50013u;
    uint32_t seen = 0, n = 0, last = 0;
    int ordered = 1;
    for (uint32_t i = nvga_geom_next_buffer(mask, 0); i < 32; i = nvga_geom_next_buffer(mask, i + 1)) {
        if (n && i <= last)
            ordered = 0;
        seen |= 1u << i;
        last = i;
        n++;
    }
    CHECK(seen == mask && n == 8 && ordered);
}

int main(void)
{
    test_level_offset();
    test_shape();
    test_buffers();
    printf("test_nvga_fam_geom: %d/%d\n", checks - failures, checks);
    return failures != 0;
}
