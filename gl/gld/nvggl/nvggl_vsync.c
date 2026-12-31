// SPDX-License-Identifier: GPL-3.0-only
// -[NSCGLSurface synchronize] lets one frame through per refresh of the display (why: nvggl_vsync.h). Process-wide, for Apple's
// GL and NVIDIA's alike, unless NVGGL_VSYNC=0. Each frame goes NVGGL_VSYNC_LEAD_US (5000) before its vblank: at the
// vblank itself only 66/s reached a 99.65 Hz screen; with 5000, 95/s (NVIDIA) and 94/s (Apple's GL) against 70-92/s
// with AppKit's wait, and 64/s both ways with 14 ms frames (31-dic).
#include <CoreGraphics/CoreGraphics.h>
#include <OpenGL/OpenGL.h>
#include <dlfcn.h>
#include <mach/mach_time.h>
#include <objc/runtime.h>
#include <stdlib.h>
#include "nvggl_vsync.h"

struct vbl { uint64_t host; double unused_d; float unused_f; uint32_t pad; };   /* one prediction, 0x18 bytes */
static size_t (*p_vbl_info)(void *, struct vbl *, size_t);
static CGLError (*p_get_surface)(CGLContextObj, int *, int *, int *);
static void (*p_synchronize)(id, SEL);
static ptrdiff_t g_queue_at;
static uint64_t g_lead;   /* mach ticks the frame is let through before the vblank: NVGGL_VSYNC_LEAD_US */

struct win { int wid; uint64_t period, until, last; };   /* last: nvggl_vsync_pace's */

/* the current context's window, with the refresh period (mach ticks, 0 unknown) of the display it is on; NULL if it has
 * none. The period is asked again once a second: a window moves, a mode changes */
static struct win *current_window(uint64_t now)
{
    static __thread struct win t_win[4];
    static __thread unsigned t_next;
    int cid = 0, wid = 0, sid = 0;
    CGLContextObj ctx = CGLGetCurrentContext();
    if (!ctx || p_get_surface(ctx, &cid, &wid, &sid) || !wid)
        return NULL;
    struct win *w = NULL;
    for (unsigned i = 0; i < 4 && !w; i++)
        if (t_win[i].wid == wid)
            w = &t_win[i];
    if (w && now < w->until)
        return w;
    if (!w) {
        w = &t_win[t_next++ % 4];
        *w = (struct win){ .wid = wid };
    }
    mach_timebase_info_data_t tb;
    mach_timebase_info(&tb);
    CGDirectDisplayID d = CGMainDisplayID(), on;
    uint32_t n = 0;
    CFArrayRef list = CGWindowListCopyWindowInfo(kCGWindowListOptionIncludingWindow, (CGWindowID) wid);
    CGRect r;
    if (list && CFArrayGetCount(list)) {
        const void *b = CFDictionaryGetValue(CFArrayGetValueAtIndex(list, 0), kCGWindowBounds);
        if (b && CGRectMakeWithDictionaryRepresentation(b, &r) && !CGGetDisplaysWithRect(r, 1, &on, &n) && n)
            d = on;
    }
    if (list)
        CFRelease(list);
    CGDisplayModeRef m = CGDisplayCopyDisplayMode(d);
    const double hz = m ? CGDisplayModeGetRefreshRate(m) : 0;
    CGDisplayModeRelease(m);
    w->until = now + 1000000000ull * tb.denom / tb.numer;
    w->period = hz > 0 ? (uint64_t) (1e9 / hz * tb.denom / tb.numer) : 0;
    return w;
}

static void w_synchronize(id self, SEL cmd)
{
    void *q = *(void **) ((char *) self + g_queue_at);
    struct vbl v[4];
    if (q && p_vbl_info(q, v, 4) >= 2) {
        const uint64_t now = mach_absolute_time();
        struct win *w = current_window(now);
        uint64_t until = 0;
        if (w && nvggl_vsync_pace(v[0].host - g_lead, v[1].host - g_lead, w->period, now, &w->last, &until)) {
            if (until)
                mach_wait_until(until);
            return;
        }
    }
    p_synchronize(self, cmd);
}

__attribute__((visibility("default"))) void nvggl_vsync_install(void)
{
    static int done;
    const char *on = getenv("NVGGL_VSYNC");
    Class k = objc_getClass("NSCGLSurface");
    if (done || !k || (on && on[0] == '0'))
        return;
    done = 1;
    const char *lead = getenv("NVGGL_VSYNC_LEAD_US");
    mach_timebase_info_data_t tb;
    mach_timebase_info(&tb);
    g_lead = (uint64_t) (lead ? strtoul(lead, NULL, 10) : 5000) * 1000 * tb.denom / tb.numer;
    p_vbl_info = (size_t (*)(void *, struct vbl *, size_t)) dlsym(RTLD_DEFAULT, "CAImageQueueGetVBLInfo");
    p_get_surface = (CGLError (*)(CGLContextObj, int *, int *, int *)) dlsym(RTLD_DEFAULT, "CGLGetSurface");
    Method m = class_getInstanceMethod(k, sel_registerName("synchronize"));
    Ivar q = class_getInstanceVariable(k, "_imageQueue");
    if (!p_vbl_info || !p_get_surface || !m || !q)
        return;
    g_queue_at = ivar_getOffset(q);
    p_synchronize = (void (*)(id, SEL)) method_getImplementation(m);
    method_setImplementation(m, (IMP) w_synchronize);
}
