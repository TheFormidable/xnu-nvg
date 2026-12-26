/* SPDX-License-Identifier: GPL-3.0-only
 * vtref: decodes the video track of a movie (MP4/MOV: AVAssetReader gives the compressed samples) through VideoToolbox and
 * writes FFmpeg-style framemd5 lines in display order, so that any movie gets an oracle on a Mac without FFmpeg.
 *   vtref [--sw|--hw] [--frames N] MOVIE OUT.md5
 *   --sw: Apple's decoder on the CPU (hardware disabled), the oracle; --hw: a hardware decoder required (ours, once registered:
 *   NVGVIDEO_PLUGIN=.../NVGVideoDecoder as in vthw). Default: whatever VideoToolbox picks.
 * Then: nvgvideo_gpu CLIP.264 with CLIP.md5 = OUT.md5 compares our decoder on the GPU, frame by frame (display order).
 * Frames are hashed as FFmpeg's yuv420p / yuv420p10le framemd5 (Y, then U, then V). */
#import <AVFoundation/AVFoundation.h>
#import <VideoToolbox/VideoToolbox.h>
#include <dlfcn.h>
#include "nvg_md5.h"

@interface Frame : NSObject
@property CMTime pts; @property NSString *md5; @property size_t size;
@end
@implementation Frame
@end

static NSMutableArray *got; static int errs, ten; static OSStatus first;
static void cb(void *r, void *f, OSStatus s, VTDecodeInfoFlags i, CVImageBufferRef im, CMTime t, CMTime d)
{
    (void)r; (void)f; (void)i; (void)d;
    @synchronized(got) {
        if (s || !im) { if (!errs++) first = s; return; }
        CVPixelBufferLockBaseAddress(im, kCVPixelBufferLock_ReadOnly);
        size_t w = CVPixelBufferGetWidth(im), h = CVPixelBufferGetHeight(im), b = ten ? 2 : 1, cw = (w + 1) / 2, ch = (h + 1) / 2;
        uint8_t *y = CVPixelBufferGetBaseAddressOfPlane(im, 0), *u = CVPixelBufferGetBaseAddressOfPlane(im, 1);
        size_t sy = CVPixelBufferGetBytesPerRowOfPlane(im, 0), su = CVPixelBufferGetBytesPerRowOfPlane(im, 1);
        uint8_t *row = malloc(w * 2 + 16); nvg_md5 m; nvg_md5_init(&m);
#define PUT(src, n, step) do { for (size_t x = 0; x < (n); x++) { const uint8_t *q = (src) + x * (step) * b; \
            if (b == 1) row[x] = q[0]; else { unsigned v = (q[0] | q[1] << 8) >> 6; row[2 * x] = v; row[2 * x + 1] = v >> 8; } } \
            nvg_md5_add(&m, row, (n) * b); } while (0)
        for (size_t k = 0; k < h; k++) PUT(y + k * sy, w, 1);
        for (int c = 0; c < 2; c++) for (size_t k = 0; k < ch; k++) PUT(u + k * su + c * b, cw, 2);
        char o[33]; nvg_md5_hex(&m, o);
        Frame *fr = [Frame new]; fr.pts = t; fr.md5 = @(o); fr.size = (w * h + 2 * cw * ch) * b;
        [got addObject:fr]; free(row);
        CVPixelBufferUnlockBaseAddress(im, kCVPixelBufferLock_ReadOnly);
    }
}

int main(int c, char **a)
{
    @autoreleasepool {
        setvbuf(stdout, 0, _IOLBF, 0);
        int mode = 0, i = 1; long maxf = 0;
        const char *p = getenv("NVGVIDEO_PLUGIN");
        if (p) { void *hd = dlopen(p, RTLD_NOW); OSStatus (*reg)(void) = hd ? dlsym(hd, "NVGVideoDecoder_Register") : NULL;
                 printf("plugin: register %d\n", reg ? (int)reg() : -1); }
        for (; i < c && a[i][0] == '-'; i++) {
            if (!strcmp(a[i], "--sw")) mode = 1;
            else if (!strcmp(a[i], "--hw")) mode = 2;
            else if (!strcmp(a[i], "--frames") && i + 1 < c) maxf = atol(a[++i]);
            else { printf("unknown option %s\n", a[i]); return 2; }
        }
        if (c - i != 2) { printf("usage: vtref [--sw|--hw] [--frames N] MOVIE OUT.md5\n"); return 2; }
        VTRegisterSupplementalVideoDecoderIfAvailable('vp09');
        AVURLAsset *as = [AVURLAsset URLAssetWithURL:[NSURL fileURLWithPath:@(a[i])] options:nil];
        AVAssetTrack *tr = [as tracksWithMediaType:AVMediaTypeVideo].firstObject;
        if (!tr) { printf("%s: no video track\n", a[i]); return 1; }
        NSError *e = nil; AVAssetReader *rd = [AVAssetReader assetReaderWithAsset:as error:&e];
        AVAssetReaderTrackOutput *out = [AVAssetReaderTrackOutput assetReaderTrackOutputWithTrack:tr outputSettings:nil];   /* compressed */
        [rd addOutput:out];
        if (![rd startReading]) { printf("%s: reader: %s\n", a[i], e.localizedDescription.UTF8String ?: "?"); return 1; }
        CMFormatDescriptionRef fd = (__bridge CMFormatDescriptionRef)tr.formatDescriptions.firstObject;
        FourCharCode cc = CMFormatDescriptionGetMediaSubType(fd); CMVideoDimensions dim = CMVideoFormatDescriptionGetDimensions(fd);
        CFNumberRef bits = CMFormatDescriptionGetExtension(fd, CFSTR("BitsPerComponent")); int bpc = 8;
        if (bits) CFNumberGetValue(bits, kCFNumberIntType, &bpc);
        ten = bpc > 8; got = [NSMutableArray array];
        NSDictionary *spec = mode == 1 ? @{ (id)kVTVideoDecoderSpecification_EnableHardwareAcceleratedVideoDecoder: @NO }
                           : mode == 2 ? @{ (id)kVTVideoDecoderSpecification_RequireHardwareAcceleratedVideoDecoder: @YES } : @{};
        VTDecompressionSessionRef v = NULL; VTDecompressionOutputCallbackRecord r = { cb, 0 };
        OSStatus s = VTDecompressionSessionCreate(0, fd, (__bridge CFDictionaryRef)spec,
            (__bridge CFDictionaryRef)@{ (id)kCVPixelBufferPixelFormatTypeKey: @(ten ? kCVPixelFormatType_420YpCbCr10BiPlanarVideoRange : kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange) }, &r, &v);
        if (s) { printf("%s: session %d: FAIL\n", a[i], (int)s); return 1; }
        CFTypeRef hw = NULL; VTSessionCopyProperty(v, kVTDecompressionPropertyKey_UsingHardwareAcceleratedVideoDecoder, 0, &hw);
        long n = 0;
        for (CMSampleBufferRef sb; (!maxf || n < maxf) && (sb = [out copyNextSampleBuffer]); n++) {
            if (CMSampleBufferGetNumSamples(sb)) { s = VTDecompressionSessionDecodeFrame(v, sb, 0, NULL, 0); if (s && !errs++) first = s; }
            CFRelease(sb);
        }
        VTDecompressionSessionFinishDelayedFrames(v); VTDecompressionSessionWaitForAsynchronousFrames(v);
        VTDecompressionSessionInvalidate(v); CFRelease(v);
        [got sortUsingComparator:^NSComparisonResult(Frame *x, Frame *y) { return CMTimeCompare(x.pts, y.pts); }];
        FILE *f = fopen(a[i + 1], "w"); if (!f) { printf("%s: cannot write\n", a[i + 1]); return 1; }
        fprintf(f, "#format: frame checksums\n#version: 2\n#hash: MD5\n#software: vtref (VideoToolbox, %s)\n#tb 0: 1/1\n#media_type 0: video\n"
                   "#codec_id 0: rawvideo\n#dimensions 0: %dx%d\n#sar 0: 1/1\n#stream#, dts,        pts, duration,     size, hash\n",
                hw == kCFBooleanTrue ? "hardware" : "software", dim.width, dim.height);
        long k = 0; for (Frame *fr in got) { fprintf(f, "0, %ld, %ld, 1, %zu, %s\n", k, k, fr.size, fr.md5.UTF8String); k++; }
        fclose(f);
        printf("%s: '%.4s' %dx%d %d-bit, %s, %ld samples, %lu frames, %d errors%s -> %s\n", a[i], (char *)&(uint32_t){ CFSwapInt32HostToBig(cc) },
               dim.width, dim.height, bpc, hw == kCFBooleanTrue ? "hardware" : "software", n, (unsigned long)got.count, errs,
               errs ? [NSString stringWithFormat:@" (first %d)", (int)first].UTF8String : "", a[i + 1]);
        return errs != 0;
    }
}
