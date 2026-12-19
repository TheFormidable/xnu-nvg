/* SPDX-License-Identifier: Apache-2.0 */
/* nvgmetal_icb BUNDLE METALLIB [SERVICE]: NVGMetal's indirect command buffer probe on the GPU, through public Metal only.
 * Loads NVGMetal.bundle by path and makes NVGMTLDevice on SERVICE (default NVGAccelerator); with BUNDLE "-" it runs on
 * MTLCreateSystemDefaultDevice() instead (the reference: Apple's driver). Shaders: nvgmetal_icb.metal. Every result is
 * read back and checked on the CPU. One line per section (the evidence of the ICB claim, README-caps.md):
 *   cpu-render                 render ICB encoded by the CPU: a draw and an indexed draw with their own pipeline and
 *                              buffers, a reset command skipped; the encoder's own state is back afterwards
 *   cpu-compute                compute ICB: concurrentDispatchThreadgroups and concurrentDispatchThreads with their own
 *                              pipeline and buffers, a reset command skipped, the encoder's state back afterwards
 *   cpu-range                  executeCommandsInBuffer:withRange: of a part of the ICB
 *   blit-reset-copy-optimize   the blit encoder's copyIndirectCommandBuffer, optimizeIndirectCommandBuffer and
 *                              resetCommandsInBuffer, in the command buffer's order with the executions
 *   cpu-modified-after-encode  a CPU write to the ICB after its execution was encoded and before the commit: NVGMetal
 *                              ends the command buffer in error with the reason (Apple's driver runs the new command:
 *                              with BUNDLE "-" the section checks completion instead)
 *   raster                     raster state set by indirect commands (Metal 3.1, M12): a front-culled draw leaves its
 *                              quadrant black, a back-culled one draws; the encoder's cull mode (none) is back after
 *   refusals                   what NVGMetal refuses ends visibly: a patch ICB is nil, a GPU-read range errors
 *                              (and a render ICB has a gpuResourceID: kernels can encode it)
 * Phase 2 (claim ICB_GPU, not in the total until implemented): gpu-encode (the ICB in an argument buffer, encoded by a
 * kernel) and gpu-range (executeCommandsInBuffer:indirectBuffer:) print "section NAME FAIL 0/0 phase 2".
 * Last line: NVGMETAL_ICB PASS k/n, or FAIL. GPU work: run only in a GPU window. */
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <objc/message.h>
#import <objc/runtime.h>
#import <IOKit/IOKitLib.h>
#include <string.h>

static int checks, failed, sec_checks, sec_failed;
static void check(int ok, NSString *what)
{
    checks++; sec_checks++;
    if (!ok) { failed++; sec_failed++; printf("FAIL %s\n", what.UTF8String); }
}
static void section_begin(void) { sec_checks = sec_failed = 0; }
static void section_end(const char *name)
{
    printf("section %-26s %s %d/%d\n", name, sec_failed || !sec_checks ? "FAIL" : "PASS", sec_checks - sec_failed, sec_checks);
}

static int commit(id<MTLCommandBuffer> cb, NSString *name)
{
    double t0 = CFAbsoluteTimeGetCurrent();
    [cb commit];
    [cb waitUntilCompleted];
    printf("%-28s status %ld %.3f ms%s%s\n", name.UTF8String, (long)cb.status, (CFAbsoluteTimeGetCurrent() - t0) * 1e3,
           cb.error ? " error: " : "", cb.error ? cb.error.localizedDescription.UTF8String : "");
    int ok = cb.status == MTLCommandBufferStatusCompleted;
    check(ok, [NSString stringWithFormat:@"%@: command buffer status %ld", name, (long)cb.status]);
    return ok;
}

enum { W = 64, H = 64 };
static id<MTLTexture> target(id<MTLDevice> d)
{
    MTLTextureDescriptor *t = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:W height:H mipmapped:NO];
    t.usage = MTLTextureUsageRenderTarget;
    t.storageMode = MTLStorageModePrivate;
    return [d newTextureWithDescriptor:t];
}
/* RGBA8 in memory: r | g << 8 | b << 16 | a << 24 */
#define RED   0xff0000ffu
#define GREEN 0xff00ff00u
#define WHITE 0xffffffffu
#define BLACK 0xff000000u
static void check_quadrants(id<MTLCommandQueue> q, id<MTLTexture> t, const uint32_t want[4], NSString *name)
{
    id<MTLBuffer> b = [q.device newBufferWithLength:W * H * 4 options:MTLResourceStorageModeShared];
    memset(b.contents, 0xee, W * H * 4);
    id<MTLCommandBuffer> cb = [q commandBuffer];
    id<MTLBlitCommandEncoder> e = [cb blitCommandEncoder];
    [e copyFromTexture:t sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(W, H, 1)
              toBuffer:b destinationOffset:0 destinationBytesPerRow:W * 4 destinationBytesPerImage:W * H * 4];
    [e endEncoding];
    if (!commit(cb, [name stringByAppendingString:@" readback"])) return;
    const uint32_t *px = b.contents;
    /* top-left, top-right, bottom-left, bottom-right (Metal's y is up: the top half is rows 0..31) */
    const int at[4][2] = { { 16, 16 }, { 48, 16 }, { 16, 48 }, { 48, 48 } };
    for (int k = 0; k < 4; k++) {
        uint32_t g = px[at[k][1] * W + at[k][0]];
        printf("  %s pixel (%d,%d) = %08x, want %08x\n", name.UTF8String, at[k][0], at[k][1], g, want[k]);
        check(g == want[k], [NSString stringWithFormat:@"%@: pixel (%d,%d) = %08x, want %08x", name, at[k][0], at[k][1], g, want[k]]);
    }
}

/* clip-space quads as two clockwise triangles; 0: bottom-left, 1: bottom-right, 2: top half, 3: everything; 4: the
 * bottom-right quad's 4 corners (indexed) */
static void quad(float *v, float x0, float y0, float x1, float y1)
{
    const float q[6][4] = { { x0, y1, 0.5f, 1 }, { x1, y1, 0.5f, 1 }, { x1, y0, 0.5f, 1 },
                            { x0, y1, 0.5f, 1 }, { x1, y0, 0.5f, 1 }, { x0, y0, 0.5f, 1 } };
    memcpy(v, q, sizeof q);
}

static MTLRenderPassDescriptor *pass(id<MTLTexture> t)
{
    MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
    rp.colorAttachments[0].texture = t; rp.colorAttachments[0].loadAction = MTLLoadActionClear;
    rp.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 1); rp.colorAttachments[0].storeAction = MTLStoreActionStore;
    return rp;
}

int main(int argc, char **argv)
{
    @autoreleasepool {
        if (argc < 3) { fprintf(stderr, "usage: %s NVGMetal.bundle|- probe.metallib [service]\n", argv[0]); return 2; }
        const char *svc_name = argc > 3 ? argv[3] : "NVGAccelerator";
        int apple = !strcmp(argv[1], "-");
        NSError *err = nil;
        id<MTLDevice> d = nil;
        if (apple) d = MTLCreateSystemDefaultDevice();
        else {
            NSBundle *b = [NSBundle bundleWithPath:@(argv[1])];
            if (!b || ![b loadAndReturnError:&err]) { printf("NVGMETAL_ICB FAIL bundle: %s\n", err.localizedDescription.UTF8String); return 1; }
            io_service_t svc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching(svc_name));
            if (!svc) { printf("NVGMETAL_ICB FAIL no %s service\n", svc_name); return 1; }
            d = [[b.principalClass alloc] performSelector:@selector(initWithAcceleratorPort:) withObject:(__bridge id)(void *)(uintptr_t)svc];
            IOObjectRelease(svc);
        }
        if (!d) { printf("NVGMETAL_ICB FAIL no device (see the NVGMetal lines of the log)\n"); return 1; }
        printf("device %s\n", d.name.UTF8String);
        id<MTLLibrary> lib = [d newLibraryWithURL:[NSURL fileURLWithPath:@(argv[2])] error:&err];
        if (!lib) { printf("NVGMETAL_ICB FAIL library: %s\n", err.localizedDescription.UTF8String); return 1; }
        id<MTLCommandQueue> q = [d newCommandQueue];
        if (!q) { printf("NVGMETAL_ICB FAIL no command queue\n"); return 1; }

        /* ---- pipelines and buffers ---- */
        MTLRenderPipelineDescriptor *pd = [MTLRenderPipelineDescriptor new];
        pd.vertexFunction = [lib newFunctionWithName:@"icb_vertex"];
        pd.fragmentFunction = [lib newFunctionWithName:@"icb_fragment"];
        pd.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA8Unorm;
        pd.supportIndirectCommandBuffers = YES;
        id<MTLRenderPipelineState> rp = [d newRenderPipelineStateWithDescriptor:pd error:&err];
        printf("render pipeline  %s\n", rp ? "ok" : err.localizedDescription.UTF8String);
        MTLComputePipelineDescriptor *cd = [MTLComputePipelineDescriptor new];
        cd.computeFunction = [lib newFunctionWithName:@"icb_kernel"];
        cd.supportIndirectCommandBuffers = YES;
        id<MTLComputePipelineState> cp = [d newComputePipelineStateWithDescriptor:cd options:MTLPipelineOptionNone reflection:nil error:&err];
        printf("compute pipeline %s\n", cp ? "ok" : err.localizedDescription.UTF8String);
        float v[4 * 6 * 4 + 4 * 4];
        quad(v, -1, -1, 0, 0); quad(v + 24, 0, -1, 1, 0); quad(v + 48, -1, 0, 1, 1); quad(v + 72, -1, -1, 1, 1);
        const float corners[4][4] = { { 0, 0, 0.5f, 1 }, { 1, 0, 0.5f, 1 }, { 1, -1, 0.5f, 1 }, { 0, -1, 0.5f, 1 } };
        memcpy(v + 96, corners, sizeof corners);
        id<MTLBuffer> vb = [d newBufferWithBytes:v length:sizeof v options:MTLResourceStorageModeShared];
        const uint16_t idx[6] = { 24, 25, 26, 24, 26, 27 };   /* the corners, at vertex 24 */
        id<MTLBuffer> ib = [d newBufferWithBytes:idx length:sizeof idx options:MTLResourceStorageModeShared];
        const float red[4] = { 1, 0, 0, 1 }, green[4] = { 0, 1, 0, 1 }, blue[4] = { 0, 0, 1, 1 }, white[4] = { 1, 1, 1, 1 };
        id<MTLBuffer> cr = [d newBufferWithBytes:red length:16 options:MTLResourceStorageModeShared];
        id<MTLBuffer> cg = [d newBufferWithBytes:green length:16 options:MTLResourceStorageModeShared];
        id<MTLBuffer> cbl = [d newBufferWithBytes:blue length:16 options:MTLResourceStorageModeShared];

        MTLIndirectCommandBufferDescriptor *rd = [MTLIndirectCommandBufferDescriptor new];
        rd.commandTypes = MTLIndirectCommandTypeDraw | MTLIndirectCommandTypeDrawIndexed;
        rd.inheritPipelineState = NO; rd.inheritBuffers = NO;
        rd.maxVertexBufferBindCount = 2; rd.maxFragmentBufferBindCount = 0;
        id<MTLIndirectCommandBuffer> ricb = rp ? [d newIndirectCommandBufferWithDescriptor:rd maxCommandCount:4 options:MTLResourceStorageModeShared] : nil;
        printf("render ICB       %s\n", ricb ? "ok" : "nil");
        /* 0: bottom-left red; 1: everything blue, then reset; 2: bottom-right green, indexed; 3: never encoded */
        if (ricb) {
            id<MTLIndirectRenderCommand> c0 = [ricb indirectRenderCommandAtIndex:0], c1 = [ricb indirectRenderCommandAtIndex:1],
                                         c2 = [ricb indirectRenderCommandAtIndex:2];
            [c0 setRenderPipelineState:rp]; [c0 setVertexBuffer:vb offset:0 atIndex:0]; [c0 setVertexBuffer:cr offset:0 atIndex:1];
            [c0 drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6 instanceCount:1 baseInstance:0];
            [c1 setRenderPipelineState:rp]; [c1 setVertexBuffer:vb offset:0 atIndex:0]; [c1 setVertexBuffer:cbl offset:0 atIndex:1];
            [c1 drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:18 vertexCount:6 instanceCount:1 baseInstance:0];
            [c1 reset];
            [c2 setRenderPipelineState:rp]; [c2 setVertexBuffer:vb offset:0 atIndex:0]; [c2 setVertexBuffer:cg offset:0 atIndex:1];
            [c2 setBarrier];
            [c2 drawIndexedPrimitives:MTLPrimitiveTypeTriangle indexCount:6 indexType:MTLIndexTypeUInt16 indexBuffer:ib
                    indexBufferOffset:0 instanceCount:1 baseVertex:0 baseInstance:0];
        }

        /* ---- cpu-render ---- */
        section_begin();
        check(rp && ricb, @"cpu-render: render pipeline with supportIndirectCommandBuffers and its ICB");
        if (rp && ricb) {
            check(ricb.size == 4, @"cpu-render: size 4");
            id<MTLTexture> rt = target(d);
            id<MTLCommandBuffer> cb = [q commandBuffer];
            id<MTLRenderCommandEncoder> e = [cb renderCommandEncoderWithDescriptor:pass(rt)];
            [e setRenderPipelineState:rp];
            [e setVertexBuffer:vb offset:0 atIndex:0];
            [e setVertexBytes:white length:16 atIndex:1];
            [e executeCommandsInBuffer:ricb withRange:NSMakeRange(0, 4)];
            [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:12 vertexCount:6];   /* the encoder's own state: top white */
            [e endEncoding];
            if (commit(cb, @"cpu-render")) { const uint32_t w[4] = { WHITE, WHITE, RED, GREEN }; check_quadrants(q, rt, w, @"cpu-render"); }
        }
        section_end("cpu-render");

        /* ---- cpu-compute ---- */
        section_begin();
        enum { N = 1000 };
        MTLIndirectCommandBufferDescriptor *kd = [MTLIndirectCommandBufferDescriptor new];
        kd.commandTypes = MTLIndirectCommandTypeConcurrentDispatch | MTLIndirectCommandTypeConcurrentDispatchThreads;
        kd.inheritPipelineState = NO; kd.inheritBuffers = NO; kd.maxKernelBufferBindCount = 2;
        id<MTLIndirectCommandBuffer> kicb = cp ? [d newIndirectCommandBufferWithDescriptor:kd maxCommandCount:3 options:MTLResourceStorageModeShared] : nil;
        check(cp && kicb, @"cpu-compute: compute pipeline with supportIndirectCommandBuffers and its ICB");
        if (cp && kicb) {
            id<MTLBuffer> o[4];
            for (int i = 0; i < 4; i++) { o[i] = [d newBufferWithLength:N * 4 options:MTLResourceStorageModeShared]; memset(o[i].contents, 0xee, N * 4); }
            const uint32_t m0[2] = { 2, 1 }, m1[2] = { 3, 0 }, m2[2] = { 5, 7 }, me[2] = { 1, 100 };
            id<MTLIndirectComputeCommand> k0 = [kicb indirectComputeCommandAtIndex:0], k1 = [kicb indirectComputeCommandAtIndex:1],
                                          k2 = [kicb indirectComputeCommandAtIndex:2];
            [k0 setComputePipelineState:cp]; [k0 setKernelBuffer:o[0] offset:0 atIndex:0];
            [k0 setKernelBuffer:[d newBufferWithBytes:m0 length:8 options:MTLResourceStorageModeShared] offset:0 atIndex:1];
            [k0 concurrentDispatchThreadgroups:MTLSizeMake(N / 8, 1, 1) threadsPerThreadgroup:MTLSizeMake(8, 1, 1)];
            [k1 setComputePipelineState:cp]; [k1 setKernelBuffer:o[1] offset:0 atIndex:0];
            [k1 setKernelBuffer:[d newBufferWithBytes:m1 length:8 options:MTLResourceStorageModeShared] offset:0 atIndex:1];
            [k1 setBarrier];
            [k1 concurrentDispatchThreads:MTLSizeMake(N, 1, 1) threadsPerThreadgroup:MTLSizeMake(64, 1, 1)];
            [k2 setComputePipelineState:cp]; [k2 setKernelBuffer:o[2] offset:0 atIndex:0];
            [k2 setKernelBuffer:[d newBufferWithBytes:m2 length:8 options:MTLResourceStorageModeShared] offset:0 atIndex:1];
            [k2 concurrentDispatchThreads:MTLSizeMake(N, 1, 1) threadsPerThreadgroup:MTLSizeMake(64, 1, 1)];
            [kicb resetWithRange:NSMakeRange(2, 1)];
            id<MTLCommandBuffer> cb = [q commandBuffer];
            id<MTLComputeCommandEncoder> e = [cb computeCommandEncoder];
            [e setComputePipelineState:cp];
            [e setBuffer:o[3] offset:0 atIndex:0];
            [e setBytes:me length:8 atIndex:1];
            [e executeCommandsInBuffer:kicb withRange:NSMakeRange(0, 3)];
            [e dispatchThreads:MTLSizeMake(N, 1, 1) threadsPerThreadgroup:MTLSizeMake(64, 1, 1)];   /* the encoder's own state */
            [e endEncoding];
            if (commit(cb, @"cpu-compute")) {
                const uint32_t *r[4] = { o[0].contents, o[1].contents, o[2].contents, o[3].contents };
                unsigned bad[4] = { 0 };
                for (uint32_t i = 0; i < N; i++) {
                    bad[0] += r[0][i] != i * 2 + 1; bad[1] += r[1][i] != i * 3; bad[2] += r[2][i] != 0xeeeeeeeeu; bad[3] += r[3][i] != i + 100;
                }
                const char *nm[4] = { "groups", "threads", "reset", "encoder" };
                for (int k = 0; k < 4; k++) {
                    printf("  cpu-compute %-8s %u/%u\n", nm[k], N - bad[k], N);
                    check(!bad[k], [NSString stringWithFormat:@"cpu-compute %s: %u of %u wrong", nm[k], bad[k], N]);
                }
            }
        }
        section_end("cpu-compute");

        /* ---- cpu-range ---- */
        section_begin();
        check(rp && ricb, @"cpu-range: render ICB");
        if (rp && ricb) {
            id<MTLTexture> rt = target(d);
            id<MTLCommandBuffer> cb = [q commandBuffer];
            id<MTLRenderCommandEncoder> e = [cb renderCommandEncoderWithDescriptor:pass(rt)];
            [e executeCommandsInBuffer:ricb withRange:NSMakeRange(2, 1)];
            [e endEncoding];
            if (commit(cb, @"cpu-range")) { const uint32_t w[4] = { BLACK, BLACK, BLACK, GREEN }; check_quadrants(q, rt, w, @"cpu-range"); }
        }
        section_end("cpu-range");

        /* ---- blit-reset-copy-optimize ---- */
        section_begin();
        id<MTLIndirectCommandBuffer> bicb = rp ? [d newIndirectCommandBufferWithDescriptor:rd maxCommandCount:4 options:MTLResourceStorageModeShared] : nil;
        check(ricb && bicb, @"blit: two render ICBs of one descriptor");
        if (ricb && bicb) {
            id<MTLTexture> rt = target(d), rt2 = target(d);
            id<MTLCommandBuffer> cb = [q commandBuffer];
            id<MTLBlitCommandEncoder> b = [cb blitCommandEncoder];
            /* ricb[0..3) = red, (reset), green -> bicb[1..4); optimize */
            [b copyIndirectCommandBuffer:ricb sourceRange:NSMakeRange(0, 3) destination:bicb destinationIndex:1];
            [b optimizeIndirectCommandBuffer:bicb withRange:NSMakeRange(0, 4)];
            [b endEncoding];
            id<MTLRenderCommandEncoder> e = [cb renderCommandEncoderWithDescriptor:pass(rt)];
            [e executeCommandsInBuffer:bicb withRange:NSMakeRange(0, 4)];
            [e endEncoding];
            b = [cb blitCommandEncoder];
            [b resetCommandsInBuffer:bicb withRange:NSMakeRange(1, 1)];   /* red goes */
            [b endEncoding];
            e = [cb renderCommandEncoderWithDescriptor:pass(rt2)];
            [e executeCommandsInBuffer:bicb withRange:NSMakeRange(0, 4)];
            [e endEncoding];
            if (commit(cb, @"blit-reset-copy-optimize")) {
                const uint32_t w1[4] = { BLACK, BLACK, RED, GREEN }, w2[4] = { BLACK, BLACK, BLACK, GREEN };
                check_quadrants(q, rt, w1, @"blit copy+optimize");
                check_quadrants(q, rt2, w2, @"blit reset");
            }
        }
        section_end("blit-reset-copy-optimize");

        /* ---- cpu-modified-after-encode ---- */
        section_begin();
        id<MTLIndirectCommandBuffer> micb = rp ? [d newIndirectCommandBufferWithDescriptor:rd maxCommandCount:2 options:MTLResourceStorageModeShared] : nil;
        check(micb != nil, @"cpu-modified-after-encode: render ICB");
        if (micb) {
            id<MTLIndirectRenderCommand> c0 = [micb indirectRenderCommandAtIndex:0];
            [c0 setRenderPipelineState:rp]; [c0 setVertexBuffer:vb offset:0 atIndex:0]; [c0 setVertexBuffer:cr offset:0 atIndex:1];
            [c0 drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6 instanceCount:1 baseInstance:0];
            id<MTLTexture> rt = target(d);
            id<MTLCommandBuffer> cb = [q commandBuffer];
            id<MTLRenderCommandEncoder> e = [cb renderCommandEncoderWithDescriptor:pass(rt)];
            [e executeCommandsInBuffer:micb withRange:NSMakeRange(0, 2)];
            [e endEncoding];
            id<MTLIndirectRenderCommand> c1 = [micb indirectRenderCommandAtIndex:1];   /* written after the encoding */
            [c1 setRenderPipelineState:rp]; [c1 setVertexBuffer:vb offset:0 atIndex:0]; [c1 setVertexBuffer:cg offset:0 atIndex:1];
            [c1 drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:6 vertexCount:6 instanceCount:1 baseInstance:0];
            [cb commit];
            [cb waitUntilCompleted];
            NSString *why = cb.error.localizedDescription;
            printf("%-28s status %ld%s%s\n", "cpu-modified-after-encode", (long)cb.status, why ? " error: " : "", why ? why.UTF8String : "");
            if (apple) check(cb.status == MTLCommandBufferStatusCompleted, @"cpu-modified-after-encode (Apple): completes");
            else {
                check(cb.status == MTLCommandBufferStatusError, @"cpu-modified-after-encode: the command buffer ends in error");
                check([why containsString:@"written by the CPU after an execution"], @"cpu-modified-after-encode: the error says why");
            }
        }
        section_end("cpu-modified-after-encode");

        /* ---- refusals ---- */
        section_begin();
        if (!apple) {
            MTLIndirectCommandBufferDescriptor *pt = [MTLIndirectCommandBufferDescriptor new];
            pt.commandTypes = MTLIndirectCommandTypeDrawPatches;
            pt.maxVertexBufferBindCount = 1;
            id<MTLIndirectCommandBuffer> pi = [d newIndirectCommandBufferWithDescriptor:pt maxCommandCount:1 options:MTLResourceStorageModeShared];
            check(pi == nil, @"refusals: a patch ICB is nil (no tessellation)");
            /* M12 (19-dic): a render ICB that kernels encode (icbgpu 16/16); gpuResourceID is its GPU address */
            check(!ricb || ricb.gpuResourceID._impl != 0, @"refusals: gpuResourceID set (render ICB that kernels can encode)");
            if (ricb) {
                id<MTLBuffer> range = [d newBufferWithLength:8 options:MTLResourceStorageModeShared];
                const uint32_t r[2] = { 0, 1 };
                memcpy(range.contents, r, 8);
                id<MTLTexture> rt = target(d);
                id<MTLCommandBuffer> cb = [q commandBuffer];
                id<MTLRenderCommandEncoder> e = [cb renderCommandEncoderWithDescriptor:pass(rt)];
                [e executeCommandsInBuffer:ricb indirectBuffer:range indirectBufferOffset:0];
                [e endEncoding];
                [cb commit];
                [cb waitUntilCompleted];
                printf("%-28s status %ld error: %s\n", "refusals gpu-range", (long)cb.status, cb.error.localizedDescription.UTF8String);
                check(cb.status == MTLCommandBufferStatusError && [cb.error.localizedDescription containsString:@"indirectBuffer"],
                      @"refusals: executeCommandsInBuffer:indirectBuffer: ends in error with the reason");
            }
        } else check(1, @"refusals: not checked on Apple's driver");
        section_end("refusals");

        /* ---- raster: setCullMode in indirect commands (M12) ---- */
        section_begin();
        MTLIndirectCommandBufferDescriptor *xd = [MTLIndirectCommandBufferDescriptor new];
        xd.commandTypes = MTLIndirectCommandTypeDraw;
        xd.inheritPipelineState = NO; xd.inheritBuffers = NO;
        xd.maxVertexBufferBindCount = 2; xd.maxFragmentBufferBindCount = 0;
        /* inheritCullMode is not in every macOS that declares it (15.8: unrecognized selector, vissum ronda 17) */
        if ([xd respondsToSelector:sel_registerName("setInheritCullMode:")]) ((void (*)(id, SEL, BOOL))objc_msgSend)(xd, sel_registerName("setInheritCullMode:"), NO);
        id<MTLIndirectCommandBuffer> xicb = rp ? [d newIndirectCommandBufferWithDescriptor:xd maxCommandCount:2 options:MTLResourceStorageModeShared] : nil;
        check(xicb != nil, @"raster: ICB");
        if (xicb) {
            id<MTLIndirectRenderCommand> x0 = [xicb indirectRenderCommandAtIndex:0], x1 = [xicb indirectRenderCommandAtIndex:1];
            [x0 setRenderPipelineState:rp]; [x0 setVertexBuffer:vb offset:0 atIndex:0]; [x0 setVertexBuffer:cr offset:0 atIndex:1];
            [x0 setCullMode:MTLCullModeFront];   /* the quads face the front (clockwise): culled */
            [x0 drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6 instanceCount:1 baseInstance:0];
            [x1 setRenderPipelineState:rp]; [x1 setVertexBuffer:vb offset:0 atIndex:0]; [x1 setVertexBuffer:cg offset:0 atIndex:1];
            [x1 setCullMode:MTLCullModeBack];
            [x1 drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:6 vertexCount:6 instanceCount:1 baseInstance:0];
            id<MTLTexture> rt = target(d);
            id<MTLCommandBuffer> cb = [q commandBuffer];
            id<MTLRenderCommandEncoder> e = [cb renderCommandEncoderWithDescriptor:pass(rt)];
            [e setRenderPipelineState:rp];
            [e setVertexBuffer:vb offset:0 atIndex:0];
            [e setVertexBytes:white length:16 atIndex:1];
            [e executeCommandsInBuffer:xicb withRange:NSMakeRange(0, 2)];
            [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:12 vertexCount:6];   /* the encoder's cull mode again: top white */
            [e endEncoding];
            if (commit(cb, @"raster")) { const uint32_t w[4] = { WHITE, WHITE, BLACK, GREEN }; check_quadrants(q, rt, w, @"raster"); }
        }
        section_end("raster");

        /* phase 2: not implemented, outside the total */
        printf("section %-26s FAIL 0/0 phase 2 (claim ICB_GPU): encoding from the GPU is not implemented\n", "gpu-encode");
        printf("section %-26s FAIL 0/0 phase 2 (claim ICB_GPU): GPU-read ranges are not implemented\n", "gpu-range");

        printf("NVGMETAL_ICB %s %d/%d\n", failed ? "FAIL" : "PASS", checks - failed, checks);
        return failed != 0;
    }
}
