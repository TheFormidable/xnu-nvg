// SPDX-License-Identifier: GPL-3.0-only
// cubeval BUNDLE: audit PB7. Reads and writes of cube faces through NVGMetal on the GPU, checked texel by texel:
// texturecube<access::read> (sampled cube read), texturecube_array<access::read> and <access::read_write> reads, and
// texturecube_array<access::write> writes. Cube arrays are filled and read back per slice (slice = 6 * array + face).
// One line per kernel, then CUBEVAL PASS|FAIL.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <IOKit/IOKitLib.h>
#include <string.h>

static const char *src =
"#include <metal_stdlib>\n using namespace metal;\n"
"kernel void cube_r(texturecube<float, access::read> t [[texture(0)]], device float4 *o [[buffer(0)]], uint i [[thread_position_in_grid]])\n"
"{ uint x = i & 3, y = (i >> 2) & 3, f = i >> 4; o[i] = t.read(uint2(x, y), f); }\n"
"kernel void cubearr_r(texturecube_array<float, access::read> t [[texture(0)]], device float4 *o [[buffer(0)]], uint i [[thread_position_in_grid]])\n"
"{ uint x = i & 3, y = (i >> 2) & 3, f = (i >> 4) % 6, s = (i >> 4) / 6; o[i] = t.read(uint2(x, y), f, s); }\n"
"kernel void cubearr_rw(texturecube_array<float, access::read_write> t [[texture(0)]], device float4 *o [[buffer(0)]], uint i [[thread_position_in_grid]])\n"
"{ uint x = i & 3, y = (i >> 2) & 3, f = (i >> 4) % 6, s = (i >> 4) / 6; o[i] = t.read(uint2(x, y), f, s); }\n"
"kernel void cubearr_w(texturecube_array<float, access::write> t [[texture(0)]], uint i [[thread_position_in_grid]])\n"
"{ uint x = i & 3, y = (i >> 2) & 3, f = (i >> 4) % 6, s = (i >> 4) / 6; t.write(float4(i, i + 0.25, i + 0.5, i + 0.75), uint2(x, y), f, s); }\n";

static id<MTLDevice> d; static id<MTLLibrary> lib; static id<MTLCommandQueue> q; static int fails;
enum { W = 4, ARR = 2 };
static float val(uint32_t i, int c) { return (float)i + 0.25f * c; }

static id<MTLTexture> tex(BOOL array, MTLTextureUsage u)
{
    MTLTextureDescriptor *td = [MTLTextureDescriptor new];
    td.textureType = array ? MTLTextureTypeCubeArray : MTLTextureTypeCube; td.pixelFormat = MTLPixelFormatRGBA32Float;
    td.width = td.height = W; td.arrayLength = array ? ARR : 1; td.usage = u; td.storageMode = MTLStorageModeShared;
    return [d newTextureWithDescriptor:td];
}
static void fill(id<MTLTexture> t, unsigned slices)
{
    float px[W * W * 4];
    for (unsigned s = 0; s < slices; s++) {
        for (uint32_t k = 0; k < W * W; k++) for (int c = 0; c < 4; c++) px[k * 4 + c] = val(s * W * W + k, c);
        [t replaceRegion:MTLRegionMake2D(0, 0, W, W) mipmapLevel:0 slice:s withBytes:px bytesPerRow:W * 16 bytesPerImage:0];
    }
}
static void run(NSString *n, id<MTLTexture> t, id<MTLBuffer> o, NSUInteger count)
{
    NSError *e = nil; id<MTLFunction> f = [lib newFunctionWithName:n];
    id<MTLComputePipelineState> p = f ? [d newComputePipelineStateWithFunction:f error:&e] : nil;
    if (!p) { printf("%-11s FAIL pipeline: %s\n", n.UTF8String, e.localizedDescription.UTF8String ?: "no function"); fails++; return; }
    id<MTLCommandBuffer> cb = [q commandBuffer]; id<MTLComputeCommandEncoder> c = [cb computeCommandEncoder];
    [c setComputePipelineState:p]; [c setTexture:t atIndex:0]; if (o) [c setBuffer:o offset:0 atIndex:0];
    [c dispatchThreads:MTLSizeMake(count, 1, 1) threadsPerThreadgroup:MTLSizeMake(16, 1, 1)]; [c endEncoding];
    [cb commit]; [cb waitUntilCompleted];
    if (cb.status != MTLCommandBufferStatusCompleted) { printf("%-11s FAIL command buffer: %s\n", n.UTF8String, cb.error.localizedDescription.UTF8String); fails++; }
}
static void check(const char *n, const float *got, unsigned count)
{
    unsigned bad = 0, first = ~0u;
    for (unsigned i = 0; i < count; i++) for (int c = 0; c < 4; c++) if (got[i * 4 + c] != val(i, c)) { bad++; if (first == ~0u) first = i; break; }
    if (bad) printf("%-11s FAIL %u of %u texels wrong, first %u: (%g %g %g %g)\n", n, bad, count, first,
                    got[first * 4], got[first * 4 + 1], got[first * 4 + 2], got[first * 4 + 3]);
    else printf("%-11s ok   %u texels\n", n, count);
    fails += bad != 0;
}
static void readCase(NSString *n, BOOL array, MTLTextureUsage u)
{
    const unsigned slices = array ? 6 * ARR : 6, count = slices * W * W;
    id<MTLTexture> t = tex(array, u); fill(t, slices);
    id<MTLBuffer> o = [d newBufferWithLength:count * 16 options:MTLResourceStorageModeShared]; memset(o.contents, 0xff, count * 16);
    run(n, t, o, count); check(n.UTF8String, o.contents, count);
}

int main(int argc, char **argv) { @autoreleasepool {
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (argc < 2) { printf("usage: cubeval BUNDLE\nCUBEVAL FAIL usage\n"); return 2; }
    NSBundle *b = [NSBundle bundleWithPath:@(argv[1])]; NSError *e = nil;
    if (![b loadAndReturnError:&e]) { printf("CUBEVAL FAIL bundle: %s\n", e.localizedDescription.UTF8String); return 1; }
    io_service_t svc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("NVGAccelerator"));
    d = svc ? [[b.principalClass alloc] performSelector:@selector(initWithAcceleratorPort:) withObject:(__bridge id)(void *)(uintptr_t)svc] : nil;
    if (!d) { printf("CUBEVAL FAIL no NVGMTLDevice\n"); return 1; }
    lib = [d newLibraryWithSource:@(src) options:[MTLCompileOptions new] error:&e];
    if (!lib) { printf("CUBEVAL FAIL library: %s\n", e.localizedDescription.UTF8String); return 1; }
    q = [d newCommandQueue];
    readCase(@"cube_r", NO, MTLTextureUsageShaderRead);
    readCase(@"cubearr_r", YES, MTLTextureUsageShaderRead);
    readCase(@"cubearr_rw", YES, MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite);
    {
        const unsigned slices = 6 * ARR, count = slices * W * W;
        id<MTLTexture> t = tex(YES, MTLTextureUsageShaderWrite);
        run(@"cubearr_w", t, nil, count);
        float *got = calloc(count * 4, sizeof(float));
        for (unsigned s = 0; s < slices; s++)
            [t getBytes:got + s * W * W * 4 bytesPerRow:W * 16 bytesPerImage:0 fromRegion:MTLRegionMake2D(0, 0, W, W) mipmapLevel:0 slice:s];
        check("cubearr_w", got, count); free(got);
    }
    printf(fails ? "CUBEVAL FAIL\n" : "CUBEVAL PASS\n");
    return fails != 0;
}}
