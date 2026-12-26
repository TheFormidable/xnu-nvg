/* SPDX-License-Identifier: GPL-3.0-only */
/* nvgmetal_compute BUNDLE METALLIB [SERVICE]: NVGMetal's F1 probe on the GPU, as a Metal application sees the device.
 * Loads NVGMetal.bundle by path (nothing installed, no MetalPluginName needed), makes NVGMTLDevice on the accelerator
 * service SERVICE (default NVGAccelerator; the normal boot's is NVAccel), and runs the kernels of
 * nvgmetal_compute.metal through public Metal calls only, checking every element on the CPU:
 *   fill    4096 threads, groups of 64 (one region)        and 1000 threads, groups of 64 (an edge region)
 *   copy    65536 threads through two buffers
 *   shared  4096 threads, groups of 64, own threadgroup array + [[threadgroup(0)]] of 256 B
 *   fc      function constants 0 and 1 by index, then by name
 *   stagein a kernel's [[stage_in]] from MTLStageInputOutputDescriptor (two buffers, 256 threads) (M8)
 *   simdmat simdgroup_float8x8: C = A * B + I and transpose(A) * B by one simdgroup (S4)
 *   vft     a kernel calling [[visible]] functions through a visible function table (entries 0, 1 set; M5)
 *   dylib   a dynamic library compiled from source, serialized and read back, called by a kernel linked against it
 *           (MTLCompileOptions.libraries) and by one given it as preloadedLibraries (M6)
 * Last line: NVGMETAL_COMPUTE PASS n/n, or FAIL with what failed. GPU work: run only in a GPU window. */
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <IOKit/IOKitLib.h>

static int checks, failed;
static void check(int ok, NSString *what)
{
    checks++;
    if (!ok) { failed++; printf("FAIL %s\n", what.UTF8String); }
}

static id<MTLBuffer> buf(id<MTLDevice> d, NSUInteger n)
{
    id<MTLBuffer> b = [d newBufferWithLength:n * 4 options:MTLResourceStorageModeShared];
    if (b) memset(b.contents, 0xee, n * 4);
    return b;
}

static int run(id<MTLCommandQueue> q, id<MTLComputePipelineState> p, NSArray<id<MTLBuffer>> *bufs, const void *bytes,
               NSUInteger bytes_len, NSUInteger bytes_index, NSUInteger tg_len, MTLSize grid, MTLSize group, NSString *name)
{
    id<MTLCommandBuffer> cb = [q commandBuffer];
    id<MTLComputeCommandEncoder> e = [cb computeCommandEncoder];
    [e setComputePipelineState:p];
    for (NSUInteger i = 0; i < bufs.count; i++) [e setBuffer:bufs[i] offset:0 atIndex:i];
    if (bytes) [e setBytes:bytes length:bytes_len atIndex:bytes_index];
    if (tg_len) [e setThreadgroupMemoryLength:tg_len atIndex:0];
    [e dispatchThreads:grid threadsPerThreadgroup:group];
    [e endEncoding];
    double t0 = CFAbsoluteTimeGetCurrent();
    [cb commit];
    [cb waitUntilCompleted];
    double ms = (CFAbsoluteTimeGetCurrent() - t0) * 1e3;
    int ok = cb.status == MTLCommandBufferStatusCompleted;
    printf("%-8s status %ld %.3f ms%s%s\n", name.UTF8String, (long)cb.status, ms, cb.error ? " error: " : "",
           cb.error ? cb.error.localizedDescription.UTF8String : "");
    check(ok, [NSString stringWithFormat:@"%@: command buffer status %ld", name, (long)cb.status]);
    return ok;
}

static unsigned count_bad(const uint32_t *v, NSUInteger n, uint32_t (^want)(uint32_t), NSString *name)
{
    unsigned bad = 0;
    for (uint32_t i = 0; i < n; i++)
        if (v[i] != want(i)) { if (bad < 4) printf("  %s[%u] = 0x%08x, want 0x%08x\n", name.UTF8String, i, v[i], want(i)); bad++; }
    printf("%-8s %lu/%lu\n", name.UTF8String, (unsigned long)(n - bad), (unsigned long)n);
    check(!bad, [NSString stringWithFormat:@"%@: %u of %lu wrong", name, bad, (unsigned long)n]);
    return bad;
}

int main(int argc, char **argv)
{
    @autoreleasepool {
        if (argc < 3) { fprintf(stderr, "usage: %s NVGMetal.bundle probe.metallib [service]\n", argv[0]); return 2; }
        const char *svc_name = argc > 3 ? argv[3] : "NVGAccelerator";
        NSBundle *b = [NSBundle bundleWithPath:@(argv[1])];
        NSError *err = nil;
        if (!b || ![b loadAndReturnError:&err]) { printf("NVGMETAL_COMPUTE FAIL bundle: %s\n", err.localizedDescription.UTF8String); return 1; }
        Class cls = b.principalClass;
        io_service_t svc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching(svc_name));
        if (!svc) { printf("NVGMETAL_COMPUTE FAIL no %s service\n", svc_name); return 1; }
        id<MTLDevice> d = [[cls alloc] performSelector:@selector(initWithAcceleratorPort:) withObject:(__bridge id)(void *)(uintptr_t)svc];
        IOObjectRelease(svc);
        if (!d) { printf("NVGMETAL_COMPUTE FAIL NVGMTLDevice refused (see the NVGMetal lines of the log)\n"); return 1; }
        printf("device %s on %s, max threads per group %lu\n", d.name.UTF8String, svc_name,
               (unsigned long)d.maxThreadsPerThreadgroup.width);
        id<MTLLibrary> lib = [d newLibraryWithURL:[NSURL fileURLWithPath:@(argv[2])] error:&err];
        if (!lib) { printf("NVGMETAL_COMPUTE FAIL library: %s\n", err.localizedDescription.UTF8String); return 1; }
        id<MTLCommandQueue> q = [d newCommandQueue];
        NSMutableDictionary<NSString *, id<MTLComputePipelineState>> *P = [NSMutableDictionary new];
        for (NSString *n in @[ @"probe_fill", @"probe_copy", @"probe_shared" ]) {
            double t0 = CFAbsoluteTimeGetCurrent();
            id<MTLComputePipelineState> p = [d newComputePipelineStateWithFunction:[lib newFunctionWithName:n] error:&err];
            printf("pipeline %-12s %s %.1f ms max %lu static tg %lu\n", n.UTF8String, p ? "ok" : err.localizedDescription.UTF8String,
                   (CFAbsoluteTimeGetCurrent() - t0) * 1e3, (unsigned long)p.maxTotalThreadsPerThreadgroup,
                   (unsigned long)p.staticThreadgroupMemoryLength);
            check(p != nil, [NSString stringWithFormat:@"pipeline %@", n]);
            if (p) P[n] = p;
        }
        if (P[@"probe_shared"]) {
            check(P[@"probe_shared"].maxTotalThreadsPerThreadgroup == 64, @"probe_shared: maxTotalThreadsPerThreadgroup != 64");
            check(P[@"probe_shared"].staticThreadgroupMemoryLength == 256, @"probe_shared: staticThreadgroupMemoryLength != 256");
        }
        if (P[@"probe_fill"]) {
            for (int pass = 0; pass < 2; pass++) {
                uint32_t n = pass ? 1000 : 4096;
                id<MTLBuffer> o = buf(d, 4096);
                if (run(q, P[@"probe_fill"], @[ o ], &n, 4, 1, 0, MTLSizeMake(n, 1, 1), MTLSizeMake(64, 1, 1), pass ? @"fill1000" : @"fill4096")) {
                    const uint32_t *v = o.contents;
                    count_bad(v, n, ^uint32_t(uint32_t i) { return i * 3u + 7u; }, pass ? @"fill1000" : @"fill4096");
                    if (pass) count_bad(v + n, 4096 - n, ^uint32_t(uint32_t i) { (void)i; return 0xeeeeeeeeu; }, @"untouched");
                }
            }
        }
        if (P[@"probe_copy"]) {
            id<MTLBuffer> in = buf(d, 65536), o = buf(d, 65536);
            uint32_t *iv = in.contents;
            for (uint32_t i = 0; i < 65536; i++) iv[i] = i * 2654435761u;
            if (run(q, P[@"probe_copy"], @[ in, o ], NULL, 0, 0, 0, MTLSizeMake(65536, 1, 1), MTLSizeMake(256, 1, 1), @"copy"))
                count_bad(o.contents, 65536, ^uint32_t(uint32_t i) { return (i * 2654435761u) ^ 0x5a5a5a5au; }, @"copy");
        }
        if (P[@"probe_shared"]) {
            id<MTLBuffer> in = buf(d, 4096), o = buf(d, 4096);
            uint32_t *iv = in.contents;
            for (uint32_t i = 0; i < 4096; i++) iv[i] = i * 11u;
            if (run(q, P[@"probe_shared"], @[ in, o ], NULL, 0, 0, 256, MTLSizeMake(4096, 1, 1), MTLSizeMake(64, 1, 1), @"shared"))
                count_bad(o.contents, 4096, ^uint32_t(uint32_t i) {
                    uint32_t g = i & ~63u, m = g + 63u - (i & 63u);
                    return m * 11u + m;
                }, @"shared");
        }
        {   /* fc-defined (17-dic, MPS cnnConvArray_* of mediaanalysisd): is_function_constant_defined in the kernel itself, with
             * the short2 constant given (its x) and not given (-1) */
            NSString *src = @"#include <metal_stdlib>\nusing namespace metal;\n"
                             "constant short2 fcd [[function_constant(40)]];\n"
                             "kernel void probe_fc_defined(device int *o [[buffer(0)]], uint i [[thread_position_in_grid]])"
                             " { short2 v = is_function_constant_defined(fcd) ? fcd : short2(-1, -1); o[i] = int(v.x) + int(i); }\n";
            id<MTLLibrary> fl = [d newLibraryWithSource:src options:nil error:&err];
            if (!fl) printf("fc-defined: source %s\n", err.localizedDescription.UTF8String);
            check(fl != nil, @"fc-defined: source");
            for (int given = 0; fl && given < 2; given++) {
                MTLFunctionConstantValues *cv = [MTLFunctionConstantValues new];
                const int16_t v2[2] = { 37, 5 };
                if (given) [cv setConstantValue:v2 type:MTLDataTypeShort2 atIndex:40];
                id<MTLFunction> f = [fl newFunctionWithName:@"probe_fc_defined" constantValues:cv error:&err];
                id<MTLComputePipelineState> p = f ? [d newComputePipelineStateWithFunction:f error:&err] : nil;
                NSString *nm = given ? @"fc-defined-set" : @"fc-defined-unset";
                printf("pipeline %-16s %s\n", nm.UTF8String, p ? "ok" : err.localizedDescription.UTF8String);
                check(p != nil, [NSString stringWithFormat:@"pipeline %@", nm]);
                if (!p) continue;
                id<MTLBuffer> o = buf(d, 256);
                const int base = given ? 37 : -1;
                if (run(q, p, @[ o ], NULL, 0, 0, 0, MTLSizeMake(256, 1, 1), MTLSizeMake(64, 1, 1), nm))
                    count_bad(o.contents, 256, ^uint32_t(uint32_t i) { return (uint32_t)(base + (int)i); }, nm);
            }
        }
        for (int named = 0; named < 2; named++) {
            MTLFunctionConstantValues *cv = [MTLFunctionConstantValues new];
            uint32_t mul = named ? 13 : 5, add = named ? 1000 : 9;
            if (named) { [cv setConstantValue:&mul type:MTLDataTypeUInt withName:@"fc_mul"]; [cv setConstantValue:&add type:MTLDataTypeUInt withName:@"fc_add"]; }
            else { [cv setConstantValue:&mul type:MTLDataTypeUInt atIndex:0]; [cv setConstantValue:&add type:MTLDataTypeUInt atIndex:1]; }
            id<MTLFunction> f = [lib newFunctionWithName:@"probe_fc" constantValues:cv error:&err];
            id<MTLComputePipelineState> p = f ? [d newComputePipelineStateWithFunction:f error:&err] : nil;
            NSString *nm = named ? @"fc-name" : @"fc-index";
            printf("pipeline %-12s %s\n", nm.UTF8String, p ? "ok" : err.localizedDescription.UTF8String);
            check(p != nil, [NSString stringWithFormat:@"pipeline %@", nm]);
            if (!p) continue;
            id<MTLBuffer> o = buf(d, 4096);
            if (run(q, p, @[ o ], NULL, 0, 0, 0, MTLSizeMake(4096, 1, 1), MTLSizeMake(128, 1, 1), nm))
                count_bad(o.contents, 4096, ^uint32_t(uint32_t i) { return i * mul + add; }, nm);
        }
        /* levels: a read_write texture written and read at levels 0-3 the kernel picks at run time (storage heap, one
         * view per level); then each level copied out by a blit and compared too. levels-ab: the same texture through
         * a Tier 2 argument buffer (gpuResourceID) */
        for (int ab = 0; ab < 2; ab++) {
        NSString *fname = ab ? @"probe_levels_ab" : @"probe_levels";
        id<MTLComputePipelineState> pl = [d newComputePipelineStateWithFunction:[lib newFunctionWithName:fname] error:&err];
        printf("pipeline %-12s %s\n", fname.UTF8String, pl ? "ok" : err.localizedDescription.UTF8String);
        check(pl != nil, [NSString stringWithFormat:@"pipeline %@", fname]);
        if (pl) {
            MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatR32Uint width:16 height:16 mipmapped:YES];
            td.usage = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite; td.storageMode = MTLStorageModePrivate;
            id<MTLTexture> t = [d newTextureWithDescriptor:td];
            id<MTLBuffer> lod = buf(d, 4), o = buf(d, 4096), cp = buf(d, 4 * 4 * 256), args = buf(d, 64);
            *(uint32_t *)lod.contents = 0;
            *(MTLResourceID *)args.contents = t.gpuResourceID;
            id<MTLCommandBuffer> cb = [q commandBuffer];
            id<MTLComputeCommandEncoder> e = [cb computeCommandEncoder];
            [e setComputePipelineState:pl]; [e setBuffer:lod offset:0 atIndex:0]; [e setBuffer:o offset:0 atIndex:1];
            if (ab) { [e setBuffer:args offset:0 atIndex:2]; [e useResource:t usage:MTLResourceUsageRead | MTLResourceUsageWrite]; }
            else [e setTexture:t atIndex:0];
            [e dispatchThreads:MTLSizeMake(16, 16, 1) threadsPerThreadgroup:MTLSizeMake(8, 8, 1)];
            [e endEncoding];
            id<MTLBlitCommandEncoder> bl = [cb blitCommandEncoder];
            for (NSUInteger l = 0; l < 4; l++) {
                NSUInteger w = 16 >> l;
                [bl copyFromTexture:t sourceSlice:0 sourceLevel:l sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(w, w, 1)
                           toBuffer:cp destinationOffset:l * 1024 destinationBytesPerRow:w * 4 destinationBytesPerImage:w * w * 4];
            }
            [bl endEncoding];
            [cb commit]; [cb waitUntilCompleted];
            check(cb.status == MTLCommandBufferStatusCompleted, [NSString stringWithFormat:@"%@: command buffer %ld %@", fname, (long)cb.status, cb.error]);
            unsigned bad_r = 0, bad_b = 0;
            const uint32_t *ov = o.contents, *cv = cp.contents;
            for (uint32_t l = 0; l < 4; l++)
                for (uint32_t y = 0; y < (16u >> l); y++)
                    for (uint32_t x = 0; x < (16u >> l); x++) {
                        uint32_t want = l << 16 | y << 8 | x;
                        bad_r += ov[l * 256 + y * 16 + x] != want + 1;
                        bad_b += cv[l * 256 + y * (16u >> l) + x] != want;
                    }
            printf("%s: read back %u wrong, blit %u wrong (of 340)\n", ab ? "levels-ab" : "levels", bad_r, bad_b);
            check(!bad_r && !bad_b, [NSString stringWithFormat:@"%@: %u read, %u blit wrong", fname, bad_r, bad_b]);
        }
        }
        {   /* stagein: MTLComputePipelineDescriptor.stageInputDescriptor (M8) */
            MTLComputePipelineDescriptor *cd = [MTLComputePipelineDescriptor new];
            cd.computeFunction = [lib newFunctionWithName:@"probe_stagein"];
            MTLStageInputOutputDescriptor *sd = [MTLStageInputOutputDescriptor stageInputOutputDescriptor];
            sd.attributes[0].format = MTLAttributeFormatFloat4; sd.attributes[0].offset = 0; sd.attributes[0].bufferIndex = 0;
            sd.attributes[1].format = MTLAttributeFormatUInt2; sd.attributes[1].offset = 16; sd.attributes[1].bufferIndex = 0;
            sd.attributes[2].format = MTLAttributeFormatHalf2; sd.attributes[2].offset = 0; sd.attributes[2].bufferIndex = 1;
            sd.layouts[0].stride = 32; sd.layouts[0].stepFunction = MTLStepFunctionThreadPositionInGridX;
            sd.layouts[1].stride = 4; sd.layouts[1].stepFunction = MTLStepFunctionThreadPositionInGridX;
            cd.stageInputDescriptor = sd;
            id<MTLComputePipelineState> ps = cd.computeFunction ? [d newComputePipelineStateWithDescriptor:cd options:MTLPipelineOptionNone reflection:nil error:&err] : nil;
            printf("pipeline %-12s %s\n", "probe_stagein", ps ? "ok" : err.localizedDescription.UTF8String);
            check(ps != nil, @"pipeline probe_stagein");
            if (ps) {
                id<MTLBuffer> b0 = buf(d, 256 * 8), b1 = buf(d, 256), o = buf(d, 256 * 4);
                for (uint32_t i = 0; i < 256; i++) {
                    float *f = (float *)((char *)b0.contents + 32 * i);
                    f[0] = i; f[1] = 2 * i; f[2] = 0.5f; f[3] = -1;
                    uint32_t *u = (uint32_t *)(f + 4); u[0] = 3 * i; u[1] = 7;
                    __fp16 *h = (__fp16 *)((char *)b1.contents + 4 * i); h[0] = (__fp16)(i % 64); h[1] = (__fp16)0.25f;
                }
                id<MTLCommandBuffer> cb = [q commandBuffer];
                id<MTLComputeCommandEncoder> e = [cb computeCommandEncoder];
                [e setComputePipelineState:ps]; [e setBuffer:b0 offset:0 atIndex:0]; [e setBuffer:b1 offset:0 atIndex:1]; [e setBuffer:o offset:0 atIndex:3];
                [e setStageInRegion:MTLRegionMake1D(0, 256)];
                [e dispatchThreads:MTLSizeMake(256, 1, 1) threadsPerThreadgroup:MTLSizeMake(64, 1, 1)];
                [e endEncoding];
                [cb commit]; [cb waitUntilCompleted];
                check(cb.status == MTLCommandBufferStatusCompleted, [NSString stringWithFormat:@"stagein: command buffer %ld %@", (long)cb.status, cb.error]);
                unsigned bad = 0;
                const float *v = o.contents;
                for (uint32_t i = 0; i < 256; i++) {
                    float w[4] = { (float)i + 3 * i, 2.0f * i + 7, 0.5f + (float)(i % 64), -1 + 0.25f };
                    for (int c = 0; c < 4; c++) if (v[4 * i + c] != w[c]) { if (bad < 4) printf("  stagein [%u].%d = %g, want %g\n", i, c, v[4 * i + c], w[c]); bad++; }
                }
                printf("stagein: %u of 1024 wrong\n", bad);
                check(!bad, [NSString stringWithFormat:@"stagein: %u wrong", bad]);
            }
        }
        {   /* stagein-dyn: a stage-in layout of dynamic stride, the stride from setBuffer:offset:attributeStride:atIndex:
             * (a pipeline variant per stride, 17-dic); two strides in one encoder, each checked */
            MTLComputePipelineDescriptor *cd = [MTLComputePipelineDescriptor new];
            cd.computeFunction = [lib newFunctionWithName:@"probe_stagein"];
            MTLStageInputOutputDescriptor *sd = [MTLStageInputOutputDescriptor stageInputOutputDescriptor];
            sd.attributes[0].format = MTLAttributeFormatFloat4; sd.attributes[0].offset = 0; sd.attributes[0].bufferIndex = 0;
            sd.attributes[1].format = MTLAttributeFormatUInt2; sd.attributes[1].offset = 16; sd.attributes[1].bufferIndex = 0;
            sd.attributes[2].format = MTLAttributeFormatHalf2; sd.attributes[2].offset = 0; sd.attributes[2].bufferIndex = 1;
            sd.layouts[0].stride = MTLBufferLayoutStrideDynamic; sd.layouts[0].stepFunction = MTLStepFunctionThreadPositionInGridX;
            sd.layouts[1].stride = 4; sd.layouts[1].stepFunction = MTLStepFunctionThreadPositionInGridX;
            cd.stageInputDescriptor = sd;
            id<MTLComputePipelineState> ps = cd.computeFunction ? [d newComputePipelineStateWithDescriptor:cd options:MTLPipelineOptionNone reflection:nil error:&err] : nil;
            printf("pipeline %-12s %s\n", "stagein-dyn", ps ? "ok" : err.localizedDescription.UTF8String);
            check(ps != nil, @"pipeline stagein-dyn");
            if (ps) {
                const uint32_t strides[2] = { 32, 48 };
                id<MTLBuffer> b0[2] = { buf(d, 256 * 48), buf(d, 256 * 48) }, b1 = buf(d, 256), o[2] = { buf(d, 256 * 16), buf(d, 256 * 16) };
                for (int k = 0; k < 2; k++)
                    for (uint32_t i = 0; i < 256; i++) {
                        float *f = (float *)((char *)b0[k].contents + strides[k] * i);
                        f[0] = i + k; f[1] = 2 * i; f[2] = 0.5f; f[3] = -1;
                        uint32_t *u = (uint32_t *)(f + 4); u[0] = 3 * i; u[1] = 7;
                    }
                for (uint32_t i = 0; i < 256; i++) { __fp16 *h = (__fp16 *)((char *)b1.contents + 4 * i); h[0] = (__fp16)(i % 64); h[1] = (__fp16)0.25f; }
                id<MTLCommandBuffer> cb = [q commandBuffer];
                id<MTLComputeCommandEncoder> e = [cb computeCommandEncoder];
                [e setComputePipelineState:ps]; [e setBuffer:b1 offset:0 atIndex:1];
                for (int k = 0; k < 2; k++) {
                    [e setBuffer:b0[k] offset:0 attributeStride:strides[k] atIndex:0]; [e setBuffer:o[k] offset:0 atIndex:3];
                    [e dispatchThreads:MTLSizeMake(256, 1, 1) threadsPerThreadgroup:MTLSizeMake(64, 1, 1)];
                }
                [e endEncoding];
                [cb commit]; [cb waitUntilCompleted];
                check(cb.status == MTLCommandBufferStatusCompleted, [NSString stringWithFormat:@"stagein-dyn: command buffer %ld %@", (long)cb.status, cb.error]);
                unsigned bad = 0;
                for (int k = 0; k < 2; k++) {
                    const float *v = o[k].contents;
                    for (uint32_t i = 0; i < 256; i++) {
                        float w[4] = { (float)(i + k) + 3 * i, 2.0f * i + 7, 0.5f + (float)(i % 64), -1 + 0.25f };
                        for (int c = 0; c < 4; c++) if (v[4 * i + c] != w[c]) { if (bad < 4) printf("  stagein-dyn %d [%u].%d = %g, want %g\n", k, i, c, v[4 * i + c], w[c]); bad++; }
                    }
                }
                printf("stagein-dyn: %u of 2048 wrong\n", bad);
                check(!bad, [NSString stringWithFormat:@"stagein-dyn: %u wrong", bad]);
            }
        }
        {   /* gaps: selectors of the macOS 15 protocols that answered nil or 0 before 17-dic (NVGMTLProtocolGaps.m) */
            MTLCommandQueueDescriptor *qd = [MTLCommandQueueDescriptor new];
            qd.maxCommandBufferCount = 16;
            id<MTLCommandQueue> q2 = [d newCommandQueueWithDescriptor:qd];
            /* maxCommandBufferCount is not on id<MTLCommandQueue> in the SDK: read by key */
            const NSUInteger qmax = [(id)q2 respondsToSelector:@selector(maxCommandBufferCount)] ? [[(id)q2 valueForKey:@"maxCommandBufferCount"] unsignedIntegerValue] : 0;
            printf("gaps: newCommandQueueWithDescriptor %s (max %lu)\n", q2 ? "ok" : "nil", (unsigned long)qmax);
            check(q2 != nil && qmax == 16, @"gaps: newCommandQueueWithDescriptor");
            id<MTLCommandBuffer> cb = [(q2 ?: q) commandBuffer];
            id<MTLFence> fence = [d newFence];
            id<MTLResourceStateCommandEncoder> rs = [cb resourceStateCommandEncoder];
            check(rs != nil, @"gaps: resourceStateCommandEncoder");
            [rs updateFence:fence]; [rs endEncoding];
            MTLHeapDescriptor *hd = [MTLHeapDescriptor new]; hd.size = 1 << 20; hd.storageMode = MTLStorageModePrivate;
            id<MTLHeap> heap = [d newHeapWithDescriptor:hd];
            check(heap != nil && heap.allocatedSize >= hd.size, @"gaps: heap allocatedSize");
            id<MTLComputeCommandEncoder> e = [cb computeCommandEncoder];
            [e waitForFence:fence];
            if (heap) { id<MTLHeap> hs[1] = { heap }; [e useHeaps:hs count:1]; }
            [e endEncoding];
            [cb commit]; [cb waitUntilCompleted];
            printf("gaps: resource state + useHeaps command buffer %ld\n", (long)cb.status);
            check(cb.status == MTLCommandBufferStatusCompleted, [NSString stringWithFormat:@"gaps: command buffer %ld %@", (long)cb.status, cb.error]);
        }
        {   /* base: MTLDevice selectors NVGMetal leaves to Apple's MTLIOAccelDevice (cruce_sdk.py lists them); printed, and
             * the ones an app sizes work by must not be 0 */
            printf("base: location %ld number %lu maxTransferRate %llu peerGroupID %llu peerCount %u peerIndex %u maxArgumentBufferSamplerCount %lu\n",
                   (long)d.location, (unsigned long)d.locationNumber, (unsigned long long)d.maxTransferRate, (unsigned long long)d.peerGroupID,
                   d.peerCount, d.peerIndex, (unsigned long)d.maxArgumentBufferSamplerCount);
            check(d.maxArgumentBufferSamplerCount > 0, @"base: maxArgumentBufferSamplerCount 0");
            check(d.location == MTLDeviceLocationSlot, @"base: a PCIe card is MTLDeviceLocationSlot");
            check(d.maxTransferRate > 0, @"base: maxTransferRate 0 (PCIe link not read)");
            NSError *le = nil;
            MTLLogStateDescriptor *lsd = [MTLLogStateDescriptor new];
            id<MTLLogState> ls = [d newLogStateWithDescriptor:lsd error:&le];
            printf("base: newLogStateWithDescriptor %s %s\n", ls ? "ok" : "nil", le ? le.localizedDescription.UTF8String : "");
            NSError *ie = nil;
            id<MTLIOCommandQueue> ioq = [d newIOCommandQueueWithDescriptor:[MTLIOCommandQueueDescriptor new] error:&ie];
            printf("base: newIOCommandQueueWithDescriptor %s %s\n", ioq ? "ok" : "nil", ie ? ie.localizedDescription.UTF8String : "");
        }
        {   /* simdmat: simdgroup_matrix 8x8 (the translator's whole-matrix lowering, S4) */
            id<MTLComputePipelineState> pm = [d newComputePipelineStateWithFunction:[lib newFunctionWithName:@"probe_simdmat"] error:&err];
            printf("pipeline %-12s %s\n", "probe_simdmat", pm ? "ok" : err.localizedDescription.UTF8String);
            check(pm != nil, @"pipeline probe_simdmat");
            if (pm) {
                id<MTLBuffer> A = buf(d, 128), Bm = buf(d, 64), C = buf(d, 64), D = buf(d, 64);
                float *a = A.contents, *b = Bm.contents;
                for (int i = 0; i < 128; i++) a[i] = (float)((i * 7) % 13) - 6;
                for (int i = 0; i < 64; i++) b[i] = (float)((i * 5) % 11) - 5;
                if (run(q, pm, @[ A, Bm, C, D ], NULL, 0, 0, 0, MTLSizeMake(32, 1, 1), MTLSizeMake(32, 1, 1), @"simdmat")) {
                    unsigned bad = 0;
                    const float *c = C.contents, *dd = D.contents;
                    for (int r = 0; r < 8; r++)
                        for (int k = 0; k < 8; k++) {
                            float wc = r == k ? 1.0f : 0.0f, wd = 0;
                            for (int j = 0; j < 8; j++) { wc += a[r * 16 + j] * b[j * 8 + k]; wd += a[j * 16 + r] * b[j * 8 + k]; }
                            if (c[r * 8 + k] != wc || dd[r * 8 + k] != wd) {
                                if (bad < 4) printf("  simdmat [%d][%d]: C %g (want %g), D %g (want %g)\n", r, k, c[r * 8 + k], wc, dd[r * 8 + k], wd);
                                bad++;
                            }
                        }
                    printf("simdmat: %u of 64 wrong\n", bad);
                    check(!bad, [NSString stringWithFormat:@"simdmat: %u wrong", bad]);
                }
            }
        }
        {   /* vft: visible function table (M5) */
            MTLComputePipelineDescriptor *cd = [MTLComputePipelineDescriptor new];
            cd.computeFunction = [lib newFunctionWithName:@"probe_vft"];
            id<MTLFunction> f0 = [lib newFunctionWithName:@"probe_vis_twice"], f1 = [lib newFunctionWithName:@"probe_vis_plus"];
            MTLLinkedFunctions *lf = [MTLLinkedFunctions linkedFunctions];
            lf.functions = f0 && f1 ? @[ f0, f1 ] : @[];
            cd.linkedFunctions = lf;
            id<MTLComputePipelineState> pv = cd.computeFunction ? [d newComputePipelineStateWithDescriptor:cd options:MTLPipelineOptionNone reflection:NULL error:&err] : nil;
            printf("pipeline probe_vft %s (supportsFunctionPointers %d)\n", pv ? "ok" : err.localizedDescription.UTF8String, (int)d.supportsFunctionPointers);
            check(pv != nil, @"pipeline probe_vft");
            if (pv) {
                MTLVisibleFunctionTableDescriptor *td = [MTLVisibleFunctionTableDescriptor visibleFunctionTableDescriptor];
                td.functionCount = 3;
                id<MTLVisibleFunctionTable> vt = [pv newVisibleFunctionTableWithDescriptor:td];
                id<MTLFunctionHandle> h0 = [pv functionHandleWithFunction:f0], h1 = [pv functionHandleWithFunction:f1];
                check(vt && h0 && h1, @"vft: table or handles");
                [vt setFunction:h0 atIndex:0]; [vt setFunction:h1 atIndex:1];
                id<MTLBuffer> o = buf(d, 300);
                id<MTLCommandBuffer> cb = [q commandBuffer];
                id<MTLComputeCommandEncoder> e = [cb computeCommandEncoder];
                [e setComputePipelineState:pv];
                [e setVisibleFunctionTable:vt atBufferIndex:0];
                [e setBuffer:o offset:0 atIndex:1];
                [e dispatchThreads:MTLSizeMake(300, 1, 1) threadsPerThreadgroup:MTLSizeMake(64, 1, 1)];
                [e endEncoding];
                [cb commit]; [cb waitUntilCompleted];
                check(cb.status == MTLCommandBufferStatusCompleted, [NSString stringWithFormat:@"vft: command buffer %ld %@", (long)cb.status, cb.error]);
                if (cb.status == MTLCommandBufferStatusCompleted) {
                    unsigned bad = 0;
                    const float *v = o.contents;
                    for (unsigned i = 0; i < 300; i++) {
                        float w = i % 3 == 0 ? 2.0f * i : i % 3 == 1 ? i + 100.0f : -1.0f;
                        if (v[i] != w) { if (bad < 4) printf("  vft [%u] = %g, want %g\n", i, v[i], w); bad++; }
                    }
                    printf("vft: %u of 300 wrong\n", bad);
                    check(!bad, [NSString stringWithFormat:@"vft: %u wrong", bad]);
                }
            }
        }
        {   /* dylib: MTLDynamicLibrary (M6) */
            MTLCompileOptions *lo = [MTLCompileOptions new];
            lo.libraryType = MTLLibraryTypeDynamic;
            lo.installName = @"@executable_path/nvgmetal_probe_dylib.metallib";
            id<MTLLibrary> dsrc = [d newLibraryWithSource:@"#include <metal_stdlib>\nusing namespace metal;\n"
                                                            "float probe_dyn_scale(float x) { return 3.0f * x + 0.5f; }\n"
                                                 options:lo error:&err];
            id<MTLDynamicLibrary> dl = dsrc ? [d newDynamicLibrary:dsrc error:&err] : nil;
            printf("dylib %s\n", dl ? dl.installName.UTF8String : err.localizedDescription.UTF8String);
            check(dl != nil, @"dylib: newDynamicLibrary");
            NSURL *u = [NSURL fileURLWithPath:[NSTemporaryDirectory() stringByAppendingPathComponent:@"nvgmetal_probe_dylib.metallib"]];
            id<MTLDynamicLibrary> dl2 = dl && [dl serializeToURL:u error:&err] ? [d newDynamicLibraryWithURL:u error:&err] : nil;
            check(dl2 != nil, [NSString stringWithFormat:@"dylib: serialize/read back: %@", err.localizedDescription]);
            NSString *user = @"#include <metal_stdlib>\nusing namespace metal;\nextern float probe_dyn_scale(float x);\n"
                              "kernel void probe_dyn(device float *o [[buffer(0)]], uint i [[thread_position_in_grid]]) { o[i] = probe_dyn_scale(float(i)); }\n";
            for (int way = 0; dl && dl2 && way < 2; way++) {
                MTLCompileOptions *uo = [MTLCompileOptions new];
                uo.libraries = @[ way ? dl2 : dl ];   /* Apple's compiler resolves the extern function from it (both ways) */
                id<MTLLibrary> ul = [d newLibraryWithSource:user options:uo error:&err];
                const char *wn = way ? "preloaded" : "linked";
                id<MTLFunction> uf = ul ? [ul newFunctionWithName:@"probe_dyn"] : nil;
                if (!uf) {
                    printf("pipeline probe_dyn %-9s %s\n", wn, ul ? "library has no probe_dyn" : err.localizedDescription.UTF8String);
                    check(0, [NSString stringWithFormat:@"dylib %s: user library", wn]);
                    continue;
                }
                MTLComputePipelineDescriptor *cd = [MTLComputePipelineDescriptor new];
                cd.computeFunction = uf;
                if (way) cd.preloadedLibraries = @[ dl2 ];
                id<MTLComputePipelineState> pd = ul ? [d newComputePipelineStateWithDescriptor:cd options:MTLPipelineOptionNone reflection:NULL error:&err] : nil;
                printf("pipeline probe_dyn %-9s %s\n", wn, pd ? "ok" : err.localizedDescription.UTF8String);
                check(pd != nil, [NSString stringWithFormat:@"pipeline probe_dyn %s", wn]);
                id<MTLBuffer> o = buf(d, 1024);
                if (pd && run(q, pd, @[ o ], NULL, 0, 0, 0, MTLSizeMake(256, 1, 1), MTLSizeMake(64, 1, 1), @"dylib")) {
                    unsigned bad = 0;
                    const float *v = o.contents;
                    for (unsigned i = 0; i < 256; i++) if (v[i] != 3.0f * (float)i + 0.5f) { if (bad < 4) printf("  dylib %s [%u] = %g\n", wn, i, v[i]); bad++; }
                    printf("dylib %s: %u of 256 wrong\n", wn, bad);
                    check(!bad, [NSString stringWithFormat:@"dylib %s: %u wrong", wn, bad]);
                }
            }
            /* refused-capture (auditoría causa 3): a kernel the translator refuses (a write to a texturecube_array, "not
             * measured yet" in air2nvvm; change the probe when that is measured); NVGMetal keeps that stage for replay in
             * NVG_REFUSED_DIR (one .job + .air) */
            const char *rdir = getenv("NVG_REFUSED_DIR");
            if (rdir && *rdir && strcmp(rdir, "0")) {
                NSString *rs = @"#include <metal_stdlib>\nusing namespace metal;\n"
                                "kernel void probe_refuse(texturecube_array<float, access::write> t [[texture(0)]], uint2 p [[thread_position_in_grid]])"
                                " { t.write(float4(1.0), p, 0, 0); }\n";
                id<MTLLibrary> rl = [d newLibraryWithSource:rs options:nil error:&err];
                id<MTLFunction> rf = rl ? [rl newFunctionWithName:@"probe_refuse"] : nil;
                if (!rf) printf("refused-capture: source %s\n", err.localizedDescription.UTF8String);
                NSArray *before = [[NSFileManager defaultManager] contentsOfDirectoryAtPath:@(rdir) error:nil] ?: @[];
                id<MTLComputePipelineState> pr = rf ? [d newComputePipelineStateWithFunction:rf error:&err] : nil;
                if (rf && !pr) printf("refused-capture: refused: %s\n", err.localizedDescription.UTF8String);
                NSArray *after = [[NSFileManager defaultManager] contentsOfDirectoryAtPath:@(rdir) error:nil] ?: @[];
                unsigned jobs = 0, airs = 0;
                for (NSString *f in after) if (![before containsObject:f]) { jobs += [f hasSuffix:@".job"]; airs += [f hasSuffix:@".air"]; }
                printf("refused-capture: pipeline %s; new records %u .job %u .air\n", pr ? "made (want refused)" : "refused", jobs, airs);
                check(rf && !pr && jobs == 1 && airs == 1, [NSString stringWithFormat:@"refused-capture: %u .job %u .air", jobs, airs]);
            }
        }
        {   /* cube-write: a storage cube written by faces (texturecube::write(color, uint2, face)), read back face by face */
            id<MTLComputePipelineState> pc = [d newComputePipelineStateWithFunction:[lib newFunctionWithName:@"probe_cube_write"] error:&err];
            printf("pipeline probe_cube_write %s\n", pc ? "ok" : err.localizedDescription.UTF8String);
            check(pc != nil, @"pipeline probe_cube_write");
            MTLTextureDescriptor *td = [MTLTextureDescriptor textureCubeDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm size:8 mipmapped:NO];
            td.usage = MTLTextureUsageShaderWrite | MTLTextureUsageShaderRead; td.storageMode = MTLStorageModeShared;
            id<MTLTexture> ct = pc ? [d newTextureWithDescriptor:td] : nil;
            if (ct) {
                id<MTLCommandBuffer> cb = [q commandBuffer];
                id<MTLComputeCommandEncoder> e = [cb computeCommandEncoder];
                [e setComputePipelineState:pc]; [e setTexture:ct atIndex:0];
                [e dispatchThreads:MTLSizeMake(8, 8, 6) threadsPerThreadgroup:MTLSizeMake(8, 8, 1)];
                [e endEncoding]; [cb commit]; [cb waitUntilCompleted];
                unsigned bad = 0;
                for (unsigned f = 0; f < 6 && cb.status == MTLCommandBufferStatusCompleted; f++) {
                    uint32_t px[64];
                    [ct getBytes:px bytesPerRow:32 bytesPerImage:256 fromRegion:MTLRegionMake2D(0, 0, 8, 8) mipmapLevel:0 slice:f];
                    for (unsigned i = 0; i < 64; i++) {
                        uint32_t want = 0xff000000u | f << 16 | (i / 8) << 8 | (i % 8);
                        if (px[i] != want) { if (bad < 4) printf("  cube-write face %u [%u] = 0x%08x (want 0x%08x)\n", f, i, px[i], want); bad++; }
                    }
                }
                printf("cube-write: status %ld, %u of 384 wrong\n", (long)cb.status, bad);
                check(cb.status == MTLCommandBufferStatusCompleted && !bad, [NSString stringWithFormat:@"cube-write: %u wrong", bad]);
            }
        }
        printf("NVGMETAL_COMPUTE %s %d/%d\n", failed ? "FAIL" : "PASS", checks - failed, checks);
        return failed ? 1 : 0;
    }
}
