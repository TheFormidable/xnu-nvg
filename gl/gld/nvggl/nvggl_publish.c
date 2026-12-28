/* SPDX-License-Identifier: GPL-3.0-only
 * nvggl_publish apple|nvgl: choose NVGAccelerator's OpenGL bundle (root), then print what it publishes. The same
 * property nvga_ctl publish sets ({"nvga-gl": key}, NVGA's closed list), without nvga_ctl's NVIDIA headers, so the
 * NVGGL K1 run (k1_nvggl.sh) builds alone. No argument: print only. Exit 0 when IOGLBundleName names the choice. */
#include <stdio.h>
#include <string.h>
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>

static void str(io_service_t s, const char *k, char *out, size_t n)
{
    CFStringRef key = CFStringCreateWithCString(NULL, k, kCFStringEncodingUTF8);
    CFTypeRef v = IORegistryEntryCreateCFProperty(s, key, NULL, 0);
    out[0] = 0;
    if (v && CFGetTypeID(v) == CFStringGetTypeID())
        CFStringGetCString(v, out, (CFIndex) n, kCFStringEncodingUTF8);
    if (v)
        CFRelease(v);
    CFRelease(key);
}

int main(int argc, char **argv)
{
    const char *want = argc > 1 ? argv[1] : NULL;
    if (want && strcmp(want, "apple") && strcmp(want, "nvgl")) {
        fprintf(stderr, "usage: nvggl_publish [apple|nvgl]\n");
        return 2;
    }
    io_service_t s = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("NVGAccelerator"));
    if (!s) {
        printf("NVGGL_PUBLISH FAIL NVGAccelerator absent\n");
        return 1;
    }
    kern_return_t kr = KERN_SUCCESS;
    if (want) {
        CFStringRef v = CFStringCreateWithCString(NULL, want, kCFStringEncodingUTF8);
        kr = IORegistryEntrySetCFProperty(s, CFSTR("nvga-gl"), v);
        CFRelease(v);
    }
    char key[32], gl[256];
    str(s, "nvga-gl", key, sizeof key);
    str(s, "IOGLBundleName", gl, sizeof gl);
    IOObjectRelease(s);
    const char *name = !strcmp(key, "nvgl") ? "../../../Library/GPUBundles/NVGGL" : "AppleMetalOpenGLRenderer";
    int ok = kr == KERN_SUCCESS && (!want || !strcmp(key, want)) && !strcmp(gl, name);
    printf("NVGGL_PUBLISH %s set 0x%x%s, nvga-gl \"%s\", IOGLBundleName \"%s\"%s\n", ok ? "PASS" : "FAIL", kr,
           kr == kIOReturnNotPrivileged ? " (sudo)" : kr == kIOReturnBadArgument ? " (NVGA without nvgl: < 0.6.31?)" : "",
           key, gl, gl[0] ? "" : " (Metal not armed: nvga_ctl metal on)");
    return !ok;
}
