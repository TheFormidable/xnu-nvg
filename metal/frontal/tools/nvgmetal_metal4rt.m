/* SPDX-License-Identifier: GPL-3.0-only */
/* GPU probe of NVGMetal's Metal 4 ray tracing (docs/METAL4.md), macOS 26: a primitive and an instance structure built
 * from Metal 4's descriptors, rays traced through an argument table, the compacted size and copy, a refit, and the
 * indirect instance descriptor. Usage:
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
    "  o[i] = h.type == intersection_type::triangle ? h.distance : -1.0f; }\n";

static MTL4BufferRange range(id<MTLBuffer> b) { return (MTL4BufferRange){ b.gpuAddress, b.length }; }

int main(int argc, char **argv)
{
    setenv("NVG_METAL4", "1", 1);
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
        for (NSString *name in @[ @"trace_prim", @"trace_inst" ]) {
            MTL4LibraryFunctionDescriptor *f = [MTL4LibraryFunctionDescriptor new];
            f.library = lib;
            f.name = name;
            MTL4ComputePipelineDescriptor *cd = [MTL4ComputePipelineDescriptor new];
            cd.computeFunctionDescriptor = f;
            ps[name] = [comp newComputePipelineStateWithDescriptor:cd compilerTaskOptions:nil error:&e];
            if (!ps[name]) printf("%s: %s\n", name.UTF8String, e.localizedDescription.UTF8String);
        }
        check("pipelines", q && cb && ps.count == 2);
        if (!q || ps.count != 2) return 1;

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
        printf("NVGMETAL_METAL4RT %s %d/%d\n", passed == total ? "PASS" : "FAIL", passed, total);
    }
    return passed == total ? 0 : 1;
}
