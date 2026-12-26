/* SPDX-License-Identifier: GPL-3.0-only
 * P7: the rectangles of WindowServer's legacy blits in plane bytes (kext/nvga_wsurf_plan.h): formats, geometry,
 * clipping by hand, and every rectangle of a small range against a pixel-by-pixel brute force. */
#include <stdio.h>
#include "nvga_wsurf_plan.h"

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

#define BGRA NVGA_WS_FOURCC('B', 'G', 'R', 'A')
#define RGBA NVGA_WS_FOURCC('R', 'G', 'B', 'A')
#define RGHA NVGA_WS_FOURCC('R', 'G', 'h', 'A')

static struct nvga_ws_plane plane(uint32_t w, uint32_t h, uint32_t pitch, uint32_t fmt)
{
    struct nvga_ws_plane p = { w, h, pitch, fmt, (uint64_t) pitch * h };
    return p;
}

static void test_by_hand(void)
{
    struct nvga_ws_plane a = plane(100, 100, 512, BGRA), b = plane(100, 100, 512, BGRA);
    struct nvga_ws_op op;
    int clipped = -1;
    int16_t r1[6] = { 10, 20, 30, 40, 5, 6 };
    CHECK(nvga_ws_copy(r1, &a, &b, &op, &clipped) == NVGA_WS_OK);
    CHECK(op.src_off == 20u * 512 + 40 && op.dst_off == 40u * 512 + 120 && op.width_bytes == 20 && op.lines == 6);
    CHECK(clipped == 0);
    /* a negative source x moves the destination with it */
    int16_t r2[6] = { -3, 0, 10, 0, 8, 2 };
    CHECK(nvga_ws_copy(r2, &a, &b, &op, &clipped) == NVGA_WS_OK);
    CHECK(op.src_off == 0 && op.dst_off == 13u * 4 && op.width_bytes == 5u * 4 && op.lines == 2 && clipped == 1);
    /* past the right edge of the destination */
    int16_t r3[6] = { 0, 0, 95, 0, 10, 1 };
    CHECK(nvga_ws_copy(r3, &a, &b, &op, &clipped) == NVGA_WS_OK && op.width_bytes == 20 && clipped == 1);
    /* nothing inside, or no size */
    int16_t r4[6] = { 0, 0, 100, 0, 5, 1 }, r5[6] = { 0, 0, 0, 0, 0, 3 }, r6[6] = { 0, 0, 0, 0, 3, -1 };
    CHECK(nvga_ws_copy(r4, &a, &b, &op, &clipped) == NVGA_WS_EMPTY);
    CHECK(nvga_ws_copy(r5, &a, &b, &op, &clipped) == NVGA_WS_EMPTY);
    CHECK(nvga_ws_copy(r6, &a, &b, &op, &clipped) == NVGA_WS_EMPTY);
    /* the int16 extremes do not overflow */
    int16_t r7[6] = { -32768, -32768, 32767, 32767, 32767, 32767 }, r8[6] = { -32768, -32768, 0, 0, 32767, 32767 };
    CHECK(nvga_ws_copy(r7, &a, &b, &op, &clipped) == NVGA_WS_EMPTY);
    CHECK(nvga_ws_copy(r8, &a, &b, &op, &clipped) == NVGA_WS_EMPTY);   /* the source part is x, y < -1 */
    int16_t r9[6] = { 0, 0, 0, 0, 32767, 32767 };
    CHECK(nvga_ws_copy(r9, &a, &b, &op, &clipped) == NVGA_WS_OK && op.width_bytes == 400 && op.lines == 100 && clipped);
    /* a smaller source clips the copy */
    struct nvga_ws_plane small = plane(10, 10, 64, BGRA);
    int16_t r10[6] = { 5, 5, 50, 50, 20, 20 };
    CHECK(nvga_ws_copy(r10, &small, &b, &op, &clipped) == NVGA_WS_OK);
    CHECK(op.src_off == 5u * 64 + 20 && op.dst_off == 50u * 512 + 200 && op.width_bytes == 20 && op.lines == 5);
    /* formats */
    struct nvga_ws_plane rgba = plane(100, 100, 512, RGBA), half = plane(10, 10, 80, RGHA), odd = plane(10, 10, 80, 0x34323076u);
    CHECK(nvga_ws_copy(r1, &a, &rgba, &op, &clipped) == NVGA_WS_FORMAT);   /* B and R would swap */
    CHECK(nvga_ws_copy(r1, &rgba, &rgba, &op, &clipped) == NVGA_WS_OK);
    CHECK(nvga_ws_copy(r1, &odd, &odd, &op, &clipped) == NVGA_WS_FORMAT);   /* '420v': planar YUV */
    int16_t r11[6] = { 1, 2, 3, 4, 2, 2 };
    CHECK(nvga_ws_copy(r11, &half, &half, &op, &clipped) == NVGA_WS_OK);
    CHECK(op.src_off == 2u * 80 + 8 && op.dst_off == 4u * 80 + 24 && op.width_bytes == 16);
    /* geometry: a pitch that does not hold the width, bytes that do not hold the height */
    struct nvga_ws_plane narrow = plane(100, 100, 396, BGRA), shortp = plane(100, 100, 512, BGRA);
    shortp.bytes = 512u * 99 + 399;
    CHECK(nvga_ws_copy(r1, &narrow, &b, &op, &clipped) == NVGA_WS_GEOMETRY);
    CHECK(nvga_ws_copy(r1, &a, &shortp, &op, &clipped) == NVGA_WS_GEOMETRY);
    shortp.bytes = 512u * 99 + 400;   /* the last line needs only width * bpp */
    CHECK(nvga_ws_copy(r1, &a, &shortp, &op, &clipped) == NVGA_WS_OK);
    struct nvga_ws_plane zero = plane(0, 0, 0, BGRA);
    CHECK(nvga_ws_copy(r1, &zero, &b, &op, &clipped) == NVGA_WS_GEOMETRY);
    /* fills: destination words only, 'BGRA' only */
    int16_t f1[6] = { 77, 77, 10, -2, 4, 5 };
    CHECK(nvga_ws_fill(f1, &a, &op, &clipped) == NVGA_WS_OK);
    CHECK(op.dst_off == 40 && op.width_bytes == 16 && op.lines == 3 && op.src_off == 0 && clipped == 1);
    CHECK(nvga_ws_fill(f1, &rgba, &op, &clipped) == NVGA_WS_FORMAT);
    CHECK(nvga_ws_fill(f1, &half, &op, &clipped) == NVGA_WS_FORMAT);
    int16_t f2[6] = { 0, 0, 100, 0, 4, 5 };
    CHECK(nvga_ws_fill(f2, &a, &op, &clipped) == NVGA_WS_EMPTY);
    CHECK(nvga_ws_fill(f1, &narrow, &op, &clipped) == NVGA_WS_GEOMETRY);
}

/* Every copy rectangle in a range, against the pixels a brute force finds inside both planes. */
static void test_brute(void)
{
    const struct nvga_ws_plane s = plane(9, 7, 40, BGRA), d = plane(6, 11, 32, BGRA);
    long cases = 0;
    for (int sx = -8; sx <= 10; sx++)
        for (int dx = -7; dx <= 7; dx++)
            for (int w = -1; w <= 12; w++)
                for (int sy = -3; sy <= 4; sy += 7)
                    for (int dy = -2; dy <= 9; dy += 11)
                        for (int h = 0; h <= 9; h += 3) {
                            int16_t r[6] = { (int16_t) sx, (int16_t) sy, (int16_t) dx, (int16_t) dy, (int16_t) w, (int16_t) h };
                            /* brute force: the pixels (i, j) of the rectangle inside both planes */
                            int n = 0, i0 = 99, j0 = 99, i1 = -1, j1 = -1;
                            for (int j = 0; j < h; j++)
                                for (int i = 0; i < w; i++) {
                                    if (sx + i < 0 || sx + i >= 9 || dx + i < 0 || dx + i >= 6) continue;
                                    if (sy + j < 0 || sy + j >= 7 || dy + j < 0 || dy + j >= 11) continue;
                                    n++;
                                    if (i < i0) i0 = i;
                                    if (j < j0) j0 = j;
                                    if (i > i1) i1 = i;
                                    if (j > j1) j1 = j;
                                }
                            struct nvga_ws_op op = { 0, 0, 0, 0 };
                            int clipped = -1;
                            const enum nvga_ws_plan pl = nvga_ws_copy(r, &s, &d, &op, &clipped);
                            cases++;
                            if (!n) {
                                CHECK(pl == NVGA_WS_EMPTY);
                                continue;
                            }
                            CHECK(pl == NVGA_WS_OK);
                            const int bw = i1 - i0 + 1, bh = j1 - j0 + 1;
                            CHECK(bw * bh == n);   /* the inside part is a rectangle */
                            CHECK(op.width_bytes == (uint32_t) bw * 4 && op.lines == (uint32_t) bh);
                            CHECK(op.src_off == (uint64_t) (sy + j0) * 40 + (uint64_t) (sx + i0) * 4);
                            CHECK(op.dst_off == (uint64_t) (dy + j0) * 32 + (uint64_t) (dx + i0) * 4);
                            CHECK(clipped == (bw != w || bh != h));
                        }
    printf("brute force: %ld rectangles\n", cases);
}

int main(void)
{
    test_by_hand();
    test_brute();
    printf("wsurf plan: %d/%d %s\n", checks - fails, checks, fails ? "FAIL" : "PASS");
    return fails != 0;
}
