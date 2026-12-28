/* SPDX-License-Identifier: GPL-3.0-only */
/* nvgmetal_textures BUNDLE METALLIB [SERVICE] [--only SECTION,...]: the GPU probe of NVGMetal's package "texturas", as a Metal application
 * sees the device. Loads NVGMetal.bundle by path (nothing installed), makes NVGMTLDevice on the accelerator service
 * SERVICE (default NVGAccelerator; the normal boot's is NVAccel) and checks, through public Metal calls only, every
 * texel on the CPU:
 *   cpu       replaceRegion / getBytes of 1D, 1D array, 2D (with mips), 2D array, cube, 3D; Shared and Managed
 *   refuse    ASTC, getBytes of a Private texture (nil or a logged refusal, never data); a Memoryless render target is made (M15)
 *   blit      buffer -> Private texture -> texture -> buffer, copyFromTexture:toTexture:, generateMipmaps (exact on a
 *             2x2-block pattern), depth and stencil of a Depth32Float_Stencil8 up from a buffer and back, compared
 *   views     a level and slice view, an sRGB view, a swizzled view (through tex_sample)
 *   bc        BC1 and BC7 blocks copied as they are (when the device makes BC textures)
 *   sample    tex_sample: nearest sampler, write-only texture
 *   read      tex_read_u32, tex_read_array (slice and level), tex_read_3d
 *   sample-ng tex_sample split, with no size query: tex_sample_buf (sampler into a buffer) and tex_fstore_ng (floats
 *             into a write-only RGBA8Unorm texture)
 *   rw        tex_rw (read_write access), read back by getBytes and by tex_read_u32 (rw-gpu)
 *   rw-buf    tex_rw_buf: tex_rw (size guard included) that also writes what it read into a buffer
 *   fstore-buf tex_fstore_ng_buf: tex_fstore_ng that also writes the value into a buffer (a kernel with a buffer reads
 *             the address table: tells the S3 state of table-less kernels from a broken image store)
 *   rw-ng     tex_rw_ng: tex_rw without the size guard, the value read also into a buffer (rw-ng-read, rw-ng-tex)
 *   store     tex_store: a write-only texture and a buffer from the same thread (store-buf, store-tex); tex_store_ng
 *             without the size guard (store-ng-*); tex_size: get_width/get_height of write, read_write and sampled
 *   linear    a texture over a buffer, read by tex_read_u32 and written by replaceRegion straight into the buffer
 *   heap      automatic heap: a texture and a buffer, copies between them; placement heap at offset 0
 *   ws-*      what WindowServer / CoreAnimation use: ws-fmt (BGRA8, its sRGB, RGBA16Float, BGR10A2, RGB10A2, R8, RG8,
 *             R16Float, RG16Float: CPU round trip and Shared -> Private -> buffer), ws-view (pixel format views read back,
 *             sampled sRGB and BGRA order), ws-size (BGRA8, RGBA16Float, Depth32Float Private from 64 to 8192 and 5K/6K:
 *             64x64 tiles at the corners and centre), ws-linear (BGRA8 over a buffer), ws-mip (generateMipmaps),
 *             ws-smp (nearest/linear, clamp, mip filters, anisotropy 1), ws-ios (BGRA, RGhA, l10r, L008, 2C08, 420v
 *             planes -> Private copy), ws-req (the driver's linear image requirements for IOSurface planes:
 *             size and row pitch per format, width, height and pitch alignment, printed; NVGMetal's diagnostic
 *             NVGMTLLinearRequirementsReport), ws-perf
 *             (replaceRegion / getBytes times, printed only)
 *   nil       tex_nil: is_null_texture of a [[texture]] never set, set to nil after a texture, and set (PR #143: the
 *             binding's handle against heap entry 0's); nil-never 1 0 0, nil-reset 1 1 0, nil-set 0 0 x
 * --only runs the sections named (cpu refuse blit ds d32 view bc sample sample-ng nil fstore-buf read-array read-3d rw rw-ng
 * rw-buf store store-ng size linear heap ws-fmt ws-view ws-size ws-linear ws-mip ws-smp ws-ios ws-perf ws-req) and prints SKIP for every other one; only their pipelines are made.
 * read-array and read-3d also run cpu-2darr / cpu-3d, which write what they read.
 * Last line: NVGMETAL_TEXTURES PASS n/n, or FAIL. Capability answers (supportsBCTextureCompression,
 * readWriteTextureSupport, ...) flip only after this passes on the GPU. GPU work: run only in a GPU window. */
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <IOKit/IOKitLib.h>
#import <IOSurface/IOSurface.h>
#import <objc/message.h>
#import <objc/runtime.h>
#include <stdlib.h>
#include <dlfcn.h>
#import "probe_diag.h"

static int checks, failed;
static void check(int ok, NSString *what)
{
    checks++;
    if (!ok) { failed++; printf("FAIL %s\n", what.UTF8String); }
}
static uint32_t px(uint32_t x, uint32_t y, uint32_t z, uint32_t salt) { return x | y << 8 | z << 16 | salt << 24; }

static int commit(id<MTLCommandBuffer> cb, NSString *name)
{
    double t0 = CFAbsoluteTimeGetCurrent();
    [cb commit];
    [cb waitUntilCompleted];
    int ok = cb.status == MTLCommandBufferStatusCompleted;
    printf("%-10s status %ld %.3f ms%s%s\n", name.UTF8String, (long)cb.status, (CFAbsoluteTimeGetCurrent() - t0) * 1e3,
           cb.error ? " error: " : "", cb.error ? cb.error.localizedDescription.UTF8String : "");
    check(ok, [NSString stringWithFormat:@"%@: command buffer status %ld", name, (long)cb.status]);
    return ok;
}
static unsigned compare(const uint32_t *v, const uint32_t *want, NSUInteger n, NSString *name)
{
    unsigned bad = 0;
    for (NSUInteger i = 0; i < n; i++)
        if (v[i] != want[i]) { if (bad < 4) printf("  %s[%lu] = 0x%08x, want 0x%08x\n", name.UTF8String, (unsigned long)i, v[i], want[i]); bad++; }
    printf("%-10s %lu/%lu\n", name.UTF8String, (unsigned long)(n - bad), (unsigned long)n);
    check(!bad, [NSString stringWithFormat:@"%@: %u of %lu wrong", name, bad, (unsigned long)n]);
    return bad;
}
static MTLTextureDescriptor *desc(MTLTextureType type, MTLPixelFormat pf, NSUInteger w, NSUInteger h, NSUInteger d, NSUInteger mips,
                                  NSUInteger arr, MTLTextureUsage u, MTLStorageMode sm)
{
    MTLTextureDescriptor *t = [MTLTextureDescriptor new];
    t.textureType = type; t.pixelFormat = pf; t.width = w; t.height = h; t.depth = d; t.mipmapLevelCount = mips;
    t.arrayLength = arr; t.usage = u; t.storageMode = sm;
    return t;
}
/* replaceRegion then getBytes of one region, compared */
static void roundtrip(id<MTLTexture> t, NSUInteger level, NSUInteger slice, MTLRegion r, uint32_t salt, NSString *name)
{
    NSUInteger n = r.size.width * r.size.height * r.size.depth, bpr = r.size.width * 4, bpi = bpr * r.size.height;
    NSMutableData *a = [NSMutableData dataWithLength:n * 4], *b = [NSMutableData dataWithLength:n * 4];
    uint32_t *av = a.mutableBytes;
    for (NSUInteger z = 0; z < r.size.depth; z++)
        for (NSUInteger y = 0; y < r.size.height; y++)
            for (NSUInteger x = 0; x < r.size.width; x++) av[(z * r.size.height + y) * r.size.width + x] = px((uint32_t)x, (uint32_t)y, (uint32_t)z, salt);
    [t replaceRegion:r mipmapLevel:level slice:slice withBytes:av bytesPerRow:bpr bytesPerImage:bpi];
    memset(b.mutableBytes, 0xee, n * 4);
    [t getBytes:b.mutableBytes bytesPerRow:bpr bytesPerImage:bpi fromRegion:r mipmapLevel:level slice:slice];
    compare(b.bytes, av, n, name);
}

/* --only a,b,...: the sections named run, every other one prints SKIP (a GPU window can run the risky ones one at a time) */
static NSArray<NSString *> *g_only;
static BOOL wants(NSString *n) { return !g_only || [g_only containsObject:n]; }
static BOOL section(NSString *n)
{
    if (wants(n)) return YES;
    printf("%-10s SKIP (--only)\n", n.UTF8String);
    return NO;
}
static NSString *const kSections = @"cpu,refuse,blit,ds,d32,view,bc,sample,sample-ng,nil,fstore-buf,read-array,read-3d,rw,rw-ng,rw-buf,store,store-ng,size,linear,heap,ws-fmt,ws-view,ws-size,ws-linear,ws-tiled,ws-mip,ws-smp,ws-ios,ws-perf,ws-req";

static id<MTLComputePipelineState> mkpipe(id<MTLDevice> d, id<MTLLibrary> lib, NSString *n)
{
    NSError *err = nil;
    id<MTLFunction> f = [lib newFunctionWithName:n];
    id<MTLComputePipelineState> p = f ? [d newComputePipelineStateWithFunction:f error:&err] : nil;
    printf("pipeline %-14s %s\n", n.UTF8String, p ? "ok" : (f ? err.localizedDescription.UTF8String : "no such function"));
    check(p != nil, [NSString stringWithFormat:@"pipeline %@", n]);
    return p;
}

/* ---- ws-*: what WindowServer / CoreAnimation use ---------------------------------------------------------------- */
static void fill_bytes(uint8_t *a, NSUInteger n, uint32_t salt, BOOL halfs)
{
    for (NSUInteger i = 0; i < n; i++) a[i] = (uint8_t)(i * 7u + salt + (i >> 8));
    if (halfs) for (NSUInteger i = 1; i < n; i += 2) a[i] &= 0x3b;   /* halfs without NaN/Inf (the copies are exact anyway) */
}
static BOOL same_bytes(const void *got, const void *want, NSUInteger n, NSString *name)
{
    NSUInteger bad = 0, first = n;
    for (NSUInteger i = 0; i < n; i++) if (((const uint8_t *)got)[i] != ((const uint8_t *)want)[i]) { if (!bad) first = i; bad++; }
    printf("%-10s %lu/%lu bytes%s", name.UTF8String, (unsigned long)(n - bad), (unsigned long)n, bad ? "" : "\n");
    if (bad) printf(" (first at %lu: 0x%02x, want 0x%02x)\n", (unsigned long)first, ((const uint8_t *)got)[first], ((const uint8_t *)want)[first]);
    check(!bad, [NSString stringWithFormat:@"%@: %lu bytes wrong", name, (unsigned long)bad]);
    return !bad;
}
static BOOL near_rgba(uint32_t got, uint32_t want, uint32_t tol)
{
    for (int c = 0; c < 32; c += 8) {
        int a = (got >> c) & 0xff, b = (want >> c) & 0xff;
        if (abs(a - b) > (int)tol) return NO;
    }
    return YES;
}

static const char *g_bundle_exec;   /* NVGMetal's executable, for ws-req's dlsym */
static void ws_sections(id<MTLDevice> d, id<MTLCommandQueue> q, id<MTLLibrary> lib)
{
    const MTLTextureUsage CA = MTLTextureUsageShaderRead | MTLTextureUsageRenderTarget | MTLTextureUsagePixelFormatView;
    static const struct { MTLPixelFormat f; NSUInteger bpp; const char *name; } fm[] = {
        { MTLPixelFormatBGRA8Unorm, 4, "BGRA8" }, { MTLPixelFormatBGRA8Unorm_sRGB, 4, "BGRA8s" }, { MTLPixelFormatRGBA16Float, 8, "RGBA16F" },
        { MTLPixelFormatBGR10A2Unorm, 4, "BGR10A2" }, { MTLPixelFormatRGB10A2Unorm, 4, "RGB10A2" }, { MTLPixelFormatR8Unorm, 1, "R8" },
        { MTLPixelFormatRG8Unorm, 2, "RG8" }, { MTLPixelFormatR16Float, 2, "R16F" }, { MTLPixelFormatRG16Float, 4, "RG16F" } };
    /* ws-fmt: CPU round trip of each format, then Shared -> Private -> buffer */
    if (section(@"ws-fmt"))
        for (size_t i = 0; i < sizeof fm / sizeof *fm; i++) {
            NSUInteger w = 40, h = 29, bpp = fm[i].bpp, n = w * h * bpp;
            NSString *nm = [NSString stringWithFormat:@"ws-fmt %s", fm[i].name];
            id<MTLTexture> sh = [d newTextureWithDescriptor:desc(MTLTextureType2D, fm[i].f, w, h, 1, 1, 1, CA, MTLStorageModeShared)];
            id<MTLTexture> pv = [d newTextureWithDescriptor:desc(MTLTextureType2D, fm[i].f, w, h, 1, 1, 1, CA, MTLStorageModePrivate)];
            id<MTLBuffer> ob = [d newBufferWithLength:n options:MTLResourceStorageModeShared];
            check(sh && pv && ob, [NSString stringWithFormat:@"%@: texture refused", nm]);
            if (!sh || !pv || !ob) { printf("%-10s refused\n", nm.UTF8String); continue; }
            NSMutableData *a = [NSMutableData dataWithLength:n], *b = [NSMutableData dataWithLength:n];
            fill_bytes(a.mutableBytes, n, (uint32_t)i, bpp == 8 || bpp == 2 || fm[i].f == MTLPixelFormatRG16Float);
            [sh replaceRegion:MTLRegionMake2D(0, 0, w, h) mipmapLevel:0 withBytes:a.bytes bytesPerRow:w * bpp];
            [sh getBytes:b.mutableBytes bytesPerRow:w * bpp fromRegion:MTLRegionMake2D(0, 0, w, h) mipmapLevel:0];
            same_bytes(b.bytes, a.bytes, n, [nm stringByAppendingString:@" cpu"]);
            id<MTLCommandBuffer> cb = [q commandBuffer];
            id<MTLBlitCommandEncoder> be = [cb blitCommandEncoder];
            [be copyFromTexture:sh toTexture:pv];
            [be copyFromTexture:pv sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(w, h, 1)
                       toBuffer:ob destinationOffset:0 destinationBytesPerRow:w * bpp destinationBytesPerImage:n];
            [be endEncoding];
            if (commit(cb, nm)) same_bytes(ob.contents, a.bytes, n, [nm stringByAppendingString:@" priv"]);
        }
    /* ws-view: pixel format views read back by getBytes (bits unchanged) */
    if (section(@"ws-view")) {
        static const struct { MTLPixelFormat from, to; NSUInteger bpp; const char *name; } vw[] = {
            { MTLPixelFormatBGRA8Unorm, MTLPixelFormatBGRA8Unorm_sRGB, 4, "BGRA8>sRGB" }, { MTLPixelFormatBGRA8Unorm, MTLPixelFormatRGBA8Unorm, 4, "BGRA8>RGBA8" },
            { MTLPixelFormatBGRA8Unorm, MTLPixelFormatR32Uint, 4, "BGRA8>R32U" }, { MTLPixelFormatBGRA8Unorm, MTLPixelFormatBGR10A2Unorm, 4, "BGRA8>BGR10A2" },
            { MTLPixelFormatBGR10A2Unorm, MTLPixelFormatBGRA8Unorm, 4, "BGR10A2>BGRA8" }, { MTLPixelFormatRGBA16Float, MTLPixelFormatRG32Float, 8, "RGBA16F>RG32F" },
            { MTLPixelFormatR8Unorm, MTLPixelFormatR8Uint, 1, "R8>R8U" }, { MTLPixelFormatRG8Unorm, MTLPixelFormatR16Float, 2, "RG8>R16F" },
            { MTLPixelFormatBGRA8Unorm_sRGB, MTLPixelFormatBGRA8Unorm, 4, "sRGB>BGRA8" } };
        for (size_t i = 0; i < sizeof vw / sizeof *vw; i++) {
            NSUInteger w = 16, h = 8, n = w * h * vw[i].bpp;
            NSString *nm = [NSString stringWithFormat:@"ws-view %s", vw[i].name];
            id<MTLTexture> t = [d newTextureWithDescriptor:desc(MTLTextureType2D, vw[i].from, w, h, 1, 1, 1, CA, MTLStorageModeShared)];
            NSMutableData *a = [NSMutableData dataWithLength:n], *b = [NSMutableData dataWithLength:n];
            fill_bytes(a.mutableBytes, n, 13, vw[i].bpp != 4 || vw[i].to == MTLPixelFormatRG16Float);
            [t replaceRegion:MTLRegionMake2D(0, 0, w, h) mipmapLevel:0 withBytes:a.bytes bytesPerRow:w * vw[i].bpp];
            id<MTLTexture> v = [t newTextureViewWithPixelFormat:vw[i].to];
            check(t && v, [NSString stringWithFormat:@"%@: view refused", nm]);
            if (!v) { printf("%-10s refused\n", nm.UTF8String); continue; }
            [v getBytes:b.mutableBytes bytesPerRow:w * vw[i].bpp fromRegion:MTLRegionMake2D(0, 0, w, h) mipmapLevel:0];
            same_bytes(b.bytes, a.bytes, n, nm);
        }
    }
    /* ws-smp (and the sampled half of ws-view): points sampled by tex_sample_pts */
    id<MTLComputePipelineState> pp = wants(@"ws-smp") || wants(@"ws-view") ? mkpipe(d, lib, @"tex_sample_pts") : nil;
    id<MTLBuffer> pts = [d newBufferWithLength:64 * 16 options:MTLResourceStorageModeShared];
    id<MTLBuffer> po = [d newBufferWithLength:64 * 4 options:MTLResourceStorageModeShared];
    BOOL (^sample)(id<MTLTexture>, id<MTLSamplerState>, const float *, NSUInteger, NSString *) =
        ^BOOL(id<MTLTexture> t, id<MTLSamplerState> s, const float *xyz, NSUInteger np, NSString *nm) {
            float *pv = pts.contents;
            for (NSUInteger k = 0; k < np; k++) { pv[k * 4] = xyz[k * 3]; pv[k * 4 + 1] = xyz[k * 3 + 1]; pv[k * 4 + 2] = xyz[k * 3 + 2]; pv[k * 4 + 3] = 0; }
            memset(po.contents, 0xcd, np * 4);
            id<MTLCommandBuffer> cb = [q commandBuffer];
            id<MTLComputeCommandEncoder> e = [cb computeCommandEncoder];
            [e setComputePipelineState:pp];
            [e setTexture:t atIndex:0]; [e setSamplerState:s atIndex:0]; [e setBuffer:pts offset:0 atIndex:0]; [e setBuffer:po offset:0 atIndex:1];
            [e dispatchThreads:MTLSizeMake(np, 1, 1) threadsPerThreadgroup:MTLSizeMake(np, 1, 1)];
            [e endEncoding];
            return commit(cb, nm);
        };
    MTLSamplerDescriptor *sn = [MTLSamplerDescriptor new];   /* nearest, clamp to edge, no mips */
    sn.sAddressMode = sn.tAddressMode = MTLSamplerAddressModeClampToEdge;
    if (section(@"ws-view") && pp && pts && po) {
        /* a BGRA8 texture sampled as it is (channel order) and through its sRGB view (decode) */
        id<MTLTexture> t = [d newTextureWithDescriptor:desc(MTLTextureType2D, MTLPixelFormatBGRA8Unorm, 4, 1, 1, 1, 1, CA, MTLStorageModeShared)];
        const uint8_t bgra[16] = { 10, 20, 30, 255, 0, 0, 0, 255, 0x40, 0x40, 0x40, 255, 0x80, 0x80, 0x80, 255 };
        [t replaceRegion:MTLRegionMake2D(0, 0, 4, 1) mipmapLevel:0 withBytes:bgra bytesPerRow:16];
        id<MTLTexture> sv = [t newTextureViewWithPixelFormat:MTLPixelFormatBGRA8Unorm_sRGB];
        id<MTLSamplerState> s = [d newSamplerStateWithDescriptor:sn];
        const float xyz[12] = { 0.125f, 0.5f, 0, 0.375f, 0.5f, 0, 0.625f, 0.5f, 0, 0.875f, 0.5f, 0 };
        if (t && sv && s && sample(t, s, xyz, 4, @"ws-view smp")) {
            const uint32_t *o = po.contents;
            check(o[0] == (30u | 20u << 8 | 10u << 16 | 255u << 24), @"ws-view: BGRA8 sampled with the wrong channel order");
            printf("ws-view   bgra 0x%08x (want 0xff0a141e)\n", o[0]);
        }
        if (t && sv && s && sample(sv, s, xyz, 4, @"ws-view srgb")) {
            /* sRGB decode of 0, 0x40, 0x80 (13.08, 55.04 in 0..255) and the alpha kept linear */
            const uint32_t *o = po.contents, want[3] = { 0xff000000u, 0xff0d0d0du, 0xff373737u };
            int ok = near_rgba(o[1], want[0], 0) && near_rgba(o[2], want[1], 1) && near_rgba(o[3], want[2], 1);
            printf("ws-view   srgb 0x%08x 0x%08x 0x%08x (want ~0x%08x 0x%08x 0x%08x)\n", o[1], o[2], o[3], want[0], want[1], want[2]);
            check(ok, @"ws-view: sRGB view decoded wrong");
        } else check(t && sv && s, @"ws-view: sRGB view or sampler refused");
    }
    if (section(@"ws-smp") && pp && pts && po) {
        /* RGBA8 4x4, 3 levels: level 0 columns R = 0, 100, 200, 255; level 1 all 77; level 2 all 33 */
        id<MTLTexture> t = [d newTextureWithDescriptor:desc(MTLTextureType2D, MTLPixelFormatRGBA8Unorm, 4, 4, 1, 3, 1, CA, MTLStorageModeShared)];
        uint32_t l0[16], l1[4], l2 = 0xff212121u;
        const uint32_t col[4] = { 0, 100, 200, 255 };
        for (int k = 0; k < 16; k++) l0[k] = col[k % 4] | 0xff000000u;
        for (int k = 0; k < 4; k++) l1[k] = 0xff4d4d4du;
        [t replaceRegion:MTLRegionMake2D(0, 0, 4, 4) mipmapLevel:0 withBytes:l0 bytesPerRow:16];
        [t replaceRegion:MTLRegionMake2D(0, 0, 2, 2) mipmapLevel:1 withBytes:l1 bytesPerRow:8];
        [t replaceRegion:MTLRegionMake2D(0, 0, 1, 1) mipmapLevel:2 withBytes:&l2 bytesPerRow:4];
        MTLSamplerDescriptor *sl = [MTLSamplerDescriptor new];
        sl.minFilter = sl.magFilter = MTLSamplerMinMagFilterLinear; sl.mipFilter = MTLSamplerMipFilterLinear;
        sl.sAddressMode = sl.tAddressMode = MTLSamplerAddressModeClampToEdge; sl.maxAnisotropy = 1;
        MTLSamplerDescriptor *smn = [MTLSamplerDescriptor new];
        smn.mipFilter = MTLSamplerMipFilterNearest; smn.sAddressMode = smn.tAddressMode = MTLSamplerAddressModeClampToEdge;
        id<MTLSamplerState> s0 = [d newSamplerStateWithDescriptor:sn], s1 = [d newSamplerStateWithDescriptor:sl], s2 = [d newSamplerStateWithDescriptor:smn];
        check(t && s0 && s1 && s2, @"ws-smp: texture or sampler refused");
        /* nearest: texel 1 centre, clamped left and right */
        const float pn[9] = { 0.375f, 0.5f, 0, -0.5f, 0.5f, 0, 1.5f, 0.5f, 0 };
        if (t && s0 && sample(t, s0, pn, 3, @"ws-smp nearest")) {
            const uint32_t *o = po.contents;
            int ok = (o[0] & 0xff) == 100 && (o[1] & 0xff) == 0 && (o[2] & 0xff) == 255;
            printf("ws-smp    nearest R %u %u %u (want 100 0 255)\n", o[0] & 0xff, o[1] & 0xff, o[2] & 0xff);
            check(ok, @"ws-smp: nearest / clamp to edge");
        }
        /* linear, mip linear, anisotropy 1: halfway between texels 1 and 2; level 1; level 1.5; level 2 */
        const float pl[12] = { 0.5f, 0.5f, 0, 0.5f, 0.5f, 1, 0.5f, 0.5f, 1.5f, 0.5f, 0.5f, 2 };
        if (t && s1 && sample(t, s1, pl, 4, @"ws-smp linear")) {
            const uint32_t *o = po.contents;
            int ok = abs((int)(o[0] & 0xff) - 150) <= 1 && (o[1] & 0xff) == 77 && abs((int)(o[2] & 0xff) - 55) <= 1 && (o[3] & 0xff) == 33;
            printf("ws-smp    linear R %u, lvl1 %u, lvl1.5 %u, lvl2 %u (want 150 77 55 33)\n", o[0] & 0xff, o[1] & 0xff, o[2] & 0xff, o[3] & 0xff);
            check(ok, @"ws-smp: linear / mip linear");
        }
        /* mip nearest: level 1.4 -> 1, level 1.6 -> 2 */
        const float pm[6] = { 0.5f, 0.5f, 1.4f, 0.5f, 0.5f, 1.6f };
        if (t && s2 && sample(t, s2, pm, 2, @"ws-smp mipnear")) {
            const uint32_t *o = po.contents;
            printf("ws-smp    mip nearest %u %u (want 77 33)\n", o[0] & 0xff, o[1] & 0xff);
            check((o[0] & 0xff) == 77 && (o[1] & 0xff) == 33, @"ws-smp: mip nearest");
        }
    }
    /* ws-size: Private BGRA8, RGBA16Float and Depth32Float of every size, 64x64 tiles at the corners and the centre */
    if (section(@"ws-size")) {
        static const NSUInteger sides[][2] = { { 64, 64 }, { 128, 128 }, { 256, 256 }, { 512, 512 }, { 1024, 1024 }, { 2048, 2048 },
                                               { 4096, 4096 }, { 8192, 8192 }, { 5120, 2880 }, { 6016, 3384 }, { 6144, 3456 } };
        static const struct { MTLPixelFormat f; NSUInteger bpp; const char *name; } sf[] = {
            { MTLPixelFormatBGRA8Unorm, 4, "BGRA8" }, { MTLPixelFormatRGBA16Float, 8, "RGBA16F" }, { MTLPixelFormatDepth32Float, 4, "D32F" } };
        id<MTLBuffer> in = [d newBufferWithLength:5 * 64 * 64 * 8 options:MTLResourceStorageModeShared];
        id<MTLBuffer> out = [d newBufferWithLength:5 * 64 * 64 * 8 options:MTLResourceStorageModeShared];
        for (size_t i = 0; in && out && i < sizeof sides / sizeof *sides; i++)
            for (size_t k = 0; k < sizeof sf / sizeof *sf; k++) {
                NSUInteger w = sides[i][0], h = sides[i][1], bpp = sf[k].bpp, tile = 64 * 64 * bpp;
                NSUInteger nt = w >= 192 && h >= 192 ? 5 : 1;
                NSString *nm = [NSString stringWithFormat:@"ws-size %s %lux%lu", sf[k].name, (unsigned long)w, (unsigned long)h];
                double t0 = CFAbsoluteTimeGetCurrent();
                MTLTextureUsage u = MTLTextureUsageShaderRead | MTLTextureUsageRenderTarget;
                id<MTLTexture> t = [d newTextureWithDescriptor:desc(MTLTextureType2D, sf[k].f, w, h, 1, 1, 1, u, MTLStorageModePrivate)];
                check(t != nil, [NSString stringWithFormat:@"%@: refused", nm]);
                if (!t) { printf("%-10s refused\n", nm.UTF8String); continue; }
                double tc = (CFAbsoluteTimeGetCurrent() - t0) * 1e3;
                uint8_t *src = in.contents;
                if (k == 2) for (NSUInteger j = 0; j < 5 * 64 * 64; j++) ((uint32_t *)src)[j] = 0x3e800000u + ((uint32_t)(j * 2654435761u ^ i) & 0x7fffffu);
                else fill_bytes(src, 5 * tile, (uint32_t)(i * 3 + k), bpp == 8);
                memset(out.contents, 0xcd, 5 * tile);
                const NSUInteger at[5][2] = { { 0, 0 }, { w - 64, 0 }, { 0, h - 64 }, { w - 64, h - 64 }, { w / 2 - 32, h / 2 - 32 } };
                id<MTLCommandBuffer> cb = [q commandBuffer];
                id<MTLBlitCommandEncoder> be = [cb blitCommandEncoder];
                for (NSUInteger j = 0; j < nt; j++)
                    [be copyFromBuffer:in sourceOffset:j * tile sourceBytesPerRow:64 * bpp sourceBytesPerImage:tile sourceSize:MTLSizeMake(64, 64, 1)
                             toTexture:t destinationSlice:0 destinationLevel:0 destinationOrigin:MTLOriginMake(at[j][0], at[j][1], 0)];
                for (NSUInteger j = 0; j < nt; j++)
                    [be copyFromTexture:t sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(at[j][0], at[j][1], 0) sourceSize:MTLSizeMake(64, 64, 1)
                               toBuffer:out destinationOffset:j * tile destinationBytesPerRow:64 * bpp destinationBytesPerImage:tile];
                [be endEncoding];
                printf("%-10s create %.3f ms\n", nm.UTF8String, tc);
                if (commit(cb, nm) && !same_bytes(out.contents, in.contents, nt * tile, nm))
                    for (NSUInteger j = 0; j < nt; j++) {
                        const uint8_t *got = (const uint8_t *)out.contents + j * tile, *want = (const uint8_t *)in.contents + j * tile;
                        if (!memcmp(got, want, tile)) continue;
                        NSString *en = [NSString stringWithFormat:@"%@ trozo (%lu,%lu)", nm, (unsigned long)at[j][0], (unsigned long)at[j][1]];
                        diag_texels(en, got, want, 64 * 64, 64, bpp, 0);
                        diag_reread(en, q, t, at[j][0], at[j][1], 64, 64, bpp, want, 0);
                    }
            }
    }
    /* ws-linear: a BGRA8 texture over a buffer (the rows land in the buffer), copied out by a blit */
    if (section(@"ws-linear")) {
        NSUInteger al = [d minimumLinearTextureAlignmentForPixelFormat:MTLPixelFormatBGRA8Unorm], w = 1920, h = 8;
        NSUInteger bpr = al ? (w * 4 + al - 1) / al * al : 0;
        id<MTLBuffer> lb = bpr ? [d newBufferWithLength:bpr * h options:MTLResourceStorageModeShared] : nil;
        id<MTLTexture> lt = lb ? [lb newTextureWithDescriptor:desc(MTLTextureType2D, MTLPixelFormatBGRA8Unorm, w, h, 1, 1, 1, CA, MTLStorageModeShared)
                                                       offset:0 bytesPerRow:bpr] : nil;
        id<MTLBuffer> ob = [d newBufferWithLength:w * h * 4 options:MTLResourceStorageModeShared];
        check(lt && ob, @"ws-linear: texture over a buffer refused");
        if (lt && ob) {
            NSMutableData *a = [NSMutableData dataWithLength:w * h * 4];
            fill_bytes(a.mutableBytes, w * h * 4, 0x61, NO);
            [lt replaceRegion:MTLRegionMake2D(0, 0, w, h) mipmapLevel:0 withBytes:a.bytes bytesPerRow:w * 4];
            same_bytes((const uint8_t *)lb.contents + bpr * 5, (const uint8_t *)a.bytes + w * 4 * 5, w * 4, @"ws-linear row5");
            id<MTLCommandBuffer> cb = [q commandBuffer];
            id<MTLBlitCommandEncoder> be = [cb blitCommandEncoder];
            [be copyFromTexture:lt sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(w, h, 1)
                       toBuffer:ob destinationOffset:0 destinationBytesPerRow:w * 4 destinationBytesPerImage:w * h * 4];
            [be endEncoding];
            if (commit(cb, @"ws-linear")) same_bytes(ob.contents, a.bytes, w * h * 4, @"ws-linear blit");
        }
    }
    /* K1-31 shape: 28x40 BGRA8, pitch 128, buffer 8192. Check all
     * texels and an out-of-range request, for both regular and no-copy buffers. */
    if (section(@"ws-tiled")) {
        const NSUInteger w = 28, h = 40, pitch = 128, length = 8192;
        SEL sel = sel_registerName("newTiledTextureWithDescriptor:offset:bytesPerRow:");
        typedef id<MTLTexture> (*tiled_fn)(id, SEL, MTLTextureDescriptor *, NSUInteger, NSUInteger);
        tiled_fn tiled = (tiled_fn)objc_msgSend;
        MTLTextureDescriptor *td = desc(MTLTextureType2D, MTLPixelFormatBGRA8Unorm, w, h, 1, 1, 1,
                                        MTLTextureUsageShaderRead, MTLStorageModeShared);
        uint32_t expected[28*40], got[28*40];
        for (int kind = 0; kind < 2; kind++) {
            @autoreleasepool {
                id<MTLBuffer> buf = nil;
                if (!kind) buf = [d newBufferWithLength:length options:MTLResourceStorageModeShared];
                else {
                    void *pages = NULL;
                    if (!posix_memalign(&pages, 4096, length)) {
                        buf = [d newBufferWithBytesNoCopy:pages length:length options:MTLResourceStorageModeShared
                                            deallocator:^(void *p, NSUInteger n) { (void)n; free(p); }];
                        if (!buf) free(pages);
                    }
                }
                NSString *name = kind ? @"ws-tiled no-copy" : @"ws-tiled shared";
                check(buf && buf.contents && [buf respondsToSelector:sel], name);
                if (!buf || !buf.contents || ![buf respondsToSelector:sel]) continue;
                memset(buf.contents, 0x5a, length);
                for (NSUInteger y = 0; y < h; y++) for (NSUInteger x = 0; x < w; x++) {
                    uint32_t v = px((uint32_t)x, (uint32_t)y, 0x42, 0xff);
                    expected[y*w+x] = v;
                    ((uint32_t *)((uint8_t *)buf.contents+y*pitch))[x] = v;
                }
                id<MTLTexture> t = tiled(buf, sel, td, 0, pitch);
                check(t != nil, [name stringByAppendingString:@" create"]);
                if (t) {
                    memset(got, 0, sizeof got);
                    [t getBytes:got bytesPerRow:w*4 fromRegion:MTLRegionMake2D(0,0,w,h) mipmapLevel:0];
                    compare(got, expected, w*h, name);
                }
                check(tiled(buf, sel, td, length-16, pitch) == nil, [name stringByAppendingString:@" range"]);
                /* The compositor also uses imported buffers as blit sources.
                 * Copy into a distinct GPU texture and read back the result. */
                id<MTLTexture> dst = [d newTextureWithDescriptor:td];
                check(dst != nil, [name stringByAppendingString:@" blit target"]);
                if (dst) {
                    id<MTLCommandBuffer> cmd = [q commandBuffer];
                    id<MTLBlitCommandEncoder> be = [cmd blitCommandEncoder];
                    [be copyFromBuffer:buf sourceOffset:0 sourceBytesPerRow:pitch sourceBytesPerImage:pitch*h
                           sourceSize:MTLSizeMake(w,h,1) toTexture:dst destinationSlice:0 destinationLevel:0
                      destinationOrigin:MTLOriginMake(0,0,0)];
                    [be endEncoding];
                    if (commit(cmd, [name stringByAppendingString:@" blit"])) {
                        memset(got, 0, sizeof got);
                        [dst getBytes:got bytesPerRow:w*4 fromRegion:MTLRegionMake2D(0,0,w,h) mipmapLevel:0];
                        compare(got, expected, w*h, [name stringByAppendingString:@" blit pixels"]);
                    }
                }
            }
        }
    }
    /* ws-mip: generateMipmaps of BGRA8 and RGBA16Float; level 1 of 2x2-uniform blocks is exact */
    if (section(@"ws-mip"))
        for (int hf = 0; hf < 2; hf++) {
            NSUInteger bpp = hf ? 8 : 4;
            NSString *nm = hf ? @"ws-mip RGBA16F" : @"ws-mip BGRA8";
            id<MTLTexture> t = [d newTextureWithDescriptor:desc(MTLTextureType2D, hf ? MTLPixelFormatRGBA16Float : MTLPixelFormatBGRA8Unorm,
                                                                64, 64, 1, 7, 1, CA, MTLStorageModePrivate)];
            id<MTLBuffer> b = [d newBufferWithLength:64 * 64 * bpp options:MTLResourceStorageModeShared];
            id<MTLBuffer> o = [d newBufferWithLength:32 * 32 * bpp options:MTLResourceStorageModeShared];
            check(t && b && o, [NSString stringWithFormat:@"%@: refused", nm]);
            if (!t || !b || !o) continue;
            const uint64_t c8[2] = { 0xff3366ccu, 0x80104020u }, c16[2] = { 0x3c00380034003000ull, 0x3800300038003c00ull };
            NSMutableData *want = [NSMutableData dataWithLength:32 * 32 * bpp];
            for (NSUInteger y = 0; y < 64; y++)
                for (NSUInteger x = 0; x < 64; x++) {
                    int k = ((x / 2) ^ (y / 2)) & 1;
                    if (hf) ((uint64_t *)b.contents)[y * 64 + x] = c16[k]; else ((uint32_t *)b.contents)[y * 64 + x] = (uint32_t)c8[k];
                }
            for (NSUInteger y = 0; y < 32; y++)
                for (NSUInteger x = 0; x < 32; x++) {
                    int k = (x ^ y) & 1;
                    if (hf) ((uint64_t *)want.mutableBytes)[y * 32 + x] = c16[k]; else ((uint32_t *)want.mutableBytes)[y * 32 + x] = (uint32_t)c8[k];
                }
            id<MTLCommandBuffer> cb = [q commandBuffer];
            id<MTLBlitCommandEncoder> be = [cb blitCommandEncoder];
            [be copyFromBuffer:b sourceOffset:0 sourceBytesPerRow:64 * bpp sourceBytesPerImage:64 * 64 * bpp sourceSize:MTLSizeMake(64, 64, 1)
                     toTexture:t destinationSlice:0 destinationLevel:0 destinationOrigin:MTLOriginMake(0, 0, 0)];
            [be generateMipmapsForTexture:t];
            [be copyFromTexture:t sourceSlice:0 sourceLevel:1 sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(32, 32, 1)
                       toBuffer:o destinationOffset:0 destinationBytesPerRow:32 * bpp destinationBytesPerImage:32 * 32 * bpp];
            [be endEncoding];
            if (commit(cb, nm)) same_bytes(o.contents, want.bytes, 32 * 32 * bpp, nm);
        }
    /* ws-ios: the IOSurfaces WindowServer composes (BGRA, its sRGB view, RGhA, l10r, L008, 2C08 and both planes of 420v):
     * each plane written by the CPU, made a texture by newTextureWithDescriptor:iosurface:plane:, copied to a Private
     * texture and read back whole through a buffer */
    if (section(@"ws-ios")) {
        static const struct { uint32_t fourcc; const char *name; NSUInteger planes; MTLPixelFormat f[2]; NSUInteger bpe[2], sub[2]; } io[] = {
            { 'BGRA', "BGRA", 1, { MTLPixelFormatBGRA8Unorm }, { 4 }, { 1 } },
            { 'BGRA', "BGRA-srgb", 1, { MTLPixelFormatBGRA8Unorm_sRGB }, { 4 }, { 1 } },
            { 'RGhA', "RGhA", 1, { MTLPixelFormatRGBA16Float }, { 8 }, { 1 } },
            { 'l10r', "l10r", 1, { MTLPixelFormatBGR10A2Unorm }, { 4 }, { 1 } },
            { 'L008', "L008", 1, { MTLPixelFormatR8Unorm }, { 1 }, { 1 } },
            { '2C08', "2C08", 1, { MTLPixelFormatRG8Unorm }, { 2 }, { 1 } },
            { '420v', "420v", 2, { MTLPixelFormatR8Unorm, MTLPixelFormatRG8Unorm }, { 1, 2 }, { 1, 2 } } };
        const NSUInteger W = 1920, H = 1080;
        for (size_t i = 0; i < sizeof io / sizeof *io; i++) {
            NSMutableDictionary *props = [@{ (id)kIOSurfaceWidth: @(W), (id)kIOSurfaceHeight: @(H), (id)kIOSurfacePixelFormat: @(io[i].fourcc) } mutableCopy];
            if (io[i].planes == 1) {
                props[(id)kIOSurfaceBytesPerElement] = @(io[i].bpe[0]);
                props[(id)kIOSurfaceBytesPerRow] = @((W * io[i].bpe[0] + 255) / 256 * 256);
            } else {
                NSMutableArray *pl = [NSMutableArray array];
                NSUInteger off = 0;
                for (NSUInteger k = 0; k < io[i].planes; k++) {
                    NSUInteger pw = W / io[i].sub[k], ph = H / io[i].sub[k], bpr = (pw * io[i].bpe[k] + 255) / 256 * 256;
                    [pl addObject:@{ (id)kIOSurfacePlaneWidth: @(pw), (id)kIOSurfacePlaneHeight: @(ph), (id)kIOSurfacePlaneBytesPerElement: @(io[i].bpe[k]),
                                     (id)kIOSurfacePlaneBytesPerRow: @(bpr), (id)kIOSurfacePlaneOffset: @(off), (id)kIOSurfacePlaneSize: @(bpr * ph) }];
                    off += (bpr * ph + 4095) / 4096 * 4096;
                }
                props[(id)kIOSurfacePlaneInfo] = pl;
                props[(id)kIOSurfaceAllocSize] = @(off);
            }
            IOSurfaceRef sf = IOSurfaceCreate((__bridge CFDictionaryRef)props);
            if (!sf) { printf("ws-ios %-9s surface refused by IOSurfaceCreate\n", io[i].name); check(NO, @"ws-ios: IOSurfaceCreate"); continue; }
            for (NSUInteger k = 0; k < io[i].planes; k++) {
                NSString *nm = [NSString stringWithFormat:@"ws-ios %s.%lu", io[i].name, (unsigned long)k];
                NSUInteger pw = W / io[i].sub[k], ph = H / io[i].sub[k], bpe = io[i].bpe[k], row = pw * bpe;
                IOSurfaceLock(sf, 0, NULL);
                uint8_t *base = io[i].planes > 1 ? IOSurfaceGetBaseAddressOfPlane(sf, k) : IOSurfaceGetBaseAddress(sf);
                NSUInteger sbpr = io[i].planes > 1 ? IOSurfaceGetBytesPerRowOfPlane(sf, k) : IOSurfaceGetBytesPerRow(sf);
                NSMutableData *want = [NSMutableData dataWithLength:row * ph];
                fill_bytes(want.mutableBytes, row * ph, (uint32_t)(i * 5 + k), bpe == 8);
                for (NSUInteger y = 0; y < ph; y++) memcpy(base + y * sbpr, (const uint8_t *)want.bytes + y * row, row);
                IOSurfaceUnlock(sf, 0, NULL);
                id<MTLTexture> it = [d newTextureWithDescriptor:desc(MTLTextureType2D, io[i].f[k], pw, ph, 1, 1, 1, CA, MTLStorageModeShared)
                                                      iosurface:sf plane:k];
                id<MTLTexture> pv = [d newTextureWithDescriptor:desc(MTLTextureType2D, io[i].f[k], pw, ph, 1, 1, 1, CA, MTLStorageModePrivate)];
                id<MTLBuffer> ob = [d newBufferWithLength:row * ph options:MTLResourceStorageModeShared];
                printf("%-10s texture %s (surface bytesPerRow %lu)\n", nm.UTF8String, it ? "ok" : "refused (see the NVGMetal lines of the log)", (unsigned long)sbpr);
                check(it && pv && ob, [NSString stringWithFormat:@"%@: refused", nm]);
                if (!it || !pv || !ob) continue;
                id<MTLCommandBuffer> cb = [q commandBuffer];
                id<MTLBlitCommandEncoder> be = [cb blitCommandEncoder];
                [be copyFromTexture:it toTexture:pv];
                [be copyFromTexture:pv sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(pw, ph, 1)
                           toBuffer:ob destinationOffset:0 destinationBytesPerRow:row destinationBytesPerImage:row * ph];
                [be endEncoding];
                if (commit(cb, nm) && !same_bytes(ob.contents, want.bytes, row * ph, nm)) {
                    diag_texels(nm, ob.contents, want.bytes, pw * ph, pw, bpe, 0);
                    diag_reread(nm, q, pv, 0, 0, pw, ph, bpe, want.bytes, 0);
                }
            }
            CFRelease(sf);
        }
    }
    /* ws-req: NVGMetal's own report of the driver's linear requirements (no GPU work; printed, not checked) */
    if (section(@"ws-req")) {
        void *h = g_bundle_exec ? dlopen(g_bundle_exec, RTLD_LAZY | RTLD_NOLOAD) : NULL;   /* the bundle is loaded RTLD_LOCAL */
        NSString *(*report)(id<MTLDevice>) = h ? (NSString *(*)(id<MTLDevice>))dlsym(h, "NVGMTLLinearRequirementsReport") : NULL;
        check(report != NULL, @"ws-req: NVGMetal has no NVGMTLLinearRequirementsReport");
        NSString *r = report ? report(d) : nil;
        if (r) printf("%s", r.UTF8String);
        else printf("ws-req    no report\n");
    }
    /* ws-perf: replaceRegion of 256x256 and getBytes of 1920x1080 BGRA8 (Shared), mean times; printed, not checked */
    if (section(@"ws-perf")) {
        id<MTLTexture> t = [d newTextureWithDescriptor:desc(MTLTextureType2D, MTLPixelFormatBGRA8Unorm, 1920, 1080, 1, 1, 1, CA, MTLStorageModeShared)];
        check(t != nil, @"ws-perf: texture refused");
        if (t) {
            NSMutableData *a = [NSMutableData dataWithLength:1920 * 1080 * 4];
            fill_bytes(a.mutableBytes, 256 * 256 * 4, 3, NO);
            double t0 = CFAbsoluteTimeGetCurrent();
            for (int k = 0; k < 50; k++)
                [t replaceRegion:MTLRegionMake2D((k % 7) * 256, (k % 4) * 256, 256, 256) mipmapLevel:0 withBytes:a.bytes bytesPerRow:1024];
            double tr = (CFAbsoluteTimeGetCurrent() - t0) * 1e3 / 50;
            t0 = CFAbsoluteTimeGetCurrent();
            for (int k = 0; k < 10; k++) [t getBytes:a.mutableBytes bytesPerRow:1920 * 4 fromRegion:MTLRegionMake2D(0, 0, 1920, 1080) mipmapLevel:0];
            double tg = (CFAbsoluteTimeGetCurrent() - t0) * 1e3 / 10;
            printf("ws-perf   replaceRegion 256x256 %.3f ms, getBytes 1920x1080 %.3f ms (%.0f MB/s)\n", tr, tg, 1920.0 * 1080 * 4 / (tg * 1e3));
        }
    }
}

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IOLBF, 0);   /* line-buffered: the log interleaves the probe with the runtime's stderr, also on a crash */
    @autoreleasepool {
        const char *pos[3] = { NULL, NULL, NULL };
        int np = 0;
        for (int i = 1; i < argc; i++) {
            if (!strcmp(argv[i], "--only") && i + 1 < argc) {
                g_only = [@(argv[++i]) componentsSeparatedByString:@","];
                NSArray *known = [kSections componentsSeparatedByString:@","];
                for (NSString *n in g_only)
                    if (![known containsObject:n]) { fprintf(stderr, "--only: no section %s (sections: %s)\n", n.UTF8String, kSections.UTF8String); return 2; }
            } else if (np < 3) pos[np++] = argv[i];
            else { np = 0; break; }
        }
        if (np < 2) {
            fprintf(stderr, "usage: %s NVGMetal.bundle nvgmetal_textures.metallib [service] [--only %s]\n", argv[0], kSections.UTF8String);
            return 2;
        }
        if (g_only) printf("only      %s\n", [g_only componentsJoinedByString:@","].UTF8String);
        const char *svc_name = np > 2 ? pos[2] : "NVGAccelerator";
        NSBundle *b = [NSBundle bundleWithPath:@(pos[0])];
        NSError *err = nil;
        if (!b || ![b loadAndReturnError:&err]) { printf("NVGMETAL_TEXTURES FAIL bundle: %s\n", err.localizedDescription.UTF8String); return 1; }
        g_bundle_exec = strdup(b.executablePath.fileSystemRepresentation);
        io_service_t svc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching(svc_name));
        if (!svc) { printf("NVGMETAL_TEXTURES FAIL no %s service\n", svc_name); return 1; }
        id<MTLDevice> d = [[b.principalClass alloc] performSelector:@selector(initWithAcceleratorPort:) withObject:(__bridge id)(void *)(uintptr_t)svc];
        IOObjectRelease(svc);
        if (!d) { printf("NVGMETAL_TEXTURES FAIL NVGMTLDevice refused (see the NVGMetal lines of the log)\n"); return 1; }
        printf("device %s on %s\n", d.name.UTF8String, svc_name);
        id<MTLLibrary> lib = [d newLibraryWithURL:[NSURL fileURLWithPath:@(pos[1])] error:&err];
        if (!lib) { printf("NVGMETAL_TEXTURES FAIL library: %s\n", err.localizedDescription.UTF8String); return 1; }
        id<MTLCommandQueue> q = [d newCommandQueue];
        const MTLTextureUsage R = MTLTextureUsageShaderRead, W = MTLTextureUsageShaderWrite, RT = MTLTextureUsageRenderTarget;

        /* ---- cpu: replaceRegion / getBytes through the GPU copy, every type ---- */
        id<MTLTexture> t1 = [d newTextureWithDescriptor:desc(MTLTextureType1D, MTLPixelFormatRGBA8Unorm, 64, 1, 1, 1, 1, R, MTLStorageModeShared)];
        id<MTLTexture> t1a = [d newTextureWithDescriptor:desc(MTLTextureType1DArray, MTLPixelFormatRGBA8Unorm, 32, 1, 1, 1, 4, R, MTLStorageModeManaged)];
        id<MTLTexture> t2 = [d newTextureWithDescriptor:desc(MTLTextureType2D, MTLPixelFormatRGBA8Unorm, 64, 32, 1, 7, 1, R | W, MTLStorageModeShared)];
        id<MTLTexture> t2a = [d newTextureWithDescriptor:desc(MTLTextureType2DArray, MTLPixelFormatR32Uint, 16, 16, 1, 3, 3, R, MTLStorageModeManaged)];
        id<MTLTexture> tc = [d newTextureWithDescriptor:desc(MTLTextureTypeCube, MTLPixelFormatRGBA8Unorm, 8, 8, 1, 4, 1, R, MTLStorageModeShared)];
        id<MTLTexture> t3 = [d newTextureWithDescriptor:desc(MTLTextureType3D, MTLPixelFormatR32Uint, 8, 8, 8, 1, 1, R, MTLStorageModeShared)];
        check(t1 && t1a && t2 && t2a && tc && t3, @"cpu: a texture type was refused");
        BOOL cpu = section(@"cpu");
        if (cpu && t1) roundtrip(t1, 0, 0, MTLRegionMake1D(0, 64), 1, @"cpu-1d");
        if (cpu && t1a) roundtrip(t1a, 0, 3, MTLRegionMake1D(0, 32), 2, @"cpu-1darr");
        if (cpu && t2) { roundtrip(t2, 0, 0, MTLRegionMake2D(0, 0, 64, 32), 3, @"cpu-2d"); roundtrip(t2, 2, 0, MTLRegionMake2D(2, 1, 5, 3), 4, @"cpu-2d-l2"); }
        /* cpu-2darr and cpu-3d write what read-array and read-3d read: they run with those too */
        if ((cpu || wants(@"read-array")) && t2a) roundtrip(t2a, 1, 2, MTLRegionMake2D(0, 0, 8, 8), 5, @"cpu-2darr");
        if (cpu && tc) roundtrip(tc, 1, 3, MTLRegionMake2D(0, 0, 4, 4), 6, @"cpu-cube");
        if ((cpu || wants(@"read-3d")) && t3) roundtrip(t3, 0, 0, MTLRegionMake3D(0, 0, 0, 8, 8, 8), 7, @"cpu-3d");

        /* ---- refuse: never data that is not there ---- */
        if (section(@"refuse")) {
            check([d newTextureWithDescriptor:desc(MTLTextureType2D, MTLPixelFormatASTC_4x4_LDR, 16, 16, 1, 1, 1, R, MTLStorageModePrivate)] == nil,
                  @"refuse: ASTC made");
            /* M15 (2e8a0a17): Memoryless render targets are made as Private, as the reference driver does */
            check([d newTextureWithDescriptor:desc(MTLTextureType2D, MTLPixelFormatRGBA8Unorm, 16, 16, 1, 1, 1, RT, MTLStorageModeMemoryless)] != nil,
                  @"Memoryless render target refused");
        }

        /* ---- blit ---- */
        id<MTLTexture> pa = [d newTextureWithDescriptor:desc(MTLTextureType2DArray, MTLPixelFormatRGBA8Unorm, 16, 16, 1, 5, 2, R, MTLStorageModePrivate)];
        id<MTLTexture> pb = [d newTextureWithDescriptor:desc(MTLTextureType2D, MTLPixelFormatRGBA8Unorm, 16, 16, 1, 5, 1, R, MTLStorageModePrivate)];
        id<MTLBuffer> in = [d newBufferWithLength:2048 options:MTLResourceStorageModeShared];
        id<MTLBuffer> out = [d newBufferWithLength:2048 options:MTLResourceStorageModeShared];
        if (section(@"blit") && pa && pb && in && out) {
            uint32_t *iv = in.contents;
            for (uint32_t i = 0; i < 256; i++) iv[i] = px(i % 16, i / 16, 0, 0x5a);
            for (uint32_t y = 0; y < 16; y++)
                for (uint32_t x = 0; x < 16; x++) iv[256 + y * 16 + x] = ((x / 2 + y / 2) & 1) ? 0xff00ff00u : 0x0000ff00u;
            id<MTLCommandBuffer> cb = [q commandBuffer];
            id<MTLBlitCommandEncoder> e = [cb blitCommandEncoder];
            [e copyFromBuffer:in sourceOffset:0 sourceBytesPerRow:64 sourceBytesPerImage:1024 sourceSize:MTLSizeMake(16, 16, 1)
                    toTexture:pa destinationSlice:0 destinationLevel:0 destinationOrigin:MTLOriginMake(0, 0, 0)];
            [e copyFromBuffer:in sourceOffset:1024 sourceBytesPerRow:64 sourceBytesPerImage:1024 sourceSize:MTLSizeMake(16, 16, 1)
                    toTexture:pa destinationSlice:1 destinationLevel:0 destinationOrigin:MTLOriginMake(0, 0, 0)];
            [e copyFromTexture:pa sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(4, 4, 0) sourceSize:MTLSizeMake(8, 8, 1)
                     toTexture:pb destinationSlice:0 destinationLevel:0 destinationOrigin:MTLOriginMake(0, 0, 0)];
            [e generateMipmapsForTexture:pa];
            [e copyFromTexture:pb sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(8, 8, 1)
                      toBuffer:out destinationOffset:0 destinationBytesPerRow:32 destinationBytesPerImage:256];
            [e copyFromTexture:pa sourceSlice:1 sourceLevel:1 sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(8, 8, 1)
                      toBuffer:out destinationOffset:1024 destinationBytesPerRow:32 destinationBytesPerImage:256];
            [e endEncoding];
            if (commit(cb, @"blit")) {
                uint32_t want[64], want2[64];
                for (uint32_t y = 0; y < 8; y++)
                    for (uint32_t x = 0; x < 8; x++) { want[y * 8 + x] = px(x + 4, y + 4, 0, 0x5a); want2[y * 8 + x] = ((x + y) & 1) ? 0xff00ff00u : 0x0000ff00u; }
                compare(out.contents, want, 64, @"blit-copy");
                compare((const uint32_t *)out.contents + 256, want2, 64, @"blit-mips");
            }
            /* getBytes of a Private texture: refused (logged), the bytes stay as they were */
            uint32_t sentinel[4] = { 0xabababab, 0xabababab, 0xabababab, 0xabababab };
            [pb getBytes:sentinel bytesPerRow:16 fromRegion:MTLRegionMake2D(0, 0, 4, 1) mipmapLevel:0];
            check(sentinel[0] == 0xabababab, @"refuse: getBytes of a Private texture gave data");
        }
        /* depth-stencil: each aspect up from a buffer and back, compared (the runtime log puts this line before the
         * driver's work for the image, so what the driver does for a depth-stencil image lands after it) */
        BOOL dsOn = section(@"ds");
        if (dsOn) printf("ds-create  Depth32Float_Stencil8 8x8 Private\n");
        id<MTLTexture> ds = !dsOn ? nil : [d newTextureWithDescriptor:desc(MTLTextureType2D, MTLPixelFormatDepth32Float_Stencil8, 8, 8, 1, 1, 1, R | RT, MTLStorageModePrivate)];
        id<MTLBuffer> dsin = [d newBufferWithLength:1024 options:MTLResourceStorageModeShared];
        id<MTLBuffer> dsout = [d newBufferWithLength:1024 options:MTLResourceStorageModeShared];
        check(!dsOn || ds != nil, @"blit-ds: Depth32Float_Stencil8 refused");
        if (ds && dsin && dsout) {
            float *dv = dsin.contents;
            uint8_t *sv = (uint8_t *)dsin.contents + 512;
            uint32_t wantd[64], wants[16];
            for (uint32_t i = 0; i < 64; i++) { dv[i] = (float)i / 64.0f; sv[i] = (uint8_t)(i * 3 + 1); memcpy(&wantd[i], &dv[i], 4); }
            memcpy(wants, sv, 64);
            memset(dsout.contents, 0xcd, 1024);
            id<MTLCommandBuffer> cb = [q commandBuffer];
            id<MTLBlitCommandEncoder> e = [cb blitCommandEncoder];
            [e copyFromBuffer:dsin sourceOffset:0 sourceBytesPerRow:32 sourceBytesPerImage:256 sourceSize:MTLSizeMake(8, 8, 1) toTexture:ds
             destinationSlice:0 destinationLevel:0 destinationOrigin:MTLOriginMake(0, 0, 0) options:MTLBlitOptionDepthFromDepthStencil];
            [e copyFromBuffer:dsin sourceOffset:512 sourceBytesPerRow:8 sourceBytesPerImage:64 sourceSize:MTLSizeMake(8, 8, 1) toTexture:ds
             destinationSlice:0 destinationLevel:0 destinationOrigin:MTLOriginMake(0, 0, 0) options:MTLBlitOptionStencilFromDepthStencil];
            [e copyFromTexture:ds sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(8, 8, 1) toBuffer:dsout
             destinationOffset:0 destinationBytesPerRow:32 destinationBytesPerImage:256 options:MTLBlitOptionDepthFromDepthStencil];
            [e copyFromTexture:ds sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(8, 8, 1) toBuffer:dsout
             destinationOffset:512 destinationBytesPerRow:8 destinationBytesPerImage:64 options:MTLBlitOptionStencilFromDepthStencil];
            [e endEncoding];
            if (commit(cb, @"blit-ds")) {
                compare(dsout.contents, wantd, 64, @"ds-depth");
                compare((const uint32_t *)((const uint8_t *)dsout.contents + 512), wants, 16, @"ds-stencil");
            }
        }

        /* the same with a Depth32Float texture (no stencil plane): when this one keeps its data and the
         * Depth32Float_Stencil8 does not, the loss is the combined format's (the runtime's refused unmap comes with it) */
        BOOL d32On = section(@"d32");
        if (d32On) printf("d32-create Depth32Float 8x8 Private\n");
        id<MTLTexture> d32 = !d32On ? nil : [d newTextureWithDescriptor:desc(MTLTextureType2D, MTLPixelFormatDepth32Float, 8, 8, 1, 1, 1, R | RT, MTLStorageModePrivate)];
        id<MTLBuffer> d32in = [d newBufferWithLength:256 options:MTLResourceStorageModeShared];
        id<MTLBuffer> d32out = [d newBufferWithLength:256 options:MTLResourceStorageModeShared];
        check(!d32On || d32 != nil, @"blit-d32: Depth32Float refused");
        if (d32 && d32in && d32out) {
            float *dv = d32in.contents;
            uint32_t want[64];
            for (uint32_t i = 0; i < 64; i++) { dv[i] = (float)(i + 1) / 128.0f; memcpy(&want[i], &dv[i], 4); }
            memset(d32out.contents, 0xcd, 256);
            id<MTLCommandBuffer> cb = [q commandBuffer];
            id<MTLBlitCommandEncoder> e = [cb blitCommandEncoder];
            [e copyFromBuffer:d32in sourceOffset:0 sourceBytesPerRow:32 sourceBytesPerImage:256 sourceSize:MTLSizeMake(8, 8, 1) toTexture:d32
             destinationSlice:0 destinationLevel:0 destinationOrigin:MTLOriginMake(0, 0, 0)];
            [e copyFromTexture:d32 sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(8, 8, 1) toBuffer:d32out
             destinationOffset:0 destinationBytesPerRow:32 destinationBytesPerImage:256];
            [e endEncoding];
            if (commit(cb, @"blit-d32")) compare(d32out.contents, want, 64, @"d32-depth");
        }

        /* ---- views ---- */
        id<MTLTexture> vsrc = [d newTextureWithDescriptor:desc(MTLTextureType2DArray, MTLPixelFormatRGBA8Unorm, 8, 8, 1, 3, 6, R, MTLStorageModeShared)];
        if (section(@"view") && vsrc) {
            roundtrip(vsrc, 1, 4, MTLRegionMake2D(0, 0, 4, 4), 9, @"view-src");
            id<MTLTexture> v = [vsrc newTextureViewWithPixelFormat:MTLPixelFormatRGBA8Unorm textureType:MTLTextureType2D levels:NSMakeRange(1, 2) slices:NSMakeRange(4, 1)];
            id<MTLTexture> cube = [vsrc newTextureViewWithPixelFormat:MTLPixelFormatRGBA8Unorm textureType:MTLTextureTypeCube levels:NSMakeRange(0, 3) slices:NSMakeRange(0, 6)];
            id<MTLTexture> srgb = [vsrc newTextureViewWithPixelFormat:MTLPixelFormatRGBA8Unorm_sRGB];
            check(v && cube && srgb, @"views: a view was refused");
            check([vsrc newTextureViewWithPixelFormat:MTLPixelFormatR32Float] == nil, @"views: a format view without PixelFormatView was made");
            if (v && out) {
                id<MTLCommandBuffer> cb = [q commandBuffer];
                id<MTLBlitCommandEncoder> e = [cb blitCommandEncoder];
                [e copyFromTexture:v sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(4, 4, 1)
                          toBuffer:out destinationOffset:0 destinationBytesPerRow:16 destinationBytesPerImage:64];
                [e endEncoding];
                if (commit(cb, @"view")) {
                    uint32_t want[16];
                    for (uint32_t i = 0; i < 16; i++) want[i] = px(i % 4, i / 4, 0, 9);
                    compare(out.contents, want, 16, @"view");
                }
            }
        }

        /* ---- bc: blocks copied as they are ---- */
        BOOL bcOn = section(@"bc");
        id<MTLTexture> bc1 = !bcOn ? nil : [d newTextureWithDescriptor:desc(MTLTextureType2D, MTLPixelFormatBC1_RGBA, 8, 8, 1, 1, 1, R, MTLStorageModeShared)];
        id<MTLTexture> bc7 = !bcOn ? nil : [d newTextureWithDescriptor:desc(MTLTextureType2D, MTLPixelFormatBC7_RGBAUnorm, 8, 8, 1, 1, 1, R, MTLStorageModeShared)];
        if (bcOn) printf("bc        BC1 %s, BC7 %s\n", bc1 ? "made" : "refused", bc7 ? "made" : "refused");
        if (bc1 && bc7) {
            uint8_t blk[64], back[64];
            for (int i = 0; i < 64; i++) blk[i] = (uint8_t)(i * 7 + 1);
            [bc1 replaceRegion:MTLRegionMake2D(0, 0, 8, 8) mipmapLevel:0 withBytes:blk bytesPerRow:16];
            memset(back, 0, sizeof back);
            [bc1 getBytes:back bytesPerRow:16 fromRegion:MTLRegionMake2D(0, 0, 8, 8) mipmapLevel:0];
            check(!memcmp(blk, back, 32), @"bc: BC1 blocks changed");
            [bc7 replaceRegion:MTLRegionMake2D(0, 0, 8, 8) mipmapLevel:0 withBytes:blk bytesPerRow:32];
            memset(back, 0, sizeof back);
            [bc7 getBytes:back bytesPerRow:32 fromRegion:MTLRegionMake2D(0, 0, 8, 8) mipmapLevel:0];
            check(!memcmp(blk, back, 64), @"bc: BC7 blocks changed");
        }

        /* ---- sample / read / rw / linear / heap: the compute kernels ---- */
        /* only the pipelines of the sections that run */
        id<MTLComputePipelineState> ps = wants(@"sample") ? mkpipe(d, lib, @"tex_sample") : nil;
        id<MTLComputePipelineState> pr = wants(@"rw") || wants(@"linear") || wants(@"heap") ? mkpipe(d, lib, @"tex_read_u32") : nil;
        id<MTLComputePipelineState> pra = wants(@"read-array") ? mkpipe(d, lib, @"tex_read_array") : nil;
        id<MTLComputePipelineState> pr3 = wants(@"read-3d") ? mkpipe(d, lib, @"tex_read_3d") : nil;
        id<MTLComputePipelineState> prw = wants(@"rw") ? mkpipe(d, lib, @"tex_rw") : nil;
        MTLSamplerDescriptor *sd = [MTLSamplerDescriptor new];
        sd.minFilter = MTLSamplerMinMagFilterNearest; sd.magFilter = MTLSamplerMinMagFilterNearest;
        id<MTLSamplerState> smp = [d newSamplerStateWithDescriptor:sd];
        check(smp != nil, @"sampler refused");
        id<MTLTexture> ssrc = [d newTextureWithDescriptor:desc(MTLTextureType2D, MTLPixelFormatRGBA8Unorm, 16, 16, 1, 1, 1, R, MTLStorageModeShared)];
        id<MTLTexture> sdst = [d newTextureWithDescriptor:desc(MTLTextureType2D, MTLPixelFormatRGBA8Unorm, 16, 16, 1, 1, 1, W, MTLStorageModeShared)];
        if (section(@"sample") && ps && smp && ssrc && sdst) {
            uint32_t a[256], r[256], want[256];
            for (uint32_t i = 0; i < 256; i++) {
                a[i] = px(i % 16, i / 16, 0, 0x11) | 0x80000000u;
                want[i] = ((a[i] >> 16) & 0xff) | (a[i] & 0xff00) | ((a[i] & 0xff) << 16) | (a[i] & 0xff000000u);
            }
            [ssrc replaceRegion:MTLRegionMake2D(0, 0, 16, 16) mipmapLevel:0 withBytes:a bytesPerRow:64];
            id<MTLCommandBuffer> cb = [q commandBuffer];
            id<MTLComputeCommandEncoder> e = [cb computeCommandEncoder];
            [e setComputePipelineState:ps];
            [e setTexture:ssrc atIndex:0]; [e setTexture:sdst atIndex:1]; [e setSamplerState:smp atIndex:0];
            [e dispatchThreads:MTLSizeMake(16, 16, 1) threadsPerThreadgroup:MTLSizeMake(8, 8, 1)];
            [e endEncoding];
            if (commit(cb, @"sample")) {
                [sdst getBytes:r bytesPerRow:64 fromRegion:MTLRegionMake2D(0, 0, 16, 16) mipmapLevel:0];
                compare(r, want, 256, @"sample");
            }
        }
        id<MTLBuffer> ob = [d newBufferWithLength:65536 options:MTLResourceStorageModeShared];
        /* sample-ng: the sampler alone (into a buffer) and the float image store alone, neither behind a size query */
        id<MTLComputePipelineState> psb = wants(@"sample-ng") ? mkpipe(d, lib, @"tex_sample_buf") : nil;
        id<MTLComputePipelineState> pfs = wants(@"sample-ng") ? mkpipe(d, lib, @"tex_fstore_ng") : nil;
        id<MTLTexture> fdst = [d newTextureWithDescriptor:desc(MTLTextureType2D, MTLPixelFormatRGBA8Unorm, 16, 16, 1, 1, 1, W, MTLStorageModeShared)];
        if (section(@"sample-ng") && psb && pfs && smp && ssrc && fdst && ob) {
            uint32_t a[256], r[256], want[256];
            for (uint32_t i = 0; i < 256; i++) {
                a[i] = px(i % 16, i / 16, 0, 0x11) | 0x80000000u;
                want[i] = px(i % 16, i / 16, 0, 0x22) | 0x80000000u;
            }
            [ssrc replaceRegion:MTLRegionMake2D(0, 0, 16, 16) mipmapLevel:0 withBytes:a bytesPerRow:64];
            memset(ob.contents, 0xcd, 1024);
            id<MTLCommandBuffer> cb = [q commandBuffer];
            id<MTLComputeCommandEncoder> e = [cb computeCommandEncoder];
            [e setComputePipelineState:psb];
            [e setTexture:ssrc atIndex:0]; [e setSamplerState:smp atIndex:0]; [e setBuffer:ob offset:0 atIndex:0];
            [e dispatchThreads:MTLSizeMake(16, 16, 1) threadsPerThreadgroup:MTLSizeMake(8, 8, 1)];
            [e setComputePipelineState:pfs];
            [e setTexture:fdst atIndex:0];
            [e dispatchThreads:MTLSizeMake(16, 16, 1) threadsPerThreadgroup:MTLSizeMake(8, 8, 1)];
            [e endEncoding];
            if (commit(cb, @"sample-ng")) {
                compare(ob.contents, a, 256, @"sample-buf");
                [fdst getBytes:r bytesPerRow:64 fromRegion:MTLRegionMake2D(0, 0, 16, 16) mipmapLevel:0];
                compare(r, want, 256, @"fstore-ng");
            }
        }
        /* nil: is_null_texture of a binding never set, set to nil after a texture, and set (ssrc: 0x11 pixels, alpha 0x80) */
        id<MTLComputePipelineState> pnil = wants(@"nil") ? mkpipe(d, lib, @"tex_nil") : nil;
        if (section(@"nil") && pnil && smp && ssrc && ob) {
            uint32_t a[256];   /* its own contents (--only nil runs without sample-ng, which fills ssrc otherwise) */
            for (uint32_t i = 0; i < 256; i++) a[i] = px(i % 16, i / 16, 0, 0x11) | 0x80000000u;
            [ssrc replaceRegion:MTLRegionMake2D(0, 0, 16, 16) mipmapLevel:0 withBytes:a bytesPerRow:64];
            for (int k = 0; k < 3; k++) {
                static const char *const nm[3] = { "nil-never", "nil-reset", "nil-set" };
                memset(ob.contents, 0xcd, 16);
                id<MTLCommandBuffer> cb = [q commandBuffer];
                id<MTLComputeCommandEncoder> e = [cb computeCommandEncoder];
                [e setComputePipelineState:pnil];
                [e setSamplerState:smp atIndex:0]; [e setBuffer:ob offset:0 atIndex:0];
                if (k == 0) [e setTexture:ssrc atIndex:1];
                if (k == 1) { [e setTexture:ssrc atIndex:0]; [e setTexture:nil atIndex:0]; }
                if (k == 2) { [e setTexture:ssrc atIndex:0]; [e setTexture:ssrc atIndex:1]; }
                [e dispatchThreads:MTLSizeMake(1, 1, 1) threadsPerThreadgroup:MTLSizeMake(1, 1, 1)];
                [e endEncoding];
                if (commit(cb, @(nm[k]))) {
                    const uint32_t *o = ob.contents;
                    int ok = k == 0 ? o[0] == 1 && o[1] == 0 && o[2] == 0 : k == 1 ? o[0] == 1 && o[1] == 1 && o[2] == 0
                                    : o[0] == 0 && o[1] == 0 && o[2] != 0 && o[2] != 0xcdcdcdcdu;
                    printf("%-10s %s (null %u %u, sample bits 0x%08x)\n", nm[k], ok ? "PASS" : "FAIL", o[0], o[1], o[2]);
                    check(ok, [NSString stringWithFormat:@"%s: null %u %u, sample bits 0x%08x", nm[k], o[0], o[1], o[2]]);
                }
            }
        }
        /* fstore-buf: tex_fstore_ng with a buffer */
        id<MTLComputePipelineState> pfb = wants(@"fstore-buf") ? mkpipe(d, lib, @"tex_fstore_ng_buf") : nil;
        id<MTLTexture> fdst2 = [d newTextureWithDescriptor:desc(MTLTextureType2D, MTLPixelFormatRGBA8Unorm, 16, 16, 1, 1, 1, W, MTLStorageModeShared)];
        if (section(@"fstore-buf") && pfb && fdst2 && ob) {
            uint32_t r[256], want[256];
            for (uint32_t i = 0; i < 256; i++) want[i] = px(i % 16, i / 16, 0, 0x33) | 0x80000000u;
            memset(ob.contents, 0xcd, 1024);
            id<MTLCommandBuffer> cb = [q commandBuffer];
            id<MTLComputeCommandEncoder> e = [cb computeCommandEncoder];
            [e setComputePipelineState:pfb];
            [e setTexture:fdst2 atIndex:0]; [e setBuffer:ob offset:0 atIndex:0];
            [e dispatchThreads:MTLSizeMake(16, 16, 1) threadsPerThreadgroup:MTLSizeMake(8, 8, 1)];
            [e endEncoding];
            if (commit(cb, @"fstore-buf")) {
                compare(ob.contents, want, 256, @"fstore-buf-buf");
                [fdst2 getBytes:r bytesPerRow:64 fromRegion:MTLRegionMake2D(0, 0, 16, 16) mipmapLevel:0];
                compare(r, want, 256, @"fstore-buf-tex");
            }
        }
        if (section(@"read-array") && pra && t2a && ob) {   /* t2a: slice 2, level 1 written above (cpu-2darr) */
            uint32_t sl[2] = { 2, 1 };
            id<MTLCommandBuffer> cb = [q commandBuffer];
            id<MTLComputeCommandEncoder> e = [cb computeCommandEncoder];
            [e setComputePipelineState:pra];
            [e setTexture:t2a atIndex:0]; [e setBuffer:ob offset:0 atIndex:0]; [e setBytes:sl length:8 atIndex:1];
            [e dispatchThreads:MTLSizeMake(8, 8, 1) threadsPerThreadgroup:MTLSizeMake(8, 8, 1)];
            [e endEncoding];
            if (commit(cb, @"read-array")) {
                uint32_t want[64];
                for (uint32_t i = 0; i < 64; i++) want[i] = px(i % 8, i / 8, 0, 5);
                compare(ob.contents, want, 64, @"read-array");
            }
        }
        if (section(@"read-3d") && pr3 && t3 && ob) {
            id<MTLCommandBuffer> cb = [q commandBuffer];
            id<MTLComputeCommandEncoder> e = [cb computeCommandEncoder];
            [e setComputePipelineState:pr3];
            [e setTexture:t3 atIndex:0]; [e setBuffer:ob offset:0 atIndex:0];
            [e dispatchThreads:MTLSizeMake(8, 8, 8) threadsPerThreadgroup:MTLSizeMake(4, 4, 4)];
            [e endEncoding];
            if (commit(cb, @"read-3d")) {
                uint32_t want[512];
                for (uint32_t i = 0; i < 512; i++) want[i] = px(i % 8, (i / 8) % 8, i / 64, 7);
                compare(ob.contents, want, 512, @"read-3d");
            }
        }
        id<MTLTexture> rw = [d newTextureWithDescriptor:desc(MTLTextureType2D, MTLPixelFormatR32Uint, 16, 16, 1, 1, 1, R | W, MTLStorageModeShared)];
        if (section(@"rw") && prw && rw) {
            uint32_t a[256], r[256], want[256];
            for (uint32_t i = 0; i < 256; i++) { a[i] = i * 5u; want[i] = a[i] * 3u + 1u; }
            [rw replaceRegion:MTLRegionMake2D(0, 0, 16, 16) mipmapLevel:0 withBytes:a bytesPerRow:64];
            id<MTLCommandBuffer> cb = [q commandBuffer];
            id<MTLComputeCommandEncoder> e = [cb computeCommandEncoder];
            [e setComputePipelineState:prw];
            [e setTexture:rw atIndex:0];
            [e dispatchThreads:MTLSizeMake(16, 16, 1) threadsPerThreadgroup:MTLSizeMake(16, 16, 1)];
            [e endEncoding];
            if (commit(cb, @"rw")) {
                [rw getBytes:r bytesPerRow:64 fromRegion:MTLRegionMake2D(0, 0, 16, 16) mipmapLevel:0];
                compare(r, want, 256, @"rw");
            }
            /* the same texture read back by a kernel (the sampled view at 32+n, which read-u32 shows works): tells a
             * lost image store from a getBytes that reads stale data */
            if (pr && ob) {
                memset(ob.contents, 0xcd, 1024);
                cb = [q commandBuffer];
                e = [cb computeCommandEncoder];
                [e setComputePipelineState:pr];
                [e setTexture:rw atIndex:0]; [e setBuffer:ob offset:0 atIndex:0];
                [e dispatchThreads:MTLSizeMake(16, 16, 1) threadsPerThreadgroup:MTLSizeMake(16, 16, 1)];
                [e endEncoding];
                if (commit(cb, @"rw-gpu")) compare(ob.contents, want, 256, @"rw-gpu");
            }
        }
        /* rw-ng: tex_rw without the size guard; what each thread read goes to a buffer */
        id<MTLComputePipelineState> prwn = wants(@"rw-ng") ? mkpipe(d, lib, @"tex_rw_ng") : nil;
        id<MTLTexture> rwn = [d newTextureWithDescriptor:desc(MTLTextureType2D, MTLPixelFormatR32Uint, 16, 16, 1, 1, 1, R | W, MTLStorageModeShared)];
        if (section(@"rw-ng") && prwn && rwn && ob) {
            uint32_t a[256], r[256], want[256];
            for (uint32_t i = 0; i < 256; i++) { a[i] = i * 7u + 2u; want[i] = a[i] * 3u + 1u; }
            [rwn replaceRegion:MTLRegionMake2D(0, 0, 16, 16) mipmapLevel:0 withBytes:a bytesPerRow:64];
            memset(ob.contents, 0xcd, 1024);
            id<MTLCommandBuffer> cb = [q commandBuffer];
            id<MTLComputeCommandEncoder> e = [cb computeCommandEncoder];
            [e setComputePipelineState:prwn];
            [e setTexture:rwn atIndex:0]; [e setBuffer:ob offset:0 atIndex:0];
            [e dispatchThreads:MTLSizeMake(16, 16, 1) threadsPerThreadgroup:MTLSizeMake(16, 16, 1)];
            [e endEncoding];
            if (commit(cb, @"rw-ng")) {
                compare(ob.contents, a, 256, @"rw-ng-read");
                [rwn getBytes:r bytesPerRow:64 fromRegion:MTLRegionMake2D(0, 0, 16, 16) mipmapLevel:0];
                compare(r, want, 256, @"rw-ng-tex");
            }
        }
        /* rw-buf: tex_rw with its size guard and a buffer */
        id<MTLComputePipelineState> prwb = wants(@"rw-buf") ? mkpipe(d, lib, @"tex_rw_buf") : nil;
        id<MTLTexture> rwb = [d newTextureWithDescriptor:desc(MTLTextureType2D, MTLPixelFormatR32Uint, 16, 16, 1, 1, 1, R | W, MTLStorageModeShared)];
        if (section(@"rw-buf") && prwb && rwb && ob) {
            uint32_t a[256], r[256], want[256];
            for (uint32_t i = 0; i < 256; i++) { a[i] = i * 11u + 3u; want[i] = a[i] * 3u + 1u; }
            [rwb replaceRegion:MTLRegionMake2D(0, 0, 16, 16) mipmapLevel:0 withBytes:a bytesPerRow:64];
            memset(ob.contents, 0xcd, 1024);
            id<MTLCommandBuffer> cb = [q commandBuffer];
            id<MTLComputeCommandEncoder> e = [cb computeCommandEncoder];
            [e setComputePipelineState:prwb];
            [e setTexture:rwb atIndex:0]; [e setBuffer:ob offset:0 atIndex:0];
            [e dispatchThreads:MTLSizeMake(16, 16, 1) threadsPerThreadgroup:MTLSizeMake(16, 16, 1)];
            [e endEncoding];
            if (commit(cb, @"rw-buf")) {
                compare(ob.contents, a, 256, @"rw-buf-read");
                [rwb getBytes:r bytesPerRow:64 fromRegion:MTLRegionMake2D(0, 0, 16, 16) mipmapLevel:0];
                compare(r, want, 256, @"rw-buf-tex");
            }
        }
        /* store: a write-only R32Uint texture and a buffer from the same thread */
        id<MTLComputePipelineState> pst = wants(@"store") ? mkpipe(d, lib, @"tex_store") : nil;
        id<MTLTexture> st = [d newTextureWithDescriptor:desc(MTLTextureType2D, MTLPixelFormatR32Uint, 16, 16, 1, 1, 1, R | W, MTLStorageModeShared)];
        if (section(@"store") && pst && st && ob) {
            uint32_t r[256], want[256];
            for (uint32_t i = 0; i < 256; i++) want[i] = i + 0x5000u;
            memset(ob.contents, 0xcd, 1024);
            id<MTLCommandBuffer> cb = [q commandBuffer];
            id<MTLComputeCommandEncoder> e = [cb computeCommandEncoder];
            [e setComputePipelineState:pst];
            [e setTexture:st atIndex:0]; [e setBuffer:ob offset:0 atIndex:0];
            [e dispatchThreads:MTLSizeMake(16, 16, 1) threadsPerThreadgroup:MTLSizeMake(16, 16, 1)];
            [e endEncoding];
            if (commit(cb, @"store")) {
                compare(ob.contents, want, 256, @"store-buf");
                [st getBytes:r bytesPerRow:64 fromRegion:MTLRegionMake2D(0, 0, 16, 16) mipmapLevel:0];
                compare(r, want, 256, @"store-tex");
            }
        }
        /* store without the size guard, and the size queries */
        id<MTLComputePipelineState> png = wants(@"store-ng") ? mkpipe(d, lib, @"tex_store_ng") : nil;
        id<MTLComputePipelineState> psz = wants(@"size") ? mkpipe(d, lib, @"tex_size") : nil;
        id<MTLTexture> st2 = [d newTextureWithDescriptor:desc(MTLTextureType2D, MTLPixelFormatR32Uint, 16, 16, 1, 1, 1, R | W, MTLStorageModeShared)];
        if (section(@"store-ng") && png && st2 && ob) {
            uint32_t r[256], want[256];
            for (uint32_t i = 0; i < 256; i++) want[i] = i + 0x6000u;
            memset(ob.contents, 0xcd, 1024);
            id<MTLCommandBuffer> cb = [q commandBuffer];
            id<MTLComputeCommandEncoder> e = [cb computeCommandEncoder];
            [e setComputePipelineState:png];
            [e setTexture:st2 atIndex:0]; [e setBuffer:ob offset:0 atIndex:0];
            [e dispatchThreads:MTLSizeMake(16, 16, 1) threadsPerThreadgroup:MTLSizeMake(16, 16, 1)];
            [e endEncoding];
            if (commit(cb, @"store-ng")) {
                compare(ob.contents, want, 256, @"store-ng-buf");
                [st2 getBytes:r bytesPerRow:64 fromRegion:MTLRegionMake2D(0, 0, 16, 16) mipmapLevel:0];
                compare(r, want, 256, @"store-ng-tex");
            }
        }
        id<MTLTexture> szw = [d newTextureWithDescriptor:desc(MTLTextureType2D, MTLPixelFormatR32Uint, 24, 8, 1, 1, 1, W, MTLStorageModeShared)];
        id<MTLTexture> szrw = [d newTextureWithDescriptor:desc(MTLTextureType2D, MTLPixelFormatR32Uint, 12, 20, 1, 1, 1, R | W, MTLStorageModeShared)];
        id<MTLTexture> szr = [d newTextureWithDescriptor:desc(MTLTextureType2D, MTLPixelFormatR32Uint, 40, 4, 1, 1, 1, R, MTLStorageModeShared)];
        if (section(@"size") && psz && szw && szrw && szr && ob) {
            memset(ob.contents, 0xcd, 64);
            id<MTLCommandBuffer> cb = [q commandBuffer];
            id<MTLComputeCommandEncoder> e = [cb computeCommandEncoder];
            [e setComputePipelineState:psz];
            [e setTexture:szw atIndex:0]; [e setTexture:szrw atIndex:1]; [e setTexture:szr atIndex:2]; [e setBuffer:ob offset:0 atIndex:0];
            [e dispatchThreads:MTLSizeMake(1, 1, 1) threadsPerThreadgroup:MTLSizeMake(1, 1, 1)];
            [e endEncoding];
            if (commit(cb, @"size")) {
                const uint32_t want[6] = { 24, 8, 12, 20, 40, 4 };
                compare(ob.contents, want, 6, @"size");   /* write w,h; read_write w,h; sampled w,h */
            }
        }
        /* linear: a texture over a buffer, written by replaceRegion (straight into the buffer) and read by a kernel */
        NSUInteger al = [d minimumLinearTextureAlignmentForPixelFormat:MTLPixelFormatR32Uint];
        printf("linear    alignment %lu\n", (unsigned long)al);
        if (section(@"linear") && pr && al && ob) {
            NSUInteger bpr = (20 * 4 + al - 1) / al * al;
            id<MTLBuffer> lb = [d newBufferWithLength:bpr * 16 options:MTLResourceStorageModeShared];
            id<MTLTexture> lt = [lb newTextureWithDescriptor:desc(MTLTextureType2D, MTLPixelFormatR32Uint, 20, 16, 1, 1, 1, R, MTLStorageModeShared)
                                                      offset:0 bytesPerRow:bpr];
            check(lt != nil, @"linear: texture over a buffer refused");
            if (lt) {
                uint32_t a[320];
                for (uint32_t i = 0; i < 320; i++) a[i] = px(i % 20, i / 20, 0, 0x33);
                [lt replaceRegion:MTLRegionMake2D(0, 0, 20, 16) mipmapLevel:0 withBytes:a bytesPerRow:80];
                check(((const uint32_t *)lb.contents)[bpr / 4 * 3 + 5] == px(5, 3, 0, 0x33), @"linear: replaceRegion did not land in the buffer");
                id<MTLCommandBuffer> cb = [q commandBuffer];
                id<MTLComputeCommandEncoder> e = [cb computeCommandEncoder];
                [e setComputePipelineState:pr];
                [e setTexture:lt atIndex:0]; [e setBuffer:ob offset:0 atIndex:0];
                [e dispatchThreads:MTLSizeMake(20, 16, 1) threadsPerThreadgroup:MTLSizeMake(8, 8, 1)];
                [e endEncoding];
                if (commit(cb, @"linear")) compare(ob.contents, a, 320, @"linear");
            }
        }
        /* heap: a texture and a buffer in an automatic heap; a placement heap at offset 0 */
        MTLHeapDescriptor *hd = [MTLHeapDescriptor new];
        hd.size = 1 << 22; hd.storageMode = MTLStorageModePrivate; hd.type = MTLHeapTypeAutomatic;
        id<MTLHeap> h = [d newHeapWithDescriptor:hd];
        check(h != nil, @"heap: automatic heap refused");
        if (section(@"heap") && h && pr && in && ob) {
            id<MTLTexture> ht = [h newTextureWithDescriptor:desc(MTLTextureType2D, MTLPixelFormatR32Uint, 16, 16, 1, 1, 1, R, MTLStorageModePrivate)];
            id<MTLBuffer> hb = [h newBufferWithLength:1024 options:MTLResourceStorageModePrivate];
            check(ht && hb && h.usedSize > 0, @"heap: resources refused");
            if (ht && hb) {
                uint32_t *iv = in.contents;
                for (uint32_t i = 0; i < 256; i++) iv[i] = i * 9u + 4u;
                id<MTLCommandBuffer> cb = [q commandBuffer];
                id<MTLBlitCommandEncoder> be = [cb blitCommandEncoder];
                [be copyFromBuffer:in sourceOffset:0 toBuffer:hb destinationOffset:0 size:1024];
                [be copyFromBuffer:hb sourceOffset:0 sourceBytesPerRow:64 sourceBytesPerImage:1024 sourceSize:MTLSizeMake(16, 16, 1)
                         toTexture:ht destinationSlice:0 destinationLevel:0 destinationOrigin:MTLOriginMake(0, 0, 0)];
                [be endEncoding];
                id<MTLComputeCommandEncoder> e = [cb computeCommandEncoder];
                [e setComputePipelineState:pr];
                [e useHeap:h];
                [e setTexture:ht atIndex:0]; [e setBuffer:ob offset:0 atIndex:0];
                [e dispatchThreads:MTLSizeMake(16, 16, 1) threadsPerThreadgroup:MTLSizeMake(8, 8, 1)];
                [e endEncoding];
                if (commit(cb, @"heap")) compare(ob.contents, iv, 256, @"heap");
            }
        }
        hd.type = MTLHeapTypePlacement;
        id<MTLHeap> ph = [d newHeapWithDescriptor:hd];
        check(ph != nil, @"heap: placement heap refused");
        if (ph) check([ph newTextureWithDescriptor:desc(MTLTextureType2D, MTLPixelFormatRGBA8Unorm, 64, 64, 1, 1, 1, R, MTLStorageModePrivate) offset:0] != nil,
                      @"heap: placement texture refused");
        ws_sections(d, q, lib);
        printf("NVGMETAL_TEXTURES %s %d/%d\n", failed ? "FAIL" : "PASS", checks - failed, checks);
        return failed ? 1 : 0;
    }
}
