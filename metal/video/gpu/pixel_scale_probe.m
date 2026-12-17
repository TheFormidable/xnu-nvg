/* C-172: VTPixelTransferSession scaling 420v (NV12) to half its size between IOSurface-backed buffers, 10 frames a size,
 * both planes checked on the CPU. RUNS ON THE GPU: VideoToolbox scales with Metal (NVGMetal). Green lines are rows or
 * columns whose chroma came out 0 (or luma 0): counted as "croma mal" / "luma mal". Exit status 0 only if every frame
 * of every size is right. Falta K1: no GPU in the cloud.
 * cc -fobjc-arc -framework Foundation -framework VideoToolbox -framework CoreMedia -framework CoreVideo pixel_scale_probe.m */
#import <Foundation/Foundation.h>
#import <VideoToolbox/VideoToolbox.h>
#include <stdlib.h>

/* a horizontal ramp in luma (16..216) and flat chroma (128): a half-size copy keeps both within a few codes */
static int want_y(int x, int w) { return 16 + (int)((long)x * 200 / w); }

int main(void)
{
    @autoreleasepool {
        const int sz[4][2] = { { 640, 360 }, { 1280, 720 }, { 1920, 1080 }, { 3840, 2160 } };
        int total_bad = 0;
        for (int z = 0; z < 4; z++) {
            const int W = sz[z][0], H = sz[z][1], w = W / 2, h = H / 2;
            VTPixelTransferSessionRef t = NULL;
            if (VTPixelTransferSessionCreate(NULL, &t) != noErr) { printf("no session\n"); return 2; }
            NSDictionary *A = @{ (id)kCVPixelBufferIOSurfacePropertiesKey : @{} };
            CVPixelBufferRef s = NULL, d = NULL;
            CVPixelBufferCreate(NULL, W, H, '420v', (__bridge CFDictionaryRef)A, &s);
            CVPixelBufferCreate(NULL, w, h, '420v', (__bridge CFDictionaryRef)A, &d);
            if (!s || !d) { printf("%dx%d: no buffers\n", W, H); return 2; }
            int bad = 0;
            for (int f = 0; f < 10; f++) {
                CVPixelBufferLockBaseAddress(s, 0);
                for (int p = 0; p < 2; p++) {
                    uint8_t *b = CVPixelBufferGetBaseAddressOfPlane(s, p);
                    size_t r = CVPixelBufferGetBytesPerRowOfPlane(s, p);
                    for (int y = 0; y < H >> p; y++)
                        for (int x = 0; x < W; x++) b[y * r + x] = p ? 128 : (uint8_t)want_y(x, W);
                }
                CVPixelBufferUnlockBaseAddress(s, 0);
                OSStatus e = VTPixelTransferSessionTransferImage(t, s, d);
                long n[2] = { 0, 0 };
                CVPixelBufferLockBaseAddress(d, kCVPixelBufferLock_ReadOnly);
                for (int p = 0; p < 2; p++) {
                    const uint8_t *b = CVPixelBufferGetBaseAddressOfPlane(d, p);
                    size_t r = CVPixelBufferGetBytesPerRowOfPlane(d, p);
                    for (int y = 0; y < h >> p; y++)
                        for (int x = 0; x < w; x++) {
                            const int v = b[y * r + x];
                            const int want = p ? 128 : want_y(2 * x, W);
                            if (abs(v - want) > (p ? 4 : 6)) n[p]++;
                        }
                }
                CVPixelBufferUnlockBaseAddress(d, kCVPixelBufferLock_ReadOnly);
                if (e || n[0] || n[1]) {
                    bad++;
                    if (bad < 3) printf("%dx%d -> %dx%d f%d e=%d luma mal %ld croma mal %ld\n", W, H, w, h, f, (int)e, n[0], n[1]);
                }
            }
            printf("%dx%d -> %dx%d: %d de 10 mal\n", W, H, w, h, bad);
            total_bad += bad;
            CVPixelBufferRelease(s); CVPixelBufferRelease(d);
            VTPixelTransferSessionInvalidate(t); CFRelease(t);
        }
        return total_bad ? 1 : 0;
    }
}
