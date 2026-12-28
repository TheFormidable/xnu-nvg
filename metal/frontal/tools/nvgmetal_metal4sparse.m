/* SPDX-License-Identifier: GPL-3.0-only */
/* GPU probe of NVGMetal's Metal 4 placement sparse resources (docs/METAL4.md), macOS 26: a buffer and a texture without
 * memory, their tiles mapped onto a placement heap by the queue; unmapped tiles read as zero. Usage:
 *   nvgmetal_metal4sparse [NVGMetal.bundle]   (none: the installed device) */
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
    "kernel void fill(texture2d<uint, access::write> t [[texture(0)]], uint2 p [[thread_position_in_grid]]) { t.write(7u, p); }\n"
    "kernel void fill_tail(texture2d<uint, access::write> t [[texture(0)]], uint2 p [[thread_position_in_grid]]) { t.write(9u, p, 10); }\n"
    "kernel void peek(texture2d<uint, access::read> t [[texture(0)]], device uint *o [[buffer(1)]]) {\n"
    "  o[0] = t.read(uint2(0, 0)).x; o[1] = t.read(uint2(128, 0)).x; o[2] = t.read(uint2(256, 0)).x; o[3] = t.read(uint2(0, 0), 10).x; }\n";

int main(int argc, char **argv)
{
    @autoreleasepool {
        id<MTLDevice> dev = nil;
        if (argc > 1) {
            /* a device of the given bundle's own class: MTLCreateSystemDefaultDevice would give the installed one */
            NSBundle *bundle = [NSBundle bundleWithPath:@(argv[1])];
            Class c = [bundle load] ? bundle.principalClass : Nil;
            if (!c) { printf("NVGMETAL_METAL4SPARSE FAIL: the bundle did not load\n"); return 1; }
            io_service_t svc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("NVGAccelerator"));
            dev = [[c alloc] performSelector:@selector(initWithAcceleratorPort:) withObject:(__bridge id)(void *)(uintptr_t)svc];
            IOObjectRelease(svc);
        } else {
            dev = MTLCreateSystemDefaultDevice();
        }
        if (!dev) { printf("NVGMETAL_METAL4SPARSE FAIL: no device\n"); return 1; }
        printf("metal4sparse probe: %s\n", argc > 1 ? argv[1] : "installed device");
        NSError *e = nil;
        id<MTL4CommandQueue> q = [dev newMTL4CommandQueue];
        id<MTL4CommandBuffer> cb = [dev newCommandBuffer];
        id<MTL4CommandAllocator> alloc = [dev newCommandAllocator];
        id<MTLLibrary> lib = [dev newLibraryWithSource:source options:nil error:&e];
        NSMutableDictionary<NSString *, id<MTLComputePipelineState>> *ps = [NSMutableDictionary new];
        for (NSString *name in @[ @"fill", @"fill_tail", @"peek" ]) {
            id<MTLFunction> f = [lib newFunctionWithName:name];
            ps[name] = f ? [dev newComputePipelineStateWithFunction:f error:&e] : nil;
            if (!ps[name]) printf("%s: %s\n", name.UTF8String, e.localizedDescription.UTF8String);
        }
        const NSUInteger tile = 65536;
        const MTLSize ts = [dev sparseTileSizeWithTextureType:MTLTextureType2D pixelFormat:MTLPixelFormatR32Uint sampleCount:1
                                               sparsePageSize:MTLSparsePageSize64];
        check("tile-size", [dev sparseTileSizeInBytesForSparsePageSize:MTLSparsePageSize64] == tile && ts.width == 128 && ts.height == 128);
        MTLHeapDescriptor *hd = [MTLHeapDescriptor new];
        hd.type = MTLHeapTypePlacement;
        hd.storageMode = MTLStorageModePrivate;
        hd.size = 64 * tile;
        hd.maxCompatiblePlacementSparsePageSize = MTLSparsePageSize64;
        id<MTLHeap> heap = [dev newHeapWithDescriptor:hd];
        id<MTLBuffer> a = [dev newBufferWithLength:16 * tile options:MTLResourceStorageModePrivate placementSparsePageSize:MTLSparsePageSize64];
        id<MTLBuffer> b = [dev newBufferWithLength:4 * tile options:MTLResourceStorageModePrivate placementSparsePageSize:MTLSparsePageSize64];
        MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatR32Uint width:1024 height:1024 mipmapped:YES];
        td.storageMode = MTLStorageModePrivate;
        td.usage = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite;
        td.placementSparsePageSize = MTLSparsePageSize64;
        id<MTLTexture> t = [dev newTextureWithDescriptor:td], t2 = [dev newTextureWithDescriptor:td];
        check("resources", q && cb && ps.count == 3 && heap && a && b && t && t2 && a.gpuAddress && t.isSparse &&
                           t.firstMipmapInTail == 4 && t.tailSizeInBytes == tile);
        if (ps.count != 3 || !heap || !a || !b || !t || !t2) return 1;

        id<MTLBuffer> out = [dev newBufferWithLength:4 * tile options:MTLResourceStorageModeShared];
        const uint32_t *po = out.contents;
        id<MTLSharedEvent> done = [dev newSharedEvent];
        __block uint64_t value = 0;
        __block BOOL clean = YES;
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
        /* the word at the start of each of the first n tiles of a buffer */
        BOOL (^tiles)(id<MTLBuffer>, int, const uint32_t *) = ^BOOL(id<MTLBuffer> src, int n, const uint32_t *want) {
            memset(out.contents, 0xee, out.length);
            if (!run(^(id<MTL4ComputeCommandEncoder> ce) { [ce copyFromBuffer:src sourceOffset:0 toBuffer:out destinationOffset:0 size:n * tile]; }))
                return NO;
            BOOL ok = YES;
            for (int i = 0; i < n; i++)
                if (po[i * (tile / 4)] != want[i]) { printf("  tile %d: %08x, expected %08x\n", i, po[i * (tile / 4)], want[i]); ok = NO; }
            return ok;
        };
        MTL4UpdateSparseBufferMappingOperation map = { MTLSparseTextureMappingModeMap, NSMakeRange(0, 2), 4 };
        [q updateBufferMappings:a heap:heap operations:&map count:1];
        BOOL ok = run(^(id<MTL4ComputeCommandEncoder> ce) { [ce fillBuffer:a range:NSMakeRange(0, 4 * tile) value:0x5a]; });
        const uint32_t w1[4] = { 0x5a5a5a5a, 0x5a5a5a5a, 0, 0 };
        check("buffer-map", ok && tiles(a, 4, w1));
        /* tile 1 of a shows in tile 0 of b as well; a's tile 0 goes */
        MTL4CopySparseBufferMappingOperation share = { NSMakeRange(1, 1), 0 };
        [q copyBufferMappingsFromBuffer:a toBuffer:b operations:&share count:1];
        MTL4UpdateSparseBufferMappingOperation gone = { MTLSparseTextureMappingModeUnmap, NSMakeRange(0, 1), 0 };
        [q updateBufferMappings:a heap:nil operations:&gone count:1];
        const uint32_t w2[4] = { 0, 0x5a5a5a5a, 0, 0 }, w3[2] = { 0x5a5a5a5a, 0 };
        check("buffer-unmap", tiles(a, 4, w2));
        check("buffer-copy-mappings", tiles(b, 2, w3));

        BOOL (^kernel)(NSString *, id<MTLTexture>, MTLSize) = ^BOOL(NSString *name, id<MTLTexture> x, MTLSize n) {
            MTL4ArgumentTableDescriptor *d = [MTL4ArgumentTableDescriptor new];
            d.maxBufferBindCount = 2; d.maxTextureBindCount = 1;
            id<MTL4ArgumentTable> table = [dev newArgumentTableWithDescriptor:d error:NULL];
            [table setTexture:x.gpuResourceID atIndex:0];
            [table setAddress:out.gpuAddress atIndex:1];
            return run(^(id<MTL4ComputeCommandEncoder> ce) {
                [ce setComputePipelineState:ps[name]];
                [ce setArgumentTable:table];
                [ce dispatchThreads:n threadsPerThreadgroup:MTLSizeMake(MIN(n.width, 16), MIN(n.height, 16), 1)];
            });
        };
        BOOL (^texels)(id<MTLTexture>, uint32_t, uint32_t, uint32_t, uint32_t) = ^BOOL(id<MTLTexture> x, uint32_t p, uint32_t r, uint32_t s, uint32_t u) {
            memset(out.contents, 0xee, 16);
            if (!kernel(@"peek", x, MTLSizeMake(1, 1, 1))) return NO;
            const BOOL y = po[0] == p && po[1] == r && po[2] == s && po[3] == u;
            if (!y) printf("  texels %u %u %u %u, expected %u %u %u %u\n", po[0], po[1], po[2], po[3], p, r, s, u);
            return y;
        };
        MTL4UpdateSparseTextureMappingOperation tm[2] = {
            { MTLSparseTextureMappingModeMap, MTLRegionMake2D(0, 0, 2, 1), 0, 0, 8 },
            { MTLSparseTextureMappingModeMap, MTLRegionMake2D(0, 0, 1, 1), 4, 0, 10 } };
        [q updateTextureMappings:t heap:heap operations:tm count:2];
        ok = kernel(@"fill", t, MTLSizeMake(384, 128, 1)) && kernel(@"fill_tail", t, MTLSizeMake(1, 1, 1));
        check("texture-map", ok && texels(t, 7, 7, 0, 9));
        MTL4CopySparseTextureMappingOperation tc[2] = {
            { MTLRegionMake2D(1, 0, 1, 1), 0, 0, MTLOriginMake(0, 0, 0), 0, 0 },
            { MTLRegionMake2D(0, 0, 1, 1), 4, 0, MTLOriginMake(0, 0, 0), 4, 0 } };
        [q copyTextureMappingsFromTexture:t toTexture:t2 operations:tc count:2];
        check("texture-copy-mappings", texels(t2, 7, 0, 0, 9));
        MTL4UpdateSparseTextureMappingOperation off = { MTLSparseTextureMappingModeUnmap, MTLRegionMake2D(0, 0, 1, 1), 0, 0, 0 };
        [q updateTextureMappings:t heap:nil operations:&off count:1];
        check("texture-unmap", texels(t, 0, 7, 0, 9));
        printf("NVGMETAL_METAL4SPARSE %s %d/%d\n", passed == total ? "PASS" : "FAIL", passed, total);
    }
    return passed == total ? 0 : 1;
}
