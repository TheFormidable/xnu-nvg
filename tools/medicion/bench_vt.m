// SPDX-License-Identifier: GPL-3.0-only
// bench_vt: coste por llamada del escalador de VideoToolbox (VTPixelTransferSession, el que usan Fotos y Vista Previa),
// que en este Mac corre sobre NVGMetal. La primera llamada incluye crear sus funciones y pipelines; el resto mide el
// coste del driver por llamada. Comprueba además que la imagen escalada conserva el color de la fuente.
// uso: bench_vt [anchoO altoO anchoD altoD [iteraciones]]     (por defecto 4032 3024 1024 768 40)
#import <Foundation/Foundation.h>
#import <VideoToolbox/VideoToolbox.h>
#import <CoreVideo/CoreVideo.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

static double ms(void) { return clock_gettime_nsec_np(CLOCK_UPTIME_RAW) / 1e6; }
static CVPixelBufferRef make(int w, int h, uint32_t bgra)
{
    NSDictionary *a = @{ (id)kCVPixelBufferIOSurfacePropertiesKey: @{}, (id)kCVPixelBufferMetalCompatibilityKey: @YES };
    CVPixelBufferRef p = NULL;
    if (CVPixelBufferCreate(NULL, (size_t)w, (size_t)h, kCVPixelFormatType_32BGRA, (__bridge CFDictionaryRef)a, &p)) return NULL;
    CVPixelBufferLockBaseAddress(p, 0);
    uint8_t *base = CVPixelBufferGetBaseAddress(p); size_t bpr = CVPixelBufferGetBytesPerRow(p);
    for (int y = 0; y < h; y++) { uint32_t *r = (uint32_t *)(base + (size_t)y * bpr); for (int x = 0; x < w; x++) r[x] = bgra; }
    CVPixelBufferUnlockBaseAddress(p, 0);
    return p;
}
int main(int argc, char **argv)
{
    @autoreleasepool {
        int sw = 4032, sh = 3024, dw = 1024, dh = 768, it = 40;
        if (argc >= 5) { sw = atoi(argv[1]); sh = atoi(argv[2]); dw = atoi(argv[3]); dh = atoi(argv[4]); }
        if (argc >= 6) it = atoi(argv[5]);
        const uint32_t color = 0xff2060c0u;
        CVPixelBufferRef src = make(sw, sh, color), dst = make(dw, dh, 0);
        if (!src || !dst) { printf("bench_vt: no hay CVPixelBuffer\n"); return 2; }
        VTPixelTransferSessionRef s = NULL;
        if (VTPixelTransferSessionCreate(NULL, &s)) { printf("bench_vt: no hay sesión\n"); return 2; }
        double first = 0, sum = 0, worst = 0;
        for (int i = 0; i < it; i++) {
            double t = ms();
            OSStatus st = VTPixelTransferSessionTransferImage(s, src, dst);
            double e = ms() - t;
            if (st) { printf("FAIL: VTPixelTransferSessionTransferImage %d\n", (int)st); return 1; }
            if (!i) first = e; else { sum += e; if (e > worst) worst = e; }
        }
        CVPixelBufferLockBaseAddress(dst, kCVPixelBufferLock_ReadOnly);
        const uint8_t *p = CVPixelBufferGetBaseAddress(dst) + (size_t)(dh / 2) * CVPixelBufferGetBytesPerRow(dst) + (size_t)(dw / 2) * 4;
        const uint32_t got = (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
        CVPixelBufferUnlockBaseAddress(dst, kCVPixelBufferLock_ReadOnly);
        int ok = 1;
        for (int k = 0; k < 3; k++) { int a = (int)(got >> (8 * k) & 255), b = (int)(color >> (8 * k) & 255); if (abs(a - b) > 2) ok = 0; }
        printf("%dx%d -> %dx%d: primera %.2f ms, resto media %.2f ms (peor %.2f) en %d llamadas; centro 0x%08x (esperado 0x%08x)\n",
               sw, sh, dw, dh, first, it > 1 ? sum / (it - 1) : 0, worst, it, got, color);
        printf("BENCH_VT %s\n", ok ? "PASS" : "FAIL");
        VTPixelTransferSessionInvalidate(s); CFRelease(s); CVPixelBufferRelease(src); CVPixelBufferRelease(dst);
        return !ok;
    }
}
