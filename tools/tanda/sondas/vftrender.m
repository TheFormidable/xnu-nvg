// SPDX-License-Identifier: GPL-3.0-only
// vftrender BUNDLE: M37 FUNCTION_POINTERS_RENDER on the GPU. A full-screen triangle whose vertex function picks a
// visible function from a vertex table (it gives the colour) and whose fragment function picks one from a fragment
// table by pixel column (it scales that colour). Every pixel is checked. Ends with VFTRENDER PASS|FAIL.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <IOKit/IOKitLib.h>

static NSString *const src = @"#include <metal_stdlib>\nusing namespace metal;\n"
    "struct V { float4 p [[position]]; float4 c; };\n"
    "[[visible]] float4 vred(uint i) { return float4(1, 0, 0, 1); }\n"
    "[[visible]] float4 vblue(uint i) { return float4(0, 0, 1, 1); }\n"
    "[[visible]] float4 fhalf(float4 c) { return c * 0.5; }\n"
    "[[visible]] float4 fsame(float4 c) { return c; }\n"
    "vertex V vs(uint vid [[vertex_id]], constant uint &pick [[buffer(1)]],\n"
    "            visible_function_table<float4(uint)> vt [[buffer(0)]]) {\n"
    "  float2 q = float2((vid << 1) & 2, vid & 2); V o; o.p = float4(q * 2 - 1, 0, 1); o.c = vt[pick](vid); return o; }\n"
    "fragment float4 fs(V in [[stage_in]], visible_function_table<float4(float4)> ft [[buffer(0)]]) {\n"
    "  return ft[uint(in.p.x) & 1](in.c); }\n";

int main(int argc, char **argv) { @autoreleasepool {
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (argc < 2) { printf("usage: vftrender BUNDLE\nVFTRENDER FAIL usage\n"); return 2; }
    NSBundle *b = [NSBundle bundleWithPath:@(argv[1])]; NSError *e = nil;
    if (![b loadAndReturnError:&e]) { printf("VFTRENDER FAIL bundle: %s\n", e.localizedDescription.UTF8String); return 1; }
    io_service_t svc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("NVGAccelerator"));
    id<MTLDevice> d = svc ? [[b.principalClass alloc] performSelector:@selector(initWithAcceleratorPort:) withObject:(__bridge id)(void *)(uintptr_t)svc] : nil;
    if (!d) { printf("VFTRENDER FAIL no NVGMTLDevice\n"); return 1; }
    printf("supportsFunctionPointersFromRender = %d\n", (int)d.supportsFunctionPointersFromRender);
    id<MTLLibrary> lib = [d newLibraryWithSource:src options:nil error:&e];
    if (!lib) { printf("VFTRENDER FAIL library: %s\n", e.localizedDescription.UTF8String); return 1; }
    id<MTLFunction> vred = [lib newFunctionWithName:@"vred"], vblue = [lib newFunctionWithName:@"vblue"];
    id<MTLFunction> fhalf = [lib newFunctionWithName:@"fhalf"], fsame = [lib newFunctionWithName:@"fsame"];
    MTLRenderPipelineDescriptor *pd = [MTLRenderPipelineDescriptor new];
    pd.vertexFunction = [lib newFunctionWithName:@"vs"]; pd.fragmentFunction = [lib newFunctionWithName:@"fs"];
    pd.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA8Unorm;
    MTLLinkedFunctions *vl = [MTLLinkedFunctions linkedFunctions]; vl.functions = @[vred, vblue]; pd.vertexLinkedFunctions = vl;
    MTLLinkedFunctions *fl = [MTLLinkedFunctions linkedFunctions]; fl.functions = @[fhalf, fsame]; pd.fragmentLinkedFunctions = fl;
    id<MTLRenderPipelineState> p = [d newRenderPipelineStateWithDescriptor:pd error:&e];
    if (!p) { printf("VFTRENDER FAIL pipeline: %s\n", e.localizedDescription.UTF8String); return 1; }
    MTLVisibleFunctionTableDescriptor *td = [MTLVisibleFunctionTableDescriptor new]; td.functionCount = 2;
    id<MTLVisibleFunctionTable> vt = [p newVisibleFunctionTableWithDescriptor:td stage:MTLRenderStageVertex];
    id<MTLVisibleFunctionTable> ft = [p newVisibleFunctionTableWithDescriptor:td stage:MTLRenderStageFragment];
    if (!vt || !ft) { printf("VFTRENDER FAIL no table\n"); return 1; }
    /* entries in reverse order, so a translator that ignores the table and calls by position shows it */
    [vt setFunction:[p functionHandleWithFunction:vblue stage:MTLRenderStageVertex] atIndex:0];
    [vt setFunction:[p functionHandleWithFunction:vred stage:MTLRenderStageVertex] atIndex:1];
    [ft setFunction:[p functionHandleWithFunction:fsame stage:MTLRenderStageFragment] atIndex:0];
    [ft setFunction:[p functionHandleWithFunction:fhalf stage:MTLRenderStageFragment] atIndex:1];
    const NSUInteger W = 64, H = 64; int fails = 0;
    MTLTextureDescriptor *xd = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:W height:H mipmapped:NO];
    xd.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead; xd.storageMode = MTLStorageModeShared;
    id<MTLCommandQueue> q = [d newCommandQueue];
    for (uint32_t pick = 0; pick < 2; pick++) {
        id<MTLTexture> t = [d newTextureWithDescriptor:xd];
        MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
        rp.colorAttachments[0].texture = t; rp.colorAttachments[0].loadAction = MTLLoadActionClear;
        rp.colorAttachments[0].clearColor = MTLClearColorMake(0, 1, 0, 1); rp.colorAttachments[0].storeAction = MTLStoreActionStore;
        id<MTLCommandBuffer> cb = [q commandBuffer]; id<MTLRenderCommandEncoder> r = [cb renderCommandEncoderWithDescriptor:rp];
        [r setRenderPipelineState:p];
        [r setVertexVisibleFunctionTable:vt atBufferIndex:0]; [r setVertexBytes:&pick length:4 atIndex:1];
        [r setFragmentVisibleFunctionTable:ft atBufferIndex:0];
        [r drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3]; [r endEncoding];
        [cb commit]; [cb waitUntilCompleted];
        if (cb.status != MTLCommandBufferStatusCompleted) { printf("pick %u: command buffer: %s\n", pick, cb.error.localizedDescription.UTF8String); fails++; continue; }
        static uint8_t px[W * H * 4]; [t getBytes:px bytesPerRow:W * 4 fromRegion:MTLRegionMake2D(0, 0, W, H) mipmapLevel:0];
        /* pick 0 -> vblue, pick 1 -> vred; even columns full (fsame), odd columns half (fhalf) */
        int wrong = 0;
        for (NSUInteger y = 0; y < H; y++) for (NSUInteger x = 0; x < W; x++) {
            const uint8_t *c = px + 4 * (y * W + x); const int full = x & 1 ? 128 : 255, tol = 2;
            const int wr = pick ? full : 0, wb = pick ? 0 : full;
            wrong += abs(c[0] - wr) > tol || c[1] > tol || abs(c[2] - wb) > tol || abs(c[3] - full) > tol;   /* fhalf halves alpha too */
        }
        const uint8_t *c0 = px, *c1 = px + 4;
        printf("pick %u (%s): %d of %lu wrong; pixel 0 = %u,%u,%u,%u, pixel 1 = %u,%u,%u,%u\n", pick, pick ? "red" : "blue", wrong,
               (unsigned long)(W * H), c0[0], c0[1], c0[2], c0[3], c1[0], c1[1], c1[2], c1[3]);
        fails += wrong != 0;
    }
    printf("VFTRENDER %s\n", fails ? "FAIL" : "PASS");
    return fails ? 1 : 0;
} }
