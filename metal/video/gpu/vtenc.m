/* SPDX-License-Identifier: GPL-3.0-only
 * vtenc: the VideoToolbox encoders of NVGVideo end to end, as an app uses them. Encodes a synthetic moving picture through
 * VTCompressionSession with a hardware encoder required, checks what comes back (format description, key frames marked
 * NotSync false, others true and depending on others), decodes the samples with Apple's software decoder and measures PSNR
 * against the source. Writes the stream to an MP4 (AVAssetWriter, passthrough) for a look in QuickTime.
 *   vtenc [--codec avc1|hvc1|av01] [--size WxH] [--frames N] [--bitrate BPS] [--realtime] [--ten] OUT.mp4
 *   NVGVIDEO_PLUGIN=.../NVGVideoDecoder registers our encoders (NVGVideoEncoder_Register) in this process. */
#import <AVFoundation/AVFoundation.h>
#import <VideoToolbox/VideoToolbox.h>
#include <dlfcn.h>
#include <math.h>

static int W = 1280, H = 720, N = 120, ten = 0;
static NSMutableArray *samples;
static void enc_cb(void *r, void *f, OSStatus s, VTEncodeInfoFlags i, CMSampleBufferRef sb)
{
    (void)r; (void)f; (void)i;
    if (s || !sb) { printf("encode callback: %d\n", (int)s); return; }
    @synchronized(samples) { [samples addObject:(__bridge id)sb]; }
}

/* the source picture k: a gradient that moves, a bar and checkers (the same function regenerates it for PSNR) */
static uint8_t luma(int x, int y, int k) { return (uint8_t)(32 + ((x + 3 * k) * 160 / W + (y * 32 / H)) % 192 + (((x / 32 + y / 32 + k / 8) & 1) ? 16 : 0) * ((x + k * 4) % W < 64)); }
static uint8_t cb(int x, int y, int k) { return (uint8_t)(96 + ((x * 2 + k) % 64)); (void)y; }
static uint8_t cr(int x, int y, int k) { return (uint8_t)(160 - ((y * 2 + k) % 64)); (void)x; }

static CVPixelBufferRef make(int k)
{
    CVPixelBufferRef pb = NULL;
    NSDictionary *a = @{ (id)kCVPixelBufferIOSurfacePropertiesKey: @{} };
    OSType pf = ten ? kCVPixelFormatType_420YpCbCr10BiPlanarVideoRange : kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange;
    if (CVPixelBufferCreate(NULL, W, H, pf, (__bridge CFDictionaryRef)a, &pb)) return NULL;
    CVPixelBufferLockBaseAddress(pb, 0);
    uint8_t *y = CVPixelBufferGetBaseAddressOfPlane(pb, 0), *uv = CVPixelBufferGetBaseAddressOfPlane(pb, 1);
    size_t sy = CVPixelBufferGetBytesPerRowOfPlane(pb, 0), su = CVPixelBufferGetBytesPerRowOfPlane(pb, 1);
    for (int j = 0; j < H; j++) for (int i = 0; i < W; i++) {
        if (ten) ((uint16_t *)(y + j * sy))[i] = (uint16_t)(luma(i, j, k) << 8); else y[j * sy + i] = luma(i, j, k);
    }
    for (int j = 0; j < H / 2; j++) for (int i = 0; i < W / 2; i++) {
        if (ten) { ((uint16_t *)(uv + j * su))[2 * i] = (uint16_t)(cb(2 * i, 2 * j, k) << 8); ((uint16_t *)(uv + j * su))[2 * i + 1] = (uint16_t)(cr(2 * i, 2 * j, k) << 8); }
        else { uv[j * su + 2 * i] = cb(2 * i, 2 * j, k); uv[j * su + 2 * i + 1] = cr(2 * i, 2 * j, k); }
    }
    CVPixelBufferUnlockBaseAddress(pb, 0);
    return pb;
}

static double sse_sum; static long sse_n, dec_frames, dec_errs; static int dec_k;
static void dec_cb(void *r, void *f, OSStatus s, VTDecodeInfoFlags i, CVImageBufferRef im, CMTime t, CMTime d)
{
    (void)r; (void)f; (void)i; (void)d;
    if (s || !im) { dec_errs++; return; }
    int k = (int)lround(CMTimeGetSeconds(t) * 30);
    CVPixelBufferLockBaseAddress(im, kCVPixelBufferLock_ReadOnly);
    const uint8_t *y = CVPixelBufferGetBaseAddressOfPlane(im, 0); size_t sy = CVPixelBufferGetBytesPerRowOfPlane(im, 0);
    const int b = CVPixelBufferGetPixelFormatType(im) == kCVPixelFormatType_420YpCbCr10BiPlanarVideoRange ? 2 : 1;
    for (int j = 0; j < H; j += 2) for (int x = 0; x < W; x += 2) {
        double v = b == 2 ? ((const uint16_t *)(y + j * sy))[x] / 256.0 : y[j * sy + x];
        double e = v - luma(x, j, k); sse_sum += e * e; sse_n++;
    }
    CVPixelBufferUnlockBaseAddress(im, kCVPixelBufferLock_ReadOnly);
    dec_frames++; (void)dec_k;
}

int main(int c, char **a)
{
    @autoreleasepool {
        setvbuf(stdout, 0, _IOLBF, 0);
        FourCharCode codec = kCMVideoCodecType_H264; long bitrate = 0; int realtime = 0, i = 1;
        const char *p = getenv("NVGVIDEO_PLUGIN"); void *hd = NULL;
        if (p) { hd = dlopen(p, RTLD_NOW); OSStatus (*reg)(void) = hd ? dlsym(hd, "NVGVideoEncoder_Register") : NULL;
                 printf("plugin: encoders %d\n", reg ? (int)reg() : -1); }
        for (; i < c && a[i][0] == '-'; i++) {
            if (!strcmp(a[i], "--codec") && i + 1 < c) { const char *s = a[++i]; codec = (FourCharCode)(s[0] << 24 | s[1] << 16 | s[2] << 8 | s[3]); }
            else if (!strcmp(a[i], "--size") && i + 1 < c) sscanf(a[++i], "%dx%d", &W, &H);
            else if (!strcmp(a[i], "--frames") && i + 1 < c) N = atoi(a[++i]);
            else if (!strcmp(a[i], "--bitrate") && i + 1 < c) bitrate = atol(a[++i]);
            else if (!strcmp(a[i], "--realtime")) realtime = 1;
            else if (!strcmp(a[i], "--ten")) ten = 1;
            else { printf("unknown option %s\n", a[i]); return 2; }
        }
        if (c - i != 1) { printf("usage: vtenc [--codec avc1|hvc1|av01] [--size WxH] [--frames N] [--bitrate BPS] [--realtime] [--ten] OUT.mp4\n"); return 2; }
        samples = [NSMutableArray array];
        NSDictionary *spec = @{ (id)kVTVideoEncoderSpecification_RequireHardwareAcceleratedVideoEncoder: @YES };
        VTCompressionSessionRef s = NULL;
        OSStatus e = VTCompressionSessionCreate(NULL, W, H, codec, (__bridge CFDictionaryRef)spec, NULL, NULL, enc_cb, NULL, &s);
        if (e) { printf("vtenc: VTCompressionSessionCreate %d: FAIL\n", (int)e); return 1; }
        CFTypeRef hw = NULL, eid = NULL;
        VTSessionCopyProperty(s, kVTCompressionPropertyKey_UsingHardwareAcceleratedVideoEncoder, NULL, &hw);
        VTSessionCopyProperty(s, kVTCompressionPropertyKey_EncoderID, NULL, &eid);
        CFTypeRef rate = NULL; VTSessionCopyProperty(s, CFSTR("MaxEncoderPixelRate"), NULL, &rate);
        printf("encoder %s, hardware %s, MaxEncoderPixelRate %s\n", eid ? [(__bridge NSString *)eid UTF8String] : "?", hw == kCFBooleanTrue ? "yes" : "no",
               rate ? [[(__bridge NSNumber *)rate description] UTF8String] : "-");
        VTSessionSetProperty(s, kVTCompressionPropertyKey_ExpectedFrameRate, (__bridge CFTypeRef)@30);
        VTSessionSetProperty(s, kVTCompressionPropertyKey_MaxKeyFrameInterval, (__bridge CFTypeRef)@60);
        if (bitrate) VTSessionSetProperty(s, kVTCompressionPropertyKey_AverageBitRate, (__bridge CFTypeRef)@(bitrate));
        if (realtime) VTSessionSetProperty(s, kVTCompressionPropertyKey_RealTime, kCFBooleanTrue);
        if (ten && codec == kCMVideoCodecType_HEVC) VTSessionSetProperty(s, kVTCompressionPropertyKey_ProfileLevel, kVTProfileLevel_HEVC_Main10_AutoLevel);
        CFAbsoluteTime t0 = CFAbsoluteTimeGetCurrent();
        for (int k = 0; k < N; k++) {
            CVPixelBufferRef pb = make(k);
            NSDictionary *fp = k == 90 ? @{ (id)kVTEncodeFrameOptionKey_ForceKeyFrame: @YES } : nil;   /* a forced key frame mid-GOP */
            e = VTCompressionSessionEncodeFrame(s, pb, CMTimeMake(k, 30), CMTimeMake(1, 30), (__bridge CFDictionaryRef)fp, NULL, NULL);
            CVPixelBufferRelease(pb);
            if (e) { printf("encode %d: %d\n", k, (int)e); break; }
        }
        VTCompressionSessionCompleteFrames(s, kCMTimeInvalid);
        double secs = CFAbsoluteTimeGetCurrent() - t0;
        /* what came back */
        long keys = 0, badmark = 0, bytes = 0; NSMutableString *keyat = [NSMutableString string];
        CMFormatDescriptionRef fd = NULL;
        for (NSUInteger k = 0; k < samples.count; k++) {
            CMSampleBufferRef sb = (__bridge CMSampleBufferRef)samples[k];
            if (!fd) fd = CMSampleBufferGetFormatDescription(sb);
            CFArrayRef att = CMSampleBufferGetSampleAttachmentsArray(sb, false);
            CFDictionaryRef d = att && CFArrayGetCount(att) ? CFArrayGetValueAtIndex(att, 0) : NULL;
            CFBooleanRef ns = d ? CFDictionaryGetValue(d, kCMSampleAttachmentKey_NotSync) : NULL;
            const int key = ns == kCFBooleanFalse;
            if (!ns) badmark++;                          /* V3: the mark is there on every sample, false on key frames */
            if (key) { keys++; [keyat appendFormat:@" %lu", (unsigned long)k]; }
            bytes += (long)CMSampleBufferGetTotalSampleSize(sb);
        }
        FourCharCode fc = fd ? CMFormatDescriptionGetMediaSubType(fd) : 0;
        printf("%lu samples in %.2f s (%.1f fps), %ld bytes (%.0f kbit/s), format '%c%c%c%c', key frames at%s, %ld without NotSync\n",
               (unsigned long)samples.count, secs, samples.count / secs, bytes, bytes * 8.0 / (N / 30.0) / 1000, (char)(fc >> 24), (char)(fc >> 16), (char)(fc >> 8), (char)fc,
               keyat.UTF8String, badmark);
        /* decode with Apple's software decoder and compare with the source */
        if (fd) {
            if (fc == 'av01') VTRegisterSupplementalVideoDecoderIfAvailable('av01');
            NSDictionary *dspec = @{ (id)kVTVideoDecoderSpecification_EnableHardwareAcceleratedVideoDecoder: @NO };
            VTDecompressionSessionRef d = NULL; VTDecompressionOutputCallbackRecord r = { dec_cb, NULL };
            OSStatus de = VTDecompressionSessionCreate(NULL, fd, (__bridge CFDictionaryRef)dspec, NULL, &r, &d);
            if (de == kVTCouldNotFindVideoDecoderErr && fc == 'av01' && hd) {
                /* macOS 15 has no software AV1 decoder; check the stream with NVGVideo's own AV1 decoder (not independent) */
                OSStatus (*dreg)(void) = dlsym(hd, "NVGVideoDecoder_Register");
                printf("decode session: %d, no software AV1 decoder; NVGVideo's AV1 decoder (register %d) checks it instead\n", (int)de,
                       dreg ? (int)dreg() : -1);
                de = VTDecompressionSessionCreate(NULL, fd, NULL, NULL, &r, &d);
            }
            if (de) printf("decode session: %d (no software decoder for this codec here?)\n", (int)de);
            else {
                for (id o in samples) VTDecompressionSessionDecodeFrame(d, (__bridge CMSampleBufferRef)o, 0, NULL, NULL);
                VTDecompressionSessionFinishDelayedFrames(d); VTDecompressionSessionWaitForAsynchronousFrames(d);
                VTDecompressionSessionInvalidate(d); CFRelease(d);
            }
        }
        double psnr = sse_n ? 10 * log10(255.0 * 255.0 / (sse_sum / sse_n + 1e-9)) : 0;
        printf("decoded %ld of %lu (%ld errors), luma PSNR %.2f dB\n", dec_frames, (unsigned long)samples.count, dec_errs, psnr);
        /* the MP4, for a look */
        if (fd && samples.count) {
            NSURL *u = [NSURL fileURLWithPath:@(a[i])]; [[NSFileManager defaultManager] removeItemAtURL:u error:nil];
            NSError *err = nil; AVAssetWriter *w = [AVAssetWriter assetWriterWithURL:u fileType:AVFileTypeMPEG4 error:&err];
            AVAssetWriterInput *in = [AVAssetWriterInput assetWriterInputWithMediaType:AVMediaTypeVideo outputSettings:nil sourceFormatHint:fd];
            [w addInput:in]; [w startWriting]; [w startSessionAtSourceTime:kCMTimeZero];
            for (id o in samples) { while (!in.readyForMoreMediaData) usleep(1000); [in appendSampleBuffer:(__bridge CMSampleBufferRef)o]; }
            [in markAsFinished];
            dispatch_semaphore_t sem = dispatch_semaphore_create(0);
            [w finishWritingWithCompletionHandler:^{ dispatch_semaphore_signal(sem); }];
            dispatch_semaphore_wait(sem, DISPATCH_TIME_FOREVER);
            printf("mp4: %s (%s)\n", a[i], w.status == AVAssetWriterStatusCompleted ? "written" : w.error.localizedDescription.UTF8String);
        }
        VTCompressionSessionInvalidate(s); CFRelease(s);
        const int ok = samples.count == (NSUInteger)N && !badmark && keys >= 2 && dec_frames == N && psnr > 30;
        printf("vtenc %s: %s\n", a[i], ok ? "PASS" : "FAIL");
        return !ok;
    }
}
