// SPDX-License-Identifier: GPL-3.0-only
// Vsync of OpenGL windows on a display faster than 60 Hz (nvggl_vsync.c). With a frame still to be taken,
// -[NSCGLSurface synchronize] sleeps until the first vblank its image queue predicts, and those predictions are the
// window server's last vblank plus 1..4 periods of 1/60 s (measured 31-dic on 99.65 Hz: tools/pantalla/ritmo.m,
// RITMO_VBL=1): the app's frames then leave in pairs and half of them are never shown.
#ifndef NVGGL_VSYNC_H
#define NVGGL_VSYNC_H
#include <stdint.h>

/* One frame per refresh. t0 and t1 are the queue's first two predictions and period the display's own, all in one
 * clock's ticks; *last is the vblank the previous frame was let through after (0: none yet). Returns 0 when the
 * predictions are spaced right or make no sense: AppKit's wait stays. Else 1, with *until the time to sleep to, or 0
 * for a frame that is the first of its refresh (a late one never waits, so a slow app is not halved).
 * Correcting the period alone is not enough: with no frame left to take AppKit does not wait, and the app ran at 170
 * FPS on 99.65 Hz (31-dic). */
static inline int nvggl_vsync_pace(uint64_t t0, uint64_t t1, uint64_t period, uint64_t now, uint64_t *last,
                                   uint64_t *until)
{
    if (!period || t1 <= t0)
        return 0;
    const uint64_t spacing = t1 - t0;
    if (spacing <= period + period / 4 || t0 < spacing)
        return 0;
    uint64_t anchor = t0 - spacing;   /* a real vblank */
    if (anchor > now) {   /* read a moment early: the one before it */
        if (anchor - now >= period || anchor < period)
            return 0;
        anchor -= period;
    }
    if (now - anchor > 64 * period)
        return 0;
    const uint64_t here = anchor + (now - anchor) / period * period;   /* the vblank this refresh began with */
    *until = *last && here < *last + period / 2 ? here + period : 0;
    *last = *until ? *until : here;
    return 1;
}

void nvggl_vsync_install(void);   /* once AppKit is loaded; does nothing before */
#endif
