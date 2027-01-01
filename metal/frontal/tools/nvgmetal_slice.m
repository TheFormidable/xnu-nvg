/* SPDX-License-Identifier: GPL-3.0-only */
/* Explicit imageblocks written to a texture as a slice (QuartzCore's blurs on macOS 26 and 27; air2nvvm
 * src/imageblock.cpp). Every thread stores its cell, and the group's first thread copies a member of all of them:
 * the whole block, a region, and the second member. Every texel is checked; those outside the region stay as they were.
 * clang -fobjc-arc -framework Metal -framework Foundation -framework IOKit nvgmetal_slice.m
 * run: ./nvgmetal_slice NVGMetal.bundle   (the bundle as in nvgmetal_rt) */
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <IOKit/IOKitLib.h>

static NSString *const SRC = @"#include <metal_stdlib>\nusing namespace metal;\n"
    "struct Cell { half4 a; half2 b; };\n"
    "#define ARGS imageblock<Cell, imageblock_layout_explicit> ib, texture2d<half, access::write> t [[texture(0)]],\\\n"
    "  ushort2 g [[thread_position_in_grid]], ushort2 tid [[thread_position_in_threadgroup]],\\\n"
    "  ushort2 tg [[threadgroup_position_in_grid]], ushort2 n [[threads_per_threadgroup]]\n"
    "#define FILL threadgroup_imageblock Cell *p = ib.data(tid);\\\n"
    "  p->a = half4(half(g.x), half(g.y), half(tg.x), 255.0h) / 255.0h; p->b = half2(half(g.y), half(g.x)) / 255.0h;\\\n"
    "  threadgroup_barrier(mem_flags::mem_threadgroup_imageblock);\\\n"
    "  threadgroup_imageblock Cell *o = ib.data(ushort2(0));\n"
    "kernel void whole(ARGS) { FILL if (all(tid == 0)) t.write(ib.slice(o->a), tg * n); }\n"
    "kernel void part(ARGS) { FILL if (all(tid == 0)) t.write(ib.slice(o->a), ushort2(5, 3), tg * n); }\n"
    "kernel void second(ARGS) { FILL if (all(tid == 0)) t.write(ib.slice(o->b), tg * n); }\n";

enum { W = 64, H = 48, G = 16 };

int main(int argc, char **argv)
{
    @autoreleasepool {
        if (argc < 2) { printf("usage: nvgmetal_slice NVGMetal.bundle\n"); return 2; }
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
        id<MTLLibrary> lib = [dev newLibraryWithSource:SRC options:nil error:&err];
        if (!lib) { printf("library: %s\n", err.description.UTF8String); return 1; }
        id<MTLBuffer> back = [dev newBufferWithLength:W * H * 4 options:0], fill = [dev newBufferWithLength:W * H * 4 options:0];
        memset(fill.contents, 9, W * H * 4);
        NSString *const names[] = { @"whole", @"part", @"second" };
        int bad = 0;
        for (int k = 0; k < 3; k++) {
            id<MTLComputePipelineState> ps = [dev newComputePipelineStateWithFunction:[lib newFunctionWithName:names[k]] error:&err];
            if (!ps) { printf("%s: pipeline: %s\n", names[k].UTF8String, err.localizedDescription.UTF8String); bad++; continue; }
            MTLTextureDescriptor *d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:W height:H mipmapped:NO];
            d.usage = MTLTextureUsageShaderWrite; d.storageMode = MTLStorageModePrivate;
            id<MTLTexture> t = [dev newTextureWithDescriptor:d];
            id<MTLCommandBuffer> cb = [q commandBuffer];
            id<MTLBlitCommandEncoder> b = [cb blitCommandEncoder];
            [b copyFromBuffer:fill sourceOffset:0 sourceBytesPerRow:W * 4 sourceBytesPerImage:W * H * 4 sourceSize:MTLSizeMake(W, H, 1)
                    toTexture:t destinationSlice:0 destinationLevel:0 destinationOrigin:MTLOriginMake(0, 0, 0)];
            [b endEncoding];
            id<MTLComputeCommandEncoder> e = [cb computeCommandEncoder];
            [e setComputePipelineState:ps]; [e setTexture:t atIndex:0];
            [e setImageblockWidth:G height:G];
            [e dispatchThreadgroups:MTLSizeMake(W / G, H / G, 1) threadsPerThreadgroup:MTLSizeMake(G, G, 1)];
            [e endEncoding];
            b = [cb blitCommandEncoder];
            [b copyFromTexture:t sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(W, H, 1)
                      toBuffer:back destinationOffset:0 destinationBytesPerRow:W * 4 destinationBytesPerImage:W * H * 4];
            [b endEncoding];
            [cb commit]; [cb waitUntilCompleted];
            const uint8_t *p = back.contents;
            int wrong = 0, at = -1;
            for (int y = 0; y < H; y++)
                for (int x = 0; x < W; x++) {
                    int want[4] = { x, y, x / G, 255 }, n = 4;
                    if (k == 1 && (x % G >= 5 || y % G >= 3)) want[0] = want[1] = want[2] = want[3] = 9;
                    if (k == 2) { want[0] = y; want[1] = x; n = 2; }   /* the components the member lacks are not compared */
                    for (int c = 0; c < n; c++)
                        if (abs((int)p[(y * W + x) * 4 + c] - want[c]) > 0) { if (!wrong++) at = y * W + x; break; }
                }
            printf("%s: %s %d/%d wrong, status %ld %s\n", names[k].UTF8String, wrong ? "FAIL" : "PASS", wrong, W * H, (long)cb.status,
                   cb.error.localizedDescription.UTF8String ?: "");
            if (wrong) printf("  first at (%d, %d): %u %u %u %u\n", at % W, at / W, p[at * 4], p[at * 4 + 1], p[at * 4 + 2], p[at * 4 + 3]);
            bad += wrong || cb.status != MTLCommandBufferStatusCompleted;
        }
        printf("NVGMETAL_SLICE %s\n", bad ? "FAIL" : "PASS");
        return bad != 0;
    }
}
