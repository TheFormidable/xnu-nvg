// SPDX-License-Identifier: GPL-3.0-only
#include <stdio.h>
#include "../nvggl_vsync.h"

static int fails;
#define OK(c) do { if (!(c)) fails++, printf("FAIL line %d\n", __LINE__); } while (0)

int main(void)
{
    /* microseconds, as measured at 99.65 Hz (31-dic): predictions 1/60 s apart, a real vblank one spacing before */
    const uint64_t p = 10035, s = 16667, v = 1000000;   /* v: a vblank */
    uint64_t last = 0, until = 1;
    OK(nvggl_vsync_pace(v + s, v + 2 * s, p, v + 2000, &last, &until) && !until && last == v);   /* first: no wait */
    OK(nvggl_vsync_pace(v + s, v + 2 * s, p, v + 5000, &last, &until) && until == v + p);        /* same refresh */
    OK(nvggl_vsync_pace(v + p + s, v + p + 2 * s, p, v + p + 3000, &last, &until) && until == v + 2 * p);
    OK(nvggl_vsync_pace(v + 5 * p + s, v + 5 * p + 2 * s, p, v + 5 * p + 7000, &last, &until) && !until);   /* late */
    /* this flush's vblanks read 300 us late: a short wait, not a whole refresh */
    last = v + 7 * p;
    OK(nvggl_vsync_pace(v + 7 * p + 300 + s, v + 7 * p + 300 + 2 * s, p, v + 7 * p + 100, &last, &until) &&
       until == v + 7 * p + 300);
    last = 0;
    OK(!nvggl_vsync_pace(v + p, v + 2 * p, p, v + 100, &last, &until));         /* predictions already right */
    OK(!nvggl_vsync_pace(v + s, v + 2 * s, s, v + 100, &last, &until));         /* a 60 Hz display */
    OK(!nvggl_vsync_pace(v + s, v + 2 * s, 0, v + 100, &last, &until));         /* refresh unknown */
    OK(!nvggl_vsync_pace(v + 2 * s, v + 3 * s, p, v + 100, &last, &until));     /* last vblank in the future */
    OK(!nvggl_vsync_pace(v + s, v + 2 * s, p, v + 900000, &last, &until));      /* stale */
    printf("nvggl vsync: %d fallos\n", fails);
    return fails != 0;
}
