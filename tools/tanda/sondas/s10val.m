// SPDX-License-Identifier: GPL-3.0-only
// s10val BUNDLE audit3.metal: S10 with values. Every kernel of the audit3 fixture (the reference translator's fixes:
// struct read in a helper, unaligned wide reads, Metal 3.2 atomics, program-scope sampler tables, samplers picked by
// condition and index, sampler arrays, a texture in a local object, a texture by its 64-bit resource ID) runs on the GPU
// through NVGMetal and its output is checked against what the CPU computes. One line per kernel, then S10VAL PASS|FAIL.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <IOKit/IOKitLib.h>
#include <math.h>
#include <string.h>

static id<MTLDevice> d; static id<MTLLibrary> lib; static id<MTLCommandQueue> q; static int fails;
static id<MTLComputePipelineState> pipe_(NSString *n)
{
    NSError *e = nil; id<MTLFunction> f = [lib newFunctionWithName:n];
    id<MTLComputePipelineState> p = f ? [d newComputePipelineStateWithFunction:f error:&e] : nil;
    if (!p) { printf("%-14s FAIL pipeline: %s\n", n.UTF8String, e.localizedDescription.UTF8String ?: "no function"); fails++; }
    return p;
}
static void run(id<MTLComputePipelineState> p, NSArray *bufs, NSArray *texs, NSArray *samps, NSUInteger n)
{
    id<MTLCommandBuffer> cb = [q commandBuffer]; id<MTLComputeCommandEncoder> e = [cb computeCommandEncoder];
    [e setComputePipelineState:p];
    for (NSUInteger i = 0; i < bufs.count; i++) [e setBuffer:bufs[i] offset:0 atIndex:i];
    for (NSUInteger i = 0; i < texs.count; i++) [e setTexture:texs[i] atIndex:i];
    for (NSUInteger i = 0; i < samps.count; i++) [e setSamplerState:samps[i] atIndex:i];
    [e dispatchThreads:MTLSizeMake(n, 1, 1) threadsPerThreadgroup:MTLSizeMake(32, 1, 1)]; [e endEncoding];
    [cb commit]; [cb waitUntilCompleted];
    if (cb.status != MTLCommandBufferStatusCompleted) { printf("command buffer error: %s\n", cb.error.localizedDescription.UTF8String); fails++; }
}
static void verdict(const char *n, int wrong, int total, const char *detail)
{
    printf("%-14s %s %d of %d wrong%s%s\n", n, wrong ? "FAIL" : "ok  ", wrong, total, detail[0] ? ": " : "", detail);
    if (wrong) fails++;
}
static id<MTLBuffer> buf(NSUInteger len) { id<MTLBuffer> b = [d newBufferWithLength:len options:MTLResourceStorageModeShared]; memset(b.contents, 0, len); return b; }
static int close_(float a, float b) { return fabsf(a - b) <= 1e-3f * fmaxf(1.0f, fabsf(b)); }

int main(int argc, char **argv) { @autoreleasepool {
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (argc < 3) { printf("usage: s10val BUNDLE audit3.metal\nS10VAL FAIL usage\n"); return 2; }
    NSBundle *b = [NSBundle bundleWithPath:@(argv[1])]; NSError *e = nil;
    if (![b loadAndReturnError:&e]) { printf("S10VAL FAIL bundle: %s\n", e.localizedDescription.UTF8String); return 1; }
    io_service_t svc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("NVGAccelerator"));
    d = svc ? [[b.principalClass alloc] performSelector:@selector(initWithAcceleratorPort:) withObject:(__bridge id)(void *)(uintptr_t)svc] : nil;
    if (!d) { printf("S10VAL FAIL no NVGMTLDevice\n"); return 1; }
    NSString *src = [NSString stringWithContentsOfFile:@(argv[2]) encoding:NSUTF8StringEncoding error:&e];
    MTLCompileOptions *o = [MTLCompileOptions new]; o.languageVersion = MTLLanguageVersion3_2;
    lib = src ? [d newLibraryWithSource:src options:o error:&e] : nil;
    if (!lib) { printf("S10VAL FAIL library: %s\n", e.localizedDescription.UTF8String); return 1; }
    q = [d newCommandQueue];
    const NSUInteger N = 64; char det[160];
    id<MTLComputePipelineState> p;
    /* s10_struct: o = i + 3i + c[i&3], c = (1,2,3,4) * i */
    if ((p = pipe_(@"s10_struct"))) {
        id<MTLBuffer> out = buf(N * 4); run(p, @[out], @[], @[], N);
        int w = 0; const float *r = out.contents;
        for (uint32_t i = 0; i < N; i++) w += !close_(r[i], 4.0f * i + (float)((i & 3) + 1) * i);
        snprintf(det, sizeof det, "o[5] = %g (expected %g)", r[5], 4.0f * 5 + 2.0f * 5); verdict("s10_struct", w, (int)N, det);
    }
    /* s10_unaligned: a packed float4 at b + 4i + 4 (4-byte, not 16-byte aligned) and a packed float3 */
    if ((p = pipe_(@"s10_unaligned"))) {
        id<MTLBuffer> bb = buf(4 * N + 32), pp = buf(12 * N), out = buf(N * 4);
        uint8_t *bytes = bb.contents; for (NSUInteger j = 0; j < bb.length; j++) bytes[j] = (uint8_t)(j % 4 == 0 ? 0x3d + (j / 4) % 3 : 0x10 + j * 7);
        float *pf = pp.contents; for (NSUInteger j = 0; j < 3 * N; j++) pf[j] = (float)j * 0.25f;
        run(p, @[bb, pp, out], @[], @[], N);
        int w = 0; const float *r = out.contents;
        for (NSUInteger i = 0; i < N; i++) {
            float v[4]; memcpy(v, bytes + 4 * i + 4, sizeof v);
            const float want = v[0] + v[1] + v[2] + v[3] + pf[3 * i] + pf[3 * i + 1] + pf[3 * i + 2];
            w += !(isfinite(want) ? close_(r[i], want) : !isfinite(r[i]));
        }
        { float v[4]; memcpy(v, bytes + 4 * 3 + 4, sizeof v);
          snprintf(det, sizeof det, "o[3] = %g (expected %g)", r[3], v[0] + v[1] + v[2] + v[3] + pf[9] + pf[10] + pf[11]); }
        verdict("s10_unaligned", w, (int)N, det);
    }
    /* s10_atomics: max over i, min over -i, compare-exchange from 0 leaves some i */
    if ((p = pipe_(@"s10_atomics"))) {
        id<MTLBuffer> a = buf(8), s = buf(4); run(p, @[a, s], @[], @[], N);
        const uint32_t *ra = a.contents; const int32_t *rs = s.contents;
        const int w = (ra[0] != N - 1) + (rs[0] != -(int32_t)(N - 1)) + (ra[1] >= N);
        snprintf(det, sizeof det, "max %u (want %u), min %d (want %d), cas %u (< %u)", ra[0], (unsigned)(N - 1), rs[0], -(int)(N - 1), ra[1], (unsigned)N);
        verdict("s10_atomics", w, 3, det);
    }
    /* textures: 64x1 RGBA32Float, texel x = (x/64, 0.25, 0.5, 1) */
    MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA32Float width:N height:1 mipmapped:NO];
    td.usage = MTLTextureUsageShaderRead; td.storageMode = MTLStorageModeShared;
    id<MTLTexture> t = [d newTextureWithDescriptor:td];
    float texels[64 * 4]; for (NSUInteger x = 0; x < N; x++) { texels[4 * x] = x / 64.0f; texels[4 * x + 1] = 0.25f; texels[4 * x + 2] = 0.5f; texels[4 * x + 3] = 1; }
    [t replaceRegion:MTLRegionMake2D(0, 0, N, 1) mipmapLevel:0 withBytes:texels bytesPerRow:N * 16];
    /* s10_samplers, k = 0 (nearest/clamp three times) and k = 1 (linear/repeat three times; at u = i/64 the two
     * neighbours i-1 and i weigh half each, i = 0 wraps to 63) */
    if ((p = pipe_(@"s10_samplers"))) {
        MTLSamplerDescriptor *sn = [MTLSamplerDescriptor new]; sn.minFilter = sn.magFilter = MTLSamplerMinMagFilterNearest;
        sn.sAddressMode = sn.tAddressMode = MTLSamplerAddressModeClampToEdge;
        MTLSamplerDescriptor *sl = [MTLSamplerDescriptor new]; sl.minFilter = sl.magFilter = MTLSamplerMinMagFilterLinear;
        sl.sAddressMode = sl.tAddressMode = MTLSamplerAddressModeRepeat;
        NSArray *ss = @[[d newSamplerStateWithDescriptor:sn], [d newSamplerStateWithDescriptor:sl]];
        for (uint32_t k = 0; k < 2; k++) {
            id<MTLBuffer> out = buf(N * 16), kb = buf(4); *(uint32_t *)kb.contents = k;
            run(p, @[out, kb], @[t], ss, N);
            int w = 0; const float *r = out.contents;
            for (NSUInteger i = 0; i < N; i++) {
                const float x = k ? 0.5f * (texels[4 * ((i + N - 1) % N)] + texels[4 * i]) : texels[4 * i];
                w += fabsf(r[4 * i] - 3 * x) > 3e-2f || fabsf(r[4 * i + 1] - 0.75f) > 1e-3f;
            }
            snprintf(det, sizeof det, "k=%u o[1].x = %g", k, r[4]); verdict(k ? "s10_samplers1" : "s10_samplers0", w, (int)N, det);
        }
    }
    /* s10_texfield: o = 2 * texel(i) */
    if ((p = pipe_(@"s10_texfield"))) {
        id<MTLBuffer> out = buf(N * 16); run(p, @[out], @[t], @[], N);
        int w = 0; const float *r = out.contents;
        for (NSUInteger i = 0; i < N; i++) for (int c = 0; c < 4; c++) w += !close_(r[4 * i + c], 2 * texels[4 * i + c]);
        verdict("s10_texfield", w, (int)N * 4, "");
    }
    /* s10_texid: the argument buffer holds the texture's gpuResourceID, written by the host; the encoder only marks it used */
    if ((p = pipe_(@"s10_texid"))) {
        id<MTLBuffer> arg = buf(16), out = buf(N * 16);
        MTLResourceID rid = t.gpuResourceID; memcpy(arg.contents, &rid, sizeof rid);
        id<MTLCommandBuffer> cb = [q commandBuffer]; id<MTLComputeCommandEncoder> en = [cb computeCommandEncoder];
        [en setComputePipelineState:p]; [en setBuffer:arg offset:0 atIndex:0]; [en setBuffer:out offset:0 atIndex:1];
        [en useResource:t usage:MTLResourceUsageRead];
        [en dispatchThreads:MTLSizeMake(N, 1, 1) threadsPerThreadgroup:MTLSizeMake(32, 1, 1)]; [en endEncoding];
        [cb commit]; [cb waitUntilCompleted];
        int w = cb.status != MTLCommandBufferStatusCompleted; const float *r = out.contents;
        for (NSUInteger i = 0; i < N; i++) for (int c = 0; c < 4; c++) w += !close_(r[4 * i + c], texels[4 * i + c]);
        snprintf(det, sizeof det, "resource id 0x%llx", (unsigned long long)rid._impl); verdict("s10_texid", w, (int)N * 4, det);
    }
    printf("S10VAL %s (%d failing)\n", fails ? "FAIL" : "PASS", fails);
    return fails != 0;
} }
