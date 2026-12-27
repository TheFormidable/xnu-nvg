// SPDX-License-Identifier: GPL-3.0-only
// tools/pruebas/modos.c (hdmi.sh): the main display's current mode and every mode CoreGraphics offers. Read only.
// "modos probar" (tools/prueba/curioso.sh): switches to every refresh rate of the current size and of 1280x720, then
// back. The change lasts only while this program runs: macOS restores the mode if it is killed.
#include <ApplicationServices/ApplicationServices.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static int igual(CGDisplayModeRef a, CGDisplayModeRef b)
{
    return a && b && CGDisplayModeGetPixelWidth(a) == CGDisplayModeGetPixelWidth(b) &&
        CGDisplayModeGetPixelHeight(a) == CGDisplayModeGetPixelHeight(b) &&
        (int)(CGDisplayModeGetRefreshRate(a) + .5) == (int)(CGDisplayModeGetRefreshRate(b) + .5);
}
static int poner(CGDirectDisplayID d, CGDisplayModeRef m)
{
    CGError e = CGDisplaySetDisplayMode(d, m, NULL);
    sleep(3);
    CGDisplayModeRef now = CGDisplayCopyDisplayMode(d);
    int ok = e == kCGErrorSuccess && igual(now, m);
    printf("%s %zux%zu @%.0f%s\n", ok ? "bien" : "mal", CGDisplayModeGetPixelWidth(m), CGDisplayModeGetPixelHeight(m),
           CGDisplayModeGetRefreshRate(m), ok ? "" : " (no se puso)");
    fflush(stdout);
    if (now) CGDisplayModeRelease(now);
    return ok;
}
static int probar(CGDirectDisplayID d, CGDisplayModeRef cur, CFArrayRef a)
{
    int n = 0, mal = 0;
    for (CFIndex i = 0; i < CFArrayGetCount(a) && n < 8; i++) {
        CGDisplayModeRef m = (CGDisplayModeRef)CFArrayGetValueAtIndex(a, i);
        size_t w = CGDisplayModeGetPixelWidth(m), h = CGDisplayModeGetPixelHeight(m);
        if (igual(m, cur) || !CGDisplayModeIsUsableForDesktopGUI(m)) continue;
        if (!(w == CGDisplayModeGetPixelWidth(cur) && h == CGDisplayModeGetPixelHeight(cur)) && !(w == 1280 && h == 720)) continue;
        int visto = 0;
        for (CFIndex j = 0; j < i; j++) visto |= igual(m, (CGDisplayModeRef)CFArrayGetValueAtIndex(a, j));
        if (visto) continue;
        n++;
        mal += !poner(d, m);
    }
    int vuelve = poner(d, cur);
    if (!n) { printf("SKIP no hay otros modos que probar\n"); return 2; }
    if (mal || !vuelve) { printf("FAIL %d de %d modos no se pusieron%s\n", mal, n, vuelve ? "" : "; no volvió el inicial"); return 1; }
    printf("PASS %d modos y vuelta a %zux%zu @%.0f\n", n, CGDisplayModeGetPixelWidth(cur), CGDisplayModeGetPixelHeight(cur),
           CGDisplayModeGetRefreshRate(cur));
    return 0;
}
int main(int argc, char **argv)
{
    CGDirectDisplayID d = CGMainDisplayID();
    const void *k[] = { kCGDisplayShowDuplicateLowResolutionModes }, *v[] = { kCFBooleanTrue };
    CFDictionaryRef o = CFDictionaryCreate(NULL, k, v, 1, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CFArrayRef a = CGDisplayCopyAllDisplayModes(d, o);
    CGDisplayModeRef cur = CGDisplayCopyDisplayMode(d);
    if (!cur || !a) { printf("current none\n"); return 1; }
    if (argc > 1 && !strcmp(argv[1], "probar")) return probar(d, cur, a);
    printf("current %zux%zu @%.2f\n", CGDisplayModeGetPixelWidth(cur), CGDisplayModeGetPixelHeight(cur), CGDisplayModeGetRefreshRate(cur));
    for (CFIndex i = 0; i < CFArrayGetCount(a); i++) {
        CGDisplayModeRef m = (CGDisplayModeRef)CFArrayGetValueAtIndex(a, i);
        printf("mode %zux%zu @%.2f\n", CGDisplayModeGetPixelWidth(m), CGDisplayModeGetPixelHeight(m), CGDisplayModeGetRefreshRate(m));
    }
    return 0;
}
