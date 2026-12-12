/* Decodes Annex B clips (.264/.265) through VideoToolbox and compares every frame with FFmpeg's framemd5 (CLIP.md5).
 * vthw [--sw] [--pro] CLIP...   default: the hardware decoder is required; --sw: hardware disabled (the CPU control);
 *   --pro: VTRegisterProfessionalVideoWorkflowVideoDecoders() first (K1 12-dic: our bundle stays at -12906 with it).
 *   --any: no requirement, VideoToolbox chooses (a stream our decoder leaves must still decode, on the CPU);
 *   --auto (or --metal): make the Metal device and wait until NVGMetal has registered its decoder in this process (NVGMTLVideo.m).
 * NVGVIDEO_PLUGIN=.../NVGVideoDecoder: register that decoder in this process first (NVGVideoDecoder_Register).
 * The callback gives decode order and the .md5 display order, so the frames are compared as a set. */
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <VideoToolbox/VideoToolbox.h>
#include <dlfcn.h>
#include "nvg_md5.h"
#include "nvg_nal.h"
static NSMutableArray *got; static int errs, ten; static OSStatus first;
static void cb(void *r, void *f, OSStatus s, VTDecodeInfoFlags i, CVImageBufferRef im, CMTime t, CMTime d)
{
    @synchronized(got) {
        if (s || !im) { if (!errs++) first = s; return; }
        CVPixelBufferLockBaseAddress(im, 1);
        size_t w = CVPixelBufferGetWidth(im), h = CVPixelBufferGetHeight(im), b = ten ? 2 : 1, cw = (w + 1) / 2, ch = (h + 1) / 2;
        uint8_t *y = CVPixelBufferGetBaseAddressOfPlane(im, 0), *u = CVPixelBufferGetBaseAddressOfPlane(im, 1);
        size_t sy = CVPixelBufferGetBytesPerRowOfPlane(im, 0), su = CVPixelBufferGetBytesPerRowOfPlane(im, 1);
        uint8_t *row = malloc(w * 2 + 16); nvg_md5 m; nvg_md5_init(&m);
#define PUT(src, n) do { for (size_t x = 0; x < (n); x++) { if (b == 1) row[x] = (src)[0]; else { unsigned v = ((src)[0] | (src)[1] << 8) >> 6; row[2 * x] = v; row[2 * x + 1] = v >> 8; } } nvg_md5_add(&m, row, (n) * b); } while (0)
        for (size_t k = 0; k < h; k++) PUT(y + k * sy + x * b, w);
        for (int c = 0; c < 2; c++) for (size_t k = 0; k < ch; k++) PUT(u + k * su + (2 * x + c) * b, cw);
        char o[33]; nvg_md5_hex(&m, o); [got addObject:@(o)]; free(row); CVPixelBufferUnlockBaseAddress(im, 1);
    }
}
static int clip(const char *path, int sw)
{
    NSString *P = @(path); int hevc = [P hasSuffix:@".265"]; ten = strstr(path, "main10") != NULL; got = [NSMutableArray array]; errs = 0;
    NSData *D = [NSData dataWithContentsOfFile:P]; NSString *M = [NSString stringWithContentsOfFile:[[P stringByDeletingPathExtension] stringByAppendingString:@".md5"] encoding:4 error:0];
    if (!D || !M) { printf("%s: cannot read\n", path); return 1; }
    NSMutableArray *want = [NSMutableArray array];
    for (NSString *l in [M componentsSeparatedByString:@"\n"]) if (l.length && ![l hasPrefix:@"#"]) [want addObject:[[l componentsSeparatedByString:@","].lastObject stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet]];
    static nvg_nal nl[65536]; size_t cnt = nvg_annexb_split(D.bytes, D.length, nl, 65536);
    const uint8_t *ps[3] = { 0 }; size_t pn[3] = { 0 }; int np = hevc ? 3 : 2;
#define T(i) (hevc ? nl[i].data[0] >> 1 & 63 : nl[i].data[0] & 31)
    for (size_t i = 0; i < cnt; i++) { int k = T(i) - (hevc ? 32 : 7); if (k >= 0 && k < np && !ps[k]) { ps[k] = nl[i].data; pn[k] = nl[i].size; } }
    CMVideoFormatDescriptionRef fd = NULL;
    OSStatus s = hevc ? CMVideoFormatDescriptionCreateFromHEVCParameterSets(0, 3, ps, pn, 4, 0, &fd) : CMVideoFormatDescriptionCreateFromH264ParameterSets(0, 2, ps, pn, 4, &fd);
    if (s) { printf("%s: format description %d: FAIL\n", path, (int)s); return 1; }
    VTDecompressionSessionRef v = NULL; VTDecompressionOutputCallbackRecord r = { cb, 0 };
    NSDictionary *spec = sw == 2 ? @{} : sw ? @{ (id)kVTVideoDecoderSpecification_EnableHardwareAcceleratedVideoDecoder: @NO } : @{ (id)kVTVideoDecoderSpecification_RequireHardwareAcceleratedVideoDecoder: @YES };
    s = VTDecompressionSessionCreate(0, fd, (__bridge CFDictionaryRef)spec, (__bridge CFDictionaryRef)@{ (id)kCVPixelBufferPixelFormatTypeKey: @(ten ? kCVPixelFormatType_420YpCbCr10BiPlanarVideoRange : kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange) }, &r, &v);
    if (s) { printf("%s: session %d%s: FAIL\n", path, (int)s, s == -12906 ? " (no hardware decoder offered)" : ""); return 1; }
    CFTypeRef hw = NULL; VTSessionCopyProperty(v, kVTDecompressionPropertyKey_UsingHardwareAcceleratedVideoDecoder, 0, &hw);
    NSMutableData *au = [NSMutableData data]; int have = 0; long pics = 0;
    for (size_t i = 0; i <= cnt; i++) {
        int t = i < cnt ? T(i) : -1, vcl = i < cnt && (hevc ? t < 32 : t == 1 || t == 5);
        if (have && (i == cnt || (vcl && (nl[i].data[hevc ? 2 : 1] & 0x80)))) {
            CMBlockBufferRef b; void *p = malloc(au.length); memcpy(p, au.bytes, au.length);
            CMBlockBufferCreateWithMemoryBlock(0, p, au.length, kCFAllocatorMalloc, 0, 0, au.length, 0, &b);
            CMSampleBufferRef sb; size_t z = au.length; CMSampleBufferCreateReady(0, b, fd, 1, 0, 0, 1, &z, &sb);
            s = VTDecompressionSessionDecodeFrame(v, sb, 0, NULL, 0); if (s && !errs++) first = s;
            CFRelease(sb); CFRelease(b); au = [NSMutableData data]; have = 0; pics++;
        }
        if (vcl) { uint32_t L = htonl((uint32_t)nl[i].size); [au appendBytes:&L length:4]; [au appendBytes:nl[i].data length:nl[i].size]; have = 1; }
    }
    VTDecompressionSessionFinishDelayedFrames(v); VTDecompressionSessionWaitForAsynchronousFrames(v); VTDecompressionSessionInvalidate(v); CFRelease(v);
    NSCountedSet *w = [NSCountedSet setWithArray:want]; int bad = 0; for (NSString *g in got) { if ([w countForObject:g]) [w removeObject:g]; else bad++; }
    int ok = !errs && !bad && got.count == want.count;
    printf("%s: hardware %s, %ld pictures, %lu frames, %lu expected, %d md5 mismatches, %d errors", path, hw == kCFBooleanTrue ? "yes" : "no", pics, (unsigned long)got.count, (unsigned long)want.count, bad, errs);
    if (errs) printf(" (first %d)", (int)first); printf(": %s\n", ok ? "PASS" : "FAIL"); return !ok;
}
int main(int c, char **a)
{
    setvbuf(stdout, 0, _IOLBF, 0); int sw = 0, f = 0, i = 1;
    const char *p = getenv("NVGVIDEO_PLUGIN");          /* register our decoder in this process */
    if (p) { void *h = dlopen(p, RTLD_NOW); OSStatus (*r)(void) = h ? dlsym(h, "NVGVideoDecoder_Register") : NULL; int e = r ? r() : -1;
             printf("plugin: register %d%s%s, hardware H.264 %d HEVC %d\n", e, r ? "" : " ", r ? "" : dlerror(), VTIsHardwareDecodeSupported('avc1'), VTIsHardwareDecodeSupported('hvc1')); }
    for (; i < c && a[i][0] == '-'; i++) {
        if (!strcmp(a[i], "--sw")) sw = 1;
        else if (!strcmp(a[i], "--any")) sw = 2;
        else if (!strcmp(a[i], "--auto") || !strcmp(a[i], "--metal")) {
            id<MTLDevice> d = MTLCreateSystemDefaultDevice(); int ms = 0;
            while (!VTIsHardwareDecodeSupported('avc1') && ms < 5000) { usleep(50000); ms += 50; }
            printf("auto: %s, hardware H.264 %d HEVC %d after %d ms\n", d.name.UTF8String, VTIsHardwareDecodeSupported('avc1'), VTIsHardwareDecodeSupported('hvc1'), ms);
        }
        else if (!strcmp(a[i], "--pro")) { VTRegisterProfessionalVideoWorkflowVideoDecoders(); printf("pro video workflow decoders registered\n"); }
        else { printf("unknown option %s\n", a[i]); return 2; }
    }
    for (; i < c; i++) @autoreleasepool { f += clip(a[i], sw); }
    return f != 0;
}
