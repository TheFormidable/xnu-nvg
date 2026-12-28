/* SPDX-License-Identifier: GPL-3.0-only */
/* GPU probe of NVGMetal's Metal 4 ray tracing (docs/METAL4.md), macOS 26: a primitive and an instance structure built
 * from Metal 4's descriptors, rays traced through an argument table, the compacted size and copy, a refit, and the
 * indirect instance descriptor; per-primitive data through intersector<>, intersection_query<> and an intersection
 * function table. Usage:
 *   nvgmetal_metal4rt [NVGMetal.bundle]   (none: the installed device) */
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <IOKit/IOKitLib.h>
#include <math.h>
#include <stdlib.h>

static int passed, total;
static void check(const char *name, BOOL ok)
{
    total++; passed += ok;
    printf("section %s %s\n", name, ok ? "PASS" : "FAIL");
    fflush(stdout);
}

/* thread i casts straight down from (3 i, 0, 1) */
static NSString *const source =
    @"#include <metal_stdlib>\n"
    "#include <metal_raytracing>\n"
    "using namespace metal;\n"
    "using namespace metal::raytracing;\n"
    "kernel void trace_prim(primitive_acceleration_structure a [[buffer(0)]], device float *o [[buffer(1)]], uint i [[thread_position_in_grid]]) {\n"
    "  ray r(float3(3.0f * i, 0.0f, 1.0f), float3(0.0f, 0.0f, -1.0f), 0.001f, 10.0f);\n"
    "  intersector<triangle_data> s;\n"
    "  intersection_result<triangle_data> h = s.intersect(r, a);\n"
    "  o[i] = h.type == intersection_type::triangle ? h.distance : -1.0f; }\n"
    "kernel void trace_inst(instance_acceleration_structure a [[buffer(0)]], device float *o [[buffer(1)]], uint i [[thread_position_in_grid]]) {\n"
    "  ray r(float3(3.0f * i, 0.0f, 1.0f), float3(0.0f, 0.0f, -1.0f), 0.001f, 10.0f);\n"
    "  intersector<triangle_data, instancing> s;\n"
    "  intersection_result<triangle_data, instancing> h = s.intersect(r, a);\n"
    "  o[i] = h.type == intersection_type::triangle ? h.distance : -1.0f; }\n"
    "kernel void trace_move(acceleration_structure<primitive_motion> a [[buffer(0)]], device float *o [[buffer(1)]], uint i [[thread_position_in_grid]]) {\n"
    "  ray r(float3(2.0f * i, 0.0f, 1.0f), float3(0.0f, 0.0f, -1.0f), 0.001f, 10.0f);\n"
    "  intersector<triangle_data, primitive_motion> s;\n"
    "  auto h = s.intersect(r, a, 0.5f * i);\n"
    "  o[i] = h.type == intersection_type::triangle ? h.distance : -1.0f; }\n"
    "kernel void trace_move_inst(acceleration_structure<instancing, instance_motion> a [[buffer(0)]], device float *o [[buffer(1)]], uint i [[thread_position_in_grid]]) {\n"
    "  ray r(float3(2.0f * i, 0.0f, 1.0f), float3(0.0f, 0.0f, -1.0f), 0.001f, 10.0f);\n"
    "  intersector<triangle_data, instancing, instance_motion> s;\n"
    "  auto h = s.intersect(r, a, 0xffu, 0.5f * i);\n"
    "  o[i] = h.type == intersection_type::triangle && h.instance_id == 0 && h.user_instance_id == 5 ? h.distance : -1.0f; }\n"
    "kernel void trace_move_curve(acceleration_structure<primitive_motion> a [[buffer(0)]], device float *o [[buffer(1)]], uint i [[thread_position_in_grid]]) {\n"
    "  ray r(float3(2.0f * i, 0.0f, 1.0f), float3(0.0f, 0.0f, -1.0f), 0.001f, 10.0f);\n"
    "  intersector<curve_data, primitive_motion> s; s.assume_geometry_type(geometry_type::curve);\n"
    "  auto h = s.intersect(r, a, 0.5f * i);\n"
    "  o[i] = h.type == intersection_type::curve ? h.distance : -1.0f; }\n"
    "struct Accept { bool accept [[accept_intersection]]; float distance [[distance]]; };\n"
    "[[intersection(bounding_box, primitive_motion)]] Accept mbox(float3 o [[origin]], float3 d [[direction]], float time [[time]]) {\n"
    "  const float t = (-time - o.z) / d.z; const float3 p = o + d * t;\n"
    "  Accept r; r.accept = fabs(p.x - 4.0f * time) <= 1.0f && fabs(p.y) <= 1.0f; r.distance = t; return r; }\n"
    "kernel void trace_move_box(acceleration_structure<primitive_motion> a [[buffer(0)]], device float *o [[buffer(1)]],\n"
    "                           intersection_function_table<primitive_motion> f [[buffer(2)]], uint i [[thread_position_in_grid]]) {\n"
    "  ray r(float3(2.0f * i, 0.0f, 1.0f), float3(0.0f, 0.0f, -1.0f), 0.001f, 10.0f);\n"
    "  intersector<primitive_motion> s; auto h = s.intersect(r, a, 0.5f * i, f);\n"
    "  o[i] = h.type == intersection_type::bounding_box ? h.distance : -1.0f; }\n";

/* per-primitive data: two quads (two geometries) at x = 0 and 3; thread i aims at quad i/2, triangle i&1 */
static NSString *const data_source =
    @"#include <metal_stdlib>\n"
    "#include <metal_raytracing>\n"
    "using namespace metal;\n"
    "using namespace metal::raytracing;\n"
    "static ray aim(uint i) { return ray(float3(3.0f * (i / 2) + (i & 1 ? -0.5f : 0.5f), i & 1 ? 0.5f : -0.5f, 1.0f), float3(0.0f, 0.0f, -1.0f), 0.001f, 10.0f); }\n"
    "static uint tag(const device void *p) { return p ? *(const device uint *)p : 7u; }\n"
    "kernel void data_prim(primitive_acceleration_structure a [[buffer(0)]], device uint *o [[buffer(1)]], uint i [[thread_position_in_grid]]) {\n"
    "  intersector<triangle_data> s;\n"
    "  intersection_result<triangle_data> h = s.intersect(aim(i), a);\n"
    "  o[i] = h.type == intersection_type::triangle ? tag(h.primitive_data) : 0;\n"
    "  intersection_query<triangle_data> q(aim(i), a);\n"
    "  while (q.next()) { o[8 + i] = tag(q.get_candidate_primitive_data()); if (!(o[8 + i] & 1u)) q.commit_triangle_intersection(); }\n"
    "  o[4 + i] = q.get_committed_intersection_type() == intersection_type::triangle ? tag(q.get_committed_primitive_data()) : 0; }\n"
    "kernel void data_inst(instance_acceleration_structure a [[buffer(0)]], device uint *o [[buffer(1)]], uint i [[thread_position_in_grid]]) {\n"
    "  intersector<triangle_data, instancing> s;\n"
    "  intersection_result<triangle_data, instancing> h = s.intersect(aim(i), a);\n"
    "  o[i] = h.type == intersection_type::triangle ? tag(h.primitive_data) : 0; }\n"
    "[[intersection(triangle, triangle_data)]] bool only_even(const device uint *d [[primitive_data]]) { return !(*d & 1u); }\n"
    "kernel void data_ift(primitive_acceleration_structure a [[buffer(0)]], device uint *o [[buffer(1)]],\n"
    "                    intersection_function_table<triangle_data> t [[buffer(2)]], uint i [[thread_position_in_grid]]) {\n"
    "  intersector<triangle_data> s;\n"
    "  intersection_result<triangle_data> h = s.intersect(aim(i), a, t);\n"
    "  o[i] = h.type == intersection_type::triangle ? tag(h.primitive_data) : 0; }\n";

static MTL4BufferRange range(id<MTLBuffer> b) { return (MTL4BufferRange){ b.gpuAddress, b.length }; }

int main(int argc, char **argv)
{
    setenv("NVGMETAL_RAYTRACING", "1", 1);
    @autoreleasepool {
        id<MTLDevice> dev = nil;
        if (argc > 1) {
            /* a device of the given bundle's own class: MTLCreateSystemDefaultDevice would give the installed one */
            NSBundle *bundle = [NSBundle bundleWithPath:@(argv[1])];
            Class c = [bundle load] ? bundle.principalClass : Nil;
            if (!c) { printf("NVGMETAL_METAL4RT FAIL: the bundle did not load\n"); return 1; }
            io_service_t svc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("NVGAccelerator"));
            dev = [[c alloc] performSelector:@selector(initWithAcceleratorPort:) withObject:(__bridge id)(void *)(uintptr_t)svc];
            IOObjectRelease(svc);
        } else {
            dev = MTLCreateSystemDefaultDevice();
        }
        if (!dev) { printf("NVGMETAL_METAL4RT FAIL: no device\n"); return 1; }
        printf("metal4rt probe: %s\n", argc > 1 ? argv[1] : "installed device");
        NSError *e = nil;
        id<MTL4CommandQueue> q = [dev newMTL4CommandQueue];
        id<MTL4CommandBuffer> cb = [dev newCommandBuffer];
        id<MTL4CommandAllocator> alloc = [dev newCommandAllocator];
        id<MTL4Compiler> comp = [dev newCompilerWithDescriptor:[MTL4CompilerDescriptor new] error:&e];
        MTL4LibraryDescriptor *ld = [MTL4LibraryDescriptor new];
        ld.source = source;
        id<MTLLibrary> lib = [comp newLibraryWithDescriptor:ld error:&e];
        NSMutableDictionary<NSString *, id<MTLComputePipelineState>> *ps = [NSMutableDictionary new];
        for (NSString *name in @[ @"trace_prim", @"trace_inst", @"trace_move", @"trace_move_inst" ]) {
            MTL4LibraryFunctionDescriptor *f = [MTL4LibraryFunctionDescriptor new];
            f.library = lib;
            f.name = name;
            MTL4ComputePipelineDescriptor *cd = [MTL4ComputePipelineDescriptor new];
            cd.computeFunctionDescriptor = f;
            ps[name] = [comp newComputePipelineStateWithDescriptor:cd compilerTaskOptions:nil error:&e];
            if (!ps[name]) printf("%s: %s\n", name.UTF8String, e.localizedDescription.UTF8String);
        }
        check("pipelines", q && cb && ps.count == 4);
        if (!q || ps.count != 4) return 1;

        const MTLResourceOptions shared = MTLResourceStorageModeShared;
        float quad[4][3] = { { -1, -1, 0 }, { 1, -1, 0 }, { 1, 1, 0 }, { -1, 1, 0 } };
        const uint16_t order[6] = { 0, 1, 2, 0, 2, 3 };
        id<MTLBuffer> vb = [dev newBufferWithBytes:quad length:sizeof quad options:shared];
        id<MTLBuffer> ib = [dev newBufferWithBytes:order length:sizeof order options:shared];
        MTL4AccelerationStructureTriangleGeometryDescriptor *tg = [MTL4AccelerationStructureTriangleGeometryDescriptor new];
        tg.vertexBuffer = range(vb); tg.vertexStride = 12; tg.vertexFormat = MTLAttributeFormatFloat3;
        tg.indexBuffer = range(ib); tg.indexType = MTLIndexTypeUInt16; tg.triangleCount = 2; tg.opaque = YES;
        MTL4PrimitiveAccelerationStructureDescriptor *pd = [MTL4PrimitiveAccelerationStructureDescriptor new];
        pd.geometryDescriptors = @[ tg ];
        pd.usage = MTLAccelerationStructureUsageRefit;

        const MTLAccelerationStructureSizes ps1 = [dev accelerationStructureSizesWithDescriptor:pd];
        id<MTLAccelerationStructure> blas = [dev newAccelerationStructureWithDescriptor:pd];
        /* two instances of the quad, at x = 0 and x = 3; a third ray, at x = 6, misses */
        MTLIndirectAccelerationStructureInstanceDescriptor inst[2];
        memset(inst, 0, sizeof inst);
        for (int i = 0; i < 2; i++) {
            inst[i].transformationMatrix.columns[0].x = 1;
            inst[i].transformationMatrix.columns[1].y = 1;
            inst[i].transformationMatrix.columns[2].z = 1;
            inst[i].transformationMatrix.columns[3].x = 3.0f * i;
            inst[i].mask = 0xff;
            inst[i].accelerationStructureID = blas.gpuResourceID;
        }
        id<MTLBuffer> inb = [dev newBufferWithBytes:inst length:sizeof inst options:shared];
        MTL4InstanceAccelerationStructureDescriptor *id4 = [MTL4InstanceAccelerationStructureDescriptor new];
        id4.instanceDescriptorBuffer = range(inb);
        id4.instanceDescriptorStride = sizeof inst[0];
        id4.instanceCount = 2;
        const MTLAccelerationStructureSizes is1 = [dev accelerationStructureSizesWithDescriptor:id4];
        id<MTLAccelerationStructure> tlas = is1.accelerationStructureSize ? [dev newAccelerationStructureWithSize:is1.accelerationStructureSize] : nil;
        check("sizes", ps1.accelerationStructureSize && blas && tlas);
        if (!blas || !tlas) return 1;
        id<MTLBuffer> scratch = [dev newBufferWithLength:MAX(MAX(ps1.buildScratchBufferSize, is1.buildScratchBufferSize), ps1.refitScratchBufferSize) + 4096
                                                options:MTLResourceStorageModePrivate];

        id<MTLSharedEvent> done = [dev newSharedEvent];
        __block uint64_t value = 0;
        __block BOOL clean = YES;
        /* one command buffer with one compute encoder: record with `work`, commit, wait */
        BOOL (^run)(void (^)(id<MTL4ComputeCommandEncoder>)) = ^BOOL(void (^work)(id<MTL4ComputeCommandEncoder>)) {
            [cb beginCommandBufferWithAllocator:alloc];
            id<MTL4ComputeCommandEncoder> ce = [cb computeCommandEncoder];
            work(ce);
            [ce endEncoding];
            [cb endCommandBuffer];
            clean = YES;
            dispatch_semaphore_t fed = dispatch_semaphore_create(0);
            MTL4CommitOptions *opts = [MTL4CommitOptions new];
            [opts addFeedbackHandler:^(id<MTL4CommitFeedback> f) {
                if (f.error) { clean = NO; printf("command buffer: %s\n", f.error.localizedDescription.UTF8String); }
                dispatch_semaphore_signal(fed);
            }];
            [q commit:(id<MTL4CommandBuffer>[]){ cb } count:1 options:opts];
            [q signalEvent:done value:++value];
            return [done waitUntilSignaledValue:value timeoutMS:5000] &&
                   !dispatch_semaphore_wait(fed, dispatch_time(DISPATCH_TIME_NOW, 5 * NSEC_PER_SEC)) && clean;
        };
        id<MTLBuffer> out = [dev newBufferWithLength:64 options:shared];
        const float *po = out.contents;
        BOOL (^trace)(NSString *, id<MTLAccelerationStructure>) = ^BOOL(NSString *name, id<MTLAccelerationStructure> a) {
            MTL4ArgumentTableDescriptor *td = [MTL4ArgumentTableDescriptor new];
            td.maxBufferBindCount = 2;
            NSError *te = nil;
            id<MTL4ArgumentTable> table = [dev newArgumentTableWithDescriptor:td error:&te];
            [table setResource:a.gpuResourceID atBufferIndex:0];
            [table setAddress:out.gpuAddress atIndex:1];
            memset(out.contents, 0, 64);
            return run(^(id<MTL4ComputeCommandEncoder> ce) {
                [ce setComputePipelineState:ps[name]];
                [ce setArgumentTable:table];
                [ce dispatchThreads:MTLSizeMake(3, 1, 1) threadsPerThreadgroup:MTLSizeMake(3, 1, 1)];
            });
        };
        const BOOL built = run(^(id<MTL4ComputeCommandEncoder> ce) {
            [ce buildAccelerationStructure:blas descriptor:pd scratchBuffer:range(scratch)];
            [ce buildAccelerationStructure:tlas descriptor:id4 scratchBuffer:range(scratch)];
        });
        check("build", built);
        check("trace-primitive", trace(@"trace_prim", blas) && fabsf(po[0] - 1) < 0.001f && po[1] == -1);
        check("trace-instances", trace(@"trace_inst", tlas) && fabsf(po[0] - 1) < 0.001f && fabsf(po[1] - 1) < 0.001f && po[2] == -1);

        {   /* moving triangles: the quad at keyframe 0, then 4 to the right and 1 down; rays at x = 2i, time i / 2 */
            float moved[2][4][3];
            for (int k = 0; k < 2; k++)
                for (int i = 0; i < 4; i++) {
                    moved[k][i][0] = quad[i][0] + 4.0f * k; moved[k][i][1] = quad[i][1]; moved[k][i][2] = -1.0f * k;
                }
            id<MTLBuffer> mb = [dev newBufferWithBytes:moved length:sizeof moved options:shared];
            const MTL4BufferRange keys[2] = { { mb.gpuAddress, sizeof moved[0] }, { mb.gpuAddress + sizeof moved[0], sizeof moved[0] } };
            id<MTLBuffer> kb = [dev newBufferWithBytes:keys length:sizeof keys options:shared];
            MTL4AccelerationStructureMotionTriangleGeometryDescriptor *mg = [MTL4AccelerationStructureMotionTriangleGeometryDescriptor new];
            mg.vertexBuffers = range(kb); mg.vertexStride = 12; mg.vertexFormat = MTLAttributeFormatFloat3;
            mg.indexBuffer = range(ib); mg.indexType = MTLIndexTypeUInt16; mg.triangleCount = 2; mg.opaque = YES;
            MTL4PrimitiveAccelerationStructureDescriptor *md = [MTL4PrimitiveAccelerationStructureDescriptor new];
            md.geometryDescriptors = @[ mg ];
            md.motionKeyframeCount = 2; md.motionStartTime = 0; md.motionEndTime = 1;
            id<MTLAccelerationStructure> moving = [dev newAccelerationStructureWithDescriptor:md];
            const BOOL ok = moving && run(^(id<MTL4ComputeCommandEncoder> ce) {
                [ce buildAccelerationStructure:moving descriptor:md scratchBuffer:range(scratch)];
            }) && trace(@"trace_move", moving);
            if (ok) printf("motion: %f %f %f\n", po[0], po[1], po[2]);
            check("motion", ok && fabsf(po[0] - 1) < 0.001f && fabsf(po[1] - 1.5f) < 0.001f && fabsf(po[2] - 2) < 0.001f);
        }
        {   /* a moving instance of the quad, identity at time 0 and 4 to the right and 1 down at time 1 */
            MTLPackedFloat4x3 keys[2];
            memset(keys, 0, sizeof keys);
            for (int k = 0; k < 2; k++) {
                keys[k].columns[0].x = keys[k].columns[1].y = keys[k].columns[2].z = 1;
                keys[k].columns[3].x = 4.0f * k; keys[k].columns[3].z = -1.0f * k;
            }
            MTLIndirectAccelerationStructureMotionInstanceDescriptor d;
            memset(&d, 0, sizeof d);
            d.mask = 0xff; d.userID = 5; d.accelerationStructureID = blas.gpuResourceID;
            d.motionTransformsCount = 2; d.motionEndTime = 1;
            const uint32_t one = 1;
            id<MTLBuffer> tb = [dev newBufferWithBytes:keys length:sizeof keys options:shared];
            id<MTLBuffer> db = [dev newBufferWithBytes:&d length:sizeof d options:shared];
            id<MTLBuffer> nb = [dev newBufferWithBytes:&one length:sizeof one options:shared];
            MTL4InstanceAccelerationStructureDescriptor *fixed = [MTL4InstanceAccelerationStructureDescriptor new];
            fixed.instanceDescriptorType = MTLAccelerationStructureInstanceDescriptorTypeIndirectMotion;
            fixed.instanceDescriptorBuffer = range(db); fixed.instanceDescriptorStride = sizeof d; fixed.instanceCount = 1;
            fixed.motionTransformBuffer = range(tb); fixed.motionTransformCount = 2;
            MTL4IndirectInstanceAccelerationStructureDescriptor *indirect = [MTL4IndirectInstanceAccelerationStructureDescriptor new];
            indirect.instanceDescriptorType = MTLAccelerationStructureInstanceDescriptorTypeIndirectMotion;
            indirect.instanceDescriptorBuffer = range(db); indirect.instanceDescriptorStride = sizeof d;
            indirect.instanceCountBuffer = range(nb); indirect.maxInstanceCount = 1;
            indirect.motionTransformBuffer = range(tb); indirect.maxMotionTransformCount = 2;
            const char *names[] = { "motion-instance", "motion-instance-indirect" };
            NSArray<MTL4AccelerationStructureDescriptor *> *forms = @[ fixed, indirect ];
            for (int k = 0; k < 2; k++) {
                id<MTLAccelerationStructure> a = [dev newAccelerationStructureWithDescriptor:forms[k]];
                const BOOL ok = a && run(^(id<MTL4ComputeCommandEncoder> ce) {
                    [ce buildAccelerationStructure:a descriptor:forms[k] scratchBuffer:range(scratch)];
                }) && trace(@"trace_move_inst", a);
                if (ok) printf("%s: %f %f %f\n", names[k], po[0], po[1], po[2]);
                check(names[k], ok && fabsf(po[0] - 1) < 0.001f && fabsf(po[1] - 1.5f) < 0.001f && fabsf(po[2] - 2) < 0.001f);
            }
        }
        {   /* moving curves and bounding boxes: keyframe lists through Metal 4's descriptors */
            BOOL (^expect)(float, float, float) = ^BOOL(float x, float y, float z) {
                return fabsf(po[0] - x) < 0.001f && fabsf(po[1] - y) < 0.001f && fabsf(po[2] - z) < 0.001f;
            };
            const float cp[2][2][3] = { { { -1, 0, 0 }, { 1, 0, 0 } }, { { 3, 0, -1 }, { 5, 0, -1 } } }, rad[2][2] = { { 0.2f, 0.2f }, { 0.2f, 0.2f } };
            const uint16_t first = 0;
            id<MTLBuffer> cpb = [dev newBufferWithBytes:cp length:sizeof cp options:shared], rb = [dev newBufferWithBytes:rad length:sizeof rad options:shared];
            const MTL4BufferRange ck[2] = { { cpb.gpuAddress, sizeof cp[0] }, { cpb.gpuAddress + sizeof cp[0], sizeof cp[0] } },
                                  rk[2] = { { rb.gpuAddress, sizeof rad[0] }, { rb.gpuAddress + sizeof rad[0], sizeof rad[0] } };
            id<MTLBuffer> ckb = [dev newBufferWithBytes:ck length:sizeof ck options:shared], rkb = [dev newBufferWithBytes:rk length:sizeof rk options:shared];
            MTL4AccelerationStructureMotionCurveGeometryDescriptor *cg = [MTL4AccelerationStructureMotionCurveGeometryDescriptor new];
            cg.controlPointBuffers = range(ckb); cg.radiusBuffers = range(rkb);
            cg.controlPointCount = 2; cg.controlPointStride = 12; cg.controlPointFormat = MTLAttributeFormatFloat3;
            cg.radiusStride = 4; cg.radiusFormat = MTLAttributeFormatFloat;
            cg.indexBuffer = range([dev newBufferWithBytes:&first length:2 options:shared]); cg.indexType = MTLIndexTypeUInt16;
            cg.segmentCount = 1; cg.segmentControlPointCount = 2;
            cg.curveBasis = MTLCurveBasisLinear; cg.curveType = MTLCurveTypeRound; cg.curveEndCaps = MTLCurveEndCapsSphere;
            const float boxes[2][6] = { { -1, -1, -0.1f, 1, 1, 0.1f }, { 3, -1, -1.1f, 5, 1, -0.9f } };
            id<MTLBuffer> bb = [dev newBufferWithBytes:boxes length:sizeof boxes options:shared];
            const MTL4BufferRange bk[2] = { { bb.gpuAddress, 24 }, { bb.gpuAddress + 24, 24 } };
            id<MTLBuffer> bkb = [dev newBufferWithBytes:bk length:sizeof bk options:shared];
            MTL4AccelerationStructureMotionBoundingBoxGeometryDescriptor *bg = [MTL4AccelerationStructureMotionBoundingBoxGeometryDescriptor new];
            bg.boundingBoxBuffers = range(bkb); bg.boundingBoxStride = 24; bg.boundingBoxCount = 1;
            id<MTLAccelerationStructure> made[2] = { nil, nil };
            for (int k = 0; k < 2; k++) {
                MTL4PrimitiveAccelerationStructureDescriptor *md = [MTL4PrimitiveAccelerationStructureDescriptor new];
                md.geometryDescriptors = @[ k ? (MTL4AccelerationStructureGeometryDescriptor *)bg : cg ];
                md.motionKeyframeCount = 2; md.motionStartTime = 0; md.motionEndTime = 1;
                id<MTLAccelerationStructure> a = [dev newAccelerationStructureWithDescriptor:md];
                if (a && run(^(id<MTL4ComputeCommandEncoder> ce) { [ce buildAccelerationStructure:a descriptor:md scratchBuffer:range(scratch)]; })) made[k] = a;
            }
            MTL4LibraryFunctionDescriptor *kf = [MTL4LibraryFunctionDescriptor new], *ff = [MTL4LibraryFunctionDescriptor new],
                                          *bf = [MTL4LibraryFunctionDescriptor new];
            kf.library = lib; kf.name = @"trace_move_curve"; ff.library = lib; ff.name = @"mbox"; bf.library = lib; bf.name = @"trace_move_box";
            MTL4ComputePipelineDescriptor *cd = [MTL4ComputePipelineDescriptor new];
            cd.computeFunctionDescriptor = kf;
            ps[kf.name] = [comp newComputePipelineStateWithDescriptor:cd compilerTaskOptions:nil error:&e];
            if (!ps[kf.name]) printf("trace_move_curve: %s\n", e.localizedDescription.UTF8String);
            check("motion-curve", made[0] && ps[kf.name] && trace(kf.name, made[0]) && expect(0.8f, 1.3f, 1.8f));
            cd.computeFunctionDescriptor = bf;
            MTL4StaticLinkingDescriptor *sl = [MTL4StaticLinkingDescriptor new];
            sl.functionDescriptors = @[ ff ];
            cd.staticLinkingDescriptor = sl;
            id<MTLComputePipelineState> bp = [comp newComputePipelineStateWithDescriptor:cd compilerTaskOptions:nil error:&e];
            if (!bp) printf("trace_move_box: %s\n", e.localizedDescription.UTF8String);
            MTLIntersectionFunctionTableDescriptor *fd = [MTLIntersectionFunctionTableDescriptor intersectionFunctionTableDescriptor];
            fd.functionCount = 1;
            id<MTLIntersectionFunctionTable> ft = [bp newIntersectionFunctionTableWithDescriptor:fd];
            [ft setFunction:[bp functionHandleWithFunction:[lib newFunctionWithName:@"mbox"]] atIndex:0];
            MTL4ArgumentTableDescriptor *td = [MTL4ArgumentTableDescriptor new];
            td.maxBufferBindCount = 3;
            id<MTL4ArgumentTable> at = [dev newArgumentTableWithDescriptor:td error:&e];
            const BOOL ok = bp && ft && made[1];
            if (ok) {
                [at setResource:made[1].gpuResourceID atBufferIndex:0];
                [at setAddress:out.gpuAddress atIndex:1];
                [at setResource:ft.gpuResourceID atBufferIndex:2];
                memset(out.contents, 0, 64);
            }
            check("motion-box", ok && run(^(id<MTL4ComputeCommandEncoder> ce) {
                [ce setComputePipelineState:bp];
                [ce setArgumentTable:at];
                [ce dispatchThreads:MTLSizeMake(3, 1, 1) threadsPerThreadgroup:MTLSizeMake(3, 1, 1)];
            }) && expect(1, 1.5f, 2));
            printf("motion box: %f %f %f\n", po[0], po[1], po[2]);
        }

        /* the compacted size is 64 bits */
        id<MTLBuffer> sizes = [dev newBufferWithLength:16 options:shared];
        memset(sizes.contents, 0xff, 16);
        const uint64_t *ps64 = sizes.contents;
        BOOL ok = run(^(id<MTL4ComputeCommandEncoder> ce) {
            [ce writeCompactedAccelerationStructureSize:blas toBuffer:(MTL4BufferRange){ sizes.gpuAddress, 8 }];
        });
        ok = ok && ps64[0] > 0 && ps64[0] <= ps1.accelerationStructureSize && ps64[1] == ~0ull;
        id<MTLAccelerationStructure> small = ok ? [dev newAccelerationStructureWithSize:(NSUInteger)ps64[0]] : nil;
        ok = small && run(^(id<MTL4ComputeCommandEncoder> ce) { [ce copyAndCompactAccelerationStructure:blas toAccelerationStructure:small]; });
        check("compact", ok && trace(@"trace_prim", small) && fabsf(po[0] - 1) < 0.001f && po[1] == -1);

        /* the quad moves half a unit down: after the refit the rays travel 1.5 */
        float *v = vb.contents;
        for (int i = 0; i < 4; i++) v[i * 3 + 2] = -0.5f;
        ok = run(^(id<MTL4ComputeCommandEncoder> ce) {
            [ce refitAccelerationStructure:blas descriptor:pd destination:nil scratchBuffer:range(scratch)];
            [ce barrierAfterEncoderStages:MTLStageAccelerationStructure beforeEncoderStages:MTLStageAccelerationStructure
                        visibilityOptions:MTL4VisibilityOptionDevice];
            [ce buildAccelerationStructure:tlas descriptor:id4 scratchBuffer:range(scratch)];
        });
        check("refit", ok && trace(@"trace_inst", tlas) && fabsf(po[0] - 1.5f) < 0.001f && fabsf(po[1] - 1.5f) < 0.001f);

        /* the count comes from a buffer: one instance of the two */
        const uint32_t one = 1;
        id<MTLBuffer> count = [dev newBufferWithBytes:&one length:sizeof one options:shared];
        MTL4IndirectInstanceAccelerationStructureDescriptor *ii = [MTL4IndirectInstanceAccelerationStructureDescriptor new];
        ii.instanceDescriptorBuffer = range(inb);
        ii.instanceDescriptorStride = sizeof inst[0];
        ii.maxInstanceCount = 2;
        ii.instanceCountBuffer = range(count);
        const MTLAccelerationStructureSizes is2 = [dev accelerationStructureSizesWithDescriptor:ii];
        id<MTLAccelerationStructure> t2 = is2.accelerationStructureSize ? [dev newAccelerationStructureWithSize:is2.accelerationStructureSize] : nil;
        ok = t2 && run(^(id<MTL4ComputeCommandEncoder> ce) { [ce buildAccelerationStructure:t2 descriptor:ii scratchBuffer:range(scratch)]; });
        check("indirect-count", ok && trace(@"trace_inst", t2) && fabsf(po[0] - 1.5f) < 0.001f && po[1] == -1);
        /* primitive data: elements of 4 bytes every 16, one block per geometry; the source buffer is overwritten after
         * the build, which keeps its own copy */
        uint32_t tags[16] = { 100, 0, 0, 0, 101, 0, 0, 0, 200, 0, 0, 0, 201, 0, 0, 0 };
        id<MTLBuffer> data = [dev newBufferWithBytes:tags length:sizeof tags options:shared];
        float quads[2][4][3];
        for (int g = 0; g < 2; g++)
            for (int i = 0; i < 4; i++) {
                quads[g][i][0] = (i == 1 || i == 2 ? 1.0f : -1.0f) + 3.0f * g;
                quads[g][i][1] = i >= 2 ? 1.0f : -1.0f;
                quads[g][i][2] = 0;
            }
        id<MTLBuffer> qb = [dev newBufferWithBytes:quads length:sizeof quads options:shared];
        NSMutableArray<id<MTLAccelerationStructure>> *with = [NSMutableArray new];   /* opaque, then not */
        NSMutableArray<MTL4PrimitiveAccelerationStructureDescriptor *> *dd = [NSMutableArray new];
        for (int o = 0; o < 2; o++) {
            NSMutableArray *gs = [NSMutableArray new];
            for (int g = 0; g < 2; g++) {
                MTL4AccelerationStructureTriangleGeometryDescriptor *t = [MTL4AccelerationStructureTriangleGeometryDescriptor new];
                t.vertexBuffer = (MTL4BufferRange){ qb.gpuAddress + g * sizeof quads[0], sizeof quads[0] };
                t.vertexStride = 12; t.vertexFormat = MTLAttributeFormatFloat3;
                t.indexBuffer = range(ib); t.indexType = MTLIndexTypeUInt16; t.triangleCount = 2; t.opaque = !o;
                t.primitiveDataBuffer = (MTL4BufferRange){ data.gpuAddress + 32 * g, 32 };
                t.primitiveDataStride = 16; t.primitiveDataElementSize = 4;
                [gs addObject:t];
            }
            [dd addObject:[MTL4PrimitiveAccelerationStructureDescriptor new]];
            dd[o].geometryDescriptors = gs;
            const MTLAccelerationStructureSizes z = [dev accelerationStructureSizesWithDescriptor:dd[o]];
            id<MTLAccelerationStructure> a = z.accelerationStructureSize ? [dev newAccelerationStructureWithDescriptor:dd[o]] : nil;
            if (a) [with addObject:a];
        }
        inst[0].accelerationStructureID = with.count ? with[0].gpuResourceID : (MTLResourceID){ 0 };
        inst[1].accelerationStructureID = inst[0].accelerationStructureID;
        inst[1].transformationMatrix.columns[3].x = 100;   /* out of the rays' way */
        id<MTLBuffer> inb2 = [dev newBufferWithBytes:inst length:sizeof inst options:shared];
        id4.instanceDescriptorBuffer = range(inb2);
        id<MTLAccelerationStructure> t3 = [dev newAccelerationStructureWithSize:is1.accelerationStructureSize];
        id<MTLBuffer> scratch2 = [dev newBufferWithLength:1 << 20 options:MTLResourceStorageModePrivate];
        ok = with.count == 2 && t3 && run(^(id<MTL4ComputeCommandEncoder> ce) {
            [ce buildAccelerationStructure:with[0] descriptor:dd[0] scratchBuffer:range(scratch2)];
            [ce barrierAfterEncoderStages:MTLStageAccelerationStructure beforeEncoderStages:MTLStageAccelerationStructure
                        visibilityOptions:MTL4VisibilityOptionDevice];
            [ce buildAccelerationStructure:with[1] descriptor:dd[1] scratchBuffer:range(scratch2)];
            [ce barrierAfterEncoderStages:MTLStageAccelerationStructure beforeEncoderStages:MTLStageAccelerationStructure
                        visibilityOptions:MTL4VisibilityOptionDevice];
            [ce buildAccelerationStructure:t3 descriptor:id4 scratchBuffer:range(scratch2)];
        });
        memset(data.contents, 0xee, data.length);
        const uint32_t *u = out.contents;
        id<MTLLibrary> dl = [dev newLibraryWithSource:data_source options:nil error:&e];
        if (!dl) printf("data library: %s\n", e.localizedDescription.UTF8String);
        id<MTLCommandQueue> q3 = [dev newCommandQueue];
        /* a Metal 3 dispatch of 4 threads; table: the intersection function table of data_ift */
        BOOL (^dispatch)(NSString *, id<MTLAccelerationStructure>) = ^BOOL(NSString *name, id<MTLAccelerationStructure> a) {
            NSError *de = nil;
            MTLComputePipelineDescriptor *cd = [MTLComputePipelineDescriptor new];
            cd.computeFunction = [dl newFunctionWithName:name];
            id<MTLFunction> fn = [name isEqualToString:@"data_ift"] ? [dl newFunctionWithName:@"only_even"] : nil;
            if (fn) { MTLLinkedFunctions *lf = [MTLLinkedFunctions linkedFunctions]; lf.functions = @[ fn ]; cd.linkedFunctions = lf; }
            id<MTLComputePipelineState> p = cd.computeFunction ? [dev newComputePipelineStateWithDescriptor:cd options:0 reflection:nil error:&de] : nil;
            if (!p) { printf("%s: %s\n", name.UTF8String, de.localizedDescription.UTF8String); return NO; }
            memset(out.contents, 0, 64);
            id<MTLCommandBuffer> c3 = [q3 commandBuffer];
            id<MTLComputeCommandEncoder> ce = [c3 computeCommandEncoder];
            [ce setComputePipelineState:p];
            [ce setAccelerationStructure:a atBufferIndex:0];
            [ce useResource:a usage:MTLResourceUsageRead];
            [ce setBuffer:out offset:0 atIndex:1];
            if (fn) {
                MTLIntersectionFunctionTableDescriptor *td = [MTLIntersectionFunctionTableDescriptor intersectionFunctionTableDescriptor];
                td.functionCount = 1;
                id<MTLIntersectionFunctionTable> tab = [p newIntersectionFunctionTableWithDescriptor:td];
                [tab setFunction:[p functionHandleWithFunction:fn] atIndex:0];
                [ce setIntersectionFunctionTable:tab atBufferIndex:2];
            }
            [ce dispatchThreads:MTLSizeMake(4, 1, 1) threadsPerThreadgroup:MTLSizeMake(4, 1, 1)];
            [ce endEncoding];
            [c3 commit]; [c3 waitUntilCompleted];
            if (c3.error) printf("%s: %s\n", name.UTF8String, c3.error.localizedDescription.UTF8String);
            return c3.status == MTLCommandBufferStatusCompleted;
        };
        BOOL (^is)(int, uint32_t, uint32_t, uint32_t, uint32_t) = ^BOOL(int at, uint32_t a, uint32_t b, uint32_t c, uint32_t d) {
            const BOOL y = u[at] == a && u[at + 1] == b && u[at + 2] == c && u[at + 3] == d;
            if (!y) printf("  got %u %u %u %u, expected %u %u %u %u\n", u[at], u[at + 1], u[at + 2], u[at + 3], a, b, c, d);
            return y;
        };
        check("data-intersect", ok && dl && dispatch(@"data_prim", with[0]) && is(0, 100, 101, 200, 201));
        check("data-query", ok && dl && is(4, 100, 101, 200, 201));
        check("data-instances", ok && dl && dispatch(@"data_inst", t3) && is(0, 100, 101, 200, 201));
        check("data-candidate", ok && dl && dispatch(@"data_prim", with[1]) && is(8, 100, 101, 200, 201) && is(4, 100, 0, 200, 0));
        check("data-function", ok && dl && dispatch(@"data_ift", with[1]) && is(0, 100, 0, 200, 0));
        id<MTLAccelerationStructure> copy = with.count ? [dev newAccelerationStructureWithSize:with[0].size] : nil;
        ok = ok && copy && run(^(id<MTL4ComputeCommandEncoder> ce) { [ce copyAccelerationStructure:with[0] toAccelerationStructure:copy]; });
        check("data-copy", ok && dl && dispatch(@"data_prim", copy) && is(0, 100, 101, 200, 201) && is(4, 100, 101, 200, 201));
        printf("NVGMETAL_METAL4RT %s %d/%d\n", passed == total ? "PASS" : "FAIL", passed, total);
    }
    return passed == total ? 0 : 1;
}
