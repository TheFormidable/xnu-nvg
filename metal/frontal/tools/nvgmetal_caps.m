/* SPDX-License-Identifier: GPL-3.0-only */
/* nvgmetal_caps BUNDLE METALLIB [SERVICE]: the GPU probe of NVGMetal's package P6 (capabilities), as a Metal application
 * sees the device. It runs what a claim of metal/caps/nvgmetal-caps.json needs before it can be ON
 * (metal/core/README-caps.md, "Validation on the RTX"), whatever the device answers today. Loads NVGMetal.bundle by
 * path (nothing installed), makes NVGMTLDevice on the accelerator service SERVICE (default NVGAccelerator) and checks,
 * through public Metal calls only, every pixel or texel on the CPU:
 *   answers           what the device announces (printed; the log's "NVGMetal: caps" lines say why)
 *   indirect-draw     drawPrimitives / drawIndexedPrimitives with indirect buffers written by the CPU: instance count,
 *                     baseInstance, vertexStart, baseVertex (claim FAMILY_COMMON2)
 *   indirect-draw-gpu the same arguments written by a compute kernel into a Private buffer (FAMILY_COMMON2)
 *   msaa-N            N = 2, 4, 8: a half-target triangle into an N-sample colour + depth target, resolved; inside and
 *                     outside exact, edge pixels at coverage k/N (SAMPLES_N)
 *   rw1               read_write R32Float / R32Uint / R32Sint in a kernel, and R32Float in a fragment function
 *                     (RW_TEXTURE_TIER1)
 *   rw2               read_write in a kernel of the 12 other tier 2 formats (RW_TEXTURE_TIER2)
 * One line per section ("section X PASS|FAIL"), the evidence for its claim; last line NVGMETAL_CAPS PASS n/n or FAIL.
 * GPU work: run only in a GPU window. */
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <IOKit/IOKitLib.h>
#include <math.h>
#include <stdlib.h>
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
    printf("section %-17s %s %d/%d\n", name, sec_failed || !sec_checks ? "FAIL" : "PASS", sec_checks - sec_failed, sec_checks);
}

static int commit(id<MTLCommandBuffer> cb, NSString *name)
{
    double t0 = CFAbsoluteTimeGetCurrent();
    [cb commit];
    [cb waitUntilCompleted];
    printf("%-18s status %ld %.3f ms%s%s\n", name.UTF8String, (long)cb.status, (CFAbsoluteTimeGetCurrent() - t0) * 1e3,
           cb.error ? " error: " : "", cb.error ? cb.error.localizedDescription.UTF8String : "");
    check(cb.status == MTLCommandBufferStatusCompleted, [NSString stringWithFormat:@"%@: command buffer status %ld", name, (long)cb.status]);
    return cb.status == MTLCommandBufferStatusCompleted;
}

static id<MTLTexture> texture(id<MTLDevice> d, MTLPixelFormat f, NSUInteger w, NSUInteger h, NSUInteger samples, MTLTextureUsage usage)
{
    MTLTextureDescriptor *t = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:f width:w height:h mipmapped:NO];
    if (samples > 1) { t.textureType = MTLTextureType2DMultisample; t.sampleCount = samples; }
    t.usage = usage;
    t.storageMode = MTLStorageModePrivate;
    return [d newTextureWithDescriptor:t];
}

/* the texture's bytes into a shared buffer (blit) */
static id<MTLBuffer> readback(id<MTLCommandQueue> q, id<MTLTexture> t, NSUInteger bpp, NSString *name)
{
    NSUInteger w = t.width, h = t.height;
    id<MTLBuffer> b = [q.device newBufferWithLength:w * h * bpp options:MTLResourceStorageModeShared];
    if (!b) { check(0, [NSString stringWithFormat:@"%@ readback buffer", name]); return nil; }
    memset(b.contents, 0xee, w * h * bpp);
    id<MTLCommandBuffer> cb = [q commandBuffer];
    id<MTLBlitCommandEncoder> e = [cb blitCommandEncoder];
    [e copyFromTexture:t sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(w, h, 1)
              toBuffer:b destinationOffset:0 destinationBytesPerRow:w * bpp destinationBytesPerImage:w * h * bpp];
    [e endEncoding];
    return commit(cb, [name stringByAppendingString:@" readback"]) ? b : nil;
}

/* bytes from a shared buffer into a Private texture (blit) */
static int upload(id<MTLCommandQueue> q, id<MTLTexture> t, const void *bytes, NSUInteger bpp, NSString *name)
{
    NSUInteger w = t.width, h = t.height;
    id<MTLBuffer> b = [q.device newBufferWithBytes:bytes length:w * h * bpp options:MTLResourceStorageModeShared];
    if (!b) { check(0, [NSString stringWithFormat:@"%@ upload buffer", name]); return 0; }
    id<MTLCommandBuffer> cb = [q commandBuffer];
    id<MTLBlitCommandEncoder> e = [cb blitCommandEncoder];
    [e copyFromBuffer:b sourceOffset:0 sourceBytesPerRow:w * bpp sourceBytesPerImage:w * h * bpp sourceSize:MTLSizeMake(w, h, 1)
            toTexture:t destinationSlice:0 destinationLevel:0 destinationOrigin:MTLOriginMake(0, 0, 0)];
    [e endEncoding];
    return commit(cb, [name stringByAppendingString:@" upload"]);
}

static int near_rgba(uint32_t px, unsigned r, unsigned g, unsigned b, unsigned a)   /* RGBA8: r in the low byte */
{
    int c[4] = { (int)(px & 255), (int)(px >> 8 & 255), (int)(px >> 16 & 255), (int)(px >> 24) };
    int w[4] = { (int)r, (int)g, (int)b, (int)a };
    for (int i = 0; i < 4; i++) if (abs(c[i] - w[i]) > 2) return 0;
    return 1;
}

static id<MTLRenderPipelineState> render_pipeline(id<MTLDevice> d, id<MTLLibrary> lib, NSString *vs, NSString *fs, MTLPixelFormat color,
                                                  MTLPixelFormat depth, NSUInteger samples, NSString *name)
{
    MTLRenderPipelineDescriptor *pd = [MTLRenderPipelineDescriptor new];
    pd.vertexFunction = [lib newFunctionWithName:vs];
    pd.fragmentFunction = [lib newFunctionWithName:fs];
    pd.colorAttachments[0].pixelFormat = color;
    pd.depthAttachmentPixelFormat = depth;
    pd.rasterSampleCount = samples;
    NSError *err = nil;
    id<MTLRenderPipelineState> p = pd.vertexFunction && pd.fragmentFunction ? [d newRenderPipelineStateWithDescriptor:pd error:&err] : nil;
    printf("pipeline %-12s %s\n", name.UTF8String, p ? "ok" : err ? err.localizedDescription.UTF8String : "no function");
    check(p != nil, [NSString stringWithFormat:@"pipeline %@", name]);
    return p;
}

static id<MTLComputePipelineState> compute_pipeline(id<MTLDevice> d, id<MTLLibrary> lib, NSString *fn)
{
    id<MTLFunction> f = [lib newFunctionWithName:fn];
    NSError *err = nil;
    id<MTLComputePipelineState> p = f ? [d newComputePipelineStateWithFunction:f error:&err] : nil;
    printf("pipeline %-12s %s\n", fn.UTF8String, p ? "ok" : err ? err.localizedDescription.UTF8String : "no function");
    check(p != nil, [NSString stringWithFormat:@"pipeline %@", fn]);
    return p;
}

/* ---- indirect draws ---------------------------------------------------------------------------------------------- */
/* the 64x64 target after the draws: left half red and right half green (instances 1 and 2), or all blue (instance 3) */
static void check_quads(id<MTLCommandQueue> q, id<MTLTexture> rt, int all_blue, NSString *name)
{
    id<MTLBuffer> rb = readback(q, rt, 4, name);
    if (!rb) return;
    const uint32_t *px = rb.contents;
    unsigned bad = 0;
    for (int y = 0; y < 64; y++)
        for (int x = 0; x < 64; x++) {
            if (!all_blue && (x == 31 || x == 32)) continue;   /* the seam between the halves */
            uint32_t p = px[y * 64 + x];
            int ok = all_blue ? near_rgba(p, 0, 0, 255, 255) : x < 32 ? near_rgba(p, 255, 0, 0, 255) : near_rgba(p, 0, 255, 0, 255);
            if (!ok) { if (bad < 4) printf("  %s (%d,%d) = %08x\n", name.UTF8String, x, y, p); bad++; }
        }
    printf("%-18s %u pixels wrong\n", name.UTF8String, bad);
    check(!bad, [NSString stringWithFormat:@"%@: %u pixels wrong", name, bad]);
}

static void indirect_draws(id<MTLDevice> d, id<MTLLibrary> lib, id<MTLCommandQueue> q, int gpu_args)
{
    section_begin();
    id<MTLRenderPipelineState> p = render_pipeline(d, lib, @"caps_quad_vertex", @"caps_color_fragment", MTLPixelFormatRGBA8Unorm,
                                                   MTLPixelFormatInvalid, 1, @"quads");
    id<MTLComputePipelineState> mk = gpu_args ? compute_pipeline(d, lib, @"caps_make_args") : nil;
    if (!p || (gpu_args && !mk)) { section_end(gpu_args ? "indirect-draw-gpu" : "indirect-draw"); return; }
    MTLDrawPrimitivesIndirectArguments da = { 6, 2, 0, 1 };   /* instances 1 and 2, block 0 */
    MTLDrawIndexedPrimitivesIndirectArguments ia = { 6, 1, 0, 6, 3 };   /* one instance (3), indices + baseVertex 6: block 1 */
    const uint16_t idx[6] = { 5, 4, 3, 2, 1, 0 };
    id<MTLBuffer> args = gpu_args ? [d newBufferWithLength:sizeof da options:MTLResourceStorageModePrivate]
                                  : [d newBufferWithBytes:&da length:sizeof da options:MTLResourceStorageModeShared];
    id<MTLBuffer> iargs = [d newBufferWithBytes:&ia length:sizeof ia options:MTLResourceStorageModeShared];
    id<MTLBuffer> ib = [d newBufferWithBytes:idx length:sizeof idx options:MTLResourceStorageModeShared];
    check(args && iargs && ib, @"indirect buffers");
    for (int indexed = 0; indexed < (gpu_args ? 1 : 2) && args && iargs && ib; indexed++) {
        id<MTLTexture> rt = texture(d, MTLPixelFormatRGBA8Unorm, 64, 64, 1, MTLTextureUsageRenderTarget);
        check(rt != nil, @"indirect target");
        if (!rt) break;
        id<MTLCommandBuffer> cb = [q commandBuffer];
        if (gpu_args) {
            id<MTLComputeCommandEncoder> ce = [cb computeCommandEncoder];
            [ce setComputePipelineState:mk];
            [ce setBuffer:args offset:0 atIndex:0];
            [ce dispatchThreads:MTLSizeMake(1, 1, 1) threadsPerThreadgroup:MTLSizeMake(1, 1, 1)];
            [ce endEncoding];
        }
        MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
        rp.colorAttachments[0].texture = rt; rp.colorAttachments[0].loadAction = MTLLoadActionClear;
        rp.colorAttachments[0].storeAction = MTLStoreActionStore; rp.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 1);
        id<MTLRenderCommandEncoder> e = [cb renderCommandEncoderWithDescriptor:rp];
        [e setRenderPipelineState:p];
        [e setCullMode:MTLCullModeNone];
        const uint32_t block = indexed ? 1 : 0;
        [e setVertexBytes:&block length:sizeof block atIndex:0];
        if (indexed)
            [e drawIndexedPrimitives:MTLPrimitiveTypeTriangle indexType:MTLIndexTypeUInt16 indexBuffer:ib indexBufferOffset:0
                      indirectBuffer:iargs indirectBufferOffset:0];
        else
            [e drawPrimitives:MTLPrimitiveTypeTriangle indirectBuffer:args indirectBufferOffset:0];
        [e endEncoding];
        NSString *name = gpu_args ? @"indirect-gpu" : indexed ? @"indirect-indexed" : @"indirect";
        if (commit(cb, name)) check_quads(q, rt, indexed, name);
    }
    section_end(gpu_args ? "indirect-draw-gpu" : "indirect-draw");
}

/* ---- MSAA ---------------------------------------------------------------------------------------------------------- */
static void msaa(id<MTLDevice> d, id<MTLLibrary> lib, id<MTLCommandQueue> q, NSUInteger n)
{
    char sec[16];
    snprintf(sec, sizeof sec, "msaa-%lu", (unsigned long)n);
    section_begin();
    printf("%s: the device answers supportsTextureSampleCount:%lu = %d\n", sec, (unsigned long)n, [d supportsTextureSampleCount:n]);
    id<MTLRenderPipelineState> p = render_pipeline(d, lib, @"caps_half_vertex", @"caps_white_fragment", MTLPixelFormatRGBA8Unorm,
                                                   MTLPixelFormatDepth32Float, n, @(sec));
    id<MTLTexture> ms = texture(d, MTLPixelFormatRGBA8Unorm, 64, 64, n, MTLTextureUsageRenderTarget);
    id<MTLTexture> dms = texture(d, MTLPixelFormatDepth32Float, 64, 64, n, MTLTextureUsageRenderTarget);
    id<MTLTexture> rs = texture(d, MTLPixelFormatRGBA8Unorm, 64, 64, 1, MTLTextureUsageRenderTarget);
    check(ms && dms && rs, [NSString stringWithFormat:@"%s targets (%d %d %d)", sec, ms != nil, dms != nil, rs != nil]);
    MTLDepthStencilDescriptor *dsd = [MTLDepthStencilDescriptor new];
    dsd.depthCompareFunction = MTLCompareFunctionLess; dsd.depthWriteEnabled = YES;
    id<MTLDepthStencilState> less = [d newDepthStencilStateWithDescriptor:dsd];
    if (p && ms && dms && rs && less) {
        MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
        rp.colorAttachments[0].texture = ms; rp.colorAttachments[0].resolveTexture = rs;
        rp.colorAttachments[0].loadAction = MTLLoadActionClear; rp.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 1);
        rp.colorAttachments[0].storeAction = MTLStoreActionMultisampleResolve;
        rp.depthAttachment.texture = dms; rp.depthAttachment.loadAction = MTLLoadActionClear; rp.depthAttachment.clearDepth = 1;
        rp.depthAttachment.storeAction = MTLStoreActionDontCare;
        id<MTLCommandBuffer> cb = [q commandBuffer];
        id<MTLRenderCommandEncoder> e = [cb renderCommandEncoderWithDescriptor:rp];
        [e setRenderPipelineState:p];
        [e setDepthStencilState:less];
        [e setCullMode:MTLCullModeNone];
        [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [e endEncoding];
        id<MTLBuffer> rb = commit(cb, @(sec)) ? readback(q, rs, 4, @(sec)) : nil;
        if (rb) {
            const uint32_t *px = rb.contents;
            unsigned bad = 0, partial = 0, interior = 0;
            for (int y = 0; y < 64; y++)
                for (int x = 0; x < 64; x++) {
                    float cx = (x + 0.5f) / 32 - 1, cy = 1 - (y + 0.5f) / 32, s = cx + cy;   /* inside: s < 0 */
                    uint32_t v = px[y * 64 + x];
                    unsigned r = v & 255;
                    if (fabsf(s) > 2.5f / 32) {   /* more than ~1.8 pixels from the diagonal: fully in or out */
                        interior++;
                        int ok = s < 0 ? near_rgba(v, 255, 255, 255, 255) : near_rgba(v, 0, 0, 0, 255);
                        if (!ok) { if (bad < 4) printf("  %s (%d,%d) = %08x\n", sec, x, y, v); bad++; }
                        continue;
                    }
                    /* an edge pixel: coverage k/n of n samples, the same in r, g and b */
                    double k = r * (double)n / 255.0;
                    int ok = fabs(k - round(k)) * 255.0 / (double)n <= 2.5 && (v >> 8 & 255) == r && (v >> 16 & 255) == r;
                    if (!ok) { if (bad < 4) printf("  %s edge (%d,%d) = %08x, not k/%lu\n", sec, x, y, v, (unsigned long)n); bad++; }
                    if (r > 8 && r < 247) partial++;
                }
            printf("%-18s %u wrong, %u interior, %u partially covered edge pixels\n", sec, bad, interior, partial);
            check(!bad && interior > 3000, [NSString stringWithFormat:@"%s: %u pixels wrong", sec, bad]);
            /* the edge runs along x - y = const, and Metal's two standard sample positions (0.75, 0.75) and (0.25, 0.25) share x - y:
             * both samples of a pixel are always on the same side, so 2x shows no partial coverage here (tanda K1 15-dic) */
            if (n != 2) check(partial >= 16, [NSString stringWithFormat:@"%s: only %u edge pixels partially covered (not multisampled)", sec, partial]);
        }
    }
    section_end(sec);
}

/* ---- read-write textures ------------------------------------------------------------------------------------------ */
enum kind { KF, KU, KI };
struct rwfmt { MTLPixelFormat pf; const char *name; enum kind kind; int comps, bits, unorm; };

/* IEEE half by hand (no __fp16 on every x86_64 toolchain): normal and zero values, round to nearest even */
static uint16_t to_half(float f)
{
    uint32_t x; memcpy(&x, &f, 4);
    uint32_t sign = x >> 16 & 0x8000, e = x >> 23 & 255, m = x & 0x7fffff;
    if (e < 113) return (uint16_t)sign;   /* below the smallest normal half: zero (the probe's values never are) */
    if (e > 142) return (uint16_t)(sign | 0x7c00);
    uint32_t h = (e - 112) << 10 | m >> 13, rest = m & 0x1fff;
    if (rest > 0x1000 || (rest == 0x1000 && (h & 1))) h++;
    return (uint16_t)(sign | h);
}
static float from_half(uint16_t u)
{
    uint32_t sign = (uint32_t)(u & 0x8000) << 16, e = u >> 10 & 31, m = u & 1023, x;
    if (!e) x = sign;   /* zero (subnormals are not used) */
    else if (e == 31) x = sign | 0x7f800000 | m << 13;
    else x = sign | (e + 112) << 23 | m << 13;
    float f; memcpy(&f, &x, 4); return f;
}

/* texel i, component c: the input value (as double) */
static double input(const struct rwfmt *f, unsigned i, int c)
{
    unsigned j = i * 4 + (unsigned)c;
    if (f->kind == KF) return (double)(j % 17) / 16.0;
    if (f->kind == KU) return (double)(j % 61);
    return (double)((int)(j % 31) - 15);
}
static double expected(const struct rwfmt *f, double v)
{
    return f->kind == KF ? v * 0.5 + 0.25 : f->kind == KU ? v * 3 + 1 : v * -2 + 1;
}
/* the value as the format stores it (unorm8 rounds, half rounds) */
static void store(const struct rwfmt *f, uint8_t *p, double v)
{
    switch (f->bits) {
    case 8:
        if (f->unorm) *p = (uint8_t)lround(fmin(fmax(v, 0), 1) * 255);
        else if (f->kind == KU) *p = (uint8_t)v;
        else *(int8_t *)p = (int8_t)v;
        break;
    case 16:
        if (f->kind == KF) { uint16_t h = to_half((float)v); memcpy(p, &h, 2); }
        else if (f->kind == KU) { uint16_t u = (uint16_t)v; memcpy(p, &u, 2); }
        else { int16_t s = (int16_t)v; memcpy(p, &s, 2); }
        break;
    default:
        if (f->kind == KF) { float x = (float)v; memcpy(p, &x, 4); }
        else if (f->kind == KU) { uint32_t u = (uint32_t)v; memcpy(p, &u, 4); }
        else { int32_t s = (int32_t)v; memcpy(p, &s, 4); }
    }
}
static double load(const struct rwfmt *f, const uint8_t *p)
{
    switch (f->bits) {
    case 8: return f->unorm ? *p / 255.0 : f->kind == KU ? (double)*p : (double)*(const int8_t *)p;
    case 16: {
        uint16_t u; memcpy(&u, p, 2);
        return f->kind == KF ? (double)from_half(u) : f->kind == KU ? (double)u : (double)(int16_t)u;
    }
    default: {
        uint32_t u; memcpy(&u, p, 4);
        if (f->kind == KF) { float x; memcpy(&x, &u, 4); return x; }
        return f->kind == KU ? (double)u : (double)(int32_t)u;
    }
    }
}

/* one format in a kernel (or, for fragment, R32Float in a fragment function): 32x32 texels, every one compared */
static void rw_format(id<MTLDevice> d, id<MTLLibrary> lib, id<MTLCommandQueue> q, const struct rwfmt *f, int fragment,
                      id<MTLComputePipelineState> kf, id<MTLComputePipelineState> ku, id<MTLComputePipelineState> ki,
                      id<MTLRenderPipelineState> frag)
{
    const unsigned W = 32, H = 32, bpp = (unsigned)(f->comps * f->bits / 8);
    NSString *name = [NSString stringWithFormat:@"rw %s%s", f->name, fragment ? " (fragment)" : ""];
    id<MTLTexture> t = texture(d, f->pf, W, H, 1, MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite);
    check(t != nil, [NSString stringWithFormat:@"%@ texture", name]);
    if (!t) return;
    uint8_t *in = calloc(W * H, bpp);
    for (unsigned i = 0; i < W * H; i++)
        for (int c = 0; c < f->comps; c++) store(f, in + i * bpp + c * (f->bits / 8), input(f, i, c));
    int up = upload(q, t, in, bpp, name);
    if (up) {
        id<MTLCommandBuffer> cb = [q commandBuffer];
        if (fragment) {
            id<MTLTexture> rt = texture(d, MTLPixelFormatRGBA8Unorm, W, H, 1, MTLTextureUsageRenderTarget);
            MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
            rp.colorAttachments[0].texture = rt; rp.colorAttachments[0].loadAction = MTLLoadActionClear;
            rp.colorAttachments[0].storeAction = MTLStoreActionDontCare;
            id<MTLRenderCommandEncoder> e = [cb renderCommandEncoderWithDescriptor:rp];
            [e setRenderPipelineState:frag];
            [e setCullMode:MTLCullModeNone];
            [e setFragmentTexture:t atIndex:0];
            [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
            [e endEncoding];
        } else {
            id<MTLComputeCommandEncoder> e = [cb computeCommandEncoder];
            [e setComputePipelineState:f->kind == KF ? kf : f->kind == KU ? ku : ki];
            [e setTexture:t atIndex:0];
            [e dispatchThreads:MTLSizeMake(W, H, 1) threadsPerThreadgroup:MTLSizeMake(8, 8, 1)];
            [e endEncoding];
        }
        id<MTLBuffer> rb = commit(cb, name) ? readback(q, t, bpp, name) : nil;
        if (rb) {
            const uint8_t *out = rb.contents;
            unsigned bad = 0;
            double tol = f->kind != KF ? 0 : f->unorm ? 1.5 / 255 : f->bits == 16 ? 1e-3 : 1e-6;
            for (unsigned i = 0; i < W * H; i++)
                for (int c = 0; c < f->comps; c++) {
                    /* the expected value from what the texture really held (the stored input), stored as the format does */
                    uint8_t want[4];
                    double v = load(f, in + i * bpp + c * (f->bits / 8));
                    store(f, want, expected(f, v));
                    double got = load(f, out + i * bpp + c * (f->bits / 8)), w = load(f, want);
                    if (fabs(got - w) > tol) {
                        if (bad < 4) printf("  %s texel %u comp %d = %g, want %g\n", name.UTF8String, i, c, got, w);
                        bad++;
                    }
                }
            printf("%-18s %u wrong of %u\n", name.UTF8String, bad, W * H * f->comps);
            check(!bad, [NSString stringWithFormat:@"%@: %u values wrong", name, bad]);
        }
    }
    free(in);
}

static void read_write(id<MTLDevice> d, id<MTLLibrary> lib, id<MTLCommandQueue> q, int tier)
{
    static const struct rwfmt tier1[] = {
        { MTLPixelFormatR32Float, "R32Float", KF, 1, 32, 0 }, { MTLPixelFormatR32Uint, "R32Uint", KU, 1, 32, 0 },
        { MTLPixelFormatR32Sint, "R32Sint", KI, 1, 32, 0 } };
    static const struct rwfmt tier2[] = {
        { MTLPixelFormatRGBA32Float, "RGBA32Float", KF, 4, 32, 0 }, { MTLPixelFormatRGBA32Uint, "RGBA32Uint", KU, 4, 32, 0 },
        { MTLPixelFormatRGBA32Sint, "RGBA32Sint", KI, 4, 32, 0 }, { MTLPixelFormatRGBA16Float, "RGBA16Float", KF, 4, 16, 0 },
        { MTLPixelFormatRGBA16Uint, "RGBA16Uint", KU, 4, 16, 0 }, { MTLPixelFormatRGBA16Sint, "RGBA16Sint", KI, 4, 16, 0 },
        { MTLPixelFormatRGBA8Unorm, "RGBA8Unorm", KF, 4, 8, 1 }, { MTLPixelFormatRGBA8Uint, "RGBA8Uint", KU, 4, 8, 0 },
        { MTLPixelFormatRGBA8Sint, "RGBA8Sint", KI, 4, 8, 0 }, { MTLPixelFormatR16Float, "R16Float", KF, 1, 16, 0 },
        { MTLPixelFormatR16Uint, "R16Uint", KU, 1, 16, 0 }, { MTLPixelFormatR16Sint, "R16Sint", KI, 1, 16, 0 },
        { MTLPixelFormatR8Unorm, "R8Unorm", KF, 1, 8, 1 }, { MTLPixelFormatR8Uint, "R8Uint", KU, 1, 8, 0 },
        { MTLPixelFormatR8Sint, "R8Sint", KI, 1, 8, 0 } };
    section_begin();
    printf("rw%d: the device answers readWriteTextureSupport = %ld\n", tier, (long)d.readWriteTextureSupport);
    id<MTLComputePipelineState> kf = compute_pipeline(d, lib, @"caps_rw_float"), ku = compute_pipeline(d, lib, @"caps_rw_uint"),
                                ki = compute_pipeline(d, lib, @"caps_rw_int");
    id<MTLRenderPipelineState> frag = tier == 1 ? render_pipeline(d, lib, @"caps_full_vertex", @"caps_rw_fragment", MTLPixelFormatRGBA8Unorm,
                                                                  MTLPixelFormatInvalid, 1, @"rw-fragment") : nil;
    if (kf && ku && ki) {
        const struct rwfmt *fs = tier == 1 ? tier1 : tier2;
        size_t nf = tier == 1 ? sizeof tier1 / sizeof tier1[0] : sizeof tier2 / sizeof tier2[0];
        for (size_t i = 0; i < nf; i++) rw_format(d, lib, q, &fs[i], 0, kf, ku, ki, nil);
        if (tier == 1 && frag) rw_format(d, lib, q, &tier1[0], 1, kf, ku, ki, frag);
    }
    section_end(tier == 1 ? "rw1" : "rw2");
}

int main(int argc, char **argv)
{
    @autoreleasepool {
        setvbuf(stdout, NULL, _IOLBF, 0);
        if (argc < 3) { fprintf(stderr, "usage: %s NVGMetal.bundle nvgmetal_caps.metallib [service]\n", argv[0]); return 2; }
        const char *svc_name = argc > 3 ? argv[3] : "NVGAccelerator";
        NSBundle *bundle = [NSBundle bundleWithPath:@(argv[1])];
        NSError *err = nil;
        if (!bundle || ![bundle loadAndReturnError:&err]) { printf("NVGMETAL_CAPS FAIL bundle: %s\n", err.localizedDescription.UTF8String); return 1; }
        Class cls = bundle.principalClass;
        io_service_t svc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching(svc_name));
        if (!svc) { printf("NVGMETAL_CAPS FAIL no %s service\n", svc_name); return 1; }
        id<MTLDevice> d = [[cls alloc] performSelector:@selector(initWithAcceleratorPort:) withObject:(__bridge id)(void *)(uintptr_t)svc];
        IOObjectRelease(svc);
        if (!d) { printf("NVGMETAL_CAPS FAIL NVGMTLDevice refused (see the NVGMetal lines of the log)\n"); return 1; }
        printf("device %s on %s\n", d.name.UTF8String, svc_name);

        /* answers: printed, not judged (the claims decide them; the log's "NVGMetal: caps" lines give the reasons) */
        const struct { MTLGPUFamily f; const char *n; } fam[] = {
            { MTLGPUFamilyCommon1, "Common1" }, { MTLGPUFamilyCommon2, "Common2" }, { MTLGPUFamilyCommon3, "Common3" },
            { MTLGPUFamilyMac2, "Mac2" }, { MTLGPUFamilyMetal3, "Metal3" }, { MTLGPUFamilyApple7, "Apple7" } };
        printf("answers:");
        for (size_t i = 0; i < sizeof fam / sizeof fam[0]; i++) printf(" %s=%d", fam[i].n, [d supportsFamily:fam[i].f]);
        printf(" argbuf=%ld rw=%ld bc=%d msaa2/4/8=%d/%d/%d maxBufferLength=%lu\n", (long)d.argumentBuffersSupport,
               (long)d.readWriteTextureSupport, d.supportsBCTextureCompression, [d supportsTextureSampleCount:2],
               [d supportsTextureSampleCount:4], [d supportsTextureSampleCount:8], (unsigned long)d.maxBufferLength);

        id<MTLLibrary> lib = [d newLibraryWithURL:[NSURL fileURLWithPath:@(argv[2])] error:&err];
        if (!lib) { printf("NVGMETAL_CAPS FAIL library: %s\n", err.localizedDescription.UTF8String); return 1; }
        id<MTLCommandQueue> q = [d newCommandQueue];
        if (!q) { printf("NVGMETAL_CAPS FAIL no command queue\n"); return 1; }

        indirect_draws(d, lib, q, 0);
        indirect_draws(d, lib, q, 1);
        msaa(d, lib, q, 2);
        msaa(d, lib, q, 4);
        msaa(d, lib, q, 8);
        read_write(d, lib, q, 1);
        read_write(d, lib, q, 2);
        printf("NVGMETAL_CAPS %s %d/%d\n", failed ? "FAIL" : "PASS", checks - failed, checks);
        return failed ? 1 : 0;
    }
}
