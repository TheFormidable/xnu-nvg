// SPDX-License-Identifier: GPL-3.0-only
// -[NSCGLSurface synchronize] waits by the display's own refresh period (why: nvggl_vsync.h). Process-wide, for Apple's
// GL and NVIDIA's alike; NVGGL_VSYNC=0 leaves AppKit's.
#include <CoreGraphics/CoreGraphics.h>
#include <OpenGL/OpenGL.h>
#include <dlfcn.h>
#include <mach/mach_time.h>
#include <objc/runtime.h>
#include <stdlib.h>
#include "nvggl_vsync.h"

struct vbl { uint64_t host; double unused_d; float unused_f; uint32_t pad; };   /* one prediction, 0x18 bytes */
static size_t (*p_unconsumed)(void *, int, int);
static size_t (*p_vbl_info)(void *, struct vbl *, size_t);
static CGLError (*p_get_surface)(CGLContextObj, int *, int *, int *);
static void (*p_synchronize)(id, SEL);
static ptrdiff_t g_queue_at;

/* the refresh period, in mach ticks, of the display the current context's window is on; 0 unknown. Asked again once a
 * second: a window moves, a mode changes */
static uint64_t window_period(uint64_t now)
{
    static __thread int t_wid;
    static __thread uint64_t t_period, t_until;
    int cid = 0, wid = 0, sid = 0;
    CGLContextObj ctx = CGLGetCurrentContext();
    if (!ctx || p_get_surface(ctx, &cid, &wid, &sid) || !wid)
        return 0;
    if (wid == t_wid && now < t_until)
        return t_period;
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
    t_wid = wid;
    t_until = now + 1000000000ull * tb.denom / tb.numer;
    return t_period = hz > 0 ? (uint64_t) (1e9 / hz * tb.denom / tb.numer) : 0;
}

static void w_synchronize(id self, SEL cmd)
{
    void *q = *(void **) ((char *) self + g_queue_at);
    struct vbl v[4];
    if (q && p_unconsumed(q, 0, 0) && p_vbl_info(q, v, 4) >= 2) {
        const uint64_t now = mach_absolute_time();
        const uint64_t wake = nvggl_vsync_wake(v[0].host, v[1].host, window_period(now), now);
        if (wake) {
            mach_wait_until(wake);
            return;
        }
    }
    p_synchronize(self, cmd);
}

__attribute__((visibility("default"))) void nvggl_vsync_install(void)
{
    static int done;
    const char *off = getenv("NVGGL_VSYNC");
    Class k = objc_getClass("NSCGLSurface");
    if (done || !k || (off && off[0] == '0'))
        return;
    done = 1;
    p_unconsumed = (size_t (*)(void *, int, int)) dlsym(RTLD_DEFAULT, "CAImageQueueGetUnconsumedImageCount");
    p_vbl_info = (size_t (*)(void *, struct vbl *, size_t)) dlsym(RTLD_DEFAULT, "CAImageQueueGetVBLInfo");
    p_get_surface = (CGLError (*)(CGLContextObj, int *, int *, int *)) dlsym(RTLD_DEFAULT, "CGLGetSurface");
    Method m = class_getInstanceMethod(k, sel_registerName("synchronize"));
    Ivar q = class_getInstanceVariable(k, "_imageQueue");
    if (!p_unconsumed || !p_vbl_info || !p_get_surface || !m || !q)
        return;
    g_queue_at = ivar_getOffset(q);
    p_synchronize = (void (*)(id, SEL)) method_getImplementation(m);
    method_setImplementation(m, (IMP) w_synchronize);
}
