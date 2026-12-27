// SPDX-License-Identifier: GPL-3.0-only
// icbgpu BUNDLE: M12 phase 2 on the GPU. A kernel encodes a render indirect command buffer (Apple's encode intrinsics):
// tiles 0-3 plain draws, 4-5 indexed draws (16-bit indices), slot 6 reset after a CPU draw, slot 7 left as the CPU
// encoded it. Then a render pass executes the ICB with the encoder's buffers. 8 tiles of 16x32 pixels: each must be
// its instance's colour, tile 6 the clear colour. Part 2: an ICB with inheritBuffers NO, whose kernel sets each
// command's own vertex buffers (positions, a colour table moved by the slot) and fragment buffer (a factor): tile i
// is colour 7-i, halved on odd slots. Part 3: a kernel encodes a compute ICB (inheritBuffers NO): slots 0-3 dispatch
// 2 threadgroups of 32, 4-5 dispatch 64 threads, 6 is reset, 7 is the CPU's; each writes 1000 * slot + thread into its
// own 64 words. Part 4: the same ICB with a range the GPU wrote ({2, 3}): only slots 2-4 write. Ends with ICBGPU PASS|FAIL.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <IOKit/IOKitLib.h>

static NSString *const src = @"#include <metal_stdlib>\nusing namespace metal;\n"
    "struct A { command_buffer cmd; render_pipeline_state pso; device const ushort *idx; };\n"
    "kernel void enc(device A &a [[buffer(0)]], uint i [[thread_position_in_grid]]) {\n"
    "  render_command c(a.cmd, i);\n"
    "  if (i == 6) { c.reset(); return; }\n"
    "  if (i == 7) return;\n"
    "  c.set_render_pipeline_state(a.pso);\n"
    "  if (i < 4) c.draw_primitives(primitive_type::triangle, 6 * i, 6, 1, i);\n"
    "  else c.draw_indexed_primitives(primitive_type::triangle, 6, a.idx + 6 * i, 1, 0, i);\n"
    "}\n"
    "struct V { float4 p [[position]]; float4 c; };\n"
    "vertex V vs(uint vid [[vertex_id]], uint iid [[instance_id]], device const float2 *pos [[buffer(0)]], device const float4 *col [[buffer(1)]]) {\n"
    "  V o; o.p = float4(pos[vid], 0, 1); o.c = col[iid]; return o; }\n"
    "fragment float4 fs(V in [[stage_in]]) { return in.c; }\n"
    "fragment float4 fs2(V in [[stage_in]], constant float4 &m [[buffer(0)]]) { return in.c * m; }\n"
    "struct B { command_buffer cmd; render_pipeline_state pso; device const float2 *pos; device const float4 *col; constant float4 *mul; };\n"
    "kernel void enc2(device B &a [[buffer(0)]], uint i [[thread_position_in_grid]]) {\n"
    "  render_command c(a.cmd, i);\n"
    "  c.set_render_pipeline_state(a.pso);\n"
    "  c.set_vertex_buffer(a.pos, 0); c.set_vertex_buffer(a.col + (7 - i), 1); c.set_fragment_buffer(a.mul + (i & 1), 0);\n"
    "  c.draw_primitives(primitive_type::triangle, 6 * i, 6, 1, 0);\n"
    "}\n"
    "kernel void work(device uint *o [[buffer(0)]], device const uint *v [[buffer(1)]], uint t [[thread_position_in_grid]]) { o[t] = v[0] + t; }\n"
    "struct C { command_buffer cmd; compute_pipeline_state kps; device uint *out; device const uint *val; };\n"
    "kernel void enc3(device C &a [[buffer(0)]], uint i [[thread_position_in_grid]]) {\n"
    "  compute_command c(a.cmd, i);\n"
    "  if (i == 6) { c.reset(); return; }\n"
    "  if (i == 7) return;\n"
    "  c.set_compute_pipeline_state(a.kps);\n"
    "  c.set_kernel_buffer(a.out + 64 * i, 0); c.set_kernel_buffer(a.val + i, 1);\n"
    "  if (i < 4) c.concurrent_dispatch_threadgroups(uint3(2, 1, 1), uint3(32, 1, 1));\n"
    "  else c.concurrent_dispatch_threads(uint3(64, 1, 1), uint3(32, 1, 1));\n"
    "}\n";

int main(int argc, char **argv) { @autoreleasepool {
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (argc < 2) { printf("usage: icbgpu BUNDLE\nICBGPU FAIL usage\n"); return 2; }
    NSBundle *b = [NSBundle bundleWithPath:@(argv[1])]; NSError *e = nil;
    if (![b loadAndReturnError:&e]) { printf("ICBGPU FAIL bundle: %s\n", e.localizedDescription.UTF8String); return 1; }
    io_service_t svc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("NVGAccelerator"));
    id<MTLDevice> d = svc ? [[b.principalClass alloc] performSelector:@selector(initWithAcceleratorPort:) withObject:(__bridge id)(void *)(uintptr_t)svc] : nil;
    if (!d) { printf("ICBGPU FAIL no NVGMTLDevice\n"); return 1; }
    MTLCompileOptions *o = [MTLCompileOptions new]; o.languageVersion = MTLLanguageVersion3_1;
    id<MTLLibrary> lib = [d newLibraryWithSource:src options:o error:&e];
    if (!lib) { printf("ICBGPU FAIL library: %s\n", e.localizedDescription.UTF8String); return 1; }
    id<MTLComputePipelineState> kp = [d newComputePipelineStateWithFunction:[lib newFunctionWithName:@"enc"] error:&e];
    if (!kp) { printf("ICBGPU FAIL kernel: %s\n", e.localizedDescription.UTF8String); return 1; }
    MTLRenderPipelineDescriptor *pd = [MTLRenderPipelineDescriptor new];
    pd.vertexFunction = [lib newFunctionWithName:@"vs"]; pd.fragmentFunction = [lib newFunctionWithName:@"fs"];
    pd.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA8Unorm; pd.supportIndirectCommandBuffers = YES;
    id<MTLRenderPipelineState> rp = [d newRenderPipelineStateWithDescriptor:pd error:&e];
    if (!rp) { printf("ICBGPU FAIL pipeline: %s\n", e.localizedDescription.UTF8String); return 1; }
    enum { T = 8, W = 128, H = 32 };
    /* tile k: x in [k*16, k*16+16) pixels, the whole height */
    float pos[T * 6][2];
    for (int k = 0; k < T; k++) {
        float x0 = -1 + 2.0f * k / T, x1 = -1 + 2.0f * (k + 1) / T;
        float q[6][2] = { { x0, -1 }, { x1, -1 }, { x1, 1 }, { x0, -1 }, { x1, 1 }, { x0, 1 } };
        memcpy(pos[6 * k], q, sizeof q);
    }
    float col[T][4];
    for (int k = 0; k < T; k++) { col[k][0] = (k & 1) ? 1 : 0.25f; col[k][1] = (k & 2) ? 1 : 0.25f; col[k][2] = (k & 4) ? 1 : 0.25f; col[k][3] = 1; }
    uint16_t idx[T * 6]; for (int j = 0; j < T * 6; j++) idx[j] = (uint16_t)j;
    id<MTLBuffer> pb = [d newBufferWithBytes:pos length:sizeof pos options:MTLResourceStorageModeShared];
    id<MTLBuffer> cbuf = [d newBufferWithBytes:col length:sizeof col options:MTLResourceStorageModeShared];
    id<MTLBuffer> ib = [d newBufferWithBytes:idx length:sizeof idx options:MTLResourceStorageModeShared];
    MTLIndirectCommandBufferDescriptor *idesc = [MTLIndirectCommandBufferDescriptor new];
    idesc.commandTypes = MTLIndirectCommandTypeDraw | MTLIndirectCommandTypeDrawIndexed;
    idesc.inheritBuffers = YES; idesc.inheritPipelineState = NO;
    id<MTLIndirectCommandBuffer> icb = [d newIndirectCommandBufferWithDescriptor:idesc maxCommandCount:T options:0];
    if (!icb) { printf("ICBGPU FAIL no ICB\n"); return 1; }
    /* the CPU encodes tiles 6 and 7; the kernel resets 6 and leaves 7 */
    for (NSUInteger k = 6; k < 8; k++) {
        id<MTLIndirectRenderCommand> c = [icb indirectRenderCommandAtIndex:k];
        [c setRenderPipelineState:rp];
        [c drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:6 * k vertexCount:6 instanceCount:1 baseInstance:k];
    }
    struct { uint64_t cmd, pso, idx; } args = { icb.gpuResourceID._impl, rp.gpuResourceID._impl, ib.gpuAddress };
    printf("icb 0x%llx pso 0x%llx idx 0x%llx\n", (unsigned long long)args.cmd, (unsigned long long)args.pso, (unsigned long long)args.idx);
    if (!args.cmd) { printf("ICBGPU FAIL gpuResourceID 0\n"); return 1; }
    id<MTLBuffer> ab = [d newBufferWithBytes:&args length:sizeof args options:MTLResourceStorageModeShared];
    MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:W height:H mipmapped:NO];
    td.usage = MTLTextureUsageRenderTarget; td.storageMode = MTLStorageModeShared;
    id<MTLTexture> t = [d newTextureWithDescriptor:td];
    id<MTLCommandQueue> q = [d newCommandQueue];
    id<MTLCommandBuffer> cb = [q commandBuffer];
    id<MTLComputeCommandEncoder> ce = [cb computeCommandEncoder];
    [ce setComputePipelineState:kp]; [ce setBuffer:ab offset:0 atIndex:0];
    [ce useResource:icb usage:MTLResourceUsageWrite]; [ce useResource:ib usage:MTLResourceUsageRead];
    [ce dispatchThreads:MTLSizeMake(T, 1, 1) threadsPerThreadgroup:MTLSizeMake(T, 1, 1)]; [ce endEncoding];
    MTLRenderPassDescriptor *rpd = [MTLRenderPassDescriptor renderPassDescriptor];
    rpd.colorAttachments[0].texture = t; rpd.colorAttachments[0].loadAction = MTLLoadActionClear;
    rpd.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 1); rpd.colorAttachments[0].storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> re = [cb renderCommandEncoderWithDescriptor:rpd];
    [re setVertexBuffer:pb offset:0 atIndex:0]; [re setVertexBuffer:cbuf offset:0 atIndex:1];
    [re useResource:ib usage:MTLResourceUsageRead stages:MTLRenderStageVertex];
    [re executeCommandsInBuffer:icb withRange:NSMakeRange(0, T)];
    [re endEncoding];
    [cb commit]; [cb waitUntilCompleted];
    if (cb.status != MTLCommandBufferStatusCompleted) { printf("ICBGPU FAIL command buffer: %s\n", cb.error.localizedDescription.UTF8String); return 1; }
    static uint8_t px[W * H * 4];
    [t getBytes:px bytesPerRow:W * 4 fromRegion:MTLRegionMake2D(0, 0, W, H) mipmapLevel:0];
    int fails = 0;
    for (int k = 0; k < T; k++) {
        int wrong = 0;
        uint8_t want[4];
        for (int c = 0; c < 4; c++) want[c] = k == 6 ? (c == 3 ? 255 : 0) : (uint8_t)(col[k][c] * 255.0f + 0.5f);
        for (int y = 0; y < H; y++) for (int x = k * 16; x < k * 16 + 16; x++) {
            const uint8_t *p = px + 4 * (y * W + x);
            for (int c = 0; c < 4; c++) if (abs(p[c] - want[c]) > 2) { wrong++; break; }
        }
        const uint8_t *p = px + 4 * (H / 2 * W + k * 16 + 8);
        printf("tile %d (%s): %d of %d wrong, centre %u,%u,%u,%u, want %u,%u,%u,%u\n", k,
               k < 4 ? "kernel draw" : k < 6 ? "kernel indexed" : k == 6 ? "kernel reset" : "CPU draw", wrong, 16 * H,
               p[0], p[1], p[2], p[3], want[0], want[1], want[2], want[3]);
        fails += wrong != 0;
    }
    /* part 2: each command's own buffers */
    id<MTLComputePipelineState> kp2 = [d newComputePipelineStateWithFunction:[lib newFunctionWithName:@"enc2"] error:&e];
    pd.fragmentFunction = [lib newFunctionWithName:@"fs2"];
    id<MTLRenderPipelineState> rp2 = kp2 ? [d newRenderPipelineStateWithDescriptor:pd error:&e] : nil;
    if (!kp2 || !rp2) { printf("part 2 FAIL: %s\n", e.localizedDescription.UTF8String); fails++; }
    else {
        MTLIndirectCommandBufferDescriptor *d2 = [MTLIndirectCommandBufferDescriptor new];
        d2.commandTypes = MTLIndirectCommandTypeDraw; d2.inheritBuffers = NO; d2.inheritPipelineState = NO;
        d2.maxVertexBufferBindCount = 2; d2.maxFragmentBufferBindCount = 1;
        id<MTLIndirectCommandBuffer> icb2 = [d newIndirectCommandBufferWithDescriptor:d2 maxCommandCount:T options:0];
        const float mul[2][4] = { { 1, 1, 1, 1 }, { 0.5f, 0.5f, 0.5f, 1 } };
        id<MTLBuffer> mb = [d newBufferWithBytes:mul length:sizeof mul options:MTLResourceStorageModeShared];
        struct { uint64_t cmd, pso, pos, col, mul; } a2 = { icb2.gpuResourceID._impl, rp2.gpuResourceID._impl, pb.gpuAddress, cbuf.gpuAddress, mb.gpuAddress };
        id<MTLBuffer> ab2 = [d newBufferWithBytes:&a2 length:sizeof a2 options:MTLResourceStorageModeShared];
        id<MTLTexture> t2 = [d newTextureWithDescriptor:td];
        id<MTLCommandBuffer> cb2 = [q commandBuffer];
        id<MTLComputeCommandEncoder> c2 = [cb2 computeCommandEncoder];
        [c2 setComputePipelineState:kp2]; [c2 setBuffer:ab2 offset:0 atIndex:0]; [c2 useResource:icb2 usage:MTLResourceUsageWrite];
        [c2 dispatchThreads:MTLSizeMake(T, 1, 1) threadsPerThreadgroup:MTLSizeMake(T, 1, 1)]; [c2 endEncoding];
        rpd.colorAttachments[0].texture = t2;
        id<MTLRenderCommandEncoder> r2 = [cb2 renderCommandEncoderWithDescriptor:rpd];
        [r2 useResource:pb usage:MTLResourceUsageRead stages:MTLRenderStageVertex];
        [r2 useResource:cbuf usage:MTLResourceUsageRead stages:MTLRenderStageVertex];
        [r2 useResource:mb usage:MTLResourceUsageRead stages:MTLRenderStageFragment];
        [r2 executeCommandsInBuffer:icb2 withRange:NSMakeRange(0, T)];
        [r2 endEncoding];
        [cb2 commit]; [cb2 waitUntilCompleted];
        if (cb2.status != MTLCommandBufferStatusCompleted) { printf("part 2 FAIL command buffer: %s\n", cb2.error.localizedDescription.UTF8String); fails++; }
        else {
            [t2 getBytes:px bytesPerRow:W * 4 fromRegion:MTLRegionMake2D(0, 0, W, H) mipmapLevel:0];
            for (int k = 0; k < T; k++) {
                int wrong = 0; uint8_t want[4];
                for (int c = 0; c < 4; c++) want[c] = (uint8_t)(col[7 - k][c] * mul[k & 1][c] * 255.0f + 0.5f);
                for (int y = 0; y < H; y++) for (int x = k * 16; x < k * 16 + 16; x++) {
                    const uint8_t *p = px + 4 * (y * W + x);
                    for (int c = 0; c < 4; c++) if (abs(p[c] - want[c]) > 2) { wrong++; break; }
                }
                const uint8_t *p = px + 4 * (H / 2 * W + k * 16 + 8);
                printf("own-buffers tile %d: %d of %d wrong, centre %u,%u,%u,%u, want %u,%u,%u,%u\n", k, wrong, 16 * H,
                       p[0], p[1], p[2], p[3], want[0], want[1], want[2], want[3]);
                fails += wrong != 0;
            }
        }
    }
    /* part 3: a compute ICB a kernel encodes; part 4: its execution with a range the GPU wrote */
    {
        MTLComputePipelineDescriptor *wd = [MTLComputePipelineDescriptor new];
        wd.computeFunction = [lib newFunctionWithName:@"work"]; wd.supportIndirectCommandBuffers = YES;
        id<MTLComputePipelineState> wp = [d newComputePipelineStateWithDescriptor:wd options:0 reflection:nil error:&e];
        id<MTLComputePipelineState> kp3 = [d newComputePipelineStateWithFunction:[lib newFunctionWithName:@"enc3"] error:&e];
        if (!wp || !kp3) { printf("part 3 FAIL: %s\n", e.localizedDescription.UTF8String); fails++; }
        MTLIndirectCommandBufferDescriptor *cd = [MTLIndirectCommandBufferDescriptor new];
        cd.commandTypes = MTLIndirectCommandTypeConcurrentDispatch | MTLIndirectCommandTypeConcurrentDispatchThreads;
        cd.inheritBuffers = NO; cd.inheritPipelineState = NO; cd.maxKernelBufferBindCount = 2;
        id<MTLIndirectCommandBuffer> ci = wp && kp3 ? [d newIndirectCommandBufferWithDescriptor:cd maxCommandCount:8 options:MTLResourceStorageModeShared] : nil;
        if (wp && kp3 && !ci) { printf("part 3 FAIL: no compute ICB\n"); fails++; }
        for (int part = 3; ci && part <= 4; part++) {
            id<MTLBuffer> out = [d newBufferWithLength:8 * 64 * 4 options:MTLResourceStorageModeShared];
            memset(out.contents, 0xff, 8 * 64 * 4);
            id<MTLBuffer> val = [d newBufferWithLength:8 * 4 options:MTLResourceStorageModeShared];
            for (int i = 0; i < 8; i++) ((uint32_t *)val.contents)[i] = 1000u * i;
            /* slot 7: the CPU's command */
            id<MTLIndirectComputeCommand> c7 = [ci indirectComputeCommandAtIndex:7];
            [c7 setComputePipelineState:wp];
            [c7 setKernelBuffer:out offset:7 * 64 * 4 atIndex:0]; [c7 setKernelBuffer:val offset:7 * 4 atIndex:1];
            [c7 concurrentDispatchThreadgroups:MTLSizeMake(2, 1, 1) threadsPerThreadgroup:MTLSizeMake(32, 1, 1)];
            struct { uint64_t cmd, kps, out, val; } ca = { ci.gpuResourceID._impl, wp.gpuResourceID._impl, out.gpuAddress, val.gpuAddress };
            id<MTLBuffer> ab = [d newBufferWithBytes:&ca length:sizeof ca options:MTLResourceStorageModeShared];
            const uint32_t rg[2] = { 2, 3 };
            id<MTLBuffer> rb = [d newBufferWithBytes:rg length:8 options:MTLResourceStorageModeShared];
            id<MTLCommandBuffer> cb3 = [q commandBuffer];
            id<MTLComputeCommandEncoder> ce = [cb3 computeCommandEncoder];
            [ce setComputePipelineState:kp3]; [ce setBuffer:ab offset:0 atIndex:0];
            [ce useResource:ci usage:MTLResourceUsageWrite];
            [ce dispatchThreads:MTLSizeMake(7, 1, 1) threadsPerThreadgroup:MTLSizeMake(7, 1, 1)];
            [ce endEncoding];
            ce = [cb3 computeCommandEncoder];
            [ce useResource:out usage:MTLResourceUsageWrite]; [ce useResource:val usage:MTLResourceUsageRead];
            if (part == 3) [ce executeCommandsInBuffer:ci withRange:NSMakeRange(0, 8)];
            else [ce executeCommandsInBuffer:ci indirectBuffer:rb indirectBufferOffset:0];
            [ce endEncoding];
            [cb3 commit]; [cb3 waitUntilCompleted];
            if (cb3.status != MTLCommandBufferStatusCompleted) { printf("part %d FAIL command buffer: %s\n", part, cb3.error.localizedDescription.UTF8String); fails++; continue; }
            const uint32_t *o = out.contents;
            for (int i = 0; i < 8; i++) {
                const int runs = part == 3 ? i != 6 : (i >= 2 && i <= 4);
                int wrong = 0;
                for (int t = 0; t < 64; t++) if (o[64 * i + t] != (runs ? 1000u * i + t : 0xffffffffu)) wrong++;
                printf("%s slot %d: %d of 64 wrong (first %u, want %u)\n", part == 3 ? "compute" : "compute-range", i, wrong, o[64 * i],
                       runs ? 1000u * i : 0xffffffffu);
                fails += wrong != 0;
            }
        }
    }
    printf("ICBGPU %s\n", fails ? "FAIL" : "PASS");
    return fails ? 1 : 0;
} }
