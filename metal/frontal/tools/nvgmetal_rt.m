/* SPDX-License-Identifier: GPL-3.0-only */
/* nvgmetal_rt BUNDLE METALLIB [SERVICE]: NVGMetal's ray tracing probe on the GPU, through public Metal only (package "rt",
 * metal/core/README-rt.md). Ray tracing is on by default for applications (the device enables the acceleration structure extensions
 * then); with BUNDLE "-" it runs on MTLCreateSystemDefaultDevice() (the reference: Apple's driver). Every result is read
 * back and checked on the CPU. One line per section:
 *   sizes     accelerationStructureSizesWithDescriptor: of a triangle and a box geometry and of an instance descriptor
 *   build     the bottom-level structures (indexed triangles with padded vertices, boxes) and a top-level one over four
 *             instances (user id descriptors), built in one command buffer, completed without error
 *   compact   writeCompactedAccelerationStructureSize, a structure of that size, copyAndCompactAccelerationStructure
 *   refit     the top level refitted in place after an instance moved
 *   copy      copyAccelerationStructure of the top level
 *   refusals  what NVGMetal refuses ends visibly (a motion descriptor, a GPU-written instance buffer is not tested here)
 * Phase 2 (needs air2nvvm to translate air.intersect.*): section trace runs the kernel rayOracle of nvgmetal_rt.metal against
 * a triangle: when its pipeline is refused it prints "section trace PENDING 0/0 phase 2: <reason>" and is not in the total.
 * Last line: NVGMETAL_RT PASS k/n, or FAIL. GPU work: run only in a GPU window. */
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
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
    printf("section %-10s %s %d/%d\n", name, sec_failed || !sec_checks ? "FAIL" : "PASS", sec_checks - sec_failed, sec_checks);
}
static int commit(id<MTLCommandBuffer> cb, NSString *name)
{
    double t0 = CFAbsoluteTimeGetCurrent();
    [cb commit];
    [cb waitUntilCompleted];
    printf("%-22s status %ld %.3f ms%s%s\n", name.UTF8String, (long)cb.status, (CFAbsoluteTimeGetCurrent() - t0) * 1e3,
           cb.error ? " error: " : "", cb.error ? cb.error.localizedDescription.UTF8String : "");
    int ok = cb.status == MTLCommandBufferStatusCompleted;
    check(ok, [NSString stringWithFormat:@"%@: command buffer status %ld", name, (long)cb.status]);
    return ok;
}

typedef struct { float x, y, z, pad; } Vtx;
typedef struct { float m[12]; uint32_t options, mask, ift, index, user; } Inst;   /* MTLAccelerationStructureUserIDInstanceDescriptor */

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
            if (!b || ![b loadAndReturnError:&err]) { printf("NVGMETAL_RT FAIL bundle: %s\n", err.localizedDescription.UTF8String); return 1; }
            io_service_t svc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching(svc_name));
            if (!svc) { printf("NVGMETAL_RT FAIL no %s service\n", svc_name); return 1; }
            d = [[b.principalClass alloc] performSelector:@selector(initWithAcceleratorPort:) withObject:(__bridge id)(void *)(uintptr_t)svc];
            IOObjectRelease(svc);
        }
        if (!d) { printf("NVGMETAL_RT FAIL no device (see the NVGMetal lines of the log)\n"); return 1; }
        printf("device %s, supportsRaytracing %d\n", d.name.UTF8String, (int)d.supportsRaytracing);
        if (!d.supportsRaytracing) { printf("NVGMETAL_RT FAIL supportsRaytracing is NO\n"); return 1; }
        id<MTLCommandQueue> q = [d newCommandQueue];
        if (!q) { printf("NVGMETAL_RT FAIL no command queue\n"); return 1; }

        /* ---- geometry ---- */
        const Vtx quad[4] = { { -1, -1, 0, 0 }, { 1, -1, 0, 0 }, { 1, 1, 0, 0 }, { -1, 1, 0, 0 } };
        const uint16_t qidx[6] = { 0, 1, 2, 0, 2, 3 };
        const float box[8] = { -0.5f, -0.5f, -0.5f, 0.5f, 0.5f, 0.5f, 0, 0 };
        id<MTLBuffer> vb = [d newBufferWithBytes:quad length:sizeof quad options:MTLResourceStorageModeShared];
        id<MTLBuffer> ib = [d newBufferWithBytes:qidx length:sizeof qidx options:MTLResourceStorageModeShared];
        id<MTLBuffer> bb = [d newBufferWithBytes:box length:sizeof box options:MTLResourceStorageModeShared];
        MTLAccelerationStructureTriangleGeometryDescriptor *tg = [MTLAccelerationStructureTriangleGeometryDescriptor descriptor];
        tg.vertexBuffer = vb; tg.vertexStride = sizeof(Vtx); tg.vertexFormat = MTLAttributeFormatFloat3;
        tg.indexBuffer = ib; tg.indexType = MTLIndexTypeUInt16; tg.triangleCount = 2; tg.opaque = YES;
        MTLPrimitiveAccelerationStructureDescriptor *quadDesc = [MTLPrimitiveAccelerationStructureDescriptor descriptor];
        quadDesc.geometryDescriptors = @[ tg ];
        quadDesc.usage = MTLAccelerationStructureUsagePreferFastBuild;
        MTLAccelerationStructureBoundingBoxGeometryDescriptor *bg = [MTLAccelerationStructureBoundingBoxGeometryDescriptor descriptor];
        bg.boundingBoxBuffer = bb; bg.boundingBoxStride = 32; bg.boundingBoxCount = 1;
        MTLPrimitiveAccelerationStructureDescriptor *boxDesc = [MTLPrimitiveAccelerationStructureDescriptor descriptor];
        boxDesc.geometryDescriptors = @[ bg ];

        /* ---- sizes ---- */
        section_begin();
        MTLAccelerationStructureSizes sq = [d accelerationStructureSizesWithDescriptor:quadDesc];
        MTLAccelerationStructureSizes sb = [d accelerationStructureSizesWithDescriptor:boxDesc];
        printf("sizes: quad %lu/%lu/%lu, box %lu/%lu/%lu (structure, build scratch, refit scratch)\n", (unsigned long)sq.accelerationStructureSize,
               (unsigned long)sq.buildScratchBufferSize, (unsigned long)sq.refitScratchBufferSize, (unsigned long)sb.accelerationStructureSize,
               (unsigned long)sb.buildScratchBufferSize, (unsigned long)sb.refitScratchBufferSize);
        check(sq.accelerationStructureSize > 0 && sq.buildScratchBufferSize > 0, @"sizes of the triangle structure");
        check(sb.accelerationStructureSize > 0 && sb.buildScratchBufferSize > 0, @"sizes of the box structure");
        section_end("sizes");
        if (sq.accelerationStructureSize == 0) { printf("NVGMETAL_RT FAIL no acceleration structures on this device (NVGMETAL_RAYTRACING=1?)\n"); return 1; }

        /* ---- build ---- */
        section_begin();
        id<MTLAccelerationStructure> aq = [d newAccelerationStructureWithDescriptor:quadDesc], ab = [d newAccelerationStructureWithDescriptor:boxDesc];
        check(aq && ab, @"newAccelerationStructureWithDescriptor");
        Inst inst[4];
        memset(inst, 0, sizeof inst);
        for (int i = 0; i < 4; i++) {
            float m[12] = { 1, 0, 0, 0, 1, 0, 0, 0, 1, (float)(3 * i), 0, 0 };
            memcpy(inst[i].m, m, sizeof m);
            inst[i].mask = 0xff; inst[i].index = i & 1; inst[i].user = 100 + i; inst[i].ift = i;
        }
        id<MTLBuffer> ibuf = [d newBufferWithBytes:inst length:sizeof inst options:MTLResourceStorageModeShared];
        MTLInstanceAccelerationStructureDescriptor *td = [MTLInstanceAccelerationStructureDescriptor descriptor];
        td.instanceCount = 4; td.instanceDescriptorBuffer = ibuf; td.instanceDescriptorType = MTLAccelerationStructureInstanceDescriptorTypeUserID;
        td.instancedAccelerationStructures = @[ aq, ab ]; td.usage = MTLAccelerationStructureUsageRefit;
        MTLAccelerationStructureSizes st = [d accelerationStructureSizesWithDescriptor:td];
        check(st.accelerationStructureSize > 0, @"sizes of the instance structure");
        id<MTLAccelerationStructure> at = [d newAccelerationStructureWithDescriptor:td];
        NSUInteger scratchLen = MAX(MAX(sq.buildScratchBufferSize, sb.buildScratchBufferSize), MAX(st.buildScratchBufferSize, st.refitScratchBufferSize)) + 4096;
        id<MTLBuffer> scratch = [d newBufferWithLength:scratchLen options:MTLResourceStorageModePrivate];
        check(at && scratch, @"top level structure and scratch");
        if (!(aq && ab && at && scratch)) { section_end("build"); printf("NVGMETAL_RT FAIL %d/%d\n", checks - failed, checks); return 1; }
        id<MTLCommandBuffer> cb = [q commandBuffer];
        id<MTLAccelerationStructureCommandEncoder> e = [cb accelerationStructureCommandEncoder];
        check(e != nil, @"accelerationStructureCommandEncoder");
        [e buildAccelerationStructure:aq descriptor:quadDesc scratchBuffer:scratch scratchBufferOffset:0];
        [e buildAccelerationStructure:ab descriptor:boxDesc scratchBuffer:scratch scratchBufferOffset:0];
        [e buildAccelerationStructure:at descriptor:td scratchBuffer:scratch scratchBufferOffset:0];
        [e endEncoding];
        commit(cb, @"build");
        section_end("build");

        /* ---- compact ---- */
        section_begin();
        id<MTLBuffer> cs = [d newBufferWithLength:16 options:MTLResourceStorageModeShared];
        memset(cs.contents, 0, 16);
        cb = [q commandBuffer];
        e = [cb accelerationStructureCommandEncoder];
        [e writeCompactedAccelerationStructureSize:aq toBuffer:cs offset:0];
        [e writeCompactedAccelerationStructureSize:ab toBuffer:cs offset:4];
        [e endEncoding];
        if (commit(cb, @"compacted sizes")) {
            const uint32_t *w = cs.contents;
            printf("compacted sizes: quad %u (from %lu), box %u (from %lu)\n", w[0], (unsigned long)sq.accelerationStructureSize, w[1], (unsigned long)sb.accelerationStructureSize);
            check(w[0] > 0 && w[1] > 0, @"compacted sizes are written");
            id<MTLAccelerationStructure> cq = [d newAccelerationStructureWithSize:w[0]];
            check(cq != nil, @"a structure of the compacted size");
            if (cq) {
                cb = [q commandBuffer];
                e = [cb accelerationStructureCommandEncoder];
                [e copyAndCompactAccelerationStructure:aq toAccelerationStructure:cq];
                [e endEncoding];
                commit(cb, @"copy and compact");
            }
        }
        section_end("compact");

        /* ---- refit and copy ---- */
        section_begin();
        inst[2].m[9] = 20.0f;
        memcpy(ibuf.contents, inst, sizeof inst);
        cb = [q commandBuffer];
        e = [cb accelerationStructureCommandEncoder];
        [e refitAccelerationStructure:at descriptor:td destination:nil scratchBuffer:scratch scratchBufferOffset:0];
        [e endEncoding];
        commit(cb, @"refit");
        section_end("refit");
        section_begin();
        id<MTLAccelerationStructure> clone = [d newAccelerationStructureWithSize:at.size];
        cb = [q commandBuffer];
        e = [cb accelerationStructureCommandEncoder];
        [e copyAccelerationStructure:at toAccelerationStructure:clone];
        [e endEncoding];
        commit(cb, @"copy");
        section_end("copy");

        /* ---- refusals ---- */
        section_begin();
        MTLInstanceAccelerationStructureDescriptor *md = [MTLInstanceAccelerationStructureDescriptor descriptor];
        md.instanceCount = 4; md.instanceDescriptorBuffer = ibuf; md.instanceDescriptorType = MTLAccelerationStructureInstanceDescriptorTypeMotion;
        md.instancedAccelerationStructures = @[ aq, ab ];
        if ([md respondsToSelector:NSSelectorFromString(@"motionTransformType")]) [md setValue:@2 forKey:@"motionTransformType"];
        MTLAccelerationStructureSizes sm = [d accelerationStructureSizesWithDescriptor:md];
        check(sm.accelerationStructureSize == 0, @"motion instances with an unknown transform type have no size");
        section_end("refusals");

        /* ---- phase 2: a shader traces rays ---- */
        id<MTLLibrary> lib = [d newLibraryWithURL:[NSURL fileURLWithPath:@(argv[2])] error:&err];
        id<MTLFunction> f = lib ? [lib newFunctionWithName:@"rayOracle"] : nil;
        id<MTLComputePipelineState> ps = f ? [d newComputePipelineStateWithFunction:f error:&err] : nil;
        if (!ps) printf("section trace      PENDING 0/0 phase 2: %s\n", err ? err.localizedDescription.UTF8String : "no function");
        else {
            section_begin();
            const Vtx tri[3] = { { -1, -1, 0, 0 }, { 2, -1, 0, 0 }, { 0, 2, 0, 0 } };
            id<MTLBuffer> tv = [d newBufferWithBytes:tri length:sizeof tri options:MTLResourceStorageModeShared];
            MTLAccelerationStructureTriangleGeometryDescriptor *g = [MTLAccelerationStructureTriangleGeometryDescriptor descriptor];
            g.vertexBuffer = tv; g.vertexStride = sizeof(Vtx); g.triangleCount = 1; g.opaque = YES;
            MTLPrimitiveAccelerationStructureDescriptor *pd = [MTLPrimitiveAccelerationStructureDescriptor descriptor];
            pd.geometryDescriptors = @[ g ];
            MTLAccelerationStructureSizes z = [d accelerationStructureSizesWithDescriptor:pd];
            id<MTLBuffer> out = [d newBufferWithLength:16 options:MTLResourceStorageModeShared];
            memset(out.contents, 0xff, 16);
            id<MTLBuffer> sc = [d newBufferWithLength:z.buildScratchBufferSize + 4096 options:MTLResourceStorageModePrivate];
            /* variants, to localize a miss: build in its own command buffer, indexed geometry, an explicit instance structure */
            id<MTLFunction> fi = [lib newFunctionWithName:@"rayInst"];
            id<MTLComputePipelineState> pi = fi ? [d newComputePipelineStateWithFunction:fi error:&err] : nil;
            const uint16_t ti[3] = { 0, 1, 2 };
            id<MTLBuffer> tib = [d newBufferWithBytes:ti length:sizeof ti options:MTLResourceStorageModeShared];
            for (int v = 0; v < 7; v++) {
                NSString *vn = @[ @"trace", @"trace-split", @"trace-indexed", @"trace-instance", @"kernel-prim-on-inst", @"kernel-inst-on-wrapper", @"trace-argbuf" ][v];
                if (v >= 3 && v <= 5 && !pi) { printf("%s: no rayInst pipeline: %s\n", vn.UTF8String, err.localizedDescription.UTF8String); check(0, vn); continue; }
                g.indexBuffer = v == 2 ? tib : nil; g.indexType = MTLIndexTypeUInt16;
                id<MTLAccelerationStructure> a1 = [d newAccelerationStructureWithDescriptor:pd], top = a1;
                memset(out.contents, 0xff, 16);
                cb = [q commandBuffer];
                e = [cb accelerationStructureCommandEncoder];
                [e buildAccelerationStructure:a1 descriptor:pd scratchBuffer:sc scratchBufferOffset:0];
                [e endEncoding];
                if (v) {
                    if (!commit(cb, [vn stringByAppendingString:@" build"])) continue;
                    cb = [q commandBuffer];
                }
                if (v == 3 || v == 4) {
                    Inst one = { { 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0 }, 0, 0xff, 0, 0, 0 };
                    id<MTLBuffer> one_b = [d newBufferWithBytes:&one length:sizeof one options:MTLResourceStorageModeShared];
                    MTLInstanceAccelerationStructureDescriptor *id1 = [MTLInstanceAccelerationStructureDescriptor descriptor];
                    id1.instanceCount = 1; id1.instanceDescriptorBuffer = one_b;
                    id1.instanceDescriptorType = MTLAccelerationStructureInstanceDescriptorTypeUserID;
                    id1.instanceDescriptorStride = sizeof one;
                    id1.instancedAccelerationStructures = @[ a1 ];
                    MTLAccelerationStructureSizes zi = [d accelerationStructureSizesWithDescriptor:id1];
                    top = [d newAccelerationStructureWithDescriptor:id1];
                    id<MTLBuffer> si = [d newBufferWithLength:zi.buildScratchBufferSize + 4096 options:MTLResourceStorageModePrivate];
                    e = [cb accelerationStructureCommandEncoder];
                    [e buildAccelerationStructure:top descriptor:id1 scratchBuffer:si scratchBufferOffset:0];
                    [e endEncoding];
                }
                id<MTLComputeCommandEncoder> ce = [cb computeCommandEncoder];
                if (v == 6) {
                    id<MTLFunction> fa = [lib newFunctionWithName:@"rayArg"];
                    id<MTLComputePipelineState> pa = fa ? [d newComputePipelineStateWithFunction:fa error:&err] : nil;
                    id<MTLArgumentEncoder> ae = pa ? [fa newArgumentEncoderWithBufferIndex:0] : nil;
                    if (!ae) { printf("trace-argbuf: no pipeline or encoder: %s\n", err.localizedDescription.UTF8String); check(0, vn); [ce endEncoding]; continue; }
                    id<MTLBuffer> ab = [d newBufferWithLength:ae.encodedLength options:MTLResourceStorageModeShared];
                    [ae setArgumentBuffer:ab offset:0];
                    [ae setAccelerationStructure:top atIndex:0];
                    [ce setComputePipelineState:pa];
                    [ce setBuffer:ab offset:0 atIndex:0];
                } else {
                    [ce setComputePipelineState:v == 3 || v == 5 ? pi : ps];
                    [ce setAccelerationStructure:top atBufferIndex:0];
                }
                [ce setBuffer:out offset:0 atIndex:1];
                [ce useResource:top usage:MTLResourceUsageRead];
                if (top != a1) [ce useResource:a1 usage:MTLResourceUsageRead];
                [ce dispatchThreads:MTLSizeMake(4, 1, 1) threadsPerThreadgroup:MTLSizeMake(4, 1, 1)];
                [ce endEncoding];
                if (commit(cb, vn)) {
                    const uint32_t *o = out.contents;
                    printf("%s: %u %u %u %u\n", vn.UTF8String, o[0], o[1], o[2], o[3]);
                    check(o[0] == 1 && o[1] == 0 && o[2] == 1 && o[3] == 0, [vn stringByAppendingString:@": rays at x = 0 hit at distance 1, rays at x = 3 miss"]);
                }
            }
            /* intersection function table: non-opaque geometry, the linked function accepts or rejects by its buffer */
            {
                id<MTLFunction> kf = [lib newFunctionWithName:@"rayTable"], rf = [lib newFunctionWithName:@"rtReject"];
                MTLComputePipelineDescriptor *cd = [MTLComputePipelineDescriptor new];
                cd.computeFunction = kf;
                MTLLinkedFunctions *lf = [MTLLinkedFunctions linkedFunctions];
                if (rf) lf.functions = @[ rf ];
                cd.linkedFunctions = lf;
                id<MTLComputePipelineState> pt = kf && rf ? [d newComputePipelineStateWithDescriptor:cd options:0 reflection:NULL error:&err] : nil;
                if (!pt) { printf("trace-table: no pipeline: %s\n", err.localizedDescription.UTF8String); check(0, @"trace-table pipeline"); }
                for (uint32_t acc = 0; pt && acc < 2; acc++) {
                    MTLIntersectionFunctionTableDescriptor *td = [MTLIntersectionFunctionTableDescriptor intersectionFunctionTableDescriptor];
                    td.functionCount = 1;
                    id<MTLIntersectionFunctionTable> tab = [pt newIntersectionFunctionTableWithDescriptor:td];
                    id<MTLFunctionHandle> h = [pt functionHandleWithFunction:rf];
                    [tab setFunction:h atIndex:0];
                    id<MTLBuffer> ab = [d newBufferWithBytes:&acc length:4 options:MTLResourceStorageModeShared];
                    [tab setBuffer:ab offset:0 atIndex:0];
                    g.indexBuffer = nil; g.opaque = NO;
                    id<MTLAccelerationStructure> a2 = [d newAccelerationStructureWithDescriptor:pd];
                    memset(out.contents, 0xff, 16);
                    cb = [q commandBuffer];
                    e = [cb accelerationStructureCommandEncoder];
                    [e buildAccelerationStructure:a2 descriptor:pd scratchBuffer:sc scratchBufferOffset:0];
                    [e endEncoding];
                    id<MTLComputeCommandEncoder> ce = [cb computeCommandEncoder];
                    [ce setComputePipelineState:pt];
                    [ce setAccelerationStructure:a2 atBufferIndex:0];
                    [ce setBuffer:out offset:0 atIndex:1];
                    [ce setIntersectionFunctionTable:tab atBufferIndex:2];
                    [ce useResource:a2 usage:MTLResourceUsageRead];
                    [ce useResource:ab usage:MTLResourceUsageRead];
                    [ce dispatchThreads:MTLSizeMake(4, 1, 1) threadsPerThreadgroup:MTLSizeMake(4, 1, 1)];
                    [ce endEncoding];
                    NSString *vn = acc ? @"trace-table-accept" : @"trace-table-reject";
                    if (commit(cb, vn)) {
                        const uint32_t *o = out.contents, want = acc ? 3 : 2;
                        printf("%s: %u %u %u %u\n", vn.UTF8String, o[0], o[1], o[2], o[3]);
                        check(o[0] == want && o[1] == 0 && o[2] == want && o[3] == 0, [vn stringByAppendingString:@": the function is called on the hit rays and its answer decides"]);
                    }
                }
            }
            /* bounding box function, and two geometries with consecutive intersectionFunctionTableOffsets */
            {
                const float ab3[6] = { -0.5f, -0.5f, -0.5f, 0.5f, 0.5f, 0.5f };
                id<MTLBuffer> bx = [d newBufferWithBytes:ab3 length:sizeof ab3 options:MTLResourceStorageModeShared];
                MTLAccelerationStructureBoundingBoxGeometryDescriptor *bgd = [MTLAccelerationStructureBoundingBoxGeometryDescriptor descriptor];
                bgd.boundingBoxBuffer = bx; bgd.boundingBoxCount = 1; bgd.boundingBoxStride = 24; bgd.opaque = NO;
                const Vtx two[6] = { { -1, -1, 0, 0 }, { 2, -1, 0, 0 }, { 0, 2, 0, 0 }, { -1, -1, -.5f, 0 }, { 2, -1, -.5f, 0 }, { 0, 2, -.5f, 0 } };
                id<MTLBuffer> t2 = [d newBufferWithBytes:two length:sizeof two options:MTLResourceStorageModeShared];
                MTLAccelerationStructureTriangleGeometryDescriptor *g0 = [MTLAccelerationStructureTriangleGeometryDescriptor descriptor];
                MTLAccelerationStructureTriangleGeometryDescriptor *g1 = [MTLAccelerationStructureTriangleGeometryDescriptor descriptor];
                g0.vertexBuffer = t2; g0.vertexStride = sizeof(Vtx); g0.triangleCount = 1; g0.opaque = NO;
                g1.vertexBuffer = t2; g1.vertexStride = sizeof(Vtx); g1.triangleCount = 1; g1.opaque = NO;
                g1.vertexBufferOffset = 3 * sizeof(Vtx); g1.intersectionFunctionTableOffset = 1;
                struct { const char *name, *kernel, *fn; NSArray *geoms; uint32_t accept, want; } cases[3] = {
                    { "trace-box-accept", "rayBox", "rtBox", @[ bgd ], 1, 1 },
                    { "trace-box-reject", "rayBox", "rtBox", @[ bgd ], 0, 0 },
                    { "trace-geometry-offset", "rayTable", "rtReject", @[ g0, g1 ], 0, 3 },
                };
                for (int c = 0; c < 3; c++) {
                    NSString *vn = @(cases[c].name);
                    id<MTLFunction> kf = [lib newFunctionWithName:@(cases[c].kernel)], rf = [lib newFunctionWithName:@(cases[c].fn)];
                    MTLComputePipelineDescriptor *cd = [MTLComputePipelineDescriptor new];
                    cd.computeFunction = kf;
                    MTLLinkedFunctions *lf = [MTLLinkedFunctions linkedFunctions];
                    if (rf) lf.functions = @[ rf ];
                    cd.linkedFunctions = lf;
                    id<MTLComputePipelineState> pt = kf && rf ? [d newComputePipelineStateWithDescriptor:cd options:0 reflection:NULL error:&err] : nil;
                    if (!pt) { printf("%s: no pipeline: %s\n", cases[c].name, err.localizedDescription.UTF8String); check(0, vn); continue; }
                    MTLPrimitiveAccelerationStructureDescriptor *gd = [MTLPrimitiveAccelerationStructureDescriptor descriptor];
                    gd.geometryDescriptors = cases[c].geoms;
                    MTLAccelerationStructureSizes gz = [d accelerationStructureSizesWithDescriptor:gd];
                    id<MTLAccelerationStructure> a3 = [d newAccelerationStructureWithDescriptor:gd];
                    id<MTLBuffer> s3 = [d newBufferWithLength:gz.buildScratchBufferSize + 4096 options:MTLResourceStorageModePrivate];
                    MTLIntersectionFunctionTableDescriptor *td = [MTLIntersectionFunctionTableDescriptor intersectionFunctionTableDescriptor];
                    td.functionCount = 2;
                    id<MTLIntersectionFunctionTable> tab = [pt newIntersectionFunctionTableWithDescriptor:td];
                    [tab setFunction:[pt functionHandleWithFunction:rf] atIndex:0];
                    uint32_t acc = cases[c].accept;
                    id<MTLBuffer> ab = [d newBufferWithBytes:&acc length:4 options:MTLResourceStorageModeShared];
                    [tab setBuffer:ab offset:0 atIndex:0];
                    memset(out.contents, 0xff, 16);
                    cb = [q commandBuffer];
                    e = [cb accelerationStructureCommandEncoder];
                    [e buildAccelerationStructure:a3 descriptor:gd scratchBuffer:s3 scratchBufferOffset:0];
                    [e endEncoding];
                    id<MTLComputeCommandEncoder> ce = [cb computeCommandEncoder];
                    [ce setComputePipelineState:pt];
                    [ce setAccelerationStructure:a3 atBufferIndex:0];
                    [ce setBuffer:out offset:0 atIndex:1];
                    [ce setIntersectionFunctionTable:tab atBufferIndex:2];
                    [ce useResource:a3 usage:MTLResourceUsageRead];
                    [ce useResource:ab usage:MTLResourceUsageRead];
                    [ce dispatchThreads:MTLSizeMake(4, 1, 1) threadsPerThreadgroup:MTLSizeMake(4, 1, 1)];
                    [ce endEncoding];
                    if (commit(cb, vn)) {
                        const uint32_t *o = out.contents, want = cases[c].want;
                        printf("%s: %u %u %u %u\n", cases[c].name, o[0], o[1], o[2], o[3]);
                        check(o[0] == want && o[1] == 0 && o[2] == want && o[3] == 0, vn);
                    }
                }
            }
            /* intersection_query, and ray tracing from the fragment and vertex stages */
            {
                const float tri3[9] = { -1, -1, 0, 1, -1, 0, 0, 1, 0 };
                id<MTLBuffer> vb = [d newBufferWithBytes:tri3 length:sizeof tri3 options:MTLResourceStorageModeShared];
                MTLAccelerationStructureTriangleGeometryDescriptor *tg = [MTLAccelerationStructureTriangleGeometryDescriptor descriptor];
                tg.vertexBuffer = vb; tg.vertexStride = 12; tg.triangleCount = 1;
                MTLPrimitiveAccelerationStructureDescriptor *gd = [MTLPrimitiveAccelerationStructureDescriptor descriptor];
                gd.geometryDescriptors = @[ tg ];
                MTLAccelerationStructureSizes gz = [d accelerationStructureSizesWithDescriptor:gd];
                id<MTLAccelerationStructure> a4 = [d newAccelerationStructureWithDescriptor:gd];
                id<MTLBuffer> s4 = [d newBufferWithLength:gz.buildScratchBufferSize + 4096 options:MTLResourceStorageModePrivate];
                cb = [q commandBuffer];
                e = [cb accelerationStructureCommandEncoder];
                [e buildAccelerationStructure:a4 descriptor:gd scratchBuffer:s4 scratchBufferOffset:0];
                [e endEncoding];
                commit(cb, @"trace-stages build");

                id<MTLFunction> qf = [lib newFunctionWithName:@"rayQuery"];
                id<MTLComputePipelineState> qp = qf ? [d newComputePipelineStateWithFunction:qf error:&err] : nil;
                if (!qp) { printf("trace-query: no pipeline: %s\n", err.localizedDescription.UTF8String); check(0, @"trace-query"); }
                else {
                    memset(out.contents, 0xff, 16);
                    cb = [q commandBuffer];
                    id<MTLComputeCommandEncoder> ce = [cb computeCommandEncoder];
                    [ce setComputePipelineState:qp];
                    [ce setAccelerationStructure:a4 atBufferIndex:0];
                    [ce setBuffer:out offset:0 atIndex:1];
                    [ce dispatchThreads:MTLSizeMake(4, 1, 1) threadsPerThreadgroup:MTLSizeMake(4, 1, 1)];
                    [ce endEncoding];
                    if (commit(cb, @"trace-query")) {
                        const uint32_t *o = out.contents;
                        printf("trace-query: %u %u %u %u\n", o[0], o[1], o[2], o[3]);
                        check(o[0] == 1 && o[1] == 0 && o[2] == 1 && o[3] == 0, @"trace-query");
                    }
                }

                MTLTextureDescriptor *xd = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:4 height:1 mipmapped:NO];
                xd.usage = MTLTextureUsageRenderTarget;
                xd.storageMode = MTLStorageModePrivate;
                id<MTLTexture> rt = [d newTextureWithDescriptor:xd];
                for (int stage = 0; stage < 2; stage++) {
                    NSString *vn = stage ? @"trace-vertex" : @"trace-fragment";
                    MTLRenderPipelineDescriptor *rd = [MTLRenderPipelineDescriptor new];
                    rd.vertexFunction = [lib newFunctionWithName:stage ? @"rtVertexTrace" : @"rtVertex"];
                    rd.fragmentFunction = [lib newFunctionWithName:stage ? @"rtPass" : @"rtFragment"];
                    rd.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA8Unorm;
                    id<MTLRenderPipelineState> rp = [d newRenderPipelineStateWithDescriptor:rd error:&err];
                    if (!rp) { printf("%s: no pipeline: %s\n", vn.UTF8String, err.localizedDescription.UTF8String); check(0, vn); continue; }
                    id<MTLBuffer> rb = [d newBufferWithLength:256 options:MTLResourceStorageModeShared];
                    MTLRenderPassDescriptor *pd = [MTLRenderPassDescriptor renderPassDescriptor];
                    pd.colorAttachments[0].texture = rt;
                    pd.colorAttachments[0].loadAction = MTLLoadActionClear;
                    pd.colorAttachments[0].storeAction = MTLStoreActionStore;
                    pd.colorAttachments[0].clearColor = MTLClearColorMake(0.5, 0.5, 0.5, 1);
                    cb = [q commandBuffer];
                    id<MTLRenderCommandEncoder> re = [cb renderCommandEncoderWithDescriptor:pd];
                    [re setRenderPipelineState:rp];
                    if (stage) [re setVertexAccelerationStructure:a4 atBufferIndex:0];
                    else [re setFragmentAccelerationStructure:a4 atBufferIndex:0];
                    [re drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
                    [re endEncoding];
                    id<MTLBlitCommandEncoder> be = [cb blitCommandEncoder];
                    [be copyFromTexture:rt sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(4, 1, 1)
                               toBuffer:rb destinationOffset:0 destinationBytesPerRow:256 destinationBytesPerImage:256];
                    [be endEncoding];
                    if (commit(cb, vn)) {
                        const uint8_t *o = rb.contents;
                        printf("%s: %u %u %u %u\n", vn.UTF8String, o[0], o[4], o[8], o[12]);
                        check(o[0] == 255 && o[4] == (stage ? 255 : 0) && o[8] == 255 && o[12] == (stage ? 255 : 0), vn);
                    }
                }
            }
            {   /* indirect instance descriptors (resource ids, GPU-read count), from a Private buffer */
                const float tri3[9] = { -1, -1, 0, 1, -1, 0, 0, 1, 0 };
                id<MTLBuffer> vb = [d newBufferWithBytes:tri3 length:sizeof tri3 options:MTLResourceStorageModeShared];
                MTLAccelerationStructureTriangleGeometryDescriptor *tg = [MTLAccelerationStructureTriangleGeometryDescriptor descriptor];
                tg.vertexBuffer = vb; tg.vertexStride = 12; tg.triangleCount = 1;
                MTLPrimitiveAccelerationStructureDescriptor *gd = [MTLPrimitiveAccelerationStructureDescriptor descriptor];
                gd.geometryDescriptors = @[ tg ];
                id<MTLAccelerationStructure> p5 = [d newAccelerationStructureWithDescriptor:gd];
                MTLIndirectAccelerationStructureInstanceDescriptor one;
                memset(&one, 0, sizeof one);
                one.transformationMatrix.columns[0].x = one.transformationMatrix.columns[1].y = one.transformationMatrix.columns[2].z = 1;
                one.mask = 0xff;
                one.accelerationStructureID = p5.gpuResourceID;
                uint32_t count = 1;
                id<MTLBuffer> src = [d newBufferWithBytes:&one length:sizeof one options:MTLResourceStorageModeShared];
                id<MTLBuffer> priv = [d newBufferWithLength:4 * sizeof one options:MTLResourceStorageModePrivate];
                id<MTLBuffer> cnt = [d newBufferWithBytes:&count length:4 options:MTLResourceStorageModeShared];
                MTLIndirectInstanceAccelerationStructureDescriptor *id5 = [MTLIndirectInstanceAccelerationStructureDescriptor descriptor];
                id5.instanceDescriptorBuffer = priv; id5.instanceDescriptorStride = sizeof one;
                id5.instanceCountBuffer = cnt; id5.maxInstanceCount = 4;
                MTLAccelerationStructureSizes z5 = [d accelerationStructureSizesWithDescriptor:id5];
                id<MTLAccelerationStructure> t5 = [d newAccelerationStructureWithDescriptor:id5];
                id<MTLBuffer> s5 = [d newBufferWithLength:z5.buildScratchBufferSize + 65536 options:MTLResourceStorageModePrivate];
                id<MTLFunction> kf = [lib newFunctionWithName:@"rayInst"];
                id<MTLComputePipelineState> ip = kf ? [d newComputePipelineStateWithFunction:kf error:&err] : nil;
                if (!ip || !t5) { printf("trace-indirect: no pipeline or structure: %s\n", err.localizedDescription.UTF8String); check(0, @"trace-indirect"); }
                else {
                    memset(out.contents, 0xff, 16);
                    cb = [q commandBuffer];
                    id<MTLBlitCommandEncoder> be = [cb blitCommandEncoder];
                    [be copyFromBuffer:src sourceOffset:0 toBuffer:priv destinationOffset:0 size:sizeof one];
                    [be endEncoding];
                    e = [cb accelerationStructureCommandEncoder];
                    [e buildAccelerationStructure:p5 descriptor:gd scratchBuffer:s5 scratchBufferOffset:0];
                    [e endEncoding];
                    e = [cb accelerationStructureCommandEncoder];
                    [e buildAccelerationStructure:t5 descriptor:id5 scratchBuffer:s5 scratchBufferOffset:0];
                    [e endEncoding];
                    id<MTLComputeCommandEncoder> ce = [cb computeCommandEncoder];
                    [ce setComputePipelineState:ip];
                    [ce setAccelerationStructure:t5 atBufferIndex:0];
                    [ce setBuffer:out offset:0 atIndex:1];
                    [ce useResource:p5 usage:MTLResourceUsageRead];
                    [ce dispatchThreads:MTLSizeMake(4, 1, 1) threadsPerThreadgroup:MTLSizeMake(4, 1, 1)];
                    [ce endEncoding];
                    if (commit(cb, @"trace-indirect")) {
                        const uint32_t *o = out.contents;
                        printf("trace-indirect: %u %u %u %u\n", o[0], o[1], o[2], o[3]);
                        check(o[0] == 1 && o[1] == 0 && o[2] == 1 && o[3] == 0, @"trace-indirect");
                    }
                }
            }
            if (@available(macOS 14, *)) {   /* curve geometry: intersector and intersection_query */
                const float cp[6] = { -1, 0, 0, 1, 0, 0 }, rad[2] = { 0.1f, 0.1f };
                const uint16_t first = 0;
                MTLAccelerationStructureCurveGeometryDescriptor *cg = [MTLAccelerationStructureCurveGeometryDescriptor descriptor];
                cg.controlPointBuffer = [d newBufferWithBytes:cp length:sizeof cp options:MTLResourceStorageModeShared];
                cg.controlPointCount = 2; cg.controlPointStride = 12; cg.controlPointFormat = MTLAttributeFormatFloat3;
                cg.radiusBuffer = [d newBufferWithBytes:rad length:sizeof rad options:MTLResourceStorageModeShared];
                cg.radiusStride = 4; cg.radiusFormat = MTLAttributeFormatFloat;
                cg.indexBuffer = [d newBufferWithBytes:&first length:2 options:MTLResourceStorageModeShared];
                cg.indexType = MTLIndexTypeUInt16; cg.segmentCount = 1; cg.segmentControlPointCount = 2;
                cg.curveBasis = MTLCurveBasisLinear; cg.curveType = MTLCurveTypeRound; cg.curveEndCaps = MTLCurveEndCapsSphere;
                MTLPrimitiveAccelerationStructureDescriptor *gd = [MTLPrimitiveAccelerationStructureDescriptor descriptor];
                gd.geometryDescriptors = @[ cg ];
                MTLAccelerationStructureSizes gz = [d accelerationStructureSizesWithDescriptor:gd];
                id<MTLAccelerationStructure> a6 = [d newAccelerationStructureWithDescriptor:gd];
                id<MTLBuffer> s6 = [d newBufferWithLength:gz.buildScratchBufferSize + 4096 options:MTLResourceStorageModePrivate];
                for (NSString *kn in @[ @"rayCurve", @"queryCurve" ]) {
                    NSString *vn = [kn isEqualToString:@"rayCurve"] ? @"trace-curve" : @"trace-curve-query";
                    id<MTLFunction> kf = [lib newFunctionWithName:kn];
                    id<MTLComputePipelineState> kp = kf ? [d newComputePipelineStateWithFunction:kf error:&err] : nil;
                    if (!kp || !a6) { printf("%s: no pipeline or structure: %s\n", vn.UTF8String, err.localizedDescription.UTF8String); check(0, vn); continue; }
                    memset(out.contents, 0xff, 16);
                    cb = [q commandBuffer];
                    e = [cb accelerationStructureCommandEncoder];
                    [e buildAccelerationStructure:a6 descriptor:gd scratchBuffer:s6 scratchBufferOffset:0];
                    [e endEncoding];
                    id<MTLComputeCommandEncoder> ce = [cb computeCommandEncoder];
                    [ce setComputePipelineState:kp];
                    [ce setAccelerationStructure:a6 atBufferIndex:0];
                    [ce setBuffer:out offset:0 atIndex:1];
                    [ce dispatchThreads:MTLSizeMake(4, 1, 1) threadsPerThreadgroup:MTLSizeMake(4, 1, 1)];
                    [ce endEncoding];
                    if (commit(cb, vn)) {
                        const uint32_t *o = out.contents;
                        printf("%s: %u %u %u %u\n", vn.UTF8String, o[0], o[1], o[2], o[3]);
                        check(o[0] == 1 && o[1] == 0 && o[2] == 1 && o[3] == 0, vn);
                    }
                }
            }
            {   /* a heap's structure is charged to it */
                MTLHeapDescriptor *hd = [MTLHeapDescriptor new];
                hd.size = 1 << 20; hd.storageMode = MTLStorageModePrivate;
                id<MTLHeap> hp = [d newHeapWithDescriptor:hd];
                NSUInteger before = hp.usedSize;
                id<MTLAccelerationStructure> ha = [hp newAccelerationStructureWithSize:4096];
                check(ha && ha.heap == hp && hp.usedSize >= before + 4096, @"heap structure is charged to its heap");
            }
            section_end("trace");
        }
        printf("NVGMETAL_RT %s %d/%d\n", failed ? "FAIL" : "PASS", checks - failed, checks);
        return failed ? 1 : 0;
    }
}
