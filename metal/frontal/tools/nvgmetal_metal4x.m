/* SPDX-License-Identifier: GPL-3.0-only */
/* GPU probe of NVGMetal's Metal 4 extras (docs/METAL4.md), macOS 26: tensor to tensor copies, and a binary function
 * linked dynamically and called through a visible function table, and the depth bounds test. Usage:
 *   nvgmetal_metal4x [NVGMetal.bundle]   (none: the installed device) */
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
    "[[visible]] uint triple(uint x) { return x * 3u; }\n"
    "kernel void call(visible_function_table<uint(uint)> t [[buffer(0)]], device uint *o [[buffer(1)]], uint i [[thread_position_in_grid]]) {\n"
    "  o[i] = t[0](i) + 1u; }\n"
    "struct Texel { half4 c [[color(0)]]; };\n"
    "kernel void tile_call(imageblock<Texel, imageblock_layout_implicit> ib, ushort2 tid [[thread_position_in_threadgroup]],\n"
    "                      visible_function_table<uint(uint)> f [[buffer(0)]]) {\n"
    "  Texel t = ib.read(tid); t.c = half4(half(f[0](13u) + 1u) / 255.0h, 0, 0, 1); ib.write(t, tid); }\n"
    "struct Load { uint v; };\n"
    "[[object]] void object_call(object_data Load &p [[payload]], mesh_grid_properties g, visible_function_table<uint(uint)> f [[buffer(0)]]) {\n"
    "  p.v = f[0](5u) + 1u; g.set_threadgroups_per_grid(uint3(1, 1, 1)); }\n"
    "struct Corner { float4 pos [[position]]; uint v [[flat]]; };\n"
    "[[mesh]] void mesh_call(mesh<Corner, void, 3, 1, topology::triangle> m, const object_data Load &p [[payload]],\n"
    "                        visible_function_table<uint(uint)> f [[buffer(0)]]) {\n"
    "  m.set_primitive_count(1); const uint r = f[0](p.v) + 1u;\n"
    "  for (uint i = 0; i < 3; i++) { Corner o; o.pos = float4(float2((i << 1) & 2, i & 2) * 2.0f - 1.0f, 0.5f, 1.0f); o.v = r;\n"
    "    m.set_vertex(i, o); m.set_index(i, i); } }\n"
    "fragment float4 mesh_red(Corner c [[stage_in]]) { return float4(float(c.v) / 255.0f, 0, 0, 1); }\n"
    "vertex float4 whole(uint v [[vertex_id]]) { return float4(float2((v << 1) & 2, v & 2) * 2.0f - 1.0f, 0.5f, 1.0f); }\n"
    "fragment float4 red() { return float4(1, 0, 0, 1); }\n"
    "struct Two { float4 a [[color(0)]]; float4 b [[color(1)]]; };\n"
    "fragment Two redgreen() { return { float4(1, 0, 0, 1), float4(0, 1, 0, 1) }; }\n"
    "struct Second { float4 b [[color(1)]]; };\n"
    "fragment Second onward(float4 c [[color(0)]]) { return { c }; }\n"
    "kernel void size_of(device uint *a [[buffer(0)]], constant uint *n [[buffer(1)]]) {\n"
    "  a[0] = n[0]; a[1] = 1; a[2] = 1; a[3] = n[1]; a[4] = 1; a[5] = 1; }\n"
    "kernel void mark(device uint *o [[buffer(0)]], constant uint *k [[buffer(1)]], uint i [[thread_position_in_grid]],\n"
    "                 uint l [[thread_position_in_threadgroup]]) { o[i] = k[0] + l; }\n";

static id<MTLTensor> over(id<MTLBuffer> b, NSInteger columns, NSInteger rows)
{
    MTLTensorDescriptor *d = [MTLTensorDescriptor new];
    const NSInteger dims[2] = { columns, rows }, strides[2] = { 1, columns };
    d.dimensions = [[MTLTensorExtents alloc] initWithRank:2 values:dims];
    d.strides = [[MTLTensorExtents alloc] initWithRank:2 values:strides];
    d.dataType = MTLTensorDataTypeFloat32;
    d.usage = MTLTensorUsageCompute;
    d.storageMode = MTLStorageModeShared;
    NSError *e = nil;
    id<MTLTensor> t = [b newTensorWithDescriptor:d offset:0 error:&e];
    if (!t) printf("tensor: %s\n", e.localizedDescription.UTF8String);
    return t;
}

static MTLTensorExtents *two(NSInteger a, NSInteger b)
{
    const NSInteger v[2] = { a, b };
    return [[MTLTensorExtents alloc] initWithRank:2 values:v];
}

int main(int argc, char **argv)
{
    @autoreleasepool {
        id<MTLDevice> dev = nil;
        if (argc > 1) {
            /* a device of the given bundle's own class: MTLCreateSystemDefaultDevice would give the installed one */
            NSBundle *bundle = [NSBundle bundleWithPath:@(argv[1])];
            Class c = [bundle load] ? bundle.principalClass : Nil;
            if (!c) { printf("NVGMETAL_METAL4X FAIL: the bundle did not load\n"); return 1; }
            io_service_t svc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("NVGAccelerator"));
            dev = [[c alloc] performSelector:@selector(initWithAcceleratorPort:) withObject:(__bridge id)(void *)(uintptr_t)svc];
            IOObjectRelease(svc);
        } else {
            dev = MTLCreateSystemDefaultDevice();
        }
        if (!dev) { printf("NVGMETAL_METAL4X FAIL: no device\n"); return 1; }
        printf("metal4x probe: %s\n", argc > 1 ? argv[1] : "installed device");
        NSError *e = nil;
        id<MTL4CommandQueue> q = [dev newMTL4CommandQueue];
        id<MTL4CommandBuffer> cb = [dev newCommandBuffer];
        id<MTL4CommandAllocator> alloc = [dev newCommandAllocator];
        id<MTL4Compiler> comp = [dev newCompilerWithDescriptor:[MTL4CompilerDescriptor new] error:&e];
        if (!q || !cb || !comp) { printf("NVGMETAL_METAL4X FAIL: no Metal 4 objects\n"); return 1; }
        id<MTLSharedEvent> done = [dev newSharedEvent];
        __block uint64_t value = 0;
        /* ends and commits the command buffer, and waits for it */
        BOOL (^commit)(void) = ^BOOL(void) {
            [cb endCommandBuffer];
            __block BOOL clean = YES;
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
        BOOL (^run)(void (^)(id<MTL4ComputeCommandEncoder>)) = ^BOOL(void (^work)(id<MTL4ComputeCommandEncoder>)) {
            [cb beginCommandBufferWithAllocator:alloc];
            id<MTL4ComputeCommandEncoder> ce = [cb computeCommandEncoder];
            work(ce);
            [ce endEncoding];
            return commit();
        };
        const MTLResourceOptions shared = MTLResourceStorageModeShared;

        /* a 4 x 3 window of an 8 x 8 tensor, from (2, 1) to (1, 2) */
        float in[64];
        for (int i = 0; i < 64; i++) in[i] = i + 1;
        id<MTLBuffer> a = [dev newBufferWithBytes:in length:sizeof in options:shared], b = [dev newBufferWithLength:sizeof in options:shared];
        id<MTLTensor> ta = over(a, 8, 8), tb = over(b, 8, 8);
        BOOL ok = ta && tb && run(^(id<MTL4ComputeCommandEncoder> ce) {
            [ce copyFromTensor:ta sourceOrigin:two(2, 1) sourceDimensions:two(4, 3)
                      toTensor:tb destinationOrigin:two(1, 2) destinationDimensions:two(4, 3)];
        });
        const float *pb = b.contents;
        for (int r = 0; r < 8; r++)
            for (int c = 0; c < 8; c++) {
                const BOOL inside = r >= 2 && r < 5 && c >= 1 && c < 5;
                ok = ok && pb[r * 8 + c] == (inside ? in[(r - 1) * 8 + (c + 1)] : 0);
            }
        check("tensor-copy", ok);

        MTL4LibraryDescriptor *ld = [MTL4LibraryDescriptor new];
        ld.source = source;
        id<MTLLibrary> lib = [comp newLibraryWithDescriptor:ld error:&e];
        MTL4LibraryFunctionDescriptor *ff = [MTL4LibraryFunctionDescriptor new];
        ff.library = lib;
        ff.name = @"triple";
        MTL4BinaryFunctionDescriptor *bd = [MTL4BinaryFunctionDescriptor new];
        bd.name = @"triple_binary";
        bd.functionDescriptor = ff;
        id<MTL4BinaryFunction> bf = [comp newBinaryFunctionWithDescriptor:bd compilerTaskOptions:nil error:&e];
        MTL4LibraryFunctionDescriptor *kf = [MTL4LibraryFunctionDescriptor new];
        kf.library = lib;
        kf.name = @"call";
        MTL4ComputePipelineDescriptor *cd = [MTL4ComputePipelineDescriptor new];
        cd.computeFunctionDescriptor = kf;
        MTL4PipelineStageDynamicLinkingDescriptor *link = [MTL4PipelineStageDynamicLinkingDescriptor new];
        link.binaryLinkedFunctions = bf ? @[ bf ] : @[];
        id<MTLComputePipelineState> ps = bf ? [comp newComputePipelineStateWithDescriptor:cd dynamicLinkingDescriptor:link
                                                                     compilerTaskOptions:nil error:&e] : nil;
        id<MTLFunctionHandle> h = [ps functionHandleWithBinaryFunction:bf];
        check("binary-function", ps && h && [ps functionHandleWithName:@"triple_binary"]);
        if (!ps || !h) { printf("%s\n", e.localizedDescription.UTF8String); printf("NVGMETAL_METAL4X FAIL %d/%d\n", passed, total + 1); return 1; }
        MTLVisibleFunctionTableDescriptor *vd = [MTLVisibleFunctionTableDescriptor visibleFunctionTableDescriptor];
        vd.functionCount = 1;
        id<MTLVisibleFunctionTable> vft = [ps newVisibleFunctionTableWithDescriptor:vd];
        [vft setFunction:h atIndex:0];
        id<MTLBuffer> o = [dev newBufferWithLength:64 * 4 options:shared];
        MTL4ArgumentTableDescriptor *td = [MTL4ArgumentTableDescriptor new];
        td.maxBufferBindCount = 2;
        id<MTL4ArgumentTable> table = [dev newArgumentTableWithDescriptor:td error:&e];
        [table setResource:vft.gpuResourceID atBufferIndex:0];
        [table setAddress:o.gpuAddress atIndex:1];
        ok = run(^(id<MTL4ComputeCommandEncoder> ce) {
            [ce setComputePipelineState:ps];
            [ce setArgumentTable:table];
            [ce dispatchThreads:MTLSizeMake(64, 1, 1) threadsPerThreadgroup:MTLSizeMake(32, 1, 1)];
        });
        const uint32_t *po = o.contents;
        for (int i = 0; i < 64; i++) ok = ok && po[i] == (uint32_t)i * 3 + 1;
        check("binary-call", ok);

        /* a data set serializer's archive, loaded again, gives the pipeline; a file of another is refused */
        {
            id<MTL4PipelineDataSetSerializer> ser = [dev newPipelineDataSetSerializerWithDescriptor:[MTL4PipelineDataSetSerializerDescriptor new]];
            NSURL *url = [NSURL fileURLWithPath:[NSTemporaryDirectory() stringByAppendingPathComponent:@"nvg-metal4x.mtl4archive"]];
            NSError *ae = nil;
            id<MTL4Archive> archive = ser && [ser serializeAsArchiveAndFlushToURL:url error:&ae] ? [dev newArchiveWithURL:url error:&ae] : nil;
            id<MTLComputePipelineState> found = [archive newComputePipelineStateWithDescriptor:cd dynamicLinkingDescriptor:link error:&ae];
            if (!found) printf("archive: %s\n", ae.localizedDescription.UTF8String);
            [[@"not an archive" dataUsingEncoding:NSUTF8StringEncoding] writeToURL:url atomically:YES];
            NSError *refusal = nil;
            id other = [dev newArchiveWithURL:url error:&refusal];
            [[NSFileManager defaultManager] removeItemAtURL:url error:NULL];
            check("archive", found && found.maxTotalThreadsPerThreadgroup && !other && refusal);
        }

        /* the same function as a binary one of the tile, object and mesh stages of render pipelines, some of them added to
         * a pipeline already made; each stage calls it through its own table */
        {
            MTL4LibraryFunctionDescriptor *(^named)(NSString *) = ^(NSString *n) {
                MTL4LibraryFunctionDescriptor *d = [MTL4LibraryFunctionDescriptor new];
                d.library = lib;
                d.name = n;
                return d;
            };
            MTLTextureDescriptor *xd = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:16 height:16 mipmapped:NO];
            xd.storageMode = MTLStorageModePrivate;
            xd.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
            id<MTLTexture> x = [dev newTextureWithDescriptor:xd];
            id<MTLBuffer> back = [dev newBufferWithLength:16 * 16 * 4 options:shared];
            MTL4RenderPassDescriptor *rp = [MTL4RenderPassDescriptor new];
            rp.colorAttachments[0].texture = x;
            rp.colorAttachments[0].loadAction = MTLLoadActionClear;
            rp.colorAttachments[0].storeAction = MTLStoreActionStore;
            /* a table of the pipeline's stage, in an argument table (which holds its ID only: tables keeps it alive) */
            NSMutableArray *tables = [NSMutableArray new];
            id<MTL4ArgumentTable> (^stage_table)(id<MTLRenderPipelineState>, MTLRenderStages) = ^id<MTL4ArgumentTable>(id<MTLRenderPipelineState> p, MTLRenderStages st) {
                id<MTLVisibleFunctionTable> t = [p newVisibleFunctionTableWithDescriptor:vd stage:st];
                id<MTLFunctionHandle> fh = [p functionHandleWithBinaryFunction:bf stage:st];
                if (!t || !fh) return nil;
                [t setFunction:fh atIndex:0];
                [tables addObject:t];
                MTL4ArgumentTableDescriptor *d = [MTL4ArgumentTableDescriptor new];
                d.maxBufferBindCount = 1;
                id<MTL4ArgumentTable> a = [dev newArgumentTableWithDescriptor:d error:NULL];
                [a setResource:t.gpuResourceID atBufferIndex:0];
                return a;
            };
            /* draws into x with what the block records, and checks the red of its middle texel */
            BOOL (^drawn)(void (^)(id<MTL4RenderCommandEncoder>), int) = ^BOOL(void (^work)(id<MTL4RenderCommandEncoder>), int want) {
                [cb beginCommandBufferWithAllocator:alloc];
                id<MTL4RenderCommandEncoder> re = [cb renderCommandEncoderWithDescriptor:rp];
                work(re);
                [re endEncoding];
                if (!commit()) return NO;
                if (!run(^(id<MTL4ComputeCommandEncoder> ce) {
                        [ce copyFromTexture:x sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(16, 16, 1)
                                   toBuffer:back destinationOffset:0 destinationBytesPerRow:64 destinationBytesPerImage:1024];
                    })) return NO;
                const int got = ((const uint8_t *)back.contents)[8 * 64 + 8 * 4];
                if (got != want) printf("  red %d, expected %d\n", got, want);
                return got == want;
            };

            MTL4TileRenderPipelineDescriptor *tpd = [MTL4TileRenderPipelineDescriptor new];
            tpd.tileFunctionDescriptor = named(@"tile_call");
            tpd.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA8Unorm;
            tpd.supportBinaryLinking = YES;
            id<MTLRenderPipelineState> base = [comp newRenderPipelineStateWithDescriptor:tpd compilerTaskOptions:nil error:&e];
            MTL4RenderPipelineBinaryFunctionsDescriptor *more = [MTL4RenderPipelineBinaryFunctionsDescriptor new];
            more.tileAdditionalBinaryFunctions = @[ bf ];
            id<MTLRenderPipelineState> added = [base newRenderPipelineStateWithBinaryFunctions:more error:&e];
            MTL4RenderPipelineDynamicLinkingDescriptor *tl = [MTL4RenderPipelineDynamicLinkingDescriptor new];
            tl.tileLinkingDescriptor.binaryLinkedFunctions = @[ bf ];
            id<MTLRenderPipelineState> linked = [comp newRenderPipelineStateWithDescriptor:tpd dynamicLinkingDescriptor:tl compilerTaskOptions:nil error:&e];
            BOOL tiles = added && linked;
            if (!tiles) printf("tile: %s\n", e.localizedDescription.UTF8String);
            for (id<MTLRenderPipelineState> p in tiles ? @[ linked, added ] : @[]) {
                id<MTL4ArgumentTable> a = stage_table(p, MTLRenderStageTile);
                tiles = tiles && a && drawn(^(id<MTL4RenderCommandEncoder> re) {
                    [re setRenderPipelineState:p];
                    [re setArgumentTable:a atStages:MTLRenderStageTile];
                    [re dispatchThreadsPerTile:MTLSizeMake(re.tileWidth, re.tileHeight, 1)];
                }, 40);
            }
            check("binary-tile", tiles);

            /* a table released before the draw leaves an argument table with an ID of nothing: the command buffer ends in
             * error, its draw does not run (it would read an unbound table), and the work after it is not harmed */
            MTL4ArgumentTableDescriptor *gd = [MTL4ArgumentTableDescriptor new];
            gd.maxBufferBindCount = 1;
            id<MTL4ArgumentTable> gone = [dev newArgumentTableWithDescriptor:gd error:NULL];
            @autoreleasepool {
                id<MTLVisibleFunctionTable> t = [linked newVisibleFunctionTableWithDescriptor:vd stage:MTLRenderStageTile];
                [gone setResource:t.gpuResourceID atBufferIndex:0];
            }
            const BOOL refused = !drawn(^(id<MTL4RenderCommandEncoder> re) {
                [re setRenderPipelineState:linked];
                [re setArgumentTable:gone atStages:MTLRenderStageTile];
                [re dispatchThreadsPerTile:MTLSizeMake(re.tileWidth, re.tileHeight, 1)];
            }, -1);
            id<MTLBuffer> word = [dev newBufferWithLength:64 options:shared];
            check("failed-binding", refused && run(^(id<MTL4ComputeCommandEncoder> ce) {
                [ce fillBuffer:word range:NSMakeRange(0, 64) value:7];
            }) && *(const uint32_t *)word.contents == 0x07070707u);

            MTL4MeshRenderPipelineDescriptor *mpd = [MTL4MeshRenderPipelineDescriptor new];
            mpd.objectFunctionDescriptor = named(@"object_call");
            mpd.meshFunctionDescriptor = named(@"mesh_call");
            mpd.fragmentFunctionDescriptor = named(@"mesh_red");
            mpd.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA8Unorm;
            mpd.supportMeshBinaryLinking = YES;
            MTL4RenderPipelineDynamicLinkingDescriptor *ol = [MTL4RenderPipelineDynamicLinkingDescriptor new];
            ol.objectLinkingDescriptor.binaryLinkedFunctions = @[ bf ];
            id<MTLRenderPipelineState> objects = [comp newRenderPipelineStateWithDescriptor:mpd dynamicLinkingDescriptor:ol compilerTaskOptions:nil error:&e];
            more = [MTL4RenderPipelineBinaryFunctionsDescriptor new];
            more.meshAdditionalBinaryFunctions = @[ bf ];
            id<MTLRenderPipelineState> both = [objects newRenderPipelineStateWithBinaryFunctions:more error:&e];
            id<MTL4ArgumentTable> oa = both ? stage_table(both, MTLRenderStageObject) : nil;
            id<MTL4ArgumentTable> ma = both ? stage_table(both, MTLRenderStageMesh) : nil;
            if (!oa || !ma) printf("mesh: %s\n", e.localizedDescription.UTF8String);
            check("binary-object-mesh", oa && ma && drawn(^(id<MTL4RenderCommandEncoder> re) {
                [re setRenderPipelineState:both];
                [re setArgumentTable:oa atStages:MTLRenderStageObject];
                [re setArgumentTable:ma atStages:MTLRenderStageMesh];
                [re drawMeshThreadgroups:MTLSizeMake(1, 1, 1) threadsPerObjectThreadgroup:MTLSizeMake(1, 1, 1)
                    threadsPerMeshThreadgroup:MTLSizeMake(1, 1, 1)];
            }, 49));   /* object: 5 * 3 + 1 = 16; mesh: 16 * 3 + 1 */
        }

        /* a triangle over the whole target with bounds [0.4, 0.6]: drawn where the depth is 0.5, not where it is 0.9 */
        MTL4RenderPipelineDescriptor *rd = [MTL4RenderPipelineDescriptor new];
        MTL4LibraryFunctionDescriptor *vf = [MTL4LibraryFunctionDescriptor new], *pf = [MTL4LibraryFunctionDescriptor new];
        vf.library = pf.library = lib;
        vf.name = @"whole";
        pf.name = @"red";
        rd.vertexFunctionDescriptor = vf;
        rd.fragmentFunctionDescriptor = pf;
        rd.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA8Unorm;
        id<MTLRenderPipelineState> rps = [comp newRenderPipelineStateWithDescriptor:rd compilerTaskOptions:nil error:&e];
        MTLTextureDescriptor *xd = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:4 height:4 mipmapped:NO];
        xd.storageMode = MTLStorageModeShared;
        xd.usage = MTLTextureUsageRenderTarget;
        id<MTLTexture> color = [dev newTextureWithDescriptor:xd];
        xd.pixelFormat = MTLPixelFormatDepth32Float;
        xd.storageMode = MTLStorageModePrivate;
        id<MTLTexture> depth = [dev newTextureWithDescriptor:xd];
        ok = rps && color && depth;
        for (int pass = 0; pass < 2 && ok; pass++) {
            MTL4RenderPassDescriptor *p = [MTL4RenderPassDescriptor new];
            p.colorAttachments[0].texture = color;
            p.colorAttachments[0].loadAction = MTLLoadActionClear;
            p.colorAttachments[0].storeAction = MTLStoreActionStore;
            p.depthAttachment.texture = depth;
            p.depthAttachment.loadAction = MTLLoadActionClear;
            p.depthAttachment.clearDepth = pass ? 0.9 : 0.5;
            [cb beginCommandBufferWithAllocator:alloc];
            id<MTL4RenderCommandEncoder> re = [cb renderCommandEncoderWithDescriptor:p];
            [re setRenderPipelineState:rps];
            [re setDepthTestMinBound:0.4f maxBound:0.6f];
            [re drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
            [re endEncoding];
            ok = commit();
            uint32_t texel = 0;
            [color getBytes:&texel bytesPerRow:16 fromRegion:MTLRegionMake2D(1, 1, 1, 1) mipmapLevel:0];
            printf("depth %.1f: texel %08x\n", pass ? 0.9 : 0.5, texel);
            ok = ok && (texel & 0xff) == (pass ? 0 : 0xff);
        }
        check("depth-bounds", ok);

        /* setColorAttachmentMap: logical 0 and 1 swapped. Two targets; what each holds after one triangle */
        xd.pixelFormat = MTLPixelFormatRGBA8Unorm;
        xd.storageMode = MTLStorageModeShared;
        id<MTLTexture> second = [dev newTextureWithDescriptor:xd];
        MTLLogicalToPhysicalColorAttachmentMap *swap = [MTLLogicalToPhysicalColorAttachmentMap new];
        [swap setPhysicalIndex:1 forLogicalIndex:0];
        [swap setPhysicalIndex:0 forLogicalIndex:1];
        MTL4LibraryFunctionDescriptor *tf = [MTL4LibraryFunctionDescriptor new];
        tf.library = pf.library;
        rd.colorAttachments[1].pixelFormat = MTLPixelFormatRGBA8Unorm;
        uint32_t (^texel_of)(id<MTLTexture>) = ^uint32_t(id<MTLTexture> t) {
            uint32_t v = 0;
            [t getBytes:&v bytesPerRow:16 fromRegion:MTLRegionMake2D(1, 1, 1, 1) mipmapLevel:0];
            return v;
        };
        struct { const char *name, *function; BOOL inherit; uint32_t first, then; } cases[3] = {
            { "color-map", "redgreen", YES, 0xff00ff00u, 0xff0000ffu },
            { "color-map-identity", "redgreen", NO, 0xff0000ffu, 0xff00ff00u },
            { "color-map-fetch", "onward", YES, 0xffff0000u, 0xffff0000u },   /* reads attachment 1, writes 0 */
        };
        for (int k = 0; k < 3; k++) {
            tf.name = @(cases[k].function);
            rd.fragmentFunctionDescriptor = tf;   /* the descriptor copies it */
            rd.colorAttachmentMappingState = cases[k].inherit ? MTL4LogicalToPhysicalColorAttachmentMappingStateInherited
                                                              : MTL4LogicalToPhysicalColorAttachmentMappingStateIdentity;
            id<MTLRenderPipelineState> ps = [comp newRenderPipelineStateWithDescriptor:rd compilerTaskOptions:nil error:&e];
            if (!ps) printf("%s: %s\n", cases[k].name, e.localizedDescription.UTF8String);
            MTL4RenderPassDescriptor *p = [MTL4RenderPassDescriptor new];
            p.supportColorAttachmentMapping = YES;
            for (int a = 0; a < 2; a++) {
                p.colorAttachments[a].texture = a ? second : color;
                p.colorAttachments[a].loadAction = MTLLoadActionClear;
                p.colorAttachments[a].clearColor = MTLClearColorMake(0, 0, a, 1);   /* 1: blue */
                p.colorAttachments[a].storeAction = MTLStoreActionStore;
            }
            ok = ps != nil;
            if (ok) {
                [cb beginCommandBufferWithAllocator:alloc];
                id<MTL4RenderCommandEncoder> re = [cb renderCommandEncoderWithDescriptor:p];
                [re setRenderPipelineState:ps];
                [re setColorAttachmentMap:swap];
                [re drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
                [re endEncoding];
                ok = commit();
                printf("%s: texels %08x %08x\n", cases[k].name, texel_of(color), texel_of(second));
                ok = ok && texel_of(color) == cases[k].first && texel_of(second) == cases[k].then;
            }
            check(cases[k].name, ok);
        }

        /* the same through Metal 3's encoder */
        MTLRenderPipelineDescriptor *md = [MTLRenderPipelineDescriptor new];
        id<MTLLibrary> ml = pf.library;
        md.vertexFunction = [ml newFunctionWithName:@"whole"];
        md.fragmentFunction = [ml newFunctionWithName:@"redgreen"];
        md.colorAttachments[0].pixelFormat = md.colorAttachments[1].pixelFormat = MTLPixelFormatRGBA8Unorm;
        id<MTLRenderPipelineState> mps = [dev newRenderPipelineStateWithDescriptor:md error:&e];
        MTLRenderPassDescriptor *mp = [MTLRenderPassDescriptor renderPassDescriptor];
        mp.supportColorAttachmentMapping = YES;
        mp.colorAttachments[0].texture = color;
        mp.colorAttachments[1].texture = second;
        for (int a = 0; a < 2; a++) { mp.colorAttachments[a].loadAction = MTLLoadActionClear; mp.colorAttachments[a].storeAction = MTLStoreActionStore; }
        id<MTLCommandBuffer> mb = [[dev newCommandQueue] commandBuffer];
        id<MTLRenderCommandEncoder> me = [mb renderCommandEncoderWithDescriptor:mp];
        [me setRenderPipelineState:mps];
        [me setColorAttachmentMap:swap];
        [me drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [me setColorAttachmentMap:nil];
        [me endEncoding];
        [mb commit];
        [mb waitUntilCompleted];
        printf("color-map-metal3: texels %08x %08x\n", texel_of(color), texel_of(second));
        check("color-map-metal3", mps && !mb.error && texel_of(color) == 0xff00ff00u && texel_of(second) == 0xff0000ffu);
        /* dispatchThreadsWithIndirectBuffer: grid and threadgroup sizes written by the GPU just before; a second one after it
         * reads another table state, to show that each keeps the state it was encoded with */
        id<MTLComputePipelineState> writer = [dev newComputePipelineStateWithFunction:[pf.library newFunctionWithName:@"size_of"] error:&e];
        id<MTLComputePipelineState> marker = [dev newComputePipelineStateWithFunction:[pf.library newFunctionWithName:@"mark"] error:&e];
        const uint32_t want[2] = { 37, 8 }, k1 = 1000, k2 = 5000;
        id<MTLBuffer> sizes = [dev newBufferWithLength:24 options:MTLResourceStorageModePrivate];
        id<MTLBuffer> n = [dev newBufferWithBytes:want length:8 options:shared];
        id<MTLBuffer> out = [dev newBufferWithLength:128 * 4 options:shared], out2 = [dev newBufferWithLength:128 * 4 options:shared];
        id<MTLBuffer> c1 = [dev newBufferWithBytes:&k1 length:4 options:shared], c2 = [dev newBufferWithBytes:&k2 length:4 options:shared];
        ok = writer && marker;
        if (ok) {
            MTL4ArgumentTableDescriptor *td = [MTL4ArgumentTableDescriptor new];
            td.maxBufferBindCount = 4;
            id<MTL4ArgumentTable> t = [dev newArgumentTableWithDescriptor:td error:&e];
            [cb beginCommandBufferWithAllocator:alloc];
            id<MTL4ComputeCommandEncoder> ce = [cb computeCommandEncoder];
            [ce setArgumentTable:t];
            [ce setComputePipelineState:writer];
            [t setAddress:sizes.gpuAddress atIndex:0];
            [t setAddress:n.gpuAddress atIndex:1];
            [ce dispatchThreads:MTLSizeMake(1, 1, 1) threadsPerThreadgroup:MTLSizeMake(1, 1, 1)];
            [ce barrierAfterEncoderStages:MTLStageDispatch beforeEncoderStages:MTLStageDispatch visibilityOptions:MTL4VisibilityOptionDevice];
            [ce setComputePipelineState:marker];
            [t setAddress:out.gpuAddress atIndex:0];
            [t setAddress:c1.gpuAddress atIndex:1];
            [ce dispatchThreadsWithIndirectBuffer:sizes.gpuAddress];
            [t setAddress:out2.gpuAddress atIndex:0];
            [t setAddress:c2.gpuAddress atIndex:1];
            [ce dispatchThreadsWithIndirectBuffer:sizes.gpuAddress];
            [ce endEncoding];
            ok = commit();
            const uint32_t *o = out.contents, *o2 = out2.contents;
            for (uint32_t i = 0; i < 128; i++)
                ok = ok && o[i] == (i < want[0] ? k1 + i % want[1] : 0) && o2[i] == (i < want[0] ? k2 + i % want[1] : 0);
            printf("indirect-threads: %u %u %u %u %u\n", o[0], o[7], o[36], o[37], o2[36]);
        }
        check("indirect-threads", ok);
        /* a Metal 4 stitched function: add(a, b) of the two buffers, built by the compiler from a graph */
        NSError *se = nil;
        id<MTLLibrary> parts = [dev newLibraryWithSource:
            @"#include <metal_stdlib>\n"
             "[[stitchable]] uint join_two(uint a, uint b) { return a * 10u + b; }\n" options:nil error:&se];
        MTLFunctionStitchingInputNode *i0 = [[MTLFunctionStitchingInputNode alloc] initWithArgumentIndex:0];
        MTLFunctionStitchingInputNode *i1 = [[MTLFunctionStitchingInputNode alloc] initWithArgumentIndex:1];
        MTLFunctionStitchingFunctionNode *join = [[MTLFunctionStitchingFunctionNode alloc] initWithName:@"join_two"
                                                                                               arguments:@[ i0, i1 ] controlDependencies:@[]];
        MTL4StitchedFunctionDescriptor *st = [MTL4StitchedFunctionDescriptor new];
        st.functionGraph = [[MTLFunctionStitchingGraph alloc] initWithFunctionName:@"sewn" nodes:@[] outputNode:join attributes:@[]];
        MTL4LibraryFunctionDescriptor *jf = [MTL4LibraryFunctionDescriptor new];
        jf.library = parts;
        jf.name = @"join_two";
        st.functionDescriptors = @[ jf ];
        id<MTLLibrary> user = [dev newLibraryWithSource:
            @"#include <metal_stdlib>\n"
             "using namespace metal;\n"
             "[[visible]] uint sewn(uint a, uint b);\n"
             "kernel void use(device uint *o [[buffer(0)]]) { o[0] = sewn(4u, 7u); }\n" options:nil error:&se];
        MTL4ComputePipelineDescriptor *sc = [MTL4ComputePipelineDescriptor new];
        MTL4LibraryFunctionDescriptor *uf = [MTL4LibraryFunctionDescriptor new];
        uf.library = user;
        uf.name = @"use";
        sc.computeFunctionDescriptor = uf;
        MTL4StaticLinkingDescriptor *sl = [MTL4StaticLinkingDescriptor new];
        sl.functionDescriptors = @[ st ];
        sc.staticLinkingDescriptor = sl;
        id<MTLComputePipelineState> sp = [comp newComputePipelineStateWithDescriptor:sc compilerTaskOptions:nil error:&se];
        ok = sp != nil;
        if (ok) {
            id<MTLBuffer> one = [dev newBufferWithLength:4 options:MTLResourceStorageModeShared];
            MTL4ArgumentTableDescriptor *ad = [MTL4ArgumentTableDescriptor new];
            ad.maxBufferBindCount = 1;
            id<MTL4ArgumentTable> at = [dev newArgumentTableWithDescriptor:ad error:&se];
            [at setAddress:one.gpuAddress atIndex:0];
            [cb beginCommandBufferWithAllocator:alloc];
            id<MTL4ComputeCommandEncoder> ce = [cb computeCommandEncoder];
            [ce setComputePipelineState:sp];
            [ce setArgumentTable:at];
            [ce dispatchThreads:MTLSizeMake(1, 1, 1) threadsPerThreadgroup:MTLSizeMake(1, 1, 1)];
            [ce endEncoding];
            ok = commit() && *(const uint32_t *)one.contents == 47;
            printf("stitched: %u\n", *(const uint32_t *)one.contents);
        } else {
            printf("stitched: %s\n", se.localizedDescription.UTF8String);
        }
        check("stitched", ok);
        check("family", [dev supportsFamily:MTLGPUFamilyMetal4] && [dev supportsFamily:MTLGPUFamilyMetal3]);
        printf("NVGMETAL_METAL4X %s %d/%d\n", passed == total ? "PASS" : "FAIL", passed, total);
    }
    return passed == total ? 0 : 1;
}
