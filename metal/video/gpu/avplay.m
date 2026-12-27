/* SPDX-License-Identifier: GPL-3.0-only
 * avplay: plays a movie the way QuickTime Player does (AVPlayer on an AVPlayerLayer in a window) and, through an
 * AVPlayerItemVideoOutput with no attributes, hashes the pictures AVFoundation hands out during the first seconds, frame by
 * frame, against an oracle from vtref --sw (framemd5, display order). Tells a decoder or conversion fault inside the app's
 * process (hashes differ) from one in the composition (hashes equal, the window still wrong).
 *   avplay [--seconds S] [--view] [--no-output] [--size WxH] [--capture] MOVIE REF.md5
 *   --view: AVKit's AVPlayerView (as QuickTime Player) instead of a bare AVPlayerLayer; --no-output: no AVPlayerItemVideoOutput
 *   (the player as an app has it); --capture: this app's own window as WindowServer composes it (no screen-recording permission
 *   needed for one's own windows) at 0.1-3 s after play, with the share of near-gray pixels in each (gray = the fault).
 *   NVGVIDEO_PLUGIN=.../NVGVideoDecoder registers our decoder in this process, as in vtref and vthw.
 * Per frame: index, IOSurface id, pixel format, equal/DIFF. 8-bit 4:2:0 bi-planar pictures only (420v/420f). */
#import <AVFoundation/AVFoundation.h>
#import <AppKit/AppKit.h>
#import <AVKit/AVKit.h>
#import <VideoToolbox/VideoToolbox.h>
#include <dlfcn.h>
#include "nvg_md5.h"

static NSArray<NSString *> *read_ref(const char *path)
{
    NSString *t = [NSString stringWithContentsOfFile:@(path) encoding:NSUTF8StringEncoding error:nil];
    NSMutableArray *r = [NSMutableArray array];
    for (NSString *l in [t componentsSeparatedByString:@"\n"]) {
        if (!l.length || [l hasPrefix:@"#"]) continue;
        NSArray *f = [l componentsSeparatedByString:@","];
        if (f.count >= 6) [r addObject:[f[5] stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet]];
    }
    return r;
}

static NSString *hash_nv12(CVPixelBufferRef im)
{
    OSType pf = CVPixelBufferGetPixelFormatType(im);
    if (pf != kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange && pf != kCVPixelFormatType_420YpCbCr8BiPlanarFullRange) return nil;
    CVPixelBufferLockBaseAddress(im, kCVPixelBufferLock_ReadOnly);
    size_t w = CVPixelBufferGetWidth(im), h = CVPixelBufferGetHeight(im), cw = (w + 1) / 2, ch = (h + 1) / 2;
    const uint8_t *y = CVPixelBufferGetBaseAddressOfPlane(im, 0), *u = CVPixelBufferGetBaseAddressOfPlane(im, 1);
    size_t sy = CVPixelBufferGetBytesPerRowOfPlane(im, 0), su = CVPixelBufferGetBytesPerRowOfPlane(im, 1);
    uint8_t *row = malloc(w + 16); nvg_md5 m; nvg_md5_init(&m);
    for (size_t k = 0; k < h; k++) nvg_md5_add(&m, y + k * sy, w);
    for (int c = 0; c < 2; c++) for (size_t k = 0; k < ch; k++) {
        for (size_t x = 0; x < cw; x++) row[x] = u[k * su + 2 * x + c];
        nvg_md5_add(&m, row, cw);
    }
    char o[33]; nvg_md5_hex(&m, o); free(row);
    CVPixelBufferUnlockBaseAddress(im, kCVPixelBufferLock_ReadOnly);
    return @(o);
}

/* share of pixels with R, G and B within 12 of each other and between 96 and 168: QuickTime's fault shows as such a gray */
static double gray_share(CGImageRef im)
{
    if (!im) return -1;
    size_t w = CGImageGetWidth(im), h = CGImageGetHeight(im);
    uint8_t *px = calloc(w * h, 4);
    CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB();
    CGContextRef cx = CGBitmapContextCreate(px, w, h, 8, w * 4, cs, kCGImageAlphaPremultipliedLast);
    CGContextDrawImage(cx, CGRectMake(0, 0, w, h), im);
    size_t g = 0, n = 0;
    for (size_t y = h / 8; y < h - h / 8; y += 2) for (size_t x = w / 8; x < w - w / 8; x += 2) {
        const uint8_t *q = px + (y * w + x) * 4; int mx = q[0], mn = q[0];
        for (int k = 1; k < 3; k++) { if (q[k] > mx) mx = q[k]; if (q[k] < mn) mn = q[k]; }
        n++; if (mx - mn <= 12 && mn >= 96 && mx <= 168) g++;
    }
    CGContextRelease(cx); CGColorSpaceRelease(cs); free(px);
    return n ? 100.0 * g / n : -1;
}

int main(int c, char **a)
{
    @autoreleasepool {
        setvbuf(stdout, 0, _IOLBF, 0);
        double secs = 3; int i = 1, view = 0, nooutput = 0, capture = 0; int W = 960, H = 540;
        const char *p = getenv("NVGVIDEO_PLUGIN");
        if (p) { void *hd = dlopen(p, RTLD_NOW); OSStatus (*reg)(void) = hd ? dlsym(hd, "NVGVideoDecoder_Register") : NULL;
                 printf("plugin: register %d\n", reg ? (int)reg() : -1); }
        for (; i < c && a[i][0] == '-'; i++) {
            if (!strcmp(a[i], "--seconds") && i + 1 < c) secs = atof(a[++i]);
            else if (!strcmp(a[i], "--view")) view = 1;
            else if (!strcmp(a[i], "--no-output")) nooutput = 1;
            else if (!strcmp(a[i], "--capture")) capture = 1;
            else if (!strcmp(a[i], "--size") && i + 1 < c) { if (sscanf(a[++i], "%dx%d", &W, &H) != 2) { printf("bad size\n"); return 2; } }
            else { printf("unknown option %s\n", a[i]); return 2; }
        }
        if (c - i != 2) { printf("usage: avplay [--seconds S] MOVIE REF.md5\n"); return 2; }
        NSArray<NSString *> *ref = read_ref(a[i + 1]);
        if (!ref.count) { printf("%s: no frames\n", a[i + 1]); return 2; }
        [NSApplication sharedApplication]; [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
        AVURLAsset *as = [AVURLAsset URLAssetWithURL:[NSURL fileURLWithPath:@(a[i])] options:nil];
        AVAssetTrack *tr = [as tracksWithMediaType:AVMediaTypeVideo].firstObject;
        if (!tr) { printf("%s: no video track\n", a[i]); return 1; }
        const double fps = tr.nominalFrameRate > 0 ? tr.nominalFrameRate : 30;
        AVPlayerItem *item = [AVPlayerItem playerItemWithAsset:as];
        AVPlayerItemVideoOutput *vo = [[AVPlayerItemVideoOutput alloc] initWithPixelBufferAttributes:nil];
        if (!nooutput) [item addOutput:vo];
        AVPlayer *pl = [AVPlayer playerWithPlayerItem:item]; pl.muted = YES;
        NSWindow *win = [[NSWindow alloc] initWithContentRect:NSMakeRect(50, 50, W, H) styleMask:NSWindowStyleMaskTitled
                                                      backing:NSBackingStoreBuffered defer:NO];
        win.title = @"avplay"; win.contentView.wantsLayer = YES;
        if (view) {
            AVPlayerView *pv = [[AVPlayerView alloc] initWithFrame:win.contentView.bounds];
            pv.player = pl; pv.controlsStyle = AVPlayerViewControlsStyleNone; pv.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
            [win.contentView addSubview:pv];
        } else {
            AVPlayerLayer *lay = [AVPlayerLayer playerLayerWithPlayer:pl];
            lay.frame = win.contentView.bounds; [win.contentView.layer addSublayer:lay];
        }
        [win makeKeyAndOrderFront:nil]; [NSApp activateIgnoringOtherApps:YES];
        __block int seen = 0, diff = 0, other = 0, first_diff = -1, last_diff = -1;
        NSMutableSet *surfaces = [NSMutableSet set];
        /* the movie loaded and its first picture up, as when QuickTime opens a file, then play */
        NSDate *ready = [NSDate dateWithTimeIntervalSinceNow:3];
        while (item.status != AVPlayerItemStatusReadyToPlay && [ready timeIntervalSinceNow] > 0) [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.01]];
        [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:1]];
        const double at[] = { 0.1, 0.25, 0.5, 0.75, 1.0, 1.5, 2.0, 3.0 }; unsigned next = 0;
        NSDate *start = [NSDate date];
        [pl play];
        NSDate *end = [NSDate dateWithTimeIntervalSinceNow:secs + 1];
        while ([end timeIntervalSinceNow] > 0) {
            [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.004]];
            if (capture && next < sizeof at / sizeof *at && -[start timeIntervalSinceNow] >= at[next]) {
                /* The macOS 15 SDK marks CGWindowListCreateImage unavailable; CoreGraphics still exports it. */
                static CGImageRef (*wl_image)(CGRect, CGWindowListOption, CGWindowID, CGWindowImageOption);
                if (!wl_image) wl_image = dlsym(RTLD_DEFAULT, "CGWindowListCreateImage");
                CGImageRef im = wl_image ? wl_image(CGRectNull, kCGWindowListOptionIncludingWindow, (CGWindowID)win.windowNumber,
                                                    kCGWindowImageBoundsIgnoreFraming) : NULL;
                printf("capture %.2f s after play (item %.3f s): %zux%zu, %.1f %% gray\n", at[next], CMTimeGetSeconds(item.currentTime),
                       im ? CGImageGetWidth(im) : 0, im ? CGImageGetHeight(im) : 0, gray_share(im));
                if (im) CGImageRelease(im);
                next++;
            }
            if (nooutput) continue;
            CMTime t = [vo itemTimeForHostTime:CACurrentMediaTime()];
            if (![vo hasNewPixelBufferForItemTime:t]) continue;
            CMTime shown = kCMTimeInvalid;
            CVPixelBufferRef pb = [vo copyPixelBufferForItemTime:t itemTimeForDisplay:&shown];
            if (!pb) continue;
            const long k = lround(CMTimeGetSeconds(CMTIME_IS_VALID(shown) ? shown : t) * fps);
            IOSurfaceRef s = CVPixelBufferGetIOSurface(pb);
            const uint32_t sid = s ? IOSurfaceGetID(s) : 0;
            const OSType pf = CVPixelBufferGetPixelFormatType(pb);
            NSString *h = hash_nv12(pb);
            const char *v = !h ? "not 420v/420f" : k < 0 || k >= (long)ref.count ? "past the oracle" : [h isEqualToString:ref[k]] ? "equal" : "DIFF";
            if (!h || k < 0 || k >= (long)ref.count) other++;
            else if (!strcmp(v, "DIFF")) { diff++; if (first_diff < 0) first_diff = (int)k; last_diff = (int)k; }
            [surfaces addObject:@(sid)];
            printf("frame %ld at %.3f s: IOSurface %u '%c%c%c%c' %zux%zu %s\n", k, CMTimeGetSeconds(shown), sid, (char)(pf >> 24), (char)(pf >> 16),
                   (char)(pf >> 8), (char)pf, CVPixelBufferGetWidth(pb), CVPixelBufferGetHeight(pb), v);
            seen++; CVPixelBufferRelease(pb);
        }
        [pl pause];
        printf("avplay: %d pictures over %.1f s, %lu IOSurfaces, %d DIFF (frames %d..%d), %d not compared -> %s\n", seen, secs,
               (unsigned long)surfaces.count, diff, first_diff, last_diff, other, diff ? "FAIL" : seen ? "PASS" : "NO PICTURES");
        return diff ? 1 : seen ? 0 : 3;
    }
}
