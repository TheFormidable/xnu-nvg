// Sonda: callbacks de VTDecompressionSession tras N muestras H.264, sin Finish/WaitForAsynchronousFrames.
// uso: NVGVIDEO_PLUGIN=... sonda [--sw] CLIP.264  -> para N=1,5,20 y banderas 0/Async
#import <Foundation/Foundation.h>
#import <VideoToolbox/VideoToolbox.h>
#include <dlfcn.h>
#include <stdatomic.h>
#include "nvg_nal.h"
static atomic_int ncb, nerr; static OSStatus firste;
static void cb(void *r, void *f, OSStatus s, VTDecodeInfoFlags i, CVImageBufferRef im, CMTime t, CMTime d)
{ if (s || !im) { if (!atomic_fetch_add(&nerr, 1)) firste = s; } else atomic_fetch_add(&ncb, 1); }
static nvg_nal nl[200000];
int main(int c, char **a)
{
    setvbuf(stdout, 0, _IOLBF, 0); int sw = 0, i = 1;
    const char *p = getenv("NVGVIDEO_PLUGIN");
    if (p) { void *h = dlopen(p, RTLD_NOW); OSStatus (*r)(void) = h ? dlsym(h, "NVGVideoDecoder_Register") : NULL; printf("plugin %s register %d\n", p, r ? (int)r() : -1); }
    if (i < c && !strcmp(a[i], "--sw")) { sw = 1; i++; }
    NSData *D = [NSData dataWithContentsOfFile:@(a[i])]; if (!D) return 2;
    NSData *Dc = [D subdataWithRange:NSMakeRange(0, MIN(D.length, (NSUInteger)6000000))];
    size_t cnt = nvg_annexb_split(Dc.bytes, Dc.length, nl, 200000);
    const uint8_t *ps[2] = {0}; size_t pn[2] = {0};
    for (size_t k = 0; k < cnt; k++) { int t = (nl[k].data[0] & 31) - 7; if (t >= 0 && t < 2 && !ps[t]) { ps[t] = nl[k].data; pn[t] = nl[k].size; } }
    CMVideoFormatDescriptionRef fd = NULL;
    if (CMVideoFormatDescriptionCreateFromH264ParameterSets(0, 2, ps, pn, 4, &fd)) { printf("fd FAIL\n"); return 1; }
    CMVideoDimensions dm = CMVideoFormatDescriptionGetDimensions(fd);
    // access units (start at a VCL NAL with first_mb_in_slice==0) + slice types of their first slice
    NSMutableArray *aus = [NSMutableArray array]; NSMutableData *au = nil; int nb = 0;
    for (size_t k = 0; k <= cnt; k++) {
        int t = k < cnt ? nl[k].data[0] & 31 : -1, vcl = t == 1 || t == 5;
        if (au && (k == cnt || (vcl && (nl[k].data[1] & 0x80)))) { [aus addObject:au]; au = nil; if (aus.count >= 40) break; }
        if (vcl) { if (!au) { au = [NSMutableData data];
                       // slice_type ue(v) after first_mb ue(v)=0 ('1' bit): read from byte 1
                       uint32_t v = nl[k].data[1] << 24 | nl[k].data[2] << 16 | nl[k].data[3] << 8 | nl[k].data[4]; v <<= 1; int z = 0; while (!(v & 0x80000000u) && z < 30) { z++; v <<= 1; }
                       uint32_t st = ((v >> (31 - z)) & ((1u << z) - 1)) + (1u << z) - 1; if (z == 0) st = 0; else st = ((v << 1) >> (32 - z)) + (1u << z) - 1; if (st % 5 == 1) nb++; }
                   uint32_t L = htonl((uint32_t)nl[k].size); [au appendBytes:&L length:4]; [au appendBytes:nl[k].data length:nl[k].size]; }
    }
    printf("clip %dx%d, %lu muestras leidas, B en las primeras: %d\n", dm.width, dm.height, (unsigned long)aus.count, nb);
    int Ns[3] = {1, 5, 20};
    for (int fl = 0; fl < 2; fl++) for (int q = 0; q < 3; q++) @autoreleasepool {
        int N = Ns[q]; atomic_store(&ncb, 0); atomic_store(&nerr, 0); firste = 0;
        VTDecompressionSessionRef v = NULL; VTDecompressionOutputCallbackRecord r = { cb, 0 };
        NSDictionary *spec = sw ? @{ (id)kVTVideoDecoderSpecification_EnableHardwareAcceleratedVideoDecoder: @NO } : @{ (id)kVTVideoDecoderSpecification_RequireHardwareAcceleratedVideoDecoder: @YES };
        OSStatus s = VTDecompressionSessionCreate(0, fd, (__bridge CFDictionaryRef)spec, (__bridge CFDictionaryRef)@{ (id)kCVPixelBufferPixelFormatTypeKey: @(kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange) }, &r, &v);
        if (s) { printf("session %d FAIL\n", (int)s); return 1; }
        CFTypeRef hw = NULL; VTSessionCopyProperty(v, kVTDecompressionPropertyKey_UsingHardwareAcceleratedVideoDecoder, 0, &hw);
        VTDecodeFrameFlags f = fl ? kVTDecodeFrame_EnableAsynchronousDecompression : 0; int derr = 0; NSMutableString *trail = [NSMutableString string];
        for (int k = 0; k < N; k++) {
            NSData *x = aus[k]; CMBlockBufferRef b; void *m = malloc(x.length); memcpy(m, x.bytes, x.length);
            CMBlockBufferCreateWithMemoryBlock(0, m, x.length, kCFAllocatorMalloc, 0, 0, x.length, 0, &b);
            size_t z = x.length; CMSampleBufferRef sb; CMSampleBufferCreateReady(0, b, fd, 1, 0, 0, 1, &z, &sb);
            VTDecodeInfoFlags inf = 0; if (VTDecompressionSessionDecodeFrame(v, sb, f, NULL, &inf)) derr++;
            CFRelease(sb); CFRelease(b);
            if (N == 20) [trail appendFormat:@"%d ", atomic_load(&ncb)];
        }
        int c0 = atomic_load(&ncb); usleep(500000); int c1 = atomic_load(&ncb);
        printf("%s hw=%s N=%2d: callbacks al volver %d, tras 0.5 s %d, errores cb %d (primero %d), DecodeFrame err %d%s%s\n", fl ? "Async" : "0    ", hw == kCFBooleanTrue ? "si" : "no", N, c0, c1, atomic_load(&nerr), (int)firste, derr, N == 20 ? "  tras cada muestra: " : "", N == 20 ? trail.UTF8String : "");
        VTDecompressionSessionInvalidate(v); CFRelease(v);
    }
    return 0;
}
