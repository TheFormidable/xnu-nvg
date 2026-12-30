/* SPDX-License-Identifier: GPL-3.0-only
 * Black box of nvgfb_vibrance_matrix (docs/reescritura/nvgfb_vibrance.md). */
#include <stdio.h>
#include <string.h>
#include "../src/nvgfb_vibrance.inc"

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

static void golden(int v, const int want[3][3])
{
    int m[3][3];
    nvgfb_vibrance_matrix(v, m);
    CHECK(!memcmp(m, want, sizeof m));
}

int main(void)
{
    static const int same[3][3] = { { 65536, 0, 0 }, { 0, 65536, 0 }, { 0, 0, 65536 } };
    static const int grey[3][3] = { { 13933, 46871, 4732 }, { 13933, 46871, 4732 }, { 13933, 46871, 4732 } };
    static const int more[3][3] = { { 91338, -23435, -2367 }, { -6966, 74869, -2367 }, { -6966, -23435, 95937 } };
    static const int less[3][3] = { { 46443, 17342, 1751 }, { 5155, 58630, 1751 }, { 5155, 17342, 43039 } };
    golden(0, same); golden(-100, grey); golden(-1000, grey); golden(50, more); golden(-37, less);
    for (int v = -130; v <= 130; v++) {
        int m[3][3], edge[3][3];
        nvgfb_vibrance_matrix(v, m);
        for (int r = 0; r < 3; r++) CHECK(m[r][0] + m[r][1] + m[r][2] == 65536);
        if (v > 100) { nvgfb_vibrance_matrix(100, edge); CHECK(!memcmp(m, edge, sizeof m)); }
    }
    printf("test_vibrance: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
