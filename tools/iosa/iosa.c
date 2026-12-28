/* tools/iosa/iosa.c (GPL-3.0-only): what IOSurface does with row pitches on this Mac, no GPU work.
 * The driver lays linear images out with 128-byte rows (NVGA_DRV_PITCH_ALIGN) and WindowServer's surfaces come with
 * 64-byte rows, so most of them go through the P3 copy (k1-results/perf-p3-20261212-152356). This prints the alignment
 * IOSurface hands to CoreAnimation (IOSurfaceGetPropertyAlignment / IOSurfaceAlignProperty), the pitch IOSurfaceCreate
 * picks for the shapes seen in that K1 without and with an explicit 128-aligned pitch, and whether IOSurface keeps it.
 * Build: clang -O1 -framework IOSurface -framework CoreFoundation tools/iosa/iosa.c -o iosa */
#include <IOSurface/IOSurface.h>
#include <CoreFoundation/CoreFoundation.h>
#include <stdio.h>

static void num(CFMutableDictionaryRef d, CFStringRef k, long v)
{
    CFNumberRef n = CFNumberCreate(NULL, kCFNumberLongType, &v);
    CFDictionarySetValue(d, k, n);
    CFRelease(n);
}

static long make(long w, long h, long bpr)
{
    CFMutableDictionaryRef d = CFDictionaryCreateMutable(NULL, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    num(d, kIOSurfaceWidth, w); num(d, kIOSurfaceHeight, h); num(d, kIOSurfaceBytesPerElement, 4);
    num(d, kIOSurfacePixelFormat, 'BGRA');
    if (bpr) num(d, kIOSurfaceBytesPerRow, bpr);
    IOSurfaceRef s = IOSurfaceCreate(d);
    CFRelease(d);
    if (!s) return -1;
    long r = (long)IOSurfaceGetBytesPerRow(s);
    CFRelease(s);
    return r;
}

int main(void)
{
    printf("IOSA alignment bytesPerRow %zu, planeBytesPerRow %zu, allocSize %zu, offset %zu\n",
           IOSurfaceGetPropertyAlignment(kIOSurfaceBytesPerRow), IOSurfaceGetPropertyAlignment(kIOSurfacePlaneBytesPerRow),
           IOSurfaceGetPropertyAlignment(kIOSurfaceAllocSize), IOSurfaceGetPropertyAlignment(kIOSurfaceOffset));
    static const long shapes[][2] = { { 44, 24 }, { 1904, 954 }, { 585, 371 }, { 141, 24 }, { 16, 33 }, { 1920, 1080 } };
    for (unsigned i = 0; i < sizeof shapes / sizeof *shapes; i++) {
        long w = shapes[i][0], h = shapes[i][1], tight = w * 4;
        long a = (long)IOSurfaceAlignProperty(kIOSurfaceBytesPerRow, (size_t)tight);
        long p128 = (tight + 127) & ~127L;
        printf("IOSA %4ldx%-4ld tight %5ld align-prop %5ld create %5ld create(128) %5ld -> %s\n", w, h, tight, a, make(w, h, 0),
               make(w, h, p128), make(w, h, p128) == p128 ? "kept" : "CHANGED");
    }
    return 0;
}
