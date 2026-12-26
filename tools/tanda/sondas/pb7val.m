// SPDX-License-Identifier: GPL-3.0-only
// pb7val BUNDLE: audit PB7 on the GPU through NVGMetal. Kernel [[stage_in]] with the packed formats Int1010102Normalized,
// UInt1010102Normalized, UChar4Normalized_BGRA, FloatRG11B10 and FloatRGB9E5, value by value, and [[barycentric_coord]] (Apple's MSL refuses it with
// centroid or sample interpolation), which must sum to 1. One line per case, then PB7VAL PASS|FAIL.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <IOKit/IOKitLib.h>
#include <math.h>
#include <string.h>

static const char *src =
"#include <metal_stdlib>\n using namespace metal;\n"
"struct In { float4 a [[attribute(0)]]; };\n"
"kernel void si(In in [[stage_in]], device float4 *o [[buffer(1)]], uint i [[thread_position_in_grid]]) { o[i] = in.a; }\n"
"kernel void nt(texture2d<float> t [[texture(0)]], device float4 *o [[buffer(1)]], uint i [[thread_position_in_grid]]) { texture2d<float> n; o[i] = (i & 1 ? t : n).read(uint2(0)); }\n"
"struct V { float4 p [[position]]; };\n"
"vertex V vs(uint i [[vertex_id]]) { float2 q[3] = { float2(-0.9, -0.8), float2(0.9, -0.6), float2(-0.2, 0.9) }; V v; v.p = float4(q[i], 0, 1); return v; }\n"
"struct C { float3 b [[barycentric_coord, center_perspective]]; };\n"
"fragment float4 fc(C in [[stage_in]]) { return float4(in.b, 1); }\n";

static id<MTLDevice> d; static id<MTLLibrary> lib; static id<MTLCommandQueue> q; static int fails;
enum { N = 64, W = 64 };

static void stageCase(const char *name, MTLAttributeFormat fmt)
{
    uint32_t words[N]; float want[N][4];
    for (uint32_t i = 0; i < N; i++) {
        uint32_t w = i * 0x9e3779b9u + 0x12345u; words[i] = w;
        for (int c = 0; c < 4; c++) {
            if (fmt == MTLAttributeFormatFloatRG11B10 || fmt == MTLAttributeFormatFloatRGB9E5) {
                if (c == 3) want[i][c] = 1.0f;
                else if (fmt == MTLAttributeFormatFloatRGB9E5) want[i][c] = ldexpf((w >> (9 * c)) & 511, (int)(w >> 27) - 24);
                else {
                    const int mb = c == 2 ? 5 : 6; const uint32_t v = (w >> (11 * c)) & ((1u << (mb + 5)) - 1), ex = v >> mb, m = v & ((1u << mb) - 1);
                    want[i][c] = ex == 31 ? (m ? NAN : INFINITY) : ex ? ldexpf((1u << mb) + m, (int)ex - 15 - mb) : ldexpf(m, -14 - mb);
                }
            }
            else if (fmt == MTLAttributeFormatUChar4Normalized_BGRA) want[i][c] = ((w >> (8 * (c == 0 ? 2 : c == 2 ? 0 : c))) & 255) / 255.0f;
            else {
                const int bits = c == 3 ? 2 : 10; uint32_t f = (w >> (10 * c)) & ((1u << bits) - 1);
                if (fmt == MTLAttributeFormatUInt1010102Normalized) want[i][c] = f / (float)((1u << bits) - 1);
                else { int32_t s = f >= (1u << (bits - 1)) ? (int32_t)f - (1 << bits) : (int32_t)f; want[i][c] = fmaxf(s / (float)((1 << (bits - 1)) - 1), -1.0f); }
            }
        }
    }
    MTLComputePipelineDescriptor *pd = [MTLComputePipelineDescriptor new];
    pd.computeFunction = [lib newFunctionWithName:@"si"];
    MTLStageInputOutputDescriptor *s = [MTLStageInputOutputDescriptor stageInputOutputDescriptor];
    s.attributes[0].format = fmt; s.attributes[0].offset = 0; s.attributes[0].bufferIndex = 0;
    s.layouts[0].stride = 4; s.layouts[0].stepFunction = MTLStepFunctionThreadPositionInGridX;
    pd.stageInputDescriptor = s;
    NSError *e = nil; id<MTLComputePipelineState> p = [d newComputePipelineStateWithDescriptor:pd options:0 reflection:nil error:&e];
    if (!p) { printf("%-12s FAIL pipeline: %s\n", name, e.localizedDescription.UTF8String ?: "?"); fails++; return; }
    id<MTLBuffer> in = [d newBufferWithBytes:words length:sizeof words options:MTLResourceStorageModeShared];
    id<MTLBuffer> out = [d newBufferWithLength:N * 16 options:MTLResourceStorageModeShared];
    id<MTLCommandBuffer> cb = [q commandBuffer]; id<MTLComputeCommandEncoder> c = [cb computeCommandEncoder];
    [c setComputePipelineState:p]; [c setBuffer:in offset:0 atIndex:0]; [c setBuffer:out offset:0 atIndex:1];
    [c dispatchThreads:MTLSizeMake(N, 1, 1) threadsPerThreadgroup:MTLSizeMake(32, 1, 1)]; [c endEncoding]; [cb commit]; [cb waitUntilCompleted];
    const float *r = out.contents; unsigned bad = 0, first = 0;
    for (unsigned i = 0; i < N; i++) for (int k = 0; k < 4; k++) if ((isnan(want[i][k]) ? !isnan(r[i * 4 + k]) : isinf(want[i][k]) ? r[i * 4 + k] != want[i][k] : fabsf(r[i * 4 + k] - want[i][k]) > 1e-4f * fmaxf(1.0f, fabsf(want[i][k])))) { if (!bad++) first = i; break; }
    if (bad) printf("%-12s FAIL %u of %u wrong, first %u: %g %g %g %g (want %g %g %g %g)\n", name, bad, N, first, r[first * 4], r[first * 4 + 1], r[first * 4 + 2], r[first * 4 + 3], want[first][0], want[first][1], want[first][2], want[first][3]);
    else printf("%-12s ok   %u values\n", name, N);
    fails += bad != 0 || cb.status != MTLCommandBufferStatusCompleted;
}
/* a texture picked between an argument and Metal's null texture: the argument's texel where it is picked; the nil
 * arm reads the device's placeholder (any value), and the command buffer completes */
static void nullCase(void)
{
    NSError *e = nil; id<MTLComputePipelineState> p = [d newComputePipelineStateWithFunction:[lib newFunctionWithName:@"nt"] error:&e];
    if (!p) { printf("%-12s FAIL pipeline: %s\n", "nulltex", e.localizedDescription.UTF8String ?: "?"); fails++; return; }
    MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA32Float width:1 height:1 mipmapped:NO];
    td.storageMode = MTLStorageModeShared;
    id<MTLTexture> t = [d newTextureWithDescriptor:td]; const float px[4] = { 1, 2, 3, 4 };
    [t replaceRegion:MTLRegionMake2D(0, 0, 1, 1) mipmapLevel:0 withBytes:px bytesPerRow:16];
    id<MTLBuffer> out = [d newBufferWithLength:N * 16 options:MTLResourceStorageModeShared];
    id<MTLCommandBuffer> cb = [q commandBuffer]; id<MTLComputeCommandEncoder> c = [cb computeCommandEncoder];
    [c setComputePipelineState:p]; [c setTexture:t atIndex:0]; [c setBuffer:out offset:0 atIndex:1];
    [c dispatchThreads:MTLSizeMake(N, 1, 1) threadsPerThreadgroup:MTLSizeMake(32, 1, 1)]; [c endEncoding]; [cb commit]; [cb waitUntilCompleted];
    const float *r = out.contents; unsigned bad = 0;
    for (unsigned i = 1; i < N; i += 2) bad += r[i * 4] != 1 || r[i * 4 + 1] != 2 || r[i * 4 + 2] != 3 || r[i * 4 + 3] != 4;
    const int ok = !bad && cb.status == MTLCommandBufferStatusCompleted;
    printf("%-12s %s %u wrong; nil arm read %g %g %g %g\n", "nulltex", ok ? "ok  " : "FAIL", bad, r[0], r[1], r[2], r[3]);
    fails += !ok;
}
static NSData *draw(NSString *frag)
{
    MTLRenderPipelineDescriptor *pd = [MTLRenderPipelineDescriptor new];
    pd.vertexFunction = [lib newFunctionWithName:@"vs"]; pd.fragmentFunction = [lib newFunctionWithName:frag];
    pd.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA32Float;
    NSError *e = nil; id<MTLRenderPipelineState> p = [d newRenderPipelineStateWithDescriptor:pd error:&e];
    if (!p) { printf("bary %-7s FAIL pipeline: %s\n", frag.UTF8String, e.localizedDescription.UTF8String ?: "?"); fails++; return nil; }
    MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA32Float width:W height:W mipmapped:NO];
    td.usage = MTLTextureUsageRenderTarget; td.storageMode = MTLStorageModeShared;
    id<MTLTexture> t = [d newTextureWithDescriptor:td];
    MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
    rp.colorAttachments[0].texture = t; rp.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 0); rp.colorAttachments[0].loadAction = MTLLoadActionClear; rp.colorAttachments[0].storeAction = MTLStoreActionStore;
    id<MTLCommandBuffer> cb = [q commandBuffer]; id<MTLRenderCommandEncoder> r = [cb renderCommandEncoderWithDescriptor:rp];
    [r setRenderPipelineState:p]; [r drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3]; [r endEncoding]; [cb commit]; [cb waitUntilCompleted];
    NSMutableData *px = [NSMutableData dataWithLength:W * W * 16];
    [t getBytes:px.mutableBytes bytesPerRow:W * 16 fromRegion:MTLRegionMake2D(0, 0, W, W) mipmapLevel:0];
    return cb.status == MTLCommandBufferStatusCompleted ? px : nil;
}

int main(int argc, char **argv) { @autoreleasepool {
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (argc < 2) { printf("usage: pb7val BUNDLE\nPB7VAL FAIL usage\n"); return 2; }
    NSBundle *b = [NSBundle bundleWithPath:@(argv[1])]; NSError *e = nil;
    if (![b loadAndReturnError:&e]) { printf("PB7VAL FAIL bundle: %s\n", e.localizedDescription.UTF8String); return 1; }
    io_service_t svc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("NVGAccelerator"));
    d = svc ? [[b.principalClass alloc] performSelector:@selector(initWithAcceleratorPort:) withObject:(__bridge id)(void *)(uintptr_t)svc] : nil;
    if (!d) { printf("PB7VAL FAIL no NVGMTLDevice\n"); return 1; }
    MTLCompileOptions *o = [MTLCompileOptions new]; o.languageVersion = MTLLanguageVersion3_0;
    lib = [d newLibraryWithSource:@(src) options:o error:&e];
    if (!lib) { printf("PB7VAL FAIL library: %s\n", e.localizedDescription.UTF8String); return 1; }
    q = [d newCommandQueue];
    stageCase("int1010102n", MTLAttributeFormatInt1010102Normalized);
    stageCase("uint1010102n", MTLAttributeFormatUInt1010102Normalized);
    stageCase("uchar4bgra", MTLAttributeFormatUChar4Normalized_BGRA);
    stageCase("rg11b10f", MTLAttributeFormatFloatRG11B10);
    stageCase("rgb9e5f", MTLAttributeFormatFloatRGB9E5);
    nullCase();
    NSData *a = draw(@"fc");
    if (a) {
        const float *pa = a.bytes; unsigned covered = 0, sum = 0;
        for (unsigned i = 0; i < W * W; i++) {
            if (pa[i * 4 + 3] != 1.0f) continue;
            covered++; sum += fabsf(pa[i * 4] + pa[i * 4 + 1] + pa[i * 4 + 2] - 1.0f) > 1e-3f;
        }
        const int ok = covered > 200 && !sum;
        printf("bary         %s %u covered, %u not summing 1\n", ok ? "ok  " : "FAIL", covered, sum);
        fails += !ok;
    } else fails++;
    printf(fails ? "PB7VAL FAIL\n" : "PB7VAL PASS\n");
    return fails != 0;
}}
