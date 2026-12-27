/* SPDX-License-Identifier: GPL-3.0-only */
/* nvgmetal_present BUNDLE [SERVICE] [--frames N] [--no-window]: NVGMetal's F3 probe (presentation) on the GPU, as a Metal
 * application sees the device, public Metal, IOSurface and AppKit calls only. Loads NVGMetal.bundle by path (nothing
 * installed), makes NVGMTLDevice on the accelerator service SERVICE (default NVGAccelerator) and checks every byte:
 *   surface-read    the CPU writes an IOSurface (BGRA8 256x128), the GPU copies its texture to a buffer: same bytes
 *                   (NVGA page-on: the plane's video memory has what the CPU wrote)
 *   surface-write   the GPU copies a pattern into the texture; after completion an IOSurface lock reads it back
 *                   (NVGA hold released, page-off of the newest copy)
 *   render-clear    a render pass clears the texture to a colour: read back by the GPU and by an IOSurface lock
 *   nv12            a two-plane '420v' surface: R8 on plane 0, RG8 on plane 1, each written by the GPU, each read back
 *                   by a lock at its own offset
 *   formats         every format CoreAnimation and WindowServer put on IOSurfaces (D1): 'BGRA' as BGRA8Unorm and as
 *                   BGRA8Unorm_sRGB, an sRGB view of a 'BGRA' texture, 'RGhA' as RGBA16Float, 'l10r' as BGR10A2Unorm,
 *                   'L008' as R8Unorm, '2C08' as RG8Unorm and both planes of '420f': CPU write -> GPU read, GPU write ->
 *                   lock read, byte for byte
 *   xproc           two processes on one IOSurface, as an app and WindowServer: a child process (this binary again)
 *                   renders green into a global IOSurface with a command buffer that waits for a shared event it
 *                   signals 300 ms after the commit; the parent reads the surface on the GPU as soon as the child
 *                   committed. The parent's commit must wait for the child's write hold (NVGA SURF_STATE) and read green
 *                   (the surface starts zeroed). Prints how long the commit waited.
 *   hud-present     a drawable whose -present commits a command buffer and waits for it to be scheduled (Metal's HUD,
 *                   C-114): the present ends within 3 s
 *   window          a window with a CAMetalLayer on this device presents N frames (default 240) cycling red, green,
 *                   blue and white every 60 frames; each drawable's texture is an IOSurface texture, every 30th frame
 *                   is read back and checked, and the presented handler must report a presentation time for the frames.
 *                   The colours are also for the eye: one second each on the screen.
 * Each check prints a line; the last line is NVGMETAL_PRESENT PASS n/n, or FAIL with what failed.
 * GPU work: run only in a GPU window (K1 with NVGAccelerator, after login). Built by metal/frontal/build_macos.sh with the
 * other probes (it needs -framework AppKit there). */
#import <AppKit/AppKit.h>
#import <Foundation/Foundation.h>
#import <IOKit/IOKitLib.h>
#import <IOSurface/IOSurfaceRef.h>
#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>
#include <limits.h>
#include <stdlib.h>
#include <unistd.h>

static int checks, failed;
static void check(int ok, NSString *what)
{
    checks++;
    printf("%s %s\n", ok ? "ok  " : "FAIL", what.UTF8String);
    if (!ok) failed++;
}

static IOSurfaceRef make_surface(uint32_t w, uint32_t h, uint32_t fourcc, uint32_t bpe)
{
    NSDictionary *p = @{ (id)kIOSurfaceWidth: @(w), (id)kIOSurfaceHeight: @(h), (id)kIOSurfaceBytesPerElement: @(bpe),
                         (id)kIOSurfacePixelFormat: @(fourcc),
                         (id)kIOSurfaceBytesPerRow: @(IOSurfaceAlignProperty(kIOSurfaceBytesPerRow, (size_t)w * bpe)) };
    return IOSurfaceCreate((__bridge CFDictionaryRef)p);
}
static IOSurfaceRef make_nv12(uint32_t w, uint32_t h)
{
    const size_t r0 = IOSurfaceAlignProperty(kIOSurfacePlaneBytesPerRow, w), r1 = IOSurfaceAlignProperty(kIOSurfacePlaneBytesPerRow, w);
    const size_t s0 = r0 * h, s1 = r1 * (h / 2);
    NSDictionary *y = @{ (id)kIOSurfacePlaneWidth: @(w), (id)kIOSurfacePlaneHeight: @(h), (id)kIOSurfacePlaneBytesPerElement: @1,
                         (id)kIOSurfacePlaneBytesPerRow: @(r0), (id)kIOSurfacePlaneOffset: @0, (id)kIOSurfacePlaneSize: @(s0) };
    NSDictionary *c = @{ (id)kIOSurfacePlaneWidth: @(w / 2), (id)kIOSurfacePlaneHeight: @(h / 2), (id)kIOSurfacePlaneBytesPerElement: @2,
                         (id)kIOSurfacePlaneBytesPerRow: @(r1), (id)kIOSurfacePlaneOffset: @(s0), (id)kIOSurfacePlaneSize: @(s1) };
    NSDictionary *p = @{ (id)kIOSurfaceWidth: @(w), (id)kIOSurfaceHeight: @(h), (id)kIOSurfacePixelFormat: @((uint32_t)'420v'),
                         (id)kIOSurfacePlaneInfo: @[ y, c ], (id)kIOSurfaceAllocSize: @(s0 + s1) };
    return IOSurfaceCreate((__bridge CFDictionaryRef)p);
}
static uint8_t pat(uint32_t gen, size_t i) { return (uint8_t)((i * 131u + gen * 17u + (i >> 8) * 7u) ^ (gen * 0x5bu)); }

/* the texture's bytes through the GPU (blit to a buffer, rows tight) */
static NSData *gpu_read(id<MTLCommandQueue> q, id<MTLTexture> t, NSUInteger bpp, NSString *name)
{
    const NSUInteger row = t.width * bpp, len = row * t.height;
    id<MTLBuffer> b = [q.device newBufferWithLength:len options:MTLResourceStorageModeShared];
    id<MTLCommandBuffer> cb = [q commandBuffer];
    id<MTLBlitCommandEncoder> e = [cb blitCommandEncoder];
    [e copyFromTexture:t sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(t.width, t.height, 1)
              toBuffer:b destinationOffset:0 destinationBytesPerRow:row destinationBytesPerImage:len];
    [e endEncoding];
    [cb commit];
    [cb waitUntilCompleted];
    if (cb.status != MTLCommandBufferStatusCompleted) {
        check(0, [NSString stringWithFormat:@"%@: read-back command buffer status %ld %@", name, (long)cb.status, cb.error.localizedDescription ?: @""]);
        return nil;
    }
    return [NSData dataWithBytes:b.contents length:len];
}
static int gpu_write(id<MTLCommandQueue> q, id<MTLTexture> t, NSUInteger bpp, uint32_t gen, NSString *name)
{
    const NSUInteger row = t.width * bpp, len = row * t.height;
    id<MTLBuffer> b = [q.device newBufferWithLength:len options:MTLResourceStorageModeShared];
    for (NSUInteger i = 0; i < len; i++) ((uint8_t *)b.contents)[i] = pat(gen, i);
    id<MTLCommandBuffer> cb = [q commandBuffer];
    id<MTLBlitCommandEncoder> e = [cb blitCommandEncoder];
    [e copyFromBuffer:b sourceOffset:0 sourceBytesPerRow:row sourceBytesPerImage:len sourceSize:MTLSizeMake(t.width, t.height, 1)
            toTexture:t destinationSlice:0 destinationLevel:0 destinationOrigin:MTLOriginMake(0, 0, 0)];
    [e endEncoding];
    [cb commit];
    [cb waitUntilCompleted];
    int ok = cb.status == MTLCommandBufferStatusCompleted;
    if (!ok) check(0, [NSString stringWithFormat:@"%@: write command buffer status %ld %@", name, (long)cb.status, cb.error.localizedDescription ?: @""]);
    return ok;
}
/* first wrong byte of plane `plane` against generation gen (tight rows of w*bpp), -1 when all match */
static long lock_compare(IOSurfaceRef s, size_t plane, int planar, uint32_t gen, NSUInteger w, NSUInteger h, NSUInteger bpp)
{
    if (IOSurfaceLock(s, kIOSurfaceLockReadOnly, NULL)) return -2;
    const uint8_t *base = planar ? IOSurfaceGetBaseAddressOfPlane(s, plane) : IOSurfaceGetBaseAddress(s);
    const size_t row = planar ? IOSurfaceGetBytesPerRowOfPlane(s, plane) : IOSurfaceGetBytesPerRow(s);
    long bad = -1;
    for (NSUInteger y = 0; y < h && bad < 0; y++)
        for (NSUInteger x = 0; x < w * bpp; x++)
            if (base[y * row + x] != pat(gen, y * w * bpp + x)) { bad = (long)(y * w * bpp + x); break; }
    IOSurfaceUnlock(s, kIOSurfaceLockReadOnly, NULL);
    return bad;
}

static void surface_tests(id<MTLDevice> d, id<MTLCommandQueue> q)
{
    NSError *err = nil;
    const uint32_t W = 256, H = 128;
    IOSurfaceRef s = make_surface(W, H, 'BGRA', 4);
    check(s != NULL, @"IOSurfaceCreate BGRA 256x128");
    if (!s) return;
    /* the CPU writes generation 1 (tight rows inside the surface's own) */
    IOSurfaceLock(s, 0, NULL);
    uint8_t *base = IOSurfaceGetBaseAddress(s);
    const size_t row = IOSurfaceGetBytesPerRow(s);
    for (uint32_t y = 0; y < H; y++) for (uint32_t x = 0; x < W * 4; x++) base[y * row + x] = pat(1, (size_t)y * W * 4 + x);
    IOSurfaceUnlock(s, 0, NULL);
    MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm width:W height:H mipmapped:NO];
    td.usage = MTLTextureUsageShaderRead | MTLTextureUsageRenderTarget;
    td.storageMode = MTLStorageModeManaged;
    id<MTLTexture> t = [d newTextureWithDescriptor:td iosurface:s plane:0];
    check(t != nil, [NSString stringWithFormat:@"newTextureWithDescriptor:iosurface:plane: (row %zu)%@", row, t ? @"" : @" (see the NVGMetal log)"]);
    if (!t) { CFRelease(s); return; }
    check(t.iosurface == s && t.iosurfacePlane == 0, @"texture.iosurface and iosurfacePlane");

    NSData *got = gpu_read(q, t, 4, @"surface-read");
    long bad = -1;
    for (NSUInteger i = 0; got && i < got.length; i++) if (((const uint8_t *)got.bytes)[i] != pat(1, i)) { bad = (long)i; break; }
    check(got && bad < 0, [NSString stringWithFormat:@"surface-read: the GPU sees what the CPU wrote (first wrong byte %ld)", bad]);

    if (gpu_write(q, t, 4, 2, @"surface-write")) {
        bad = lock_compare(s, 0, 0, 2, W, H, 4);
        check(bad == -1, [NSString stringWithFormat:@"surface-write: an IOSurface lock reads what the GPU wrote (first wrong byte %ld)", bad]);
    }

    /* render-clear: a render pass that only clears (the render package's encoder) */
    MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
    rp.colorAttachments[0].texture = t;
    rp.colorAttachments[0].loadAction = MTLLoadActionClear;
    rp.colorAttachments[0].storeAction = MTLStoreActionStore;
    rp.colorAttachments[0].clearColor = MTLClearColorMake(0.0, 1.0, 0.0, 1.0);   /* BGRA bytes 00 ff 00 ff */
    id<MTLCommandBuffer> cb = [q commandBuffer];
    id<MTLRenderCommandEncoder> re = [cb renderCommandEncoderWithDescriptor:rp];
    check(re != nil, @"render-clear: render command encoder");
    if (re) {
        [re endEncoding];
        [cb commit];
        [cb waitUntilCompleted];
        check(cb.status == MTLCommandBufferStatusCompleted, [NSString stringWithFormat:@"render-clear: status %ld %@", (long)cb.status, cb.error.localizedDescription ?: @""]);
        got = gpu_read(q, t, 4, @"render-clear");
        bad = -1;
        for (NSUInteger i = 0; got && i < got.length; i += 4) {
            const uint8_t *p = (const uint8_t *)got.bytes + i;
            if (p[0] != 0 || p[1] != 0xff || p[2] != 0 || p[3] != 0xff) { bad = (long)i; break; }
        }
        check(got && bad < 0, [NSString stringWithFormat:@"render-clear: green everywhere, read by the GPU (first wrong byte %ld)", bad]);
        IOSurfaceLock(s, kIOSurfaceLockReadOnly, NULL);
        const uint8_t *b2 = IOSurfaceGetBaseAddress(s);
        bad = -1;
        for (uint32_t y = 0; y < H && bad < 0; y++)
            for (uint32_t x = 0; x < W; x++) {
                const uint8_t *p = b2 + y * row + x * 4;
                if (p[0] != 0 || p[1] != 0xff || p[2] != 0 || p[3] != 0xff) { bad = (long)(y * row + x * 4); break; }
            }
        IOSurfaceUnlock(s, kIOSurfaceLockReadOnly, NULL);
        check(bad < 0, [NSString stringWithFormat:@"render-clear: green everywhere, read by an IOSurface lock (first wrong byte %ld)", bad]);
    }
    t = nil;
    CFRelease(s);

    /* nv12: two planes, each texture exactly its plane */
    IOSurfaceRef v = make_nv12(128, 64);
    check(v != NULL && IOSurfaceGetPlaneCount(v) == 2, @"IOSurfaceCreate '420v' 128x64, two planes");
    if (!v) return;
    MTLTextureDescriptor *yd = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatR8Unorm width:128 height:64 mipmapped:NO];
    MTLTextureDescriptor *cd = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRG8Unorm width:64 height:32 mipmapped:NO];
    yd.usage = cd.usage = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite;
    id<MTLTexture> ty = [d newTextureWithDescriptor:yd iosurface:v plane:0], tc = [d newTextureWithDescriptor:cd iosurface:v plane:1];
    check(ty && tc, @"nv12: R8 texture on plane 0 and RG8 texture on plane 1");
    if (ty && tc && gpu_write(q, ty, 1, 3, @"nv12 luma") && gpu_write(q, tc, 2, 4, @"nv12 chroma")) {
        long b0 = lock_compare(v, 0, 1, 3, 128, 64, 1), b1 = lock_compare(v, 1, 1, 4, 64, 32, 2);
        check(b0 == -1 && b1 == -1, [NSString stringWithFormat:@"nv12: each plane read back at its own offset (first wrong byte %ld / %ld)", b0, b1]);
    }
    (void)err;
    CFRelease(v);
}

/* ---- window ---------------------------------------------------------------------------------------------------- */
@interface Presenter : NSObject
@property (nonatomic) id<MTLDevice> device;
@property (nonatomic) id<MTLCommandQueue> queue;
@property (nonatomic) CAMetalLayer *layer;
@property (nonatomic) NSUInteger frames, done, checkedOK, checked, noSurface;
@property (atomic) NSUInteger presented, completed, errors, handled;
@end
@implementation Presenter
- (void)frame:(NSTimer *)timer
{
    if (self.done >= self.frames) { [timer invalidate]; [NSApp stop:nil]; [NSApp postEvent:[NSEvent otherEventWithType:NSEventTypeApplicationDefined location:NSZeroPoint modifierFlags:0 timestamp:0 windowNumber:0 context:nil subtype:0 data1:0 data2:0] atStart:YES]; return; }
    const NSUInteger i = self.done++;
    static const double colors[4][3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 }, { 1, 1, 1 } };
    const double *c = colors[(i / 60) % 4];
    id<CAMetalDrawable> dr = [self.layer nextDrawable];
    if (!dr) {
        @synchronized(self) { if (!self.errors) printf("window: frame %lu: nextDrawable gave nil (drawableSize %.0fx%.0f; see the NVGMetal "
                                                      "lines of the log)\n", (unsigned long)i, self.layer.drawableSize.width, self.layer.drawableSize.height);
                              self.errors++; }
        return;
    }
    if (!dr.texture.iosurface) self.noSurface++;
    MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
    rp.colorAttachments[0].texture = dr.texture;
    rp.colorAttachments[0].loadAction = MTLLoadActionClear;
    rp.colorAttachments[0].storeAction = MTLStoreActionStore;
    rp.colorAttachments[0].clearColor = MTLClearColorMake(c[0], c[1], c[2], 1);
    id<MTLCommandBuffer> cb = [self.queue commandBuffer];
    id<MTLRenderCommandEncoder> e = [cb renderCommandEncoderWithDescriptor:rp];
    [e endEncoding];
    id<MTLBuffer> rb = nil;
    if (i % 30 == 29) {   /* read the drawable back before it is presented: what the window shows */
        rb = [self.device newBufferWithLength:dr.texture.width * dr.texture.height * 4 options:MTLResourceStorageModeShared];
        id<MTLBlitCommandEncoder> b = [cb blitCommandEncoder];
        [b copyFromTexture:dr.texture sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0)
                sourceSize:MTLSizeMake(dr.texture.width, dr.texture.height, 1) toBuffer:rb destinationOffset:0
                destinationBytesPerRow:dr.texture.width * 4 destinationBytesPerImage:dr.texture.width * dr.texture.height * 4];
        [b endEncoding];
    }
    __weak Presenter *me = self;
    [dr addPresentedHandler:^(id<MTLDrawable> drawable) { Presenter *p = me; if (!p) return; @synchronized(p) { p.handled++; if (drawable.presentedTime > 0) p.presented++; } }];
    /* a block cannot capture an array: the expected BGRA bytes as one word */
    const uint8_t want_b[4] = { (uint8_t)(c[2] * 255), (uint8_t)(c[1] * 255), (uint8_t)(c[0] * 255), 255 };
    uint32_t want_w; memcpy(&want_w, want_b, 4);
    const uint32_t want = want_w;
    const NSUInteger w = dr.texture.width, h = dr.texture.height;
    [cb addCompletedHandler:^(id<MTLCommandBuffer> done) {
        Presenter *p = me;
        if (!p) return;
        if (done.status != MTLCommandBufferStatusCompleted) {
            @synchronized(p) {
                if (!p.errors) printf("window: first failed command buffer: status %ld, %s\n", (long)done.status,
                                      done.error.localizedDescription.UTF8String ?: "(no error)");
                p.errors++;
            }
            return;
        }
        @synchronized(p) { p.completed++; }
        if (!rb) return;
        int ok = 1;
        for (NSUInteger k = 0; k < w * h * 4; k += 4) { uint32_t px; memcpy(&px, (const uint8_t *)rb.contents + k, 4); if (px != want) { ok = 0; break; } }
        @synchronized(p) { p.checked++; if (ok) p.checkedOK++; }
    }];
    [cb presentDrawable:dr];
    [cb commit];
}
@end

/* Informative, no check: which IOSurface FourCC CoreAnimation gives each CAMetalLayer pixel format, so the
 * display side (NVGA A5) can map the formats it scans out without copy. A layer outside any window still vends
 * drawables. */
static void layer_formats(id<MTLDevice> d)
{
    static const struct { MTLPixelFormat f; const char *name; } fmts[] = {
        { MTLPixelFormatBGRA8Unorm, "BGRA8Unorm" }, { MTLPixelFormatBGRA8Unorm_sRGB, "BGRA8Unorm_sRGB" },
        { MTLPixelFormatRGBA16Float, "RGBA16Float" }, { MTLPixelFormatRGB10A2Unorm, "RGB10A2Unorm" },
        { MTLPixelFormatBGR10A2Unorm, "BGR10A2Unorm" },
    };
    for (size_t i = 0; i < sizeof fmts / sizeof fmts[0]; i++) {
        @autoreleasepool {
            CAMetalLayer *l = [CAMetalLayer layer];
            l.device = d;
            @try { l.pixelFormat = fmts[i].f; } @catch (NSException *e) { (void)e; }
            if (l.pixelFormat != fmts[i].f) { printf("layer-format %s: the layer does not take it\n", fmts[i].name); continue; }
            l.framebufferOnly = NO;
            l.drawableSize = CGSizeMake(64, 64);
            id<CAMetalDrawable> dr = [l nextDrawable];
            IOSurfaceRef s = dr.texture.iosurface;
            if (!dr) { printf("layer-format %s: no drawable (see the NVGMetal log)\n", fmts[i].name); continue; }
            if (!s) { printf("layer-format %s: drawable without IOSurface\n", fmts[i].name); continue; }
            uint32_t fc = IOSurfaceGetPixelFormat(s);
            char c[5] = { (char)(fc >> 24), (char)(fc >> 16), (char)(fc >> 8), (char)fc, 0 };
            printf("layer-format %s: IOSurface '%s' (0x%08x) bpe %zu bytesPerRow %zu planes %zu\n", fmts[i].name, c, fc,
                   IOSurfaceGetBytesPerElement(s), IOSurfaceGetBytesPerRow(s), IOSurfaceGetPlaneCount(s));
        }
    }
}

static void window_test(id<MTLDevice> d, id<MTLCommandQueue> q, NSUInteger frames)
{
    [NSApplication sharedApplication];
    [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
    NSWindow *w = [[NSWindow alloc] initWithContentRect:NSMakeRect(200, 200, 512, 512)
                                              styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable
                                                backing:NSBackingStoreBuffered defer:NO];
    w.releasedWhenClosed = NO;   /* ARC owns it: the release close makes by default crashed the pool's end (K1 12-dic) */
    w.title = @"NVGMetal presentation probe";
    CAMetalLayer *layer = [CAMetalLayer layer];
    layer.device = d;
    layer.pixelFormat = MTLPixelFormatBGRA8Unorm;
    layer.framebufferOnly = NO;
    layer.drawableSize = CGSizeMake(512, 512);
    w.contentView.wantsLayer = YES;
    w.contentView.layer = layer;
    [w makeKeyAndOrderFront:nil];
    [NSApp activateIgnoringOtherApps:YES];
    Presenter *p = [Presenter new];
    p.device = d; p.queue = q; p.layer = layer; p.frames = frames;
    [NSTimer scheduledTimerWithTimeInterval:1.0 / 60 target:p selector:@selector(frame:) userInfo:nil repeats:YES];
    [NSApp run];
    /* let the last frames complete and be presented */
    for (int i = 0; i < 100 && p.completed + p.errors < p.done; i++) [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
    [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.3]];
    /* handled counts CoreAnimation's presented handlers; a handler with presentedTime 0 is a frame CA dropped */
    printf("window: %lu frames, %lu completed, %lu errors, %lu presented handlers, %lu presented, %lu/%lu read back right, %lu drawables without IOSurface\n",
           (unsigned long)p.done, (unsigned long)p.completed, (unsigned long)p.errors, (unsigned long)p.handled, (unsigned long)p.presented,
           (unsigned long)p.checkedOK, (unsigned long)p.checked, (unsigned long)p.noSurface);
    check(p.done == frames && p.completed == frames && !p.errors, @"window: every frame's command buffer completed");
    check(!p.noSurface, @"window: every drawable's texture is an IOSurface texture");
    check(p.checked > 0 && p.checkedOK == p.checked, @"window: every frame read back has its colour");
    check(p.presented >= frames * 9 / 10, @"window: at least 90% of the frames presented (presentedTime > 0)");
    [w close];
}

/* ---- formats (D1) ------------------------------------------------------------------------------------------------ */
static void cpu_fill(IOSurfaceRef s, size_t plane, int planar, uint32_t gen, NSUInteger w, NSUInteger h, NSUInteger bpp)
{
    IOSurfaceLock(s, 0, NULL);
    uint8_t *base = planar ? IOSurfaceGetBaseAddressOfPlane(s, plane) : IOSurfaceGetBaseAddress(s);
    const size_t row = planar ? IOSurfaceGetBytesPerRowOfPlane(s, plane) : IOSurfaceGetBytesPerRow(s);
    for (NSUInteger y = 0; y < h; y++)
        for (NSUInteger x = 0; x < w * bpp; x++) base[y * row + x] = pat(gen, y * w * bpp + x);
    IOSurfaceUnlock(s, 0, NULL);
}
static long data_compare(NSData *got, uint32_t gen)
{
    if (!got) return -2;
    for (NSUInteger i = 0; i < got.length; i++) if (((const uint8_t *)got.bytes)[i] != pat(gen, i)) return (long)i;
    return -1;
}
/* one plane: CPU write -> GPU read, then GPU write -> lock read */
static void format_case(id<MTLDevice> d, id<MTLCommandQueue> q, IOSurfaceRef s, size_t plane, int planar, MTLPixelFormat pf,
                        NSUInteger w, NSUInteger h, NSUInteger bpp, NSString *name)
{
    MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:pf width:w height:h mipmapped:NO];
    td.usage = MTLTextureUsageShaderRead | MTLTextureUsageRenderTarget;
    td.storageMode = MTLStorageModeShared;
    id<MTLTexture> t = [d newTextureWithDescriptor:td iosurface:s plane:plane];
    check(t != nil, [NSString stringWithFormat:@"formats %@: texture%@", name, t ? @"" : @" (see the NVGMetal log)"]);
    if (!t) return;
    cpu_fill(s, plane, planar, 11, w, h, bpp);
    long bad = data_compare(gpu_read(q, t, bpp, name), 11);
    check(bad == -1, [NSString stringWithFormat:@"formats %@: the GPU reads what the CPU wrote (first wrong byte %ld)", name, bad]);
    if (gpu_write(q, t, bpp, 12, name)) {
        bad = lock_compare(s, plane, planar, 12, w, h, bpp);
        check(bad == -1, [NSString stringWithFormat:@"formats %@: a lock reads what the GPU wrote (first wrong byte %ld)", name, bad]);
    }
}
static void formats(id<MTLDevice> d, id<MTLCommandQueue> q)
{
    const struct { uint32_t fourcc, bpe; MTLPixelFormat pf; const char *name; } f[] = {
        { 'BGRA', 4, MTLPixelFormatBGRA8Unorm, "BGRA/BGRA8Unorm" },
        { 'BGRA', 4, MTLPixelFormatBGRA8Unorm_sRGB, "BGRA/BGRA8Unorm_sRGB" },
        { 'RGhA', 8, MTLPixelFormatRGBA16Float, "RGhA/RGBA16Float" },
        { 'l10r', 4, MTLPixelFormatBGR10A2Unorm, "l10r/BGR10A2Unorm" },
        { 'L008', 1, MTLPixelFormatR8Unorm, "L008/R8Unorm" },
        { '2C08', 2, MTLPixelFormatRG8Unorm, "2C08/RG8Unorm" },
    };
    const uint32_t W = 200, H = 96;   /* a width whose rows are not a power of two */
    for (size_t i = 0; i < sizeof f / sizeof f[0]; i++) {
        IOSurfaceRef s = make_surface(W, H, f[i].fourcc, f[i].bpe);
        NSString *name = @(f[i].name);
        check(s != NULL, [NSString stringWithFormat:@"formats %@: IOSurfaceCreate %ux%u (%zu bytes a row)", name, W, H,
                          s ? IOSurfaceGetBytesPerRow(s) : 0]);
        if (!s) continue;
        format_case(d, q, s, 0, 0, f[i].pf, W, H, f[i].bpe, name);
        CFRelease(s);
    }
    /* an sRGB view of a 'BGRA' texture (CoreAnimation's drawables in sRGB): the same bytes through the view */
    IOSurfaceRef s = make_surface(W, H, 'BGRA', 4);
    if (s) {
        MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm width:W height:H mipmapped:NO];
        td.usage = MTLTextureUsageShaderRead | MTLTextureUsageRenderTarget | MTLTextureUsagePixelFormatView;
        td.storageMode = MTLStorageModeShared;
        id<MTLTexture> t = [d newTextureWithDescriptor:td iosurface:s plane:0];
        id<MTLTexture> v = [t newTextureViewWithPixelFormat:MTLPixelFormatBGRA8Unorm_sRGB];
        check(t && v, @"formats BGRA sRGB view: texture and view");
        if (v) {
            cpu_fill(s, 0, 0, 13, W, H, 4);
            long bad = data_compare(gpu_read(q, v, 4, @"sRGB view"), 13);
            check(bad == -1, [NSString stringWithFormat:@"formats BGRA sRGB view: the view reads the surface's bytes (first wrong byte %ld)", bad]);
        }
        CFRelease(s);
    }
    /* '420f' (full range): the planes are R8 and RG8 like '420v' */
    {
        const size_t r0 = IOSurfaceAlignProperty(kIOSurfacePlaneBytesPerRow, 128), s0 = r0 * 64, s1 = r0 * 32;
        NSDictionary *y = @{ (id)kIOSurfacePlaneWidth: @128, (id)kIOSurfacePlaneHeight: @64, (id)kIOSurfacePlaneBytesPerElement: @1,
                             (id)kIOSurfacePlaneBytesPerRow: @(r0), (id)kIOSurfacePlaneOffset: @0, (id)kIOSurfacePlaneSize: @(s0) };
        NSDictionary *c = @{ (id)kIOSurfacePlaneWidth: @64, (id)kIOSurfacePlaneHeight: @32, (id)kIOSurfacePlaneBytesPerElement: @2,
                             (id)kIOSurfacePlaneBytesPerRow: @(r0), (id)kIOSurfacePlaneOffset: @(s0), (id)kIOSurfacePlaneSize: @(s1) };
        NSDictionary *p = @{ (id)kIOSurfaceWidth: @128, (id)kIOSurfaceHeight: @64, (id)kIOSurfacePixelFormat: @((uint32_t)'420f'),
                             (id)kIOSurfacePlaneInfo: @[ y, c ], (id)kIOSurfaceAllocSize: @(s0 + s1) };
        IOSurfaceRef f420 = IOSurfaceCreate((__bridge CFDictionaryRef)p);
        check(f420 != NULL, @"formats 420f: IOSurfaceCreate 128x64");
        if (f420) {
            format_case(d, q, f420, 0, 1, MTLPixelFormatR8Unorm, 128, 64, 1, @"420f plane 0/R8Unorm");
            format_case(d, q, f420, 1, 1, MTLPixelFormatRG8Unorm, 64, 32, 2, @"420f plane 1/RG8Unorm");
            CFRelease(f420);
        }
    }
}

/* ---- two processes (D1) ------------------------------------------------------------------------------------------ */
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"   /* global IOSurfaces: the simplest way to share one in a probe */
static int xproc_child(id<MTLDevice> d, uint32_t sid)
{
    IOSurfaceRef s = IOSurfaceLookup(sid);
    if (!s) { printf("xproc-child: IOSurfaceLookup(%u) failed\n", sid); return 3; }
    MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                width:IOSurfaceGetWidth(s) height:IOSurfaceGetHeight(s) mipmapped:NO];
    td.usage = MTLTextureUsageShaderRead | MTLTextureUsageRenderTarget;
    td.storageMode = MTLStorageModeShared;
    id<MTLTexture> t = [d newTextureWithDescriptor:td iosurface:s plane:0];
    id<MTLSharedEvent> ev = [d newSharedEvent];
    id<MTLCommandQueue> q = [d newCommandQueue];
    if (!t || !ev || !q) { printf("xproc-child: texture %p event %p\n", (__bridge void *)t, (__bridge void *)ev); return 4; }
    id<MTLCommandBuffer> cb = [q commandBuffer];
    [cb encodeWaitForEvent:ev value:1];          /* the write stays in flight until the CPU signals */
    MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
    rp.colorAttachments[0].texture = t;
    rp.colorAttachments[0].loadAction = MTLLoadActionClear;
    rp.colorAttachments[0].storeAction = MTLStoreActionStore;
    rp.colorAttachments[0].clearColor = MTLClearColorMake(0.0, 1.0, 0.0, 1.0);
    id<MTLRenderCommandEncoder> re = [cb renderCommandEncoderWithDescriptor:rp];
    [re endEncoding];
    [cb commit];
    printf("xproc-child: committed\n");
    fflush(stdout);
    usleep(300000);
    const CFTimeInterval released = CACurrentMediaTime();   /* the same clock in both processes */
    ev.signaledValue = 1;
    printf("xproc-child: released %.6f\n", released);
    [cb waitUntilCompleted];
    printf("xproc-child: status %ld\n", (long)cb.status);
    CFRelease(s);
    return cb.status == MTLCommandBufferStatusCompleted ? 0 : 5;
}
static void xproc(id<MTLDevice> d, id<MTLCommandQueue> q, const char *self, const char *bundle, const char *svc)
{
    const uint32_t W = 256, H = 128;
    NSDictionary *p = @{ (id)kIOSurfaceWidth: @(W), (id)kIOSurfaceHeight: @(H), (id)kIOSurfaceBytesPerElement: @4,
                         (id)kIOSurfacePixelFormat: @((uint32_t)'BGRA'), (id)kIOSurfaceIsGlobal: @YES,
                         (id)kIOSurfaceBytesPerRow: @(IOSurfaceAlignProperty(kIOSurfaceBytesPerRow, (size_t)W * 4)) };
    IOSurfaceRef s = IOSurfaceCreate((__bridge CFDictionaryRef)p);
    check(s != NULL, @"xproc: global IOSurface");
    if (!s) return;
    IOSurfaceLock(s, 0, NULL);
    memset(IOSurfaceGetBaseAddress(s), 0, IOSurfaceGetAllocSize(s));
    IOSurfaceUnlock(s, 0, NULL);
    NSTask *child = [NSTask new];
    char abs[PATH_MAX];
    child.executableURL = [NSURL fileURLWithPath:@(realpath(self, abs) ? abs : self)];
    child.arguments = @[ @(bundle), @(svc), @"--xproc-child", [NSString stringWithFormat:@"%u", IOSurfaceGetID(s)] ];
    NSPipe *out = [NSPipe pipe];
    child.standardOutput = out;
    NSError *err = nil;
    if (![child launchAndReturnError:&err]) { check(0, [NSString stringWithFormat:@"xproc: child: %@", err.localizedDescription]); CFRelease(s); return; }
    /* wait for "committed" */
    NSMutableString *said = [NSMutableString string];
    NSFileHandle *fh = out.fileHandleForReading;
    while (![said containsString:@"committed"] && ![said containsString:@"failed"] && child.running) {
        NSData *chunk = [fh availableData];
        if (!chunk.length) break;
        [said appendString:[[NSString alloc] initWithData:chunk encoding:NSUTF8StringEncoding] ?: @""];
    }
    const int committed = [said containsString:@"committed"];
    CFTimeInterval began = 0, ended = 0;
    check(committed, [NSString stringWithFormat:@"xproc: the child committed its write (%@)",
                      [said stringByTrimmingCharactersInSet:NSCharacterSet.newlineCharacterSet]]);
    if (committed) {
        MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm width:W height:H mipmapped:NO];
        td.usage = MTLTextureUsageShaderRead;
        td.storageMode = MTLStorageModeShared;
        id<MTLTexture> t = [d newTextureWithDescriptor:td iosurface:s plane:0];
        began = CACurrentMediaTime();
        NSData *got = t ? gpu_read(q, t, 4, @"xproc") : nil;
        ended = CACurrentMediaTime();
        const double ms = (ended - began) * 1000.0;
        long bad = -1;
        for (NSUInteger i = 0; got && i < got.length; i += 4) {
            const uint8_t *px = (const uint8_t *)got.bytes + i;
            if (px[0] != 0 || px[1] != 0xff || px[2] != 0 || px[3] != 0xff) { bad = (long)i; break; }
        }
        printf("xproc: the read took %.1f ms (the child's write was in flight for ~300 ms)\n", ms);
        check(got && bad < 0, [NSString stringWithFormat:@"xproc: the parent's GPU read sees the child's green (first wrong byte %ld)", bad]);
    }
    [child waitUntilExit];
    NSData *rest = [fh readDataToEndOfFile];
    NSString *tail = [[NSString alloc] initWithData:rest encoding:NSUTF8StringEncoding] ?: @"";
    printf("%s", tail.UTF8String);
    /* ordering, not a duration: on a loaded Mac the parent can start late into the hold, and a fixed floor on the wait
     * then failed with the read correct (reinicio37: 139.5 ms of a 150 ms floor) */
    const NSRange at = [tail rangeOfString:@"released "];
    const CFTimeInterval released = at.location == NSNotFound ? 0 : [tail substringFromIndex:NSMaxRange(at)].doubleValue;
    if (committed) {
        check(released > 0 && ended >= released,
              [NSString stringWithFormat:@"xproc: the parent's read ended after the child released its write (%.1f ms after)",
               (ended - released) * 1000.0]);
        if (began >= released) printf("xproc: note: the parent started after the release, the wait was not exercised\n");
    }
    check(child.terminationStatus == 0, [NSString stringWithFormat:@"xproc: the child ended with %d", child.terminationStatus]);
    CFRelease(s);
}
#pragma clang diagnostic pop

/* C-114: a drawable whose -present does GPU work of its own and waits for it to be scheduled, as Metal's HUD does when it
 * draws its overlay at present time (MTL_HUD_ENABLED=1). The present must not run where the device's own submissions are
 * made, or it waits for itself: the frame never shows and the window stays white. */
@interface NVGProbeHudDrawable : NSObject <MTLDrawable>
@property (nonatomic, strong) id<MTLCommandQueue> queue;
@property (atomic) BOOL presented;
@end
@implementation NVGProbeHudDrawable
- (void)present
{
    id<MTLCommandBuffer> cb = [self.queue commandBuffer];
    [cb commit];
    [cb waitUntilScheduled];
    self.presented = YES;
}
- (void)presentAtTime:(CFTimeInterval)t { (void)t; [self present]; }
- (void)presentAfterMinimumDuration:(CFTimeInterval)d { (void)d; [self present]; }
- (void)addPresentedHandler:(MTLDrawablePresentedHandler)block { (void)block; }
- (CFTimeInterval)presentedTime { return 0; }
- (NSUInteger)drawableID { return 1; }
@end
static void hud_present(id<MTLDevice> d, id<MTLCommandQueue> q)
{
    NVGProbeHudDrawable *dr = [NVGProbeHudDrawable new];
    dr.queue = [d newCommandQueue];
    id<MTLCommandBuffer> cb = [q commandBuffer];
    [cb presentDrawable:dr];
    [cb commit];
    [cb waitUntilCompleted];
    for (int i = 0; i < 300 && !dr.presented; i++) usleep(10000);
    check(dr.presented, @"hud-present: a present that commits and waits for its own command buffer ends (C-114)");
}

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IOLBF, 0);   /* a crash must not take the results with it */
    @autoreleasepool {
        if (argc < 2) { fprintf(stderr, "usage: %s NVGMetal.bundle [service] [--frames N] [--no-window]\n", argv[0]); return 2; }
        const char *svc_name = "NVGAccelerator";
        NSUInteger frames = 240; int window = 1;
        long child_surface = -1;
        for (int i = 2; i < argc; i++) {
            if (!strcmp(argv[i], "--frames") && i + 1 < argc) frames = (NSUInteger)strtoul(argv[++i], NULL, 10);
            else if (!strcmp(argv[i], "--xproc-child") && i + 1 < argc) child_surface = strtol(argv[++i], NULL, 10);
            else if (!strcmp(argv[i], "--no-window")) window = 0;
            else svc_name = argv[i];
        }
        NSBundle *b = [NSBundle bundleWithPath:@(argv[1])];
        NSError *err = nil;
        if (!b || ![b loadAndReturnError:&err]) { printf("NVGMETAL_PRESENT FAIL bundle: %s\n", err.localizedDescription.UTF8String); return 1; }
        Class cls = b.principalClass;
        io_service_t svc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching(svc_name));
        if (!svc) { printf("NVGMETAL_PRESENT FAIL no %s service\n", svc_name); return 1; }
        id<MTLDevice> d = [[cls alloc] performSelector:@selector(initWithAcceleratorPort:) withObject:(__bridge id)(void *)(uintptr_t)svc];
        IOObjectRelease(svc);
        if (!d) { printf("NVGMETAL_PRESENT FAIL NVGMTLDevice refused (see the NVGMetal lines of the log)\n"); return 1; }
        if (child_surface >= 0) return xproc_child(d, (uint32_t)child_surface);
        printf("device %s on %s\n", d.name.UTF8String, svc_name);
        id<MTLCommandQueue> q = [d newCommandQueue];
        surface_tests(d, q);
        formats(d, q);
        xproc(d, q, argv[0], argv[1], svc_name);
        hud_present(d, q);
        layer_formats(d);
        if (window && frames) window_test(d, q, frames);
        if (failed) printf("NVGMETAL_PRESENT FAIL %d/%d failed\n", failed, checks);
        else printf("NVGMETAL_PRESENT PASS %d/%d\n", checks, checks);
        return failed != 0;
    }
}
