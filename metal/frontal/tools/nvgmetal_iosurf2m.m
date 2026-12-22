/* 64 live IOSurface textures (default 1080p, 0x7f0000 of video memory): each must read back its CPU pattern on the
 * GPU. Reservations that start on 2 MiB were left unbacked (22-dic): those planes read as zero.
 * clang -fobjc-arc -framework Metal -framework Foundation -framework IOSurface -framework IOKit nvgmetal_iosurf2m.m
 * run: ./nvgmetal_iosurf2m NVGMetal.bundle   (the bundle as in nvgmetal_rt) */
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <IOSurface/IOSurface.h>
#import <IOKit/IOKitLib.h>

enum { N = 64 };
static int W = 1920, H = 1080;   /* optional argv: width height (other sizes off the 2 MiB grid) */

int main(int argc, char **argv)
{
    @autoreleasepool {
        if (argc < 2) { printf("usage: nvgmetal_iosurf2m NVGMetal.bundle [width height]\n"); return 2; }
        if (argc > 3) { W = atoi(argv[2]); H = atoi(argv[3]); }
        NSBundle *bundle = [NSBundle bundleWithPath:@(argv[1])];
        NSError *err = nil;
        if (![bundle loadAndReturnError:&err]) { printf("bundle: %s\n", err.description.UTF8String); return 2; }
        io_service_t svc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("NVGAccelerator"));
        if (!svc) { printf("no NVGAccelerator service\n"); return 2; }
        id<MTLDevice> dev = [[bundle.principalClass alloc] performSelector:@selector(initWithAcceleratorPort:)
                                                                withObject:(__bridge id)(void *)(uintptr_t)svc];
        IOObjectRelease(svc);
        if (!dev) { printf("no device\n"); return 2; }
        id<MTLCommandQueue> q = [dev newCommandQueue];
        id<MTLBuffer> back = [dev newBufferWithLength:W * H * 4 options:0];
        NSMutableArray *keep = [NSMutableArray new];
        int bad = 0;
        for (int i = 0; i < N; i++) {
            IOSurfaceRef s = IOSurfaceCreate((__bridge CFDictionaryRef)@{
                (id)kIOSurfaceWidth : @(W), (id)kIOSurfaceHeight : @(H), (id)kIOSurfaceBytesPerElement : @4,
                (id)kIOSurfaceBytesPerRow : @(W * 4), (id)kIOSurfacePixelFormat : @((uint32_t)'BGRA') });
            if (!s) { printf("no surface\n"); return 2; }
            const uint32_t want = 0xff000000u | (uint32_t)(i + 1) * 0x010203u;
            IOSurfaceLock(s, 0, NULL);
            for (int y = 0; y < H; y++) {
                uint32_t *row = (uint32_t *)((char *)IOSurfaceGetBaseAddress(s) + y * IOSurfaceGetBytesPerRow(s));
                for (int x = 0; x < W; x++) row[x] = want;
            }
            IOSurfaceUnlock(s, 0, NULL);
            MTLTextureDescriptor *d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                                                         width:W height:H mipmapped:NO];
            d.usage = MTLTextureUsageShaderRead;
            id<MTLTexture> t = [dev newTextureWithDescriptor:d iosurface:s plane:0];
            CFRelease(s);
            if (!t) { printf("surface %d: no texture\n", i); bad++; continue; }
            [keep addObject:t];
            id<MTLCommandBuffer> cb = [q commandBuffer];
            id<MTLBlitCommandEncoder> b = [cb blitCommandEncoder];
            [b copyFromTexture:t sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(W, H, 1)
                      toBuffer:back destinationOffset:0 destinationBytesPerRow:W * 4 destinationBytesPerImage:W * H * 4];
            [b endEncoding];
            [cb commit]; [cb waitUntilCompleted];
            const uint32_t *p = back.contents;
            size_t wrong = 0;
            for (size_t k = 0; k < (size_t)W * H; k++) wrong += p[k] != want;
            if (cb.status != MTLCommandBufferStatusCompleted || wrong) { printf("surface %d: %zu of %d wrong\n", i, wrong, W * H); bad++; }
        }
        printf("NVGMETAL_IOSURF2M %s (%d of %d bad)\n", bad ? "FAIL" : "PASS", bad, N);
        return bad != 0;
    }
}
