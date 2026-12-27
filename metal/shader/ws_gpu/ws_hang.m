/* SPDX-License-Identifier: GPL-3.0-only */
/* ws_hang: which dispatch shape makes CoreImage's convert_rgb8_to_rgba8_texture / fbs_slice_trilinear hang the GPU (Xid 109)
 * in ws_gpu. One variant per process (ws_hang.sh runs them in order, a hang > 2 s ends the process with 5).
 * usage: ws_hang <CoreImage default.metallib> <kernel> <variant>
 *   variants: tg1 (1 group of 1 thread), tg32 (1 group of 32x1), tg8x8 (1 group 8x8), orig (2x2 groups of 32x8, as ws_gpu),
 *             rgba8 (orig with an RGBA8Unorm texture), data (orig with params count 256, stride 192 and a source buffer),
 *             nowrite (orig, the texture argument bound with no texture: only for comparison of the setup) */
#import <Metal/Metal.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
int main(int argc, char **argv)
{
    @autoreleasepool {
        if (argc < 4) return 2;
        id<MTLDevice> d = MTLCreateSystemDefaultDevice(); NSError *e = nil;
        id<MTLLibrary> l = [d newLibraryWithURL:[NSURL fileURLWithPath:@(argv[1])] error:&e];
        id<MTLFunction> f = [l newFunctionWithName:@(argv[2])];
        MTLComputePipelineReflection *r = nil;
        id<MTLComputePipelineState> p = [d newComputePipelineStateWithFunction:f options:MTLPipelineOptionBindingInfo | MTLPipelineOptionBufferTypeInfo reflection:&r error:&e];
        if (!p) { printf("%s %s PIPE FAIL %s\n", argv[2], argv[3], e.localizedDescription.UTF8String); return 1; }
        const char *v = argv[3];
        BOOL rgba8 = !strcmp(v, "rgba8"), data = !strcmp(v, "data"), nowrite = !strcmp(v, "nowrite");
        id<MTLBuffer> zb = [d newBufferWithLength:1 << 20 options:MTLResourceStorageModeShared]; memset(zb.contents, 0, zb.length);
        id<MTLBuffer> pb = [d newBufferWithLength:4096 options:MTLResourceStorageModeShared]; memset(pb.contents, 0, 4096);
        if (data) { uint32_t *q = pb.contents; q[0] = 256; q[1] = 192; q[2] = 64; memset(zb.contents, 0x80, zb.length); }
        id<MTLCommandQueue> qu = [d newCommandQueue];
        id<MTLCommandBuffer> cb = [qu commandBuffer];
        id<MTLComputeCommandEncoder> en = [cb computeCommandEncoder];
        [en setComputePipelineState:p];
        for (id<MTLBinding> b in r.bindings) {
            if (!b.used) continue;
            if (b.type == MTLBindingTypeBuffer) [en setBuffer:(b.index == 0 ? pb : zb) offset:0 atIndex:b.index];
            else if (b.type == MTLBindingTypeTexture && !nowrite) {
                id<MTLTextureBinding> t = (id<MTLTextureBinding>)b;
                MTLPixelFormat pf = rgba8 ? MTLPixelFormatRGBA8Unorm : t.textureDataType == MTLDataTypeUInt ? MTLPixelFormatRGBA32Uint : MTLPixelFormatRGBA16Float;
                MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:pf width:64 height:64 mipmapped:NO];
                td.storageMode = MTLStorageModePrivate; td.usage = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite;
                [en setTexture:[d newTextureWithDescriptor:td] atIndex:b.index];
            } else if (b.type == MTLBindingTypeSampler) [en setSamplerState:[d newSamplerStateWithDescriptor:[MTLSamplerDescriptor new]] atIndex:b.index];
        }
        MTLSize g = MTLSizeMake(2, 2, 1), t = MTLSizeMake(32, 8, 1);
        if (!strcmp(v, "tg1")) { g = MTLSizeMake(1, 1, 1); t = MTLSizeMake(1, 1, 1); }
        if (!strcmp(v, "tg32")) { g = MTLSizeMake(1, 1, 1); t = MTLSizeMake(32, 1, 1); }
        if (!strcmp(v, "tg8x8")) { g = MTLSizeMake(1, 1, 1); t = MTLSizeMake(8, 8, 1); }
        [en dispatchThreadgroups:g threadsPerThreadgroup:t];
        [en endEncoding];
        dispatch_semaphore_t s = dispatch_semaphore_create(0);
        [cb addCompletedHandler:^(id<MTLCommandBuffer> c) { (void)c; dispatch_semaphore_signal(s); }];
        [cb commit];
        if (dispatch_semaphore_wait(s, dispatch_time(DISPATCH_TIME_NOW, 2 * NSEC_PER_SEC))) { printf("%s %s HANG (width %lu max %lu)\n", argv[2], v, (unsigned long)p.threadExecutionWidth, (unsigned long)p.maxTotalThreadsPerThreadgroup); fflush(stdout); _exit(5); }
        printf("%s %s %s %s\n", argv[2], v, cb.status == MTLCommandBufferStatusCompleted ? "OK" : "ERROR", cb.error.localizedDescription.UTF8String ?: "");
        return 0;
    }
}
