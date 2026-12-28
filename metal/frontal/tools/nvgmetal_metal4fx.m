/* SPDX-License-Identifier: GPL-3.0-only */
/* GPU probe of MetalFX over NVGMetal's Metal 4 layer (docs/METAL4.md), macOS 26: whether Apple's MetalFX takes the
 * device and compiler, and a spatial upscale of a solid colour encoded in an MTL4 command buffer. Usage:
 *   nvgmetal_metal4fx [NVGMetal.bundle]   (none: the installed device) */
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <MetalFX/MetalFX.h>
#import <IOKit/IOKitLib.h>
#include <stdlib.h>

static int passed, total;
static void check(const char *name, BOOL ok)
{
    total++; passed += ok;
    printf("section %s %s\n", name, ok ? "PASS" : "FAIL");
    fflush(stdout);
}

int main(int argc, char **argv)
{
    setenv("NVG_METAL4", "1", 1);
    @autoreleasepool {
        id<MTLDevice> dev = nil;
        if (argc > 1) {
            /* a device of the given bundle's own class: MTLCreateSystemDefaultDevice would give the installed one */
            NSBundle *bundle = [NSBundle bundleWithPath:@(argv[1])];
            Class c = [bundle load] ? bundle.principalClass : Nil;
            if (!c) { printf("NVGMETAL_METAL4FX FAIL: the bundle did not load\n"); return 1; }
            io_service_t svc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("NVGAccelerator"));
            dev = [[c alloc] performSelector:@selector(initWithAcceleratorPort:) withObject:(__bridge id)(void *)(uintptr_t)svc];
            IOObjectRelease(svc);
        } else {
            dev = MTLCreateSystemDefaultDevice();
        }
        if (!dev) { printf("NVGMETAL_METAL4FX FAIL: no device\n"); return 1; }
        printf("metal4fx probe: %s\n", argc > 1 ? argv[1] : "installed device");
        NSError *e = nil;
        id<MTL4CommandQueue> q = [dev newMTL4CommandQueue];
        id<MTL4CommandBuffer> cb = [dev newCommandBuffer];
        id<MTL4CommandAllocator> alloc = [dev newCommandAllocator];
        id<MTL4Compiler> comp = [dev newCompilerWithDescriptor:[MTL4CompilerDescriptor new] error:&e];
        if (!q || !cb || !comp) { printf("NVGMETAL_METAL4FX FAIL: no Metal 4 objects\n"); return 1; }
        printf("supportsDevice %d, supportsMetal4FX %d\n", (int)[MTLFXSpatialScalerDescriptor supportsDevice:dev],
               (int)[MTLFXSpatialScalerDescriptor supportsMetal4FX:dev]);
        MTLFXSpatialScalerDescriptor *sd = [MTLFXSpatialScalerDescriptor new];
        sd.colorTextureFormat = sd.outputTextureFormat = MTLPixelFormatRGBA8Unorm;
        sd.inputWidth = sd.inputHeight = 64;
        sd.outputWidth = sd.outputHeight = 128;
        id<MTL4FXSpatialScaler> fx = [sd newSpatialScalerWithDevice:dev compiler:comp];
        check("spatial-create", fx != nil);
        if (!fx) { printf("NVGMETAL_METAL4FX FAIL %d/%d\n", passed, total); return 1; }
        MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:64 height:64 mipmapped:NO];
        td.storageMode = MTLStorageModeShared;
        td.usage = fx.colorTextureUsage | MTLTextureUsageShaderRead;
        id<MTLTexture> in = [dev newTextureWithDescriptor:td];
        static uint32_t texels[64 * 64];
        for (int i = 0; i < 64 * 64; i++) texels[i] = 0xff3080c0u;
        [in replaceRegion:MTLRegionMake2D(0, 0, 64, 64) mipmapLevel:0 withBytes:texels bytesPerRow:256];
        td.width = td.height = 128;
        td.storageMode = MTLStorageModePrivate;
        td.usage = fx.outputTextureUsage;
        id<MTLTexture> out = [dev newTextureWithDescriptor:td];
        id<MTLBuffer> back = [dev newBufferWithLength:128 * 128 * 4 options:MTLResourceStorageModeShared];
        fx.colorTexture = in;
        fx.outputTexture = out;
        fx.fence = [dev newFence];
        [cb beginCommandBufferWithAllocator:alloc];
        [fx encodeToCommandBuffer:cb];
        id<MTL4ComputeCommandEncoder> ce = [cb computeCommandEncoder];
        [ce waitForFence:fx.fence beforeEncoderStages:MTLStageBlit];
        [ce copyFromTexture:out sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(128, 128, 1)
                   toBuffer:back destinationOffset:0 destinationBytesPerRow:512 destinationBytesPerImage:128 * 512];
        [ce endEncoding];
        [cb endCommandBuffer];
        __block BOOL clean = YES;
        dispatch_semaphore_t fed = dispatch_semaphore_create(0);
        MTL4CommitOptions *opts = [MTL4CommitOptions new];
        [opts addFeedbackHandler:^(id<MTL4CommitFeedback> f) {
            if (f.error) { clean = NO; printf("command buffer: %s\n", f.error.localizedDescription.UTF8String); }
            dispatch_semaphore_signal(fed);
        }];
        [q commit:(id<MTL4CommandBuffer>[]){ cb } count:1 options:opts];
        BOOL ok = !dispatch_semaphore_wait(fed, dispatch_time(DISPATCH_TIME_NOW, 5 * NSEC_PER_SEC)) && clean;
        const uint8_t *p = (const uint8_t *)back.contents + (64 * 128 + 64) * 4;
        printf("centre texel %02x %02x %02x %02x (in c0 80 30 ff)\n", p[0], p[1], p[2], p[3]);
        for (int i = 0; i < 3; i++) ok = ok && abs((int)p[i] - (int)((const uint8_t *)texels)[i]) <= 2;
        check("spatial-scale", ok);
        printf("NVGMETAL_METAL4FX %s %d/%d\n", passed == total ? "PASS" : "FAIL", passed, total);
    }
    return passed == total ? 0 : 1;
}
