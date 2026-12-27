/* SPDX-License-Identifier: GPL-3.0-only */
/* nvgmetal_composite BUNDLE METALLIB [SERVICE]: what Core Animation's compositor asks of NVGMetal's render encoder, on
 * the GPU, through public Metal calls only. Loads NVGMetal.bundle by path (nothing installed), makes NVGMTLDevice on the
 * accelerator service SERVICE (default NVGAccelerator) and draws with nvgmetal_composite.metal into 64x64 targets of the
 * three formats WindowServer composes to (BGRA8Unorm, RGBA16Float, BGR10A2Unorm), each once on an IOSurface
 * (newTextureWithDescriptor:iosurface:plane:, as CAMetalLayer's drawables) and once as a Private texture, every pixel
 * read back and compared with the CPU's result for premultiplied colors:
 *   load       Clear stored; Load + source-over on the left half (scissor); DontCare + copy over everything
 *   modes      copy, source-over, plus, multiply, screen (Core Animation's blend factors), a 12-pixel column each, a
 *              scissor per draw, over a cleared destination
 *   cells      64 scissor cells of 8x8 and 64 viewport cells (a half quad), a color per draw (setFragmentBytes)
 *   many       1024 draws of 2x2 pixels in one pass, two pipelines alternating, a scissor and a color per draw; prints
 *              the CPU time to encode them (setRenderPipelineState + setVertexBytes + setFragmentBytes +
 *              setScissorRect + draw) and to commit
 *   lock       (IOSurface targets) after many, an IOSurface lock reads the same bytes the GPU copy did
 *   store      Load + store DontCare: the command buffer completes (it draws over the target, so it comes after lock)
 *   layers     BGRA8 IOSurface target: 256 layers of 4x4 pixels, each a texture (two alternating, setFragmentTexture per
 *              draw) sampled times an opacity (setFragmentBytes) and blended source-over; prints the encode time per draw
 * Last line: NVGMETAL_COMPOSITE PASS n/n, or FAIL with what failed. GPU work: run only in a GPU window. */
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <IOKit/IOKitLib.h>
#import <IOSurface/IOSurfaceRef.h>
#include <math.h>

enum { W = 64, H = 64 };
static int checks, failed, misses;
static void check(int ok, NSString *what)
{
    checks++;
    if (!ok) { failed++; printf("FAIL %s\n", what.UTF8String); }
}
static double now_ms(void) { return CFAbsoluteTimeGetCurrent() * 1e3; }

struct cfmt { MTLPixelFormat f; uint32_t fourcc, bpp; float tol; const char *name; };
static const struct cfmt CF[3] = {
    { MTLPixelFormatBGRA8Unorm, 'BGRA', 4, 1.5f / 255, "BGRA8Unorm" },
    { MTLPixelFormatRGBA16Float, 'RGhA', 8, 0.002f, "RGBA16Float" },
    { MTLPixelFormatBGR10A2Unorm, 'l10r', 4, 1.5f / 1023, "BGR10A2Unorm" } };

/* Core Animation's blend modes on premultiplied colors: (source factor, destination factor) */
struct camode { const char *name; MTLBlendFactor sf, df; };
static const struct camode CAMODE[5] = {
    { "copy", MTLBlendFactorOne, MTLBlendFactorZero },
    { "source-over", MTLBlendFactorOne, MTLBlendFactorOneMinusSourceAlpha },
    { "plus", MTLBlendFactorOne, MTLBlendFactorOne },
    { "multiply", MTLBlendFactorDestinationColor, MTLBlendFactorOneMinusSourceAlpha },   /* opaque destination */
    { "screen", MTLBlendFactorOne, MTLBlendFactorOneMinusSourceColor } };
static float factor(MTLBlendFactor f, const float *s, const float *d, int k)
{
    switch (f) {
    case MTLBlendFactorZero: return 0;
    case MTLBlendFactorOne: return 1;
    case MTLBlendFactorOneMinusSourceColor: return 1 - s[k];
    case MTLBlendFactorOneMinusSourceAlpha: return 1 - s[3];
    case MTLBlendFactorDestinationColor: return d[k];
    default: return NAN;
    }
}
static void blend_cpu(const struct camode *m, const float *s, const float *d, float *o)
{
    for (int k = 0; k < 4; k++) o[k] = s[k] * factor(m->sf, s, d, k) + d[k] * factor(m->df, s, d, k);
}

static float half_to_float(uint16_t h)
{
    uint32_t s = (uint32_t)(h >> 15) << 31, e = h >> 10 & 31, m = h & 1023, f;
    if (e == 0) { float v = ldexpf((float)m, -24); return s ? -v : v; }
    if (e == 31) f = s | 0x7f800000u | m << 13;
    else f = s | (e + 112) << 23 | m << 13;
    float v; memcpy(&v, &f, 4); return v;
}

/* the target's pixels (GPU copy to a shared buffer), as floats in RGBA order; the raw bytes in *raw */
static float PX[W * H][4];
static int readback(id<MTLCommandQueue> q, id<MTLTexture> t, const struct cfmt *f, NSString *name, NSData **raw)
{
    const NSUInteger row = W * f->bpp;
    id<MTLBuffer> b = [q.device newBufferWithLength:row * H options:MTLResourceStorageModeShared];
    memset(b.contents, 0xee, row * H);
    id<MTLCommandBuffer> cb = [q commandBuffer];
    id<MTLBlitCommandEncoder> e = [cb blitCommandEncoder];
    [e copyFromTexture:t sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(W, H, 1)
              toBuffer:b destinationOffset:0 destinationBytesPerRow:row destinationBytesPerImage:row * H];
    [e endEncoding];
    [cb commit];
    [cb waitUntilCompleted];
    int ok = cb.status == MTLCommandBufferStatusCompleted;
    check(ok, [NSString stringWithFormat:@"%@ readback: status %ld %@", name, (long)cb.status, cb.error ? cb.error.localizedDescription : @""]);
    if (!ok) return 0;
    const uint8_t *p = b.contents;
    for (int i = 0; i < W * H; i++) {
        if (f->f == MTLPixelFormatBGRA8Unorm) {
            const uint8_t *s = p + i * 4;
            PX[i][0] = s[2] / 255.f; PX[i][1] = s[1] / 255.f; PX[i][2] = s[0] / 255.f; PX[i][3] = s[3] / 255.f;
        } else if (f->f == MTLPixelFormatRGBA16Float) {
            uint16_t h[4]; memcpy(h, p + i * 8, 8);
            for (int k = 0; k < 4; k++) PX[i][k] = half_to_float(h[k]);
        } else {   /* BGR10A2: blue in the low bits, 2 bits of alpha on top */
            uint32_t v; memcpy(&v, p + i * 4, 4);
            PX[i][0] = (v >> 20 & 1023) / 1023.f; PX[i][1] = (v >> 10 & 1023) / 1023.f; PX[i][2] = (v & 1023) / 1023.f; PX[i][3] = (v >> 30) / 3.f;
        }
    }
    if (raw) *raw = [NSData dataWithBytes:p length:row * H];
    return 1;
}
/* what the format holds of want: unorm targets clamp and round (BGR10A2's alpha has 2 bits), float ones do neither */
static void quantize(const struct cfmt *f, const float *want, float *q)
{
    for (int k = 0; k < 4; k++) {
        float steps = f->f == MTLPixelFormatBGR10A2Unorm ? (k == 3 ? 3.f : 1023.f) : f->f == MTLPixelFormatBGRA8Unorm ? 255.f : 0;
        float v = steps && want[k] > 1 ? 1 : steps && want[k] < 0 ? 0 : want[k];
        q[k] = steps ? roundf(v * steps) / steps : v;
    }
}
/* the rounded value, or the other neighbour step: Vulkan and Metal round to nearest but allow either of the two (15th K1:
 * the RTX 5050 stores BGR10A2's 2-bit alpha 0.5 as 1/3, lavapipe as 2/3) */
static int px_ok(const struct cfmt *f, int x, int y, const float *want)
{
    const float *g = PX[y * W + x];
    float q[4];
    quantize(f, want, q);
    for (int k = 0; k < 4; k++) {
        float steps = f->f == MTLPixelFormatBGR10A2Unorm ? (k == 3 ? 3.f : 1023.f) : f->f == MTLPixelFormatBGRA8Unorm ? 255.f : 0;
        float v = steps && want[k] > 1 ? 1 : steps && want[k] < 0 ? 0 : want[k];
        if (fabsf(g[k] - q[k]) <= f->tol) continue;
        if (steps && (fabsf(g[k] - floorf(v * steps) / steps) <= f->tol || fabsf(g[k] - ceilf(v * steps) / steps) <= f->tol)) continue;
        return 0;
    }
    return 1;
}
static void cpx(const struct cfmt *f, NSString *where, int x, int y, const float *want, const char *what)
{
    checks++;
    if (px_ok(f, x, y, want)) return;
    failed++;
    if (misses++ < 8) {
        const float *g = PX[y * W + x];
        printf("FAIL %s %s (%d,%d) = %.4f %.4f %.4f %.4f, want %.4f %.4f %.4f %.4f\n", where.UTF8String, what, x, y,
               g[0], g[1], g[2], g[3], want[0], want[1], want[2], want[3]);
    }
}

static int commit(id<MTLCommandBuffer> cb, NSString *name)
{
    double t0 = now_ms();
    [cb commit];
    [cb waitUntilCompleted];
    int ok = cb.status == MTLCommandBufferStatusCompleted;
    if (!ok || cb.error) printf("%-28s status %ld %.3f ms%s%s\n", name.UTF8String, (long)cb.status, now_ms() - t0,
                                cb.error ? " error: " : "", cb.error ? cb.error.localizedDescription.UTF8String : "");
    check(ok, [NSString stringWithFormat:@"%@: command buffer status %ld", name, (long)cb.status]);
    return ok;
}

static MTLRenderPassDescriptor *pass(id<MTLTexture> t, MTLLoadAction l, MTLStoreAction s, const float *clear)
{
    MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
    rp.colorAttachments[0].texture = t; rp.colorAttachments[0].loadAction = l; rp.colorAttachments[0].storeAction = s;
    if (clear) rp.colorAttachments[0].clearColor = MTLClearColorMake(clear[0], clear[1], clear[2], clear[3]);
    return rp;
}

static id<MTLRenderPipelineState> pipeline(id<MTLDevice> d, id<MTLFunction> vf, id<MTLFunction> ff, MTLPixelFormat pf, const struct camode *m,
                                           const char *fmt)
{
    MTLRenderPipelineDescriptor *pd = [MTLRenderPipelineDescriptor new];
    pd.vertexFunction = vf; pd.fragmentFunction = ff;
    pd.colorAttachments[0].pixelFormat = pf;
    pd.colorAttachments[0].blendingEnabled = m->sf != MTLBlendFactorOne || m->df != MTLBlendFactorZero;
    pd.colorAttachments[0].sourceRGBBlendFactor = pd.colorAttachments[0].sourceAlphaBlendFactor = m->sf;
    pd.colorAttachments[0].destinationRGBBlendFactor = pd.colorAttachments[0].destinationAlphaBlendFactor = m->df;
    NSError *err = nil;
    double t0 = now_ms();
    id<MTLRenderPipelineState> p = [d newRenderPipelineStateWithDescriptor:pd error:&err];
    printf("pipeline %-12s %-11s %-12s %s %.1f ms\n", ff.name.UTF8String, m->name, fmt, p ? "ok" : err.localizedDescription.UTF8String, now_ms() - t0);
    check(p != nil, [NSString stringWithFormat:@"pipeline %@ %s %s", ff.name, m->name, fmt]);
    return p;
}

static id<MTLTexture> make_target(id<MTLDevice> d, const struct cfmt *f, int surface, IOSurfaceRef *out)
{
    MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:f->f width:W height:H mipmapped:NO];
    td.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
    if (!surface) { td.storageMode = MTLStorageModePrivate; return [d newTextureWithDescriptor:td]; }
    NSDictionary *p = @{ (id)kIOSurfaceWidth: @(W), (id)kIOSurfaceHeight: @(H), (id)kIOSurfaceBytesPerElement: @(f->bpp),
                         (id)kIOSurfacePixelFormat: @(f->fourcc),
                         (id)kIOSurfaceBytesPerRow: @(IOSurfaceAlignProperty(kIOSurfaceBytesPerRow, (size_t)W * f->bpp)) };
    IOSurfaceRef s = IOSurfaceCreate((__bridge CFDictionaryRef)p);
    check(s != NULL, [NSString stringWithFormat:@"IOSurfaceCreate %s", f->name]);
    if (!s) return nil;
    td.storageMode = MTLStorageModeManaged;
    id<MTLTexture> t = [d newTextureWithDescriptor:td iosurface:s plane:0];
    *out = s;
    return t;
}

/* the quad: clip position xy and texture coordinates, six vertices; placed by xf (scale xy, offset zw) */
static const float QUAD[6][4] = { { -1, -1, 0, 1 }, { 1, -1, 1, 1 }, { 1, 1, 1, 0 }, { -1, -1, 0, 1 }, { 1, 1, 1, 0 }, { -1, 1, 0, 0 } };
static const float XF_FULL[4] = { 1, 1, 0, 0 }, XF_HALF[4] = { 0.5f, 0.5f, 0, 0 };

static void target_sections(id<MTLDevice> d, id<MTLCommandQueue> q, id<MTLFunction> vf, id<MTLFunction> fc, id<MTLBuffer> quad,
                            const struct cfmt *f, int surface)
{
    NSString *where = [NSString stringWithFormat:@"%s-%s", f->name, surface ? "surface" : "private"];
    IOSurfaceRef s = NULL;
    id<MTLTexture> rt = make_target(d, f, surface, &s);
    check(rt != nil, [NSString stringWithFormat:@"%@: target texture%s", where, surface ? " (newTextureWithDescriptor:iosurface:plane:, see the NVGMetal log)" : ""]);
    if (!rt) { if (s) CFRelease(s); return; }
    id<MTLRenderPipelineState> pm[5];
    for (int m = 0; m < 5; m++) if (!(pm[m] = pipeline(d, vf, fc, f->f, &CAMODE[m], f->name))) { if (s) CFRelease(s); return; }
    const float DST[4] = { 0.2f, 0.4f, 0.6f, 1 }, SRC[4] = { 0.5f, 0.25f, 0, 0.5f }, GREEN[4] = { 0, 1, 0, 1 }, BLACK[4] = { 0, 0, 0, 1 };
    int fails = failed;

    /* load: Clear stored; Load + source-over on the left half; then DontCare + copy over everything */
    misses = 0;
    id<MTLCommandBuffer> cb = [q commandBuffer];
    id<MTLRenderCommandEncoder> e = [cb renderCommandEncoderWithDescriptor:pass(rt, MTLLoadActionClear, MTLStoreActionStore, DST)];
    [e endEncoding];
    e = [cb renderCommandEncoderWithDescriptor:pass(rt, MTLLoadActionLoad, MTLStoreActionStore, NULL)];
    [e setRenderPipelineState:pm[1]];
    [e setVertexBuffer:quad offset:0 atIndex:0];
    [e setVertexBytes:XF_FULL length:16 atIndex:1];
    [e setFragmentBytes:SRC length:16 atIndex:0];
    [e setScissorRect:(MTLScissorRect){ 0, 0, W / 2, H }];
    [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6];
    [e endEncoding];
    NSString *name = [where stringByAppendingString:@" load"];
    if (commit(cb, name) && readback(q, rt, f, name, NULL)) {
        float over[4]; blend_cpu(&CAMODE[1], SRC, DST, over);
        cpx(f, name, 8, 8, over, "Load + source-over"); cpx(f, name, 31, 60, over, "Load + source-over");
        cpx(f, name, 40, 8, DST, "Clear (outside the scissor)"); cpx(f, name, 63, 63, DST, "Clear (outside the scissor)");
    }
    cb = [q commandBuffer];
    e = [cb renderCommandEncoderWithDescriptor:pass(rt, MTLLoadActionDontCare, MTLStoreActionStore, NULL)];
    [e setRenderPipelineState:pm[0]];
    [e setVertexBuffer:quad offset:0 atIndex:0];
    [e setVertexBytes:XF_FULL length:16 atIndex:1];
    [e setFragmentBytes:GREEN length:16 atIndex:0];
    [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6];
    [e endEncoding];
    if (commit(cb, name) && readback(q, rt, f, name, NULL)) {
        cpx(f, name, 0, 0, GREEN, "DontCare + copy"); cpx(f, name, 63, 63, GREEN, "DontCare + copy"); cpx(f, name, 32, 20, GREEN, "DontCare + copy");
    }
    printf("%-28s %s\n", name.UTF8String, misses ? "FAIL" : "ok");

    /* modes: a column of 12 pixels each, a scissor per draw */
    misses = 0;
    name = [where stringByAppendingString:@" modes"];
    cb = [q commandBuffer];
    e = [cb renderCommandEncoderWithDescriptor:pass(rt, MTLLoadActionClear, MTLStoreActionStore, DST)];
    [e setVertexBuffer:quad offset:0 atIndex:0];
    [e setVertexBytes:XF_FULL length:16 atIndex:1];
    [e setFragmentBytes:SRC length:16 atIndex:0];
    for (int m = 0; m < 5; m++) {
        [e setRenderPipelineState:pm[m]];
        [e setScissorRect:(MTLScissorRect){ (NSUInteger)(12 * m), 0, 12, H }];
        [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6];
    }
    [e endEncoding];
    if (commit(cb, name) && readback(q, rt, f, name, NULL)) {
        for (int m = 0; m < 5; m++) {
            float want[4]; blend_cpu(&CAMODE[m], SRC, DST, want);
            cpx(f, name, 12 * m + 6, 32, want, CAMODE[m].name);
            float q4[4]; quantize(f, want, q4);
            const float *g = PX[32 * W + 12 * m + 6];
            printf("  %-12s %.4f %.4f %.4f %.4f (want %.4f %.4f %.4f %.4f)\n", CAMODE[m].name, g[0], g[1], g[2], g[3], q4[0], q4[1], q4[2], q4[3]);
        }
        cpx(f, name, 62, 32, DST, "outside every scissor");
    }
    printf("%-28s %s\n", name.UTF8String, misses ? "FAIL" : "ok");

    /* cells: scissor per draw, then viewport per draw with a half quad (each cell's inner 4x4) */
    misses = 0;
    name = [where stringByAppendingString:@" cells"];
    float cell[64][4], inner[64][4];
    cb = [q commandBuffer];
    e = [cb renderCommandEncoderWithDescriptor:pass(rt, MTLLoadActionClear, MTLStoreActionStore, BLACK)];
    [e setRenderPipelineState:pm[0]];
    [e setVertexBuffer:quad offset:0 atIndex:0];
    [e setVertexBytes:XF_FULL length:16 atIndex:1];
    for (int i = 0; i < 64; i++) {
        cell[i][0] = (float)(i % 8) / 7; cell[i][1] = (float)(i / 8) / 7; cell[i][2] = 0.5f; cell[i][3] = 1;
        inner[i][0] = 1 - cell[i][0]; inner[i][1] = 1 - cell[i][1]; inner[i][2] = 1; inner[i][3] = 1;
        [e setScissorRect:(MTLScissorRect){ (NSUInteger)(i % 8) * 8, (NSUInteger)(i / 8) * 8, 8, 8 }];
        [e setFragmentBytes:cell[i] length:16 atIndex:0];
        [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6];
    }
    [e setScissorRect:(MTLScissorRect){ 0, 0, W, H }];
    [e setVertexBytes:XF_HALF length:16 atIndex:1];
    for (int i = 0; i < 64; i++) {
        [e setViewport:(MTLViewport){ (i % 8) * 8, (i / 8) * 8, 8, 8, 0, 1 }];
        [e setFragmentBytes:inner[i] length:16 atIndex:0];
        [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6];
    }
    [e endEncoding];
    if (commit(cb, name) && readback(q, rt, f, name, NULL)) {
        for (int i = 0; i < 64; i++) {
            int x0 = (i % 8) * 8, y0 = (i / 8) * 8;   /* Metal's viewport and scissor origin: the top left */
            cpx(f, name, x0, y0, cell[i], "scissor cell"); cpx(f, name, x0 + 7, y0 + 7, cell[i], "scissor cell");
            cpx(f, name, x0 + 3, y0 + 3, inner[i], "viewport cell"); cpx(f, name, x0 + 4, y0 + 4, inner[i], "viewport cell");
        }
    }
    printf("%-28s %s\n", name.UTF8String, misses ? "FAIL" : "ok");

    /* many: 1024 draws of 2x2 pixels, the encode timed */
    name = [where stringByAppendingString:@" many"];
    cb = [q commandBuffer];
    double t0 = now_ms();
    e = [cb renderCommandEncoderWithDescriptor:pass(rt, MTLLoadActionDontCare, MTLStoreActionStore, NULL)];
    [e setVertexBuffer:quad offset:0 atIndex:0];
    for (int i = 0; i < 1024; i++) {
        [e setRenderPipelineState:pm[i & 1]];   /* copy, source-over with alpha 1: the same result */
        [e setVertexBytes:XF_FULL length:16 atIndex:1];
        const float t4[4] = { (float)(i % 32) / 31, (float)(i / 32) / 31, (float)(i & 7) / 7, 1 };
        [e setFragmentBytes:t4 length:16 atIndex:0];
        [e setScissorRect:(MTLScissorRect){ (NSUInteger)(i % 32) * 2, (NSUInteger)(i / 32) * 2, 2, 2 }];
        [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6];
    }
    [e endEncoding];
    double enc = now_ms() - t0;
    t0 = now_ms();
    NSData *raw = nil;
    unsigned bad = 0;
    if (commit(cb, name) && readback(q, rt, f, name, &raw)) {
        for (int i = 0; i < 1024; i++) {
            const float t4[4] = { (float)(i % 32) / 31, (float)(i / 32) / 31, (float)(i & 7) / 7, 1 };
            for (int k = 0; k < 4; k++) bad += !px_ok(f, (i % 32) * 2 + (k & 1), (i / 32) * 2 + (k >> 1), t4);
        }
        check(!bad, [NSString stringWithFormat:@"%@: %u of 4096 pixels wrong", name, bad]);
    }
    printf("%-28s %u wrong of 4096; encode 1024 draws %.3f ms (%.0f ns/draw), commit+wait+readback %.3f ms\n", name.UTF8String, bad, enc,
           enc * 1e6 / 1024, now_ms() - t0);

    /* surface: an IOSurface lock reads what the GPU copy read after many (before store, which draws over it: 16th K1) */
    if (s && raw) {
        name = [where stringByAppendingString:@" lock"];
        IOSurfaceLock(s, kIOSurfaceLockReadOnly, NULL);
        const uint8_t *base = IOSurfaceGetBaseAddress(s);
        const size_t row = IOSurfaceGetBytesPerRow(s), tight = (size_t)W * f->bpp;
        long first = -1;
        for (size_t y = 0; y < H && first < 0; y++)
            for (size_t x = 0; x < tight; x++)
                if (base[y * row + x] != ((const uint8_t *)raw.bytes)[y * tight + x]) { first = (long)(y * tight + x); break; }
        IOSurfaceUnlock(s, kIOSurfaceLockReadOnly, NULL);
        check(first < 0, [NSString stringWithFormat:@"%@: an IOSurface lock reads other bytes than the GPU copy (first at %ld)", name, first]);
        printf("%-28s %s\n", name.UTF8String, first < 0 ? "ok" : "FAIL");
    }
    /* store DontCare: the work runs and completes */
    name = [where stringByAppendingString:@" store"];
    cb = [q commandBuffer];
    e = [cb renderCommandEncoderWithDescriptor:pass(rt, MTLLoadActionLoad, MTLStoreActionDontCare, NULL)];
    [e setRenderPipelineState:pm[2]];
    [e setVertexBuffer:quad offset:0 atIndex:0];
    [e setVertexBytes:XF_FULL length:16 atIndex:1];
    [e setFragmentBytes:SRC length:16 atIndex:0];
    [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6];
    [e endEncoding];
    printf("%-28s %s\n", name.UTF8String, commit(cb, name) ? "ok" : "FAIL");

    printf("%-28s %s\n", where.UTF8String, failed == fails ? "PASS" : "FAIL");
    if (s) CFRelease(s);
}

/* layers: textures sampled times an opacity, source-over, a texture per draw */
static void layer_section(id<MTLDevice> d, id<MTLCommandQueue> q, id<MTLFunction> vf, id<MTLFunction> ft, id<MTLBuffer> quad)
{
    const struct cfmt *f = &CF[0];
    IOSurfaceRef s = NULL;
    id<MTLTexture> rt = make_target(d, f, 1, &s);
    check(rt != nil, @"layers: IOSurface target");
    id<MTLRenderPipelineState> p = pipeline(d, vf, ft, f->f, &CAMODE[1], f->name);
    if (!rt || !p) { if (s) CFRelease(s); return; }
    const float LAYER[2][4] = { { 1, 0.5f, 0, 1 }, { 0, 0.25f, 1, 1 } }, DST[4] = { 0.2f, 0.4f, 0.6f, 1 };
    id<MTLTexture> lt[2];
    for (int k = 0; k < 2; k++) {
        MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:4 height:4 mipmapped:NO];
        td.usage = MTLTextureUsageShaderRead;
        td.storageMode = MTLStorageModeManaged;
        lt[k] = [d newTextureWithDescriptor:td];
        check(lt[k] != nil, @"layers: layer texture");
        if (!lt[k]) { if (s) CFRelease(s); return; }
        uint8_t px[16 * 4];
        for (int i = 0; i < 16; i++) for (int c = 0; c < 4; c++) px[i * 4 + c] = (uint8_t)lroundf(LAYER[k][c] * 255);
        [lt[k] replaceRegion:MTLRegionMake2D(0, 0, 4, 4) mipmapLevel:0 withBytes:px bytesPerRow:16];
    }
    MTLSamplerDescriptor *sd = [MTLSamplerDescriptor new];
    sd.minFilter = sd.magFilter = MTLSamplerMinMagFilterNearest;
    sd.sAddressMode = sd.tAddressMode = MTLSamplerAddressModeClampToEdge;
    id<MTLSamplerState> smp = [d newSamplerStateWithDescriptor:sd];
    check(smp != nil, @"layers: sampler");
    if (!smp) { if (s) CFRelease(s); return; }
    misses = 0;
    NSString *name = @"layers";
    id<MTLCommandBuffer> cb = [q commandBuffer];
    double t0 = now_ms();
    id<MTLRenderCommandEncoder> e = [cb renderCommandEncoderWithDescriptor:pass(rt, MTLLoadActionClear, MTLStoreActionStore, DST)];
    [e setRenderPipelineState:p];
    [e setVertexBuffer:quad offset:0 atIndex:0];
    [e setFragmentSamplerState:smp atIndex:0];
    for (int i = 0; i < 256; i++) {
        const float o[4] = { (float)(i % 4 + 1) / 4, 0, 0, 0 };
        [e setVertexBytes:XF_FULL length:16 atIndex:1];
        [e setFragmentTexture:lt[i & 1] atIndex:0];
        [e setFragmentBytes:o length:16 atIndex:0];
        [e setScissorRect:(MTLScissorRect){ (NSUInteger)(i % 16) * 4, (NSUInteger)(i / 16) * 4, 4, 4 }];
        [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6];
    }
    [e endEncoding];
    double enc = now_ms() - t0;
    unsigned bad = 0;
    if (commit(cb, name) && readback(q, rt, f, name, NULL)) {
        for (int i = 0; i < 256; i++) {
            float o = (float)(i % 4 + 1) / 4, src[4], want[4];
            for (int c = 0; c < 4; c++) src[c] = LAYER[i & 1][c] * o;
            blend_cpu(&CAMODE[1], src, DST, want);
            for (int k = 0; k < 16; k++) {
                int x = (i % 16) * 4 + (k & 3), y = (i / 16) * 4 + (k >> 2);
                if (!px_ok(f, x, y, want)) {
                    if (bad++ < 4) printf("  layers (%d,%d) = %.4f %.4f %.4f %.4f, want %.4f %.4f %.4f %.4f\n", x, y, PX[y * W + x][0], PX[y * W + x][1],
                                          PX[y * W + x][2], PX[y * W + x][3], want[0], want[1], want[2], want[3]);
                }
            }
        }
        check(!bad, [NSString stringWithFormat:@"layers: %u of 4096 pixels wrong", bad]);
    }
    printf("%-28s %u wrong of 4096; encode 256 draws with a texture each %.3f ms (%.0f ns/draw)\n", name.UTF8String, bad, enc, enc * 1e6 / 256);
    if (s) CFRelease(s);
}

int main(int argc, char **argv)
{
    @autoreleasepool {
        if (argc < 3) { fprintf(stderr, "usage: %s NVGMetal.bundle composite.metallib [service]\n", argv[0]); return 2; }
        const char *svc_name = argc > 3 ? argv[3] : "NVGAccelerator";
        NSBundle *bundle = [NSBundle bundleWithPath:@(argv[1])];
        NSError *err = nil;
        if (!bundle || ![bundle loadAndReturnError:&err]) { printf("NVGMETAL_COMPOSITE FAIL bundle: %s\n", err.localizedDescription.UTF8String); return 1; }
        Class cls = bundle.principalClass;
        io_service_t svc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching(svc_name));
        if (!svc) { printf("NVGMETAL_COMPOSITE FAIL no %s service\n", svc_name); return 1; }
        id<MTLDevice> d = [[cls alloc] performSelector:@selector(initWithAcceleratorPort:) withObject:(__bridge id)(void *)(uintptr_t)svc];
        IOObjectRelease(svc);
        if (!d) { printf("NVGMETAL_COMPOSITE FAIL NVGMTLDevice refused (see the NVGMetal lines of the log)\n"); return 1; }
        printf("device %s on %s\n", d.name.UTF8String, svc_name);
        id<MTLLibrary> lib = [d newLibraryWithURL:[NSURL fileURLWithPath:@(argv[2])] error:&err];
        if (!lib) { printf("NVGMETAL_COMPOSITE FAIL library: %s\n", err.localizedDescription.UTF8String); return 1; }
        id<MTLCommandQueue> q = [d newCommandQueue];
        id<MTLFunction> vf = [lib newFunctionWithName:@"comp_vertex"], fc = [lib newFunctionWithName:@"comp_color"],
                        ft = [lib newFunctionWithName:@"comp_texture"];
        check(vf && fc && ft, @"functions comp_vertex, comp_color, comp_texture");
        if (!vf || !fc || !ft) { printf("NVGMETAL_COMPOSITE FAIL %d/%d\n", checks - failed, checks); return 1; }
        id<MTLBuffer> quad = [d newBufferWithBytes:QUAD length:sizeof QUAD options:MTLResourceStorageModeShared];
        for (int fi = 0; fi < 3; fi++) {
            target_sections(d, q, vf, fc, quad, &CF[fi], 1);
            target_sections(d, q, vf, fc, quad, &CF[fi], 0);
        }
        layer_section(d, q, vf, ft, quad);
        printf("NVGMETAL_COMPOSITE %s %d/%d\n", failed ? "FAIL" : "PASS", checks - failed, checks);
        return failed ? 1 : 0;
    }
}
