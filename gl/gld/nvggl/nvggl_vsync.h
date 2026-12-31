// SPDX-License-Identifier: GPL-3.0-only
// Vsync of OpenGL windows on a display faster than 60 Hz (nvggl_vsync.c). With a frame still to be taken,
// -[NSCGLSurface synchronize] sleeps until the first vblank its image queue predicts, and those predictions are the
// window server's last vblank plus 1..4 periods of 1/60 s (measured 31-dic on 99.65 Hz: tools/pantalla/ritmo.m,
// RITMO_VBL=1): the app's frames then leave in pairs and half of them are never shown.
#ifndef NVGGL_VSYNC_H
#define NVGGL_VSYNC_H
#include <stdint.h>

/* The display's next vblank after now, from the queue's first two predictions (t0, t1) and the display's own period,
 * all in one clock's ticks. 0: the predictions are spaced right, or make no sense, and AppKit's wait stays. */
static inline uint64_t nvggl_vsync_wake(uint64_t t0, uint64_t t1, uint64_t period, uint64_t now)
{
    if (!period || t1 <= t0)
        return 0;
    const uint64_t spacing = t1 - t0;
    if (spacing <= period + period / 4 || t0 < spacing)
        return 0;
    const uint64_t last = t0 - spacing;   /* a real vblank */
    if (last > now || now - last > 64 * period)
        return 0;
    return last + ((now - last) / period + 1) * period;
}

void nvggl_vsync_install(void);   /* once AppKit is loaded; does nothing before */
#endif
