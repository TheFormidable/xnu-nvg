/* Decodes Annex B clips (.264/.265) and IVF clips (AV1/VP9: av1C / vpcC built here, as an MP4 gives them) through VideoToolbox and compares every frame with FFmpeg's framemd5 (CLIP.md5).
 * vthw [--sw|--any] [--metal] [--pro] CLIP...   default: the hardware decoder is required; --sw: hardware disabled (the CPU control);
 *   --any: no decoder specification, as most apps (VideoToolbox picks by VTRating);
 *   --metal (or --auto): MTLCopyAllDevices() first, as an app does (NVGMetal registers the decoder: frontal/NVGMTLVideo.m);
 *   --pro: VTRegisterProfessionalVideoWorkflowVideoDecoders() first (K1 12-dic: our bundle stays at -12906 with it).
 * NVGVIDEO_PLUGIN=.../NVGVideoDecoder: register that decoder in this process first (NVGVideoDecoder_Register).
 * The callback gives decode order and the .md5 display order, so the frames are compared as a set. */
#import <Foundation/Foundation.h>
#import <VideoToolbox/VideoToolbox.h>
#import <Metal/Metal.h>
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
static uint32_t le32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
/* av1C = 0x81, profile/level, byte 2 (high_bitdepth 0x40, subsampling_x 0x08, subsampling_y 0x04: the corpus is 4:2:0), 0, then the
 * sequence header OBU of the first frame; vpcC = version 1, flags, profile, level, bitDepth << 4 | 4:2:0 colocated << 1, BT.709. */
static CMVideoFormatDescriptionRef ivf_format(const uint8_t *d, size_t n, int *nfr)
{
    if (n < 32 || memcmp(d, "DKIF", 4)) return NULL;
    uint32_t cc = le32(d + 8), w = d[12] | d[13] << 8, h = d[14] | d[15] << 8, av1 = cc == le32((const uint8_t *)"AV01"); NSString *key; NSMutableData *x;
    if (av1) {
        if (n < 44) return NULL;
        const uint8_t *f = d + 44; size_t fl = le32(d + 32), o = 0; if (fl > n - 44) return NULL;
        uint8_t hd[4] = { 0x81, 0, (uint8_t)((ten ? 0x40 : 0) | 0x0c), 0 }; x = [NSMutableData dataWithBytes:hd length:4];
        while (o < fl) {
            int type = f[o] >> 3 & 15, ext = f[o] >> 2 & 1, hs = 1 + ext; size_t sz = 0, l = 0; int sh = 0;
            if (!(f[o] >> 1 & 1)) return NULL;
            do { if (o + hs + l >= fl) return NULL; sz |= (size_t)(f[o + hs + l] & 0x7f) << sh; sh += 7; } while (f[o + hs + l++] & 0x80);
            if (type == 1) { [x appendBytes:f + o length:hs + l + sz]; break; }
            o += hs + l + sz;
        }
        if (x.length == 4) return NULL;
        key = @"av1C";
    } else if (cc == le32((const uint8_t *)"VP90")) {
        uint8_t v[12] = { 1, 0, 0, 0, (uint8_t)(ten ? 2 : 0), 10, (uint8_t)((ten ? 10 : 8) << 4 | 1 << 1), 1, 1, 1, 0, 0 };
        x = [NSMutableData dataWithBytes:v length:12]; key = @"vpcC";
    } else return NULL;
    CMVideoFormatDescriptionRef fd = NULL;
    NSDictionary *ext = @{ (id)kCMFormatDescriptionExtension_SampleDescriptionExtensionAtoms: @{ key: x } };
    if (CMVideoFormatDescriptionCreate(0, av1 ? 'av01' : 'vp09', w, h, (__bridge CFDictionaryRef)ext, &fd)) return NULL;
    *nfr = (int)le32(d + 24); return fd;
}
static int clip(const char *path, int sw)
{
    NSString *P = @(path); int hevc = [P hasSuffix:@".265"], ivf = [P hasSuffix:@".ivf"]; got = [NSMutableArray array]; errs = 0;
    NSData *D = [NSData dataWithContentsOfFile:P]; NSString *M = [NSString stringWithContentsOfFile:[[P stringByDeletingPathExtension] stringByAppendingString:@".md5"] encoding:4 error:0];
    if (!D || !M) { printf("%s: cannot read\n", path); return 1; }
    /* 10 bits from the .md5 itself: FFmpeg's frame size is w*h*3 for 4:2:0 at 10 bits (av1_globalmotion has no "10" in its name) */
    unsigned mw = 0, mh = 0; long fsz = 0;
    for (NSString *l in [M componentsSeparatedByString:@"\n"]) {
        if ([l hasPrefix:@"#dimensions"]) sscanf(l.UTF8String, "#dimensions %*d: %ux%u", &mw, &mh);
        else if (l.length && ![l hasPrefix:@"#"]) { NSArray *f = [l componentsSeparatedByString:@","]; if (f.count > 4) fsz = [f[4] longLongValue]; break; }
    }
    ten = mw && mh ? fsz >= (long)mw * mh * 3 : strstr(path, "main10") != NULL;
    NSMutableArray *want = [NSMutableArray array];
    for (NSString *l in [M componentsSeparatedByString:@"\n"]) if (l.length && ![l hasPrefix:@"#"]) [want addObject:[[l componentsSeparatedByString:@","].lastObject stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet]];
    static nvg_nal nl[65536]; size_t cnt = ivf ? 0 : nvg_annexb_split(D.bytes, D.length, nl, 65536);
    const uint8_t *ps[3] = { 0 }; size_t pn[3] = { 0 }; int np = hevc ? 3 : 2;
#define T(i) (hevc ? nl[i].data[0] >> 1 & 63 : nl[i].data[0] & 31)
    for (size_t i = 0; i < cnt; i++) { int k = T(i) - (hevc ? 32 : 7); if (k >= 0 && k < np && !ps[k]) { ps[k] = nl[i].data; pn[k] = nl[i].size; } }
    CMVideoFormatDescriptionRef fd = NULL; int nfr = 0;
    OSStatus s = ivf ? ((fd = ivf_format(D.bytes, D.length, &nfr)) ? 0 : -1) : hevc ? CMVideoFormatDescriptionCreateFromHEVCParameterSets(0, 3, ps, pn, 4, 0, &fd) : CMVideoFormatDescriptionCreateFromH264ParameterSets(0, 2, ps, pn, 4, &fd);
    if (s) { printf("%s: format description %d: FAIL\n", path, (int)s); return 1; }
    VTDecompressionSessionRef v = NULL; VTDecompressionOutputCallbackRecord r = { cb, 0 };
    NSDictionary *spec = sw == 1 ? @{ (id)kVTVideoDecoderSpecification_EnableHardwareAcceleratedVideoDecoder: @NO }
                       : sw == 2 ? @{} : @{ (id)kVTVideoDecoderSpecification_RequireHardwareAcceleratedVideoDecoder: @YES };
    s = VTDecompressionSessionCreate(0, fd, (__bridge CFDictionaryRef)spec, (__bridge CFDictionaryRef)@{ (id)kCVPixelBufferPixelFormatTypeKey: @(ten ? kCVPixelFormatType_420YpCbCr10BiPlanarVideoRange : kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange) }, &r, &v);
    if (s) { printf("%s: session %d%s: FAIL\n", path, (int)s, s == -12906 ? " (no hardware decoder offered)" : ""); return 1; }
    CFTypeRef hw = NULL; VTSessionCopyProperty(v, kVTDecompressionPropertyKey_UsingHardwareAcceleratedVideoDecoder, 0, &hw);
    NSMutableData *au = [NSMutableData data]; int have = 0; long pics = 0;
    for (size_t o = 32; ivf && o + 12 <= D.length; pics++) {           /* IVF: one sample per frame (a VP9 superframe stays whole) */
        const uint8_t *q = (const uint8_t *)D.bytes + o; size_t z = le32(q); if (z > D.length - o - 12) break;
        CMBlockBufferRef b; void *p = malloc(z); memcpy(p, q + 12, z);
        CMBlockBufferCreateWithMemoryBlock(0, p, z, kCFAllocatorMalloc, 0, 0, z, 0, &b);
        CMSampleBufferRef sb; CMSampleBufferCreateReady(0, b, fd, 1, 0, 0, 1, &z, &sb);
        s = VTDecompressionSessionDecodeFrame(v, sb, 0, NULL, 0); if (s && !errs++) first = s;
        CFRelease(sb); CFRelease(b); o += 12 + z;
    }
    (void)nfr;
    for (size_t i = 0; !ivf && i <= cnt; i++) {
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
    VTRegisterSupplementalVideoDecoderIfAvailable('vp09');   /* VideoToolbox offers no VP9 decoder until a process asks, as browsers do */
    const char *p = getenv("NVGVIDEO_PLUGIN");          /* register our decoder in this process */
    if (p) { void *h = dlopen(p, RTLD_NOW); OSStatus (*r)(void) = h ? dlsym(h, "NVGVideoDecoder_Register") : NULL; int e = r ? r() : -1;
             printf("plugin: register %d%s%s, hardware H.264 %d HEVC %d AV1 %d VP9 %d\n", e, r ? "" : " ", r ? "" : dlerror(), VTIsHardwareDecodeSupported('avc1'), VTIsHardwareDecodeSupported('hvc1'), VTIsHardwareDecodeSupported('av01'), VTIsHardwareDecodeSupported('vp09')); }
    for (; i < c && a[i][0] == '-'; i++) {
        if (!strcmp(a[i], "--sw")) sw = 1;
        else if (!strcmp(a[i], "--any")) sw = 2;     /* as most apps: no decoder specification, VideoToolbox picks by VTRating */
        else if (!strcmp(a[i], "--metal") || !strcmp(a[i], "--auto")) {   /* as an app: the Metal devices first; NVGMetal registers the decoder on a queue */
            NSArray *d = MTLCopyAllDevices(); int k = 0;
            while (k++ < 200 && !VTIsHardwareDecodeSupported('avc1')) usleep(10000);
            printf("metal: %lu device(s) %s, hardware H.264 %d HEVC %d AV1 %d VP9 %d\n", (unsigned long)d.count, d.count ? [[d[0] name] UTF8String] : "",
                   VTIsHardwareDecodeSupported('avc1'), VTIsHardwareDecodeSupported('hvc1'), VTIsHardwareDecodeSupported('av01'), VTIsHardwareDecodeSupported('vp09'));
        }
        else if (!strcmp(a[i], "--pro")) { VTRegisterProfessionalVideoWorkflowVideoDecoders(); printf("pro video workflow decoders registered\n"); }
        else { printf("unknown option %s\n", a[i]); return 2; }
    }
    for (; i < c; i++) @autoreleasepool { f += clip(a[i], sw); }
    return f != 0;
}
