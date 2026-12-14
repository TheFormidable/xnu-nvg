/* tools/k1disp: the K1's display tests without hands (tools/k1_13dic.sh). No sudo.
 *   k1disp rot DEG   rotate NVGFramebuffer to 0/90/180/270 the way System Settings does (IOServiceRequestProbe with
 *                    kIOFBSetTransform: IOFramebuffer stores IOFBTransform and sets the mode again)
 *   k1disp dsr SECS  switch the main display to its SMALLEST mode above the current one (1.5x before 2x) (NVGFB's DSR modes), hold SECS, put
 *                    the old mode back; prints both modes
 *   k1disp now       print the main display's mode
 *   k1disp gamma     put WindowServer's gamma back: ColorSync settings, an identity transfer formula, ColorSync again
 *   k1disp list      print every mode (duplicate low-res included)
 *   k1disp mode W H HZ  set the main display to W x H (1x) at the refresh closest to HZ, permanently
 * Build: clang -O1 -framework IOKit -framework CoreGraphics -framework CoreFoundation k1disp.c -o k1disp */
#include <CoreGraphics/CoreGraphics.h>
#include <IOKit/IOKitLib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <math.h>

static void show(const char *what, CGDisplayModeRef m) {
    printf("%s %zux%zu (pixels %zux%zu) %.2f Hz\n", what, CGDisplayModeGetWidth(m), CGDisplayModeGetHeight(m),
           CGDisplayModeGetPixelWidth(m), CGDisplayModeGetPixelHeight(m), CGDisplayModeGetRefreshRate(m));
}

int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: k1disp rot DEG | dsr SECS | now\n"); return 2; }
    CGDirectDisplayID d = CGMainDisplayID();
    if (!strcmp(argv[1], "rot") && argc > 2) {
        int deg = atoi(argv[2]);
        unsigned t = deg == 90 ? 3u : deg == 180 ? 6u : deg == 270 ? 5u : 0u;   /* kIOFBRotate90/180/270 */
        io_service_t fb = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("NVGFramebuffer"));
        if (!fb) { printf("rot: no NVGFramebuffer\n"); return 3; }
        kern_return_t kr = IOServiceRequestProbe(fb, 0x400u /* kIOFBSetTransform */ | t << 16);
        IOObjectRelease(fb);
        sleep(6);
        CGDisplayModeRef m = CGDisplayCopyDisplayMode(d);
        printf("rot %d: probe 0x%x, rotation now %.0f\n", deg, kr, CGDisplayRotation(d));
        if (m) { show("rot mode", m); CGDisplayModeRelease(m); }
        return kr ? 1 : 0;
    }
    if (!strcmp(argv[1], "gamma")) {   /* a black LUT left by a hotplug (K1 14-dic) */
        CGDisplayRestoreColorSyncSettings();
        CGError e = CGSetDisplayTransferByFormula(d, 0, 1, 1, 0, 1, 1, 0, 1, 1);
        sleep(1);
        CGDisplayRestoreColorSyncSettings();
        printf("gamma: formula %d, ColorSync restored\n", e);
        return e ? 1 : 0;
    }
    CGDisplayModeRef cur = CGDisplayCopyDisplayMode(d);
    if (!cur) { printf("no current mode\n"); return 3; }
    show("current", cur);
    if (!strcmp(argv[1], "now")) return 0;
    const void *k[] = { kCGDisplayShowDuplicateLowResolutionModes }; const void *v[] = { kCFBooleanTrue };
    CFDictionaryRef opt = CFDictionaryCreate(NULL, k, v, 1, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CFArrayRef all = CGDisplayCopyAllDisplayModes(d, opt);
    if (!strcmp(argv[1], "list")) {
        for (CFIndex i = 0; all && i < CFArrayGetCount(all); i++) show("mode", (CGDisplayModeRef)CFArrayGetValueAtIndex(all, i));
        return 0;
    }
    if (!strcmp(argv[1], "mode") && argc > 4) {   /* mode W H HZ: closest refresh at W x H pixels, 1x, set permanently */
        size_t w = (size_t)atoi(argv[2]), h = (size_t)atoi(argv[3]); double hz = atof(argv[4]);
        CGDisplayModeRef pick = NULL;
        for (CFIndex i = 0; all && i < CFArrayGetCount(all); i++) {
            CGDisplayModeRef m = (CGDisplayModeRef)CFArrayGetValueAtIndex(all, i);
            if (CGDisplayModeGetPixelWidth(m) != w || CGDisplayModeGetPixelHeight(m) != h || CGDisplayModeGetWidth(m) != w) continue;
            if (!pick || fabs(CGDisplayModeGetRefreshRate(m) - hz) < fabs(CGDisplayModeGetRefreshRate(pick) - hz)) pick = m;
        }
        if (!pick) { printf("mode: no %zux%zu mode\n", w, h); return 1; }
        show("mode to", pick);
        CGDisplayConfigRef cfg; CGError e = CGBeginDisplayConfiguration(&cfg);
        if (!e) e = CGConfigureDisplayWithDisplayMode(cfg, d, pick, NULL);
        if (!e) e = CGCompleteDisplayConfiguration(cfg, kCGConfigurePermanently);
        sleep(2);
        CGDisplayModeRef now = CGDisplayCopyDisplayMode(d);
        if (now) { show("mode now", now); CGDisplayModeRelease(now); }
        printf("mode set: %d\n", e);
        return e ? 1 : 0;
    }
    if (strcmp(argv[1], "dsr") || argc < 3) return 2;
    CGDisplayModeRef best = NULL;
    size_t cw = CGDisplayModeGetPixelWidth(cur);
    for (CFIndex i = 0; all && i < CFArrayGetCount(all); i++) {
        CGDisplayModeRef m = (CGDisplayModeRef)CFArrayGetValueAtIndex(all, i);
        if (CGDisplayModeGetPixelWidth(m) > cw && (!best || CGDisplayModeGetPixelWidth(m) < CGDisplayModeGetPixelWidth(best))) best = m;
    }
    printf("modes: %ld\n", all ? (long)CFArrayGetCount(all) : 0L);
    if (!best) { printf("dsr: no mode above the current one (DSR modes not offered)\n"); return 1; }
    show("dsr to", best);
    CGError e = CGDisplaySetDisplayMode(d, best, NULL);
    printf("dsr set: %d\n", e);
    sleep((unsigned)atoi(argv[2]));
    CGDisplayModeRef now = CGDisplayCopyDisplayMode(d);
    int changed = now && CGDisplayModeGetPixelWidth(now) == CGDisplayModeGetPixelWidth(best);
    if (now) { show("dsr now", now); CGDisplayModeRelease(now); }
    printf("dsr %s\n", changed ? "APPLIED" : "NOT APPLIED (the driver refused the mode)");
    CGError e2 = CGDisplaySetDisplayMode(d, cur, NULL);
    printf("dsr back: %d\n", e2);
    return (e || e2 || !changed) ? 1 : 0;
}
