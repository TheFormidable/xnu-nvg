// SPDX-License-Identifier: GPL-3.0-only
// tools/pruebas/modos.c (hdmi.sh): the main display's current mode and every mode CoreGraphics offers. Read only.
#include <ApplicationServices/ApplicationServices.h>
#include <stdio.h>
int main(void)
{
    CGDirectDisplayID d = CGMainDisplayID();
    const void *k[] = { kCGDisplayShowDuplicateLowResolutionModes }, *v[] = { kCFBooleanTrue };
    CFDictionaryRef o = CFDictionaryCreate(NULL, k, v, 1, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CFArrayRef a = CGDisplayCopyAllDisplayModes(d, o);
    CGDisplayModeRef cur = CGDisplayCopyDisplayMode(d);
    if (!cur || !a) { printf("current none\n"); return 1; }
    printf("current %zux%zu @%.2f\n", CGDisplayModeGetPixelWidth(cur), CGDisplayModeGetPixelHeight(cur), CGDisplayModeGetRefreshRate(cur));
    for (CFIndex i = 0; i < CFArrayGetCount(a); i++) {
        CGDisplayModeRef m = (CGDisplayModeRef)CFArrayGetValueAtIndex(a, i);
        printf("mode %zux%zu @%.2f\n", CGDisplayModeGetPixelWidth(m), CGDisplayModeGetPixelHeight(m), CGDisplayModeGetRefreshRate(m));
    }
    return 0;
}
