// SPDX-License-Identifier: GPL-3.0-only
#include <stdio.h>
#include "../nvggl_vsync.h"

static int fails;
#define OK(c) do { if (!(c)) fails++, printf("FAIL line %d\n", __LINE__); } while (0)

int main(void)
{
    /* microseconds, the two phases measured at 99.65 Hz (31-dic), now = 1 s */
    const uint64_t now = 1000000, p = 10035, s = 16667;
    const uint64_t a = nvggl_vsync_wake(now + 8800, now + 8800 + s, p, now);    /* AppKit slept 8.8 ms */
    const uint64_t b = nvggl_vsync_wake(now - 1300, now - 1300 + s, p, now);    /* AppKit slept 15.4 ms */
    OK(a > now + 2000 && a < now + 2400);   /* the same vblank from both */
    OK(b > now + 1900 && b < now + 2300);
    OK(nvggl_vsync_wake(now + 3000, now + 3000 + p, p, now) == 0);   /* predictions already right */
    OK(nvggl_vsync_wake(now + 3000, now + 3000 + s, s, now) == 0);   /* a 60 Hz display */
    OK(nvggl_vsync_wake(now, now + s, 0, now) == 0);                 /* refresh unknown */
    OK(nvggl_vsync_wake(now + 30000, now + 30000 + s, p, now) == 0); /* last vblank in the future */
    OK(nvggl_vsync_wake(now - 900000, now - 900000 + s, p, now) == 0);   /* stale */
    printf("nvggl vsync: %d fallos\n", fails);
    return fails != 0;
}
