// SPDX-License-Identifier: GPL-3.0-only
// tessst BUNDLE: M43 on the GPU. Post-tessellation vertex functions (quad patches, 4 of them) that store to device
// memory only (st), load and store it (rst), write a storage texture (ss) or only read one (sl): the evaluation stages
// whose S3 state pb50 measured (k1-results/m43t-20261220). Every value and every pixel is checked. Ends with TESSST PASS|FAIL.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <IOKit/IOKitLib.h>

static NSString *const src = @"#include <metal_stdlib>\nusing namespace metal;\n"
    "struct CP { float4 p [[attribute(0)]]; };\n"
    "struct V { float4 p [[position]]; float4 c; };\n"
    "V at(patch_control_point<CP> cp, float2 uv) {\n"
    "  float4 a = mix(cp[0].p, cp[1].p, uv.x), b = mix(cp[3].p, cp[2].p, uv.x); V o; o.p = mix(a, b, uv.y); o.c = float4(0, 1, 0, 1); return o; }\n"
    "[[patch(quad, 4)]] vertex V te_plain(patch_control_point<CP> cp [[stage_in]], float2 uv [[position_in_patch]]) { return at(cp, uv); }\n"
    "[[patch(quad, 4)]] vertex V te_st(patch_control_point<CP> cp [[stage_in]], float2 uv [[position_in_patch]], uint pid [[patch_id]],\n"
    "                                  device uint *out [[buffer(1)]]) { out[pid] = 1000 + pid; return at(cp, uv); }\n"
    "[[patch(quad, 4)]] vertex V te_rst(patch_control_point<CP> cp [[stage_in]], float2 uv [[position_in_patch]], uint pid [[patch_id]],\n"
    "                                   device uint *out [[buffer(1)]], device const uint *in [[buffer(2)]]) { out[pid] = in[pid] + 1; return at(cp, uv); }\n"
    "[[patch(quad, 4)]] vertex V te_ss(patch_control_point<CP> cp [[stage_in]], float2 uv [[position_in_patch]], uint pid [[patch_id]],\n"
    "                                  texture2d<uint, access::write> t [[texture(0)]]) { t.write(uint4(2000 + pid, 0, 0, 0), uint2(pid, 0)); return at(cp, uv); }\n"
    "[[patch(quad, 4)]] vertex V te_sl(patch_control_point<CP> cp [[stage_in]], float2 uv [[position_in_patch]], uint pid [[patch_id]],\n"
    "                                  texture2d<uint, access::read_write> t [[texture(0)]]) {\n"
    "  V o = at(cp, uv); o.c = float4(0, float(t.read(uint2(pid, 0)).x) / 255.0, 0, 1); return o; }\n"
    "fragment float4 fs(V in [[stage_in]]) { return in.c; }\n";

int main(int argc, char **argv) { @autoreleasepool {
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (argc < 2) { printf("usage: tessst BUNDLE\nTESSST FAIL usage\n"); return 2; }
    NSBundle *b = [NSBundle bundleWithPath:@(argv[1])]; NSError *e = nil;
    if (![b loadAndReturnError:&e]) { printf("TESSST FAIL bundle: %s\n", e.localizedDescription.UTF8String); return 1; }
    io_service_t svc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("NVGAccelerator"));
    id<MTLDevice> d = svc ? [[b.principalClass alloc] performSelector:@selector(initWithAcceleratorPort:) withObject:(__bridge id)(void *)(uintptr_t)svc] : nil;
    if (!d) { printf("TESSST FAIL no NVGMTLDevice\n"); return 1; }
    id<MTLLibrary> lib = [d newLibraryWithSource:src options:nil error:&e];
    if (!lib) { printf("TESSST FAIL library: %s\n", e.localizedDescription.UTF8String); return 1; }
    id<MTLCommandQueue> q = [d newCommandQueue];
    const NSUInteger W = 32, H = 32, NP = 4; int fails = 0;
    /* one full-screen quad patch, four times; factors 2 (half floats 0x4000) for every edge and the inside */
    const float cps[4][4] = { { -1, -1, 0.5, 1 }, { 1, -1, 0.5, 1 }, { 1, 1, 0.5, 1 }, { -1, 1, 0.5, 1 } };
    id<MTLBuffer> cpb = [d newBufferWithBytes:cps length:sizeof cps options:MTLResourceStorageModeShared];
    uint16_t fac[NP][6]; for (NSUInteger i = 0; i < NP; i++) for (int k = 0; k < 6; k++) fac[i][k] = 0x4000;
    id<MTLBuffer> fb = [d newBufferWithBytes:fac length:sizeof fac options:MTLResourceStorageModeShared];
    MTLVertexDescriptor *vd = [MTLVertexDescriptor vertexDescriptor];
    vd.attributes[0].format = MTLVertexFormatFloat4; vd.attributes[0].bufferIndex = 0; vd.attributes[0].offset = 0;
    vd.layouts[0].stride = 16; vd.layouts[0].stepFunction = MTLVertexStepFunctionPerPatchControlPoint;
    /* te_plain (no memory) beside the four, each with pow2 (Metal's default) and integer partitioning: which of the two a
     * failure follows */
    NSArray<NSString *> *names = @[ @"te_st", @"te_rst", @"te_ss", @"te_sl", @"te_plain" ];
    for (NSUInteger run = 0; run < 2 * names.count; run++) {
        const NSUInteger v = run % names.count; const int integer = run >= names.count;
        char nmb[32]; snprintf(nmb, sizeof nmb, "%s/%s", names[v].UTF8String, integer ? "int" : "pow2"); const char *nm = nmb;
        MTLRenderPipelineDescriptor *pd = [MTLRenderPipelineDescriptor new];
        pd.vertexFunction = [lib newFunctionWithName:names[v]]; pd.fragmentFunction = [lib newFunctionWithName:@"fs"];
        pd.vertexDescriptor = vd; pd.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA8Unorm;
        pd.tessellationFactorStepFunction = MTLTessellationFactorStepFunctionPerPatch; pd.maxTessellationFactor = 16;
        pd.tessellationPartitionMode = integer ? MTLTessellationPartitionModeInteger : MTLTessellationPartitionModePow2;
        id<MTLRenderPipelineState> p = [d newRenderPipelineStateWithDescriptor:pd error:&e];
        printf("pipeline %-14s %s\n", nm, p ? "ok" : e.localizedDescription.UTF8String);
        if (!p) { fails++; continue; }
        id<MTLBuffer> out = [d newBufferWithLength:4 * NP options:MTLResourceStorageModeShared]; memset(out.contents, 0, 4 * NP);
        uint32_t inv[NP] = { 10, 20, 30, 40 };
        id<MTLBuffer> in = [d newBufferWithBytes:inv length:sizeof inv options:MTLResourceStorageModeShared];
        MTLTextureDescriptor *sd = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatR32Uint width:NP height:1 mipmapped:NO];
        sd.usage = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite; sd.storageMode = MTLStorageModeShared;
        id<MTLTexture> st = [d newTextureWithDescriptor:sd];
        const uint32_t full[NP] = { 255, 255, 255, 255 };
        [st replaceRegion:MTLRegionMake2D(0, 0, NP, 1) mipmapLevel:0 withBytes:full bytesPerRow:4 * NP];
        MTLTextureDescriptor *xd = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:W height:H mipmapped:NO];
        xd.usage = MTLTextureUsageRenderTarget; xd.storageMode = MTLStorageModeShared;
        id<MTLTexture> rt = [d newTextureWithDescriptor:xd];
        MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
        rp.colorAttachments[0].texture = rt; rp.colorAttachments[0].loadAction = MTLLoadActionClear;
        rp.colorAttachments[0].clearColor = MTLClearColorMake(1, 0, 0, 1); rp.colorAttachments[0].storeAction = MTLStoreActionStore;
        id<MTLCommandBuffer> cb = [q commandBuffer]; id<MTLRenderCommandEncoder> r = [cb renderCommandEncoderWithDescriptor:rp];
        [r setRenderPipelineState:p];
        [r setVertexBuffer:cpb offset:0 atIndex:0]; [r setVertexBuffer:out offset:0 atIndex:1]; [r setVertexBuffer:in offset:0 atIndex:2];
        [r setVertexTexture:st atIndex:0];
        [r setTessellationFactorBuffer:fb offset:0 instanceStride:0];
        [r drawPatches:4 patchStart:0 patchCount:NP patchIndexBuffer:nil patchIndexBufferOffset:0 instanceCount:1 baseInstance:0];
        [r endEncoding];
        [cb commit]; [cb waitUntilCompleted];
        if (cb.status != MTLCommandBufferStatusCompleted) { printf("%s: command buffer: %s\n", nm, cb.error.localizedDescription.UTF8String); fails++; continue; }
        const uint32_t *o = out.contents; uint32_t tx[NP];
        [st getBytes:tx bytesPerRow:4 * NP fromRegion:MTLRegionMake2D(0, 0, NP, 1) mipmapLevel:0];
        static uint8_t px[W * H * 4]; [rt getBytes:px bytesPerRow:W * 4 fromRegion:MTLRegionMake2D(0, 0, W, H) mipmapLevel:0];
        int bad = 0, pbad = 0;
        for (NSUInteger i = 0; i < NP; i++) {
            if (v == 0) bad += o[i] != 1000 + i;
            if (v == 1) bad += o[i] != inv[i] + 1;
            if (v == 2) bad += tx[i] != 2000 + i;
        }
        for (NSUInteger i = 0; i < W * H; i++) pbad += px[4 * i] > 2 || px[4 * i + 1] < 253 || px[4 * i + 2] > 2;
        printf("%s: values %u %u %u %u, texture %u %u %u %u, %d values wrong, %d of %lu pixels not green\n", nm, o[0], o[1], o[2], o[3],
               tx[0], tx[1], tx[2], tx[3], bad, pbad, (unsigned long)(W * H));
        fails += bad || pbad;
    }
    printf("TESSST %s\n", fails ? "FAIL" : "PASS");
    return fails ? 1 : 0;
} }
