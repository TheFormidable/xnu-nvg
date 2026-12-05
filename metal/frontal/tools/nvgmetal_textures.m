/* SPDX-License-Identifier: Apache-2.0 */
/* nvgmetal_textures BUNDLE METALLIB [SERVICE] [--only SECTION,...]: the GPU probe of NVGMetal's package "texturas", as a Metal application
 * sees the device. Loads NVGMetal.bundle by path (nothing installed), makes NVGMTLDevice on the accelerator service
 * SERVICE (default NVGAccelerator; the normal boot's is NVAccel) and checks, through public Metal calls only, every
 * texel on the CPU:
 *   cpu       replaceRegion / getBytes of 1D, 1D array, 2D (with mips), 2D array, cube, 3D; Shared and Managed
 *   refuse    ASTC, Memoryless, getBytes of a Private texture (nil or a logged refusal, never data)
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
 * --only runs the sections named (cpu refuse blit ds d32 view bc sample sample-ng fstore-buf read-array read-3d rw rw-ng
 * rw-buf store store-ng size linear heap) and prints SKIP for every other one; only their pipelines are made.
 * read-array and read-3d also run cpu-2darr / cpu-3d, which write what they read.
 * Last line: NVGMETAL_TEXTURES PASS n/n, or FAIL. Capability answers (supportsBCTextureCompression,
 * readWriteTextureSupport, ...) flip only after this passes on the GPU. GPU work: run only in a GPU window. */
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <IOKit/IOKitLib.h>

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
static NSString *const kSections = @"cpu,refuse,blit,ds,d32,view,bc,sample,sample-ng,fstore-buf,read-array,read-3d,rw,rw-ng,rw-buf,store,store-ng,size,linear,heap";

static id<MTLComputePipelineState> mkpipe(id<MTLDevice> d, id<MTLLibrary> lib, NSString *n)
{
    NSError *err = nil;
    id<MTLFunction> f = [lib newFunctionWithName:n];
    id<MTLComputePipelineState> p = f ? [d newComputePipelineStateWithFunction:f error:&err] : nil;
    printf("pipeline %-14s %s\n", n.UTF8String, p ? "ok" : (f ? err.localizedDescription.UTF8String : "no such function"));
    check(p != nil, [NSString stringWithFormat:@"pipeline %@", n]);
    return p;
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
            check([d newTextureWithDescriptor:desc(MTLTextureType2D, MTLPixelFormatRGBA8Unorm, 16, 16, 1, 1, 1, RT, MTLStorageModeMemoryless)] == nil,
                  @"refuse: Memoryless made");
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
        printf("NVGMETAL_TEXTURES %s %d/%d\n", failed ? "FAIL" : "PASS", checks - failed, checks);
        return failed ? 1 : 0;
    }
}
