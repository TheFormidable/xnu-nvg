// mtl_cost: what one process's Metal device costs on the card, stage by stage. Between stages it waits 8 s so
// nvml_vram (run beside it, see vram_cost.sh) sees each step: 0 nothing, 1 MTLCreateSystemDefaultDevice,
// 2 a command queue and an empty command buffer, 3 a compute dispatch, 4 a render pass into a 256x256 texture.
// MTL_COST_METALFX=1 loads MetalFX first: the device is then made with NGX's extensions, without using DLSS.
// clang -fobjc-arc -framework Metal -framework Foundation mtl_cost.m -o mtl_cost
#import <Metal/Metal.h>
#import <Foundation/Foundation.h>
#include <dlfcn.h>
#include <stdlib.h>
#include <stdio.h>
#include <unistd.h>
static void stage(int n, const char *what) { printf("STAGE %d %s pid %d t=%.0f\n", n, what, getpid(), [NSDate date].timeIntervalSince1970); fflush(stdout); sleep(8); }
int main(void)
{
    @autoreleasepool {
        if (getenv("MTL_COST_METALFX"))
            printf("MetalFX: %s\n", dlopen("/System/Library/Frameworks/MetalFX.framework/MetalFX", RTLD_NOW) ? "loaded" : dlerror());
        stage(0, "nothing");
        id<MTLDevice> d = MTLCreateSystemDefaultDevice();
        printf("device %s, working set %llu MiB\n", d.name.UTF8String, d.recommendedMaxWorkingSetSize >> 20);
        stage(1, "device");
        id<MTLCommandQueue> q = [d newCommandQueue];
        id<MTLCommandBuffer> cb = [q commandBuffer]; [cb commit]; [cb waitUntilCompleted];
        stage(2, "queue+empty");
        NSError *e = nil;
        id<MTLLibrary> lib = [d newLibraryWithSource:@"kernel void k(device uint *o [[buffer(0)]], uint i [[thread_position_in_grid]]) { o[i] = i; }" options:nil error:&e];
        id<MTLComputePipelineState> ps = lib ? [d newComputePipelineStateWithFunction:[lib newFunctionWithName:@"k"] error:&e] : nil;
        id<MTLBuffer> b = [d newBufferWithLength:4096 options:MTLResourceStorageModeShared];
        if (ps) {
            cb = [q commandBuffer]; id<MTLComputeCommandEncoder> ce = [cb computeCommandEncoder];
            [ce setComputePipelineState:ps]; [ce setBuffer:b offset:0 atIndex:0];
            [ce dispatchThreads:MTLSizeMake(1024, 1, 1) threadsPerThreadgroup:MTLSizeMake(64, 1, 1)]; [ce endEncoding];
            [cb commit]; [cb waitUntilCompleted];
            printf("compute: %s\n", ((uint32_t *)b.contents)[1023] == 1023 ? "ok" : "wrong");
        } else printf("compute: no pipeline (%s)\n", e.localizedDescription.UTF8String);
        stage(3, "compute");
        MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm width:256 height:256 mipmapped:NO];
        td.usage = MTLTextureUsageRenderTarget; td.storageMode = MTLStorageModePrivate;
        id<MTLTexture> t = [d newTextureWithDescriptor:td];
        MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
        rp.colorAttachments[0].texture = t; rp.colorAttachments[0].loadAction = MTLLoadActionClear; rp.colorAttachments[0].storeAction = MTLStoreActionStore;
        cb = [q commandBuffer]; [[cb renderCommandEncoderWithDescriptor:rp] endEncoding]; [cb commit]; [cb waitUntilCompleted];
        stage(4, "render");
        printf("allocated %lu KiB\n", (unsigned long)(d.currentAllocatedSize >> 10));
    }
    return 0;
}
