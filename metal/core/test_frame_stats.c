/* SPDX-License-Identifier: GPL-3.0-only */
#include <stdio.h>
#include "nvg_frame_stats.h"
static int fails, checks;
#define CHECK(x) do { checks++; if (!(x)) { fails++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #x); } } while (0)
int main(void)
{
    static struct nvg_frames f;
    const uint64_t ms = 1000000ull;
    uint64_t s = 0, t = 5000 * ms;
    int a = 0, b = 0, out = 0;
    for (int i = 0; i < 100; i++, t += 10 * ms) out += nvg_frames_add(&f, &a, t, &s);   /* 100 cps, 990 ms */
    CHECK(out == 0);
    CHECK(nvg_frames_add(&f, &b, t - 5 * ms, &s) == 0 && f.key == &a);                  /* otra superficie: se ignora */
    CHECK(nvg_frames_add(&f, &a, t, &s) == 1);
    CHECK((s & 0xffff) == 1000 && (s >> 16 & 0xffff) == 1000 && (s >> 32 & 0xffff) == 1000 && (s >> 48) == 6);
    for (int i = 0; i < 99; i++) { t += 10 * ms; nvg_frames_add(&f, &a, t, &s); }
    t += 50 * ms;
    CHECK(nvg_frames_add(&f, &a, t, &s) == 1);
    CHECK((s >> 32 & 0xffff) == 3000);   /* 200 cuadros guardados: el 1 % son 2: (50 + 10) / 2 ms */
    t += 3000 * ms;
    CHECK(nvg_frames_add(&f, &a, t, &s) == 0 && f.frames == 0);                         /* pausa */
    t += 3000 * ms;
    CHECK(nvg_frames_add(&f, &b, t, &s) == 0 && f.key == &b && f.n == 0);
    printf("test_frame_stats: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
