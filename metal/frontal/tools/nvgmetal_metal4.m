/* SPDX-License-Identifier: GPL-3.0-only */
/* GPU probe of NVGMetal's Metal 4 layer (docs/METAL4.md), macOS 26: compute through an argument table, a queue that
 * waits on an event another queue signals later, and a textured, indexed draw read back. Usage:
 *   nvgmetal_metal4 [NVGMetal.bundle]   (none: the installed device) */
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <IOKit/IOKitLib.h>
#include <stdlib.h>

static int passed, total;
static void check(const char *name, BOOL ok)
{
    total++; passed += ok;
    printf("section %s %s\n", name, ok ? "PASS" : "FAIL");
    fflush(stdout);
}

static NSString *const source =
    @"#include <metal_stdlib>\n"
    "using namespace metal;\n"
    "kernel void fill(device uint *o [[buffer(0)]], uint i [[thread_position_in_grid]]) { o[i] = i * 3 + 1; }\n"
    "struct V { float4 p [[position]]; float2 uv; };\n"
    "vertex V vs(constant float2 *xy [[buffer(0)]], uint i [[vertex_id]]) { return { float4(xy[i], 0, 1), xy[i] * 0.5 + 0.5 }; }\n"
    "fragment float4 fs(V v [[stage_in]], texture2d<float> t [[texture(0)]], sampler s [[sampler(0)]]) { return t.sample(s, v.uv); }\n";

static MTL4LibraryFunctionDescriptor *fn(id<MTLLibrary> l, NSString *name)
{
    MTL4LibraryFunctionDescriptor *d = [MTL4LibraryFunctionDescriptor new];
    d.library = l;
    d.name = name;
    return d;
}

static BOOL reached(id<MTLSharedEvent> e, uint64_t v) { return [e waitUntilSignaledValue:v timeoutMS:5000]; }

int main(int argc, char **argv)
{
    setenv("NVG_METAL4", "1", 1);
    @autoreleasepool {
        id<MTLDevice> dev = nil;
        if (argc > 1) {
            /* a device of the given bundle's own class: MTLCreateSystemDefaultDevice would give the installed one */
            NSBundle *b = [NSBundle bundleWithPath:@(argv[1])];
            Class c = [b load] ? b.principalClass : Nil;
            if (!c) { printf("NVGMETAL_METAL4 FAIL: the bundle did not load\n"); return 1; }
            io_service_t svc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("NVGAccelerator"));
            dev = [[c alloc] performSelector:@selector(initWithAcceleratorPort:) withObject:(__bridge id)(void *)(uintptr_t)svc];
            IOObjectRelease(svc);
        } else {
            dev = MTLCreateSystemDefaultDevice();
        }
        if (!dev) { printf("NVGMETAL_METAL4 FAIL: no device\n"); return 1; }
        NSError *e = nil;
        id<MTL4CommandQueue> q1 = [dev newMTL4CommandQueue], q2 = [dev newMTL4CommandQueue];
        id<MTL4CommandBuffer> cb = [dev newCommandBuffer], cb2 = [dev newCommandBuffer];
        id<MTL4CommandAllocator> alloc = [dev newCommandAllocator];
        id<MTL4Compiler> comp = [dev newCompilerWithDescriptor:[MTL4CompilerDescriptor new] error:&e];
        check("objects", q1 && q2 && cb && cb2 && alloc && comp);
        if (!q1 || !cb || !comp) return 1;

        MTL4LibraryDescriptor *ld = [MTL4LibraryDescriptor new];
        ld.source = source;
        id<MTLLibrary> lib = [comp newLibraryWithDescriptor:ld error:&e];
        MTL4ComputePipelineDescriptor *cd = [MTL4ComputePipelineDescriptor new];
        cd.computeFunctionDescriptor = fn(lib, @"fill");
        id<MTLComputePipelineState> fill = [comp newComputePipelineStateWithDescriptor:cd compilerTaskOptions:nil error:&e];
        MTL4RenderPipelineDescriptor *rd = [MTL4RenderPipelineDescriptor new];
        rd.vertexFunctionDescriptor = fn(lib, @"vs");
        rd.fragmentFunctionDescriptor = fn(lib, @"fs");
        rd.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA8Unorm;
        id<MTLRenderPipelineState> draw = [comp newRenderPipelineStateWithDescriptor:rd compilerTaskOptions:nil error:&e];
        check("compiler", fill && draw);
        if (!fill || !draw) { printf("%s\n", e.localizedDescription.UTF8String); return 1; }

        MTL4ArgumentTableDescriptor *td = [MTL4ArgumentTableDescriptor new];
        td.maxBufferBindCount = 4;
        td.maxTextureBindCount = 1;
        td.maxSamplerStateBindCount = 1;
        id<MTLBuffer> a = [dev newBufferWithLength:1024 options:MTLResourceStorageModeShared];
        id<MTLBuffer> b = [dev newBufferWithLength:1024 options:MTLResourceStorageModeShared];
        id<MTLSharedEvent> ev = [dev newSharedEvent];
        id<MTLSharedEvent> done = [dev newSharedEvent];

        /* q2 copies a into b after value 1, committed before q1 has even recorded the work that signals it */
        [q2 waitForEvent:ev value:1];
        [cb2 beginCommandBufferWithAllocator:alloc];
        id<MTL4ComputeCommandEncoder> copy = [cb2 computeCommandEncoder];
        [copy copyFromBuffer:a sourceOffset:0 toBuffer:b destinationOffset:0 size:1024];
        [copy endEncoding];
        [cb2 endCommandBuffer];
        [q2 commit:(id<MTL4CommandBuffer>[]){ cb2 } count:1];
        [q2 signalEvent:done value:1];

        id<MTL4ArgumentTable> table = [dev newArgumentTableWithDescriptor:td error:&e];
        [table setAddress:a.gpuAddress atIndex:0];
        [cb beginCommandBufferWithAllocator:alloc];
        id<MTL4ComputeCommandEncoder> ce = [cb computeCommandEncoder];
        [ce setComputePipelineState:fill];
        [ce setArgumentTable:table];
        [ce dispatchThreads:MTLSizeMake(256, 1, 1) threadsPerThreadgroup:MTLSizeMake(32, 1, 1)];
        [ce endEncoding];
        [cb endCommandBuffer];
        dispatch_semaphore_t fed = dispatch_semaphore_create(0);
        MTL4CommitOptions *opts = [MTL4CommitOptions new];
        __block BOOL clean = NO;
        [opts addFeedbackHandler:^(id<MTL4CommitFeedback> f) { clean = !f.error; dispatch_semaphore_signal(fed); }];
        [q1 commit:(id<MTL4CommandBuffer>[]){ cb } count:1 options:opts];
        [q1 signalEvent:ev value:1];
        const BOOL ran = reached(done, 1);
        const uint32_t *pa = a.contents, *pb = b.contents;
        check("compute", ran && pa[0] == 1 && pa[255] == 255 * 3 + 1);
        check("cross-queue", ran && pb[255] == 255 * 3 + 1);
        check("feedback", !dispatch_semaphore_wait(fed, dispatch_time(DISPATCH_TIME_NOW, 5 * NSEC_PER_SEC)) && clean);

        MTLTextureDescriptor *xd = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:4 height:4 mipmapped:NO];
        xd.storageMode = MTLStorageModeShared;
        id<MTLTexture> source_tex = [dev newTextureWithDescriptor:xd];
        uint32_t texels[16];
        for (int i = 0; i < 16; i++) texels[i] = 0xff3080c0u;
        [source_tex replaceRegion:MTLRegionMake2D(0, 0, 4, 4) mipmapLevel:0 withBytes:texels bytesPerRow:16];
        xd.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
        id<MTLTexture> target = [dev newTextureWithDescriptor:xd];
        MTLSamplerDescriptor *sd = [MTLSamplerDescriptor new];
        sd.supportArgumentBuffers = YES;
        id<MTLSamplerState> sampler = [dev newSamplerStateWithDescriptor:sd];
        const float corners[6] = { -1, -1, 3, -1, -1, 3 };
        const uint16_t order[3] = { 0, 1, 2 };
        id<MTLBuffer> vb = [dev newBufferWithBytes:corners length:sizeof corners options:MTLResourceStorageModeShared];
        id<MTLBuffer> ib = [dev newBufferWithBytes:order length:sizeof order options:MTLResourceStorageModeShared];
        [table setAddress:vb.gpuAddress atIndex:0];
        [table setTexture:source_tex.gpuResourceID atIndex:0];
        [table setSamplerState:sampler.gpuResourceID atIndex:0];
        MTL4RenderPassDescriptor *pass = [MTL4RenderPassDescriptor new];
        pass.colorAttachments[0].texture = target;
        pass.colorAttachments[0].loadAction = MTLLoadActionClear;
        pass.colorAttachments[0].storeAction = MTLStoreActionStore;
        [cb beginCommandBufferWithAllocator:alloc];
        id<MTL4RenderCommandEncoder> re = [cb renderCommandEncoderWithDescriptor:pass];
        [re setRenderPipelineState:draw];
        [re setViewport:(MTLViewport){ 0, 0, 4, 4, 0, 1 }];
        [re setArgumentTable:table atStages:MTLRenderStageVertex | MTLRenderStageFragment];
        [re drawIndexedPrimitives:MTLPrimitiveTypeTriangle indexCount:3 indexType:MTLIndexTypeUInt16
                      indexBuffer:ib.gpuAddress indexBufferLength:sizeof order];
        [re endEncoding];
        [cb endCommandBuffer];
        [q1 commit:(id<MTL4CommandBuffer>[]){ cb } count:1];
        [q1 signalEvent:done value:2];
        uint32_t out = 0;
        const BOOL drawn = reached(done, 2);
        [target getBytes:&out bytesPerRow:16 fromRegion:MTLRegionMake2D(2, 2, 1, 1) mipmapLevel:0];
        check("render", drawn && out == 0xff3080c0u);
        printf("NVGMETAL_METAL4 %s %d/%d\n", passed == total ? "PASS" : "FAIL", passed, total);
    }
    return passed == total ? 0 : 1;
}
