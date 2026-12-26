// SPDX-License-Identifier: GPL-3.0-only
// NVGA F4 probe: a reader before the first writer on the app's own IOSurface (Terminal, 22-dic). The surface is filled
// by the CPU and shown in a window, so WindowServer takes it to the GPU first; only then the app renders into it with
// Metal. With the rule before 099179263 that write is refused (the pixels stay red); with it they turn green.
// Build: clang -fobjc-arc -O1 -framework Cocoa -framework Metal -framework IOSurface -framework QuartzCore -framework IOKit
//        tools/f4sonda/f4sonda.m -o f4sonda      Run: ./f4sonda (GUI session, GPU lock held). Exit 0 PASS, 1 refused.
#import <Cocoa/Cocoa.h>
#import <Metal/Metal.h>
#import <QuartzCore/QuartzCore.h>
#import <IOKit/IOKitLib.h>
#import <IOSurface/IOSurface.h>

enum { W = 256, H = 256, ROUNDS = 8 };

static long long refused(void)
{
    io_service_t s = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("NVGAccelerator"));
    if (!s) return -1;
    NSNumber *n = CFBridgingRelease(IORegistryEntryCreateCFProperty(s, CFSTR("nvga-holds-refused-compositor"), NULL, 0));
    IOObjectRelease(s);
    return n ? n.longLongValue : -1;   // the property may be published late: the pixels are the verdict
}

static void spin(double s) { [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:s]]; }

int main(void)
{
    @autoreleasepool {
        id<MTLDevice> dev = MTLCreateSystemDefaultDevice();
        id<MTLCommandQueue> q = [dev newCommandQueue];
        if (!dev || !q) { puts("F4SONDA: no Metal device"); return 2; }
        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
        NSWindow *win = [[NSWindow alloc] initWithContentRect:NSMakeRect(80, 80, W, H) styleMask:NSWindowStyleMaskBorderless
                                                      backing:NSBackingStoreBuffered defer:NO];
        win.level = NSFloatingWindowLevel;
        win.contentView.wantsLayer = YES;
        [win orderFrontRegardless];
        const long long before = refused();
        int bad = 0;
        for (int i = 0; i < ROUNDS; i++) {
            IOSurfaceRef s = IOSurfaceCreate((__bridge CFDictionaryRef) @{ (id) kIOSurfaceWidth: @(W), (id) kIOSurfaceHeight: @(H),
                (id) kIOSurfaceBytesPerElement: @4, (id) kIOSurfacePixelFormat: @((uint32_t) 'BGRA') });
            if (!s) { puts("F4SONDA: no IOSurface"); return 2; }
            IOSurfaceLock(s, 0, NULL);
            uint8_t *p = IOSurfaceGetBaseAddress(s);
            size_t bpr = IOSurfaceGetBytesPerRow(s);
            for (int y = 0; y < H; y++)
                for (int x = 0; x < W; x++) ((uint32_t *) (p + y * bpr))[x] = 0xffff0000u;   // red
            IOSurfaceUnlock(s, 0, NULL);
            [CATransaction begin];
            win.contentView.layer.contents = (__bridge id) s;
            [CATransaction commit];
            [CATransaction flush];
            spin(1.0);                                     // WindowServer composites it: the first to touch it on the GPU
            MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                                                          width:W height:H mipmapped:NO];
            td.usage = MTLTextureUsageRenderTarget;
            id<MTLTexture> t = [dev newTextureWithDescriptor:td iosurface:s plane:0];
            MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
            rp.colorAttachments[0].texture = t;
            rp.colorAttachments[0].loadAction = MTLLoadActionClear;
            rp.colorAttachments[0].storeAction = MTLStoreActionStore;
            rp.colorAttachments[0].clearColor = MTLClearColorMake(0, 1, 0, 1);
            id<MTLCommandBuffer> cb = [q commandBuffer];
            [[cb renderCommandEncoderWithDescriptor:rp] endEncoding];
            [cb commit];
            [cb waitUntilCompleted];
            IOSurfaceLock(s, kIOSurfaceLockReadOnly, NULL);
            const uint32_t px = ((const uint32_t *) ((const uint8_t *) IOSurfaceGetBaseAddress(s) + (H / 2) * bpr))[W / 2];
            IOSurfaceUnlock(s, kIOSurfaceLockReadOnly, NULL);
            const int ok = px == 0xff00ff00u;
            bad += !ok;
            printf("F4SONDA round %d: texture %s, command buffer status %ld, pixel %08x %s\n", i, t ? "ok" : "nil",
                   (long) cb.status, px, ok ? "written" : "NOT written");
            CFRelease(s);
        }
        printf("F4SONDA %s: %d of %d writes lost; nvga-holds-refused-compositor %lld -> %lld\n", bad ? "FAIL" : "PASS", bad,
               ROUNDS, before, refused());
        return bad ? 1 : 0;
    }
}
