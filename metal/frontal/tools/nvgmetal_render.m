/* SPDX-License-Identifier: GPL-3.0-only */
/* nvgmetal_render BUNDLE METALLIB [SERVICE]: NVGMetal's render probe on the GPU, as a Metal application sees the device.
 * Loads NVGMetal.bundle by path (nothing installed), makes NVGMTLDevice on the accelerator service SERVICE (default
 * NVGAccelerator), and draws with nvgmetal_render.metal through public Metal calls only, every pixel read back and
 * checked on the CPU:
 *   triangle  64x64 RGBA8Unorm, cleared black: a red triangle (vertex descriptor, matrix and tint in constant
 *             buffers), Metal's orientation (y up) and winding; then over a blue clear with source-over blending
 *   cube      128x128 BGRA8Unorm + Depth32Float: a cube of six colored faces, rotated, 36 uint16 indices; once with
 *             culling off and depth Less (depth alone hides the back faces), once with back faces culled and depth
 *             Always (culling alone); every pixel compared with a ray cast on the CPU (edge pixels skipped)
 *   depth-*   64x64 RGBA8Unorm + Depth32Float, a full-target quad at a constant depth, both attachments stored and read
 *             back (depth as floats): what the GPU does with the depth clear, write and each compare op on its own
 *             (14th K1: cube-depth drew nothing with Less). Each line prints the colour and depth seen:
 *               depth-clear       clear 0.5, no draw: depth 0.5 everywhere (clear and store reach the image)
 *               depth-always-w    clear 1, Always + write, z 0.25: red, depth 0.25 (write without a test)
 *               depth-less-pass   clear 1, Less, no write, z 0.25: red, depth 1
 *               depth-less-fail   clear 0, Less, z 0.25: black, depth 0
 *               depth-greater     clear 0, Greater, no write, z 0.25: red, depth 0
 *               depth-lequal      clear 0.25, LessEqual, no write, z 0.25: red (equal passes)
 *               depth-never       clear 1, Never, z 0.25: black
 *               depth-order       clear 1, Less + write: red z 0.5, green z 0.75 (hidden), blue z 0.25: blue, depth 0.25
 *             The same at 128x128 and 256x256 (name@128, name@256), and at 128x128 with cube's BGRA8 pipeline (name@128bgra);
 *             cube-* also print what their depth attachment holds after the draw; cube-zwrite is cube-cull with depth
 *             writes (Always): the depth the GPU computes for the faces (0.5 - 0.5 z, between 0.07 and 0.93 here).
 *   visibility-private  64x64, two full-target quads under Counting at offset 0 (accumulated: the core's nvg_vis_sum
 *             kernel on the GPU) and one at 8, into a Private buffer read back by a blit: 2*4096 and 4096 samples;
 *             visibility-shared is the same into a Shared buffer (the CPU sum), for comparison
 *   vertex-levels  a vertex function reads a read_write R32Uint texture at level 2 (a buffer gives it): the whole
 *             64x64 target takes the texel of that level (level k holds 40 + 50 k), red = 140/255
 *   vertex-writes  a vertex function stores 100 + vid into a device buffer and 200 + vid into a write texture
 *             (3 vertices, read back after the pass)
 *   store-only  (M43) a vertex function stores 500 + vid into a device buffer and loads nothing, another only writes
 *             600 + vid into a write texture, and a fragment that only reads an R32Uint read_write texture of 255 paints green
 *   mesh-resources  (drawn by drawMeshThreadgroupsWithIndirectBuffer, M11) a mesh function (32 threads) colours its triangle from a device buffer (red 0.2), a sampled texture
 *             (green 0.6) and a storage texture at level 2 (blue 140) and stores 300 + tid / 400 + tid into a buffer and
 *             a write texture; skipped where the device has no mesh shading
 *   memoryless / restart / dynamic-stride  (M15, M22, M7) a Memoryless depth attachment hides a quad behind another; a
 *             triangle strip cut by 0xffff leaves the centre black; a quad whose vertices are 64 bytes apart by setVertexBuffer:
 *             offset:attributeStride: (MTLBufferLayoutStrideDynamic) covers the target
 *   mesh-object-icb (M11) mesh-object-tg drawn from an indirect command buffer
 *   mesh-object-tg (M11) the same with [[threadgroup(0)]] memory of 64 bytes set by setObjectThreadgroupMemoryLength
 *   mesh-object  (M11) an object function (2 threadgroups of 4, colour from its [[buffer(0)]]) sends a payload to one mesh
 *             threadgroup each: left half ff996633, right half ff0099cc; skipped without the mesh or task stage
 *   stencil-export  a fragment writes [[stencil]] x / 4 into a Stencil8 attachment (Always, Replace, mask 0xff: the
 *             encoder's pass per bit), then a draw with stencil Equal 5 paints green: columns 20-23 green, the rest black
 *   rog     a fragment adds 1 to an R32Uint storage texture in a raster order group, 8 overlapping instances: 8 everywhere
 *   rogbuf  the same on a device buffer in a raster order group (volatile device accesses inside the interlock): 8 everywhere
 *   barycentrics  a fragment returns its [[barycentric_coord]] over a triangle covering a 64x64 target: every pixel
 *             against the barycentrics of its centre (within 2/255)
 *   sample-positions  a 4x target whose quad ends half way through column 32: with every sample at x = 0.25 (setSamplePositions)
 *             column 32 resolves to all green, with every sample at 0.75 to the clear colour (M9)
 *   amplification  two amplified views into a 2-slice array (view i to slice i): slice 0 red, slice 1 green with blue
 *             0.5 (the view index in vertex and fragment)
 * Last line: NVGMETAL_RENDER PASS n/n, or FAIL with what failed. GPU work: run only in a GPU window. */
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <IOKit/IOKitLib.h>
#include <math.h>
#include <unistd.h>
#import "probe_diag.h"

static int checks, failed;
static void check(int ok, NSString *what)
{
    checks++;
    if (!ok) { failed++; printf("FAIL %s\n", what.UTF8String); }
}

struct vtx { float x, y, z, w, r, g, b, a; };

static MTLVertexDescriptor *vertex_descriptor(void)
{
    MTLVertexDescriptor *v = [MTLVertexDescriptor vertexDescriptor];
    v.attributes[0].format = MTLVertexFormatFloat4; v.attributes[0].offset = 0; v.attributes[0].bufferIndex = 0;
    v.attributes[1].format = MTLVertexFormatFloat4; v.attributes[1].offset = 16; v.attributes[1].bufferIndex = 0;
    v.layouts[0].stride = sizeof(struct vtx); v.layouts[0].stepFunction = MTLVertexStepFunctionPerVertex; v.layouts[0].stepRate = 1;
    return v;
}

static id<MTLTexture> target(id<MTLDevice> d, MTLPixelFormat f, NSUInteger w, NSUInteger h)
{
    MTLTextureDescriptor *t = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:f width:w height:h mipmapped:NO];
    t.usage = MTLTextureUsageRenderTarget;
    t.storageMode = MTLStorageModePrivate;
    return [d newTextureWithDescriptor:t];
}

/* the texture's pixels into a shared buffer (blit), after the command buffer that drew them */
static id<MTLBuffer> readback(id<MTLCommandQueue> q, id<MTLTexture> t, NSString *name)
{
    NSUInteger w = t.width, h = t.height;
    id<MTLBuffer> b = [q.device newBufferWithLength:w * h * 4 options:MTLResourceStorageModeShared];
    memset(b.contents, 0xee, w * h * 4);
    id<MTLCommandBuffer> cb = [q commandBuffer];
    id<MTLBlitCommandEncoder> e = [cb blitCommandEncoder];
    [e copyFromTexture:t sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(w, h, 1)
              toBuffer:b destinationOffset:0 destinationBytesPerRow:w * 4 destinationBytesPerImage:w * h * 4];
    [e endEncoding];
    [cb commit];
    [cb waitUntilCompleted];
    check(cb.status == MTLCommandBufferStatusCompleted, [NSString stringWithFormat:@"%@ readback: status %ld %@", name, (long)cb.status,
                                                         cb.error ? cb.error.localizedDescription : @""]);
    return cb.status == MTLCommandBufferStatusCompleted ? b : nil;
}

static int commit(id<MTLCommandBuffer> cb, NSString *name)
{
    double t0 = CFAbsoluteTimeGetCurrent();
    /* a GPU or driver hang must name its test (stdout to a file is buffered) and end the run, not hold it until a kill */
    dispatch_semaphore_t done = dispatch_semaphore_create(0);
    [cb addCompletedHandler:^(id<MTLCommandBuffer> b) { (void)b; dispatch_semaphore_signal(done); }];
    fprintf(stderr, "nvgmetal_render: commit %s\n", name.UTF8String);
    [cb commit];
    if (dispatch_semaphore_wait(done, dispatch_time(DISPATCH_TIME_NOW, 20 * NSEC_PER_SEC))) {
        printf("FAIL %s: command buffer not completed after 20 s (status %ld)\nNVGMETAL_RENDER FAIL (hang in %s)\n",
               name.UTF8String, (long)cb.status, name.UTF8String);
        fflush(stdout); _exit(3);
    }
    printf("%-14s status %ld %.3f ms%s%s\n", name.UTF8String, (long)cb.status, (CFAbsoluteTimeGetCurrent() - t0) * 1e3,
           cb.error ? " error: " : "", cb.error ? cb.error.localizedDescription.UTF8String : "");
    check(cb.status == MTLCommandBufferStatusCompleted, [NSString stringWithFormat:@"%@: command buffer status %ld", name, (long)cb.status]);
    return cb.status == MTLCommandBufferStatusCompleted;
}

static int near_rgba(uint32_t px, unsigned r, unsigned g, unsigned b, unsigned a)   /* RGBA8: r in the low byte */
{
    int c[4] = { (int)(px & 255), (int)(px >> 8 & 255), (int)(px >> 16 & 255), (int)(px >> 24) };
    int w[4] = { (int)r, (int)g, (int)b, (int)a };
    for (int i = 0; i < 4; i++) if (abs(c[i] - w[i]) > 2) return 0;
    return 1;
}

/* ---- the cube on the CPU: which face a pixel sees ---------------------------------------------------------------------- */
static const float FACE_RGB[6][3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 }, { 1, 1, 0 }, { 1, 0, 1 }, { 0, 1, 1 } };   /* +x -x +y -y +z -z */
#define CUBE_SCALE 1.2f
static void rotation(float ax, float ay, float m[3][3])   /* R = Rx(ax) * Ry(ay), rows */
{
    float cx = cosf(ax), sx = sinf(ax), cy = cosf(ay), sy = sinf(ay);
    float rx[3][3] = { { 1, 0, 0 }, { 0, cx, -sx }, { 0, sx, cx } };
    float ry[3][3] = { { cy, 0, sy }, { 0, 1, 0 }, { -sy, 0, cy } };
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) { m[i][j] = 0; for (int k = 0; k < 3; k++) m[i][j] += rx[i][k] * ry[k][j]; }
}
/* the face a ray along +z (toward the viewer) through clip (x, y) leaves the box by last: the one nearest the viewer
 * (depth = 0.5 - 0.5 z, Less); -1 outside */
static int cube_face(float x, float y, float R[3][3])
{
    float p[3] = { x / CUBE_SCALE, y / CUBE_SCALE, 0 }, o[3], dd[3];
    for (int i = 0; i < 3; i++) {   /* box space = R^T * world */
        o[i] = R[0][i] * p[0] + R[1][i] * p[1] + R[2][i] * p[2];
        dd[i] = R[2][i];
    }
    float t0 = -INFINITY, t1 = INFINITY;
    int exit_axis = -1;
    for (int a = 0; a < 3; a++) {
        if (fabsf(dd[a]) < 1e-7f) { if (fabsf(o[a]) > 0.5f) return -1; continue; }
        float ta = (-0.5f - o[a]) / dd[a], tb = (0.5f - o[a]) / dd[a];
        float lo = fminf(ta, tb), hi = fmaxf(ta, tb);
        if (lo > t0) t0 = lo;
        if (hi < t1) { t1 = hi; exit_axis = a; }
    }
    if (t0 >= t1 || exit_axis < 0) return -1;
    return exit_axis * 2 + (dd[exit_axis] > 0 ? 0 : 1);
}

/* ---- depth sections --------------------------------------------------------------------------------------------------- */
struct zdraw { MTLCompareFunction cmp; BOOL write; float z; float rgb[3]; };
struct zcase { const char *name; double clear; unsigned ndraws; struct zdraw draw[3]; unsigned want_rgb; float want_depth; };

static id<MTLDepthStencilState> zstate(id<MTLDevice> d, MTLCompareFunction cmp, BOOL write)
{
    MTLDepthStencilDescriptor *x = [MTLDepthStencilDescriptor new];
    x.depthCompareFunction = cmp; x.depthWriteEnabled = write;
    return [d newDepthStencilStateWithDescriptor:x];
}

/* side x side targets, colour RGBA8 or BGRA8 (bgra: the pipeline's format; the expected colour swapped to match) */
static void depth_sections(id<MTLDevice> d, id<MTLCommandQueue> q, id<MTLRenderPipelineState> zp, int side, int bgra)
{
    /* a quad over the whole target (two clockwise triangles in y-up clip space), white: the tint gives the colour */
    const struct vtx Q[6] = { { -1, -1, 0, 1, 1, 1, 1, 1 }, { -1, 1, 0, 1, 1, 1, 1, 1 }, { 1, 1, 0, 1, 1, 1, 1, 1 },
                              { -1, -1, 0, 1, 1, 1, 1, 1 }, { 1, 1, 0, 1, 1, 1, 1, 1 }, { 1, -1, 0, 1, 1, 1, 1, 1 } };
    id<MTLBuffer> vb = [d newBufferWithBytes:Q length:sizeof Q options:MTLResourceStorageModeShared];
    enum { K = 0x000000, R = 0x0000ff, G = 0x00ff00, B = 0xff0000 };   /* RGBA8 in a little-endian word, alpha aside */
    static const struct zcase cases[] = {
        { "depth-clear", 0.5, 0, { { 0 } }, K, 0.5f },
        { "depth-always-w", 1, 1, { { MTLCompareFunctionAlways, YES, 0.25f, { 1, 0, 0 } } }, R, 0.25f },
        { "depth-less-pass", 1, 1, { { MTLCompareFunctionLess, NO, 0.25f, { 1, 0, 0 } } }, R, 1 },
        { "depth-less-fail", 0, 1, { { MTLCompareFunctionLess, YES, 0.25f, { 1, 0, 0 } } }, K, 0 },
        { "depth-greater", 0, 1, { { MTLCompareFunctionGreater, NO, 0.25f, { 1, 0, 0 } } }, R, 0 },
        { "depth-lequal", 0.25, 1, { { MTLCompareFunctionLessEqual, NO, 0.25f, { 1, 0, 0 } } }, R, 0.25f },
        { "depth-never", 1, 1, { { MTLCompareFunctionNever, YES, 0.25f, { 1, 0, 0 } } }, K, 1 },
        { "depth-order", 1, 3, { { MTLCompareFunctionLess, YES, 0.5f, { 1, 0, 0 } }, { MTLCompareFunctionLess, YES, 0.75f, { 0, 1, 0 } },
                                 { MTLCompareFunctionLess, YES, 0.25f, { 0, 0, 1 } } }, B, 0.25f },
    };
    const int n = side * side;
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) @autoreleasepool {   /* a queue gives 64 live command buffers */
        const struct zcase *z = &cases[i];
        NSString *name = side == 64 && !bgra ? @(z->name) : [NSString stringWithFormat:@"%s@%d%s", z->name, side, bgra ? "bgra" : ""];
        unsigned want = bgra ? (z->want_rgb & 0x00ff00) | (z->want_rgb >> 16 & 0xff) | (z->want_rgb & 0xff) << 16 : z->want_rgb;
        id<MTLTexture> rt = target(d, bgra ? MTLPixelFormatBGRA8Unorm : MTLPixelFormatRGBA8Unorm, side, side),
                       dt = target(d, MTLPixelFormatDepth32Float, side, side);
        check(rt && dt, [name stringByAppendingString:@" targets"]);
        if (!rt || !dt) continue;
        MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
        rp.colorAttachments[0].texture = rt; rp.colorAttachments[0].loadAction = MTLLoadActionClear;
        rp.colorAttachments[0].storeAction = MTLStoreActionStore; rp.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 1);
        rp.depthAttachment.texture = dt; rp.depthAttachment.loadAction = MTLLoadActionClear;
        rp.depthAttachment.storeAction = MTLStoreActionStore; rp.depthAttachment.clearDepth = z->clear;
        id<MTLCommandBuffer> cb = [q commandBuffer];
        id<MTLRenderCommandEncoder> e = [cb renderCommandEncoderWithDescriptor:rp];
        check(e != nil, [name stringByAppendingString:@" encoder"]);
        if (!e) continue;
        [e setRenderPipelineState:zp];
        [e setCullMode:MTLCullModeNone];
        [e setVertexBuffer:vb offset:0 atIndex:0];
        for (unsigned k = 0; k < z->ndraws; k++) {
            const struct zdraw *w = &z->draw[k];
            /* z' = w->z for every vertex (column-major: the z row is 0 but its translation) */
            const float mvp[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, w->z, 1 };
            const float tint[4] = { w->rgb[0], w->rgb[1], w->rgb[2], 1 };
            [e setDepthStencilState:zstate(d, w->cmp, w->write)];
            [e setVertexBytes:mvp length:sizeof mvp atIndex:1];
            [e setFragmentBytes:tint length:sizeof tint atIndex:0];
            [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6];
        }
        [e endEncoding];
        if (!commit(cb, name)) continue;
        id<MTLBuffer> cbuf = readback(q, rt, name), dbuf = readback(q, dt, [name stringByAppendingString:@" depth"]);
        if (!cbuf || !dbuf) continue;
        const uint32_t *px = cbuf.contents;
        const float *zv = dbuf.contents;
        unsigned bad_c = 0, bad_z = 0;
        for (int p = 0; p < n; p++) {
            if ((px[p] & 0xffffff) != want || px[p] >> 24 != 255) bad_c++;
            if (fabsf(zv[p] - z->want_depth) > 1e-6f) bad_z++;
        }
        const int mid = side * (side / 2) + side / 2;
        printf("%-20s colour %08x (want %08x), depth %.6g (want %.6g); %u colour and %u depth texels wrong of %d\n", name.UTF8String,
               px[mid], 0xff000000u | want, zv[mid], z->want_depth, bad_c, bad_z, n);
        check(!bad_c && !bad_z, [NSString stringWithFormat:@"%@: %u colour, %u depth texels wrong", name, bad_c, bad_z]);
        if (bad_c || bad_z) {
            NSMutableData *wc = [NSMutableData dataWithLength:n * 4], *wz = [NSMutableData dataWithLength:n * 4];
            for (int p = 0; p < n; p++) { ((uint32_t *)wc.mutableBytes)[p] = 0xff000000u | want; ((float *)wz.mutableBytes)[p] = (float)z->want_depth; }
            diag_texels(name, px, wc.bytes, n, side, 4, 0);
            diag_reread(name, q, rt, 0, 0, side, side, 4, wc.bytes, 0);
            diag_texels([name stringByAppendingString:@" depth"], zv, wz.bytes, n, side, 4, 0);
            diag_reread([name stringByAppendingString:@" depth"], q, dt, 0, 0, side, side, 4, wz.bytes, 0);
        }
    }
}

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IOLBF, 0);
    @autoreleasepool {
        if (argc < 3) { fprintf(stderr, "usage: %s NVGMetal.bundle probe.metallib [service]\n", argv[0]); return 2; }
        const char *svc_name = argc > 3 ? argv[3] : "NVGAccelerator";
        NSBundle *bundle = [NSBundle bundleWithPath:@(argv[1])];
        NSError *err = nil;
        if (!bundle || ![bundle loadAndReturnError:&err]) { printf("NVGMETAL_RENDER FAIL bundle: %s\n", err.localizedDescription.UTF8String); return 1; }
        Class cls = bundle.principalClass;
        io_service_t svc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching(svc_name));
        if (!svc) { printf("NVGMETAL_RENDER FAIL no %s service\n", svc_name); return 1; }
        id<MTLDevice> d = [[cls alloc] performSelector:@selector(initWithAcceleratorPort:) withObject:(__bridge id)(void *)(uintptr_t)svc];
        IOObjectRelease(svc);
        if (!d) { printf("NVGMETAL_RENDER FAIL NVGMTLDevice refused (see the NVGMetal lines of the log)\n"); return 1; }
        printf("device %s on %s\n", d.name.UTF8String, svc_name);
        id<MTLLibrary> lib = [d newLibraryWithURL:[NSURL fileURLWithPath:@(argv[2])] error:&err];
        if (!lib) { printf("NVGMETAL_RENDER FAIL library: %s\n", err.localizedDescription.UTF8String); return 1; }
        id<MTLCommandQueue> q = [d newCommandQueue];
        id<MTLFunction> vf = [lib newFunctionWithName:@"probe_vertex"], ff = [lib newFunctionWithName:@"probe_fragment"];
        check(vf && ff, @"functions probe_vertex and probe_fragment");
        if (!vf || !ff) { printf("NVGMETAL_RENDER FAIL %d/%d\n", checks - failed, checks); return 1; }

        /* ---- pipelines ---- */
        MTLRenderPipelineDescriptor *pd = [MTLRenderPipelineDescriptor new];
        pd.vertexFunction = vf; pd.fragmentFunction = ff; pd.vertexDescriptor = vertex_descriptor();
        pd.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA8Unorm;
        double t0 = CFAbsoluteTimeGetCurrent();
        id<MTLRenderPipelineState> tri = [d newRenderPipelineStateWithDescriptor:pd error:&err];
        printf("pipeline triangle %s %.1f ms\n", tri ? "ok" : err.localizedDescription.UTF8String, (CFAbsoluteTimeGetCurrent() - t0) * 1e3);
        check(tri != nil, @"pipeline triangle");
        pd.colorAttachments[0].blendingEnabled = YES;
        pd.colorAttachments[0].sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
        pd.colorAttachments[0].destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
        pd.colorAttachments[0].sourceAlphaBlendFactor = MTLBlendFactorOne;
        pd.colorAttachments[0].destinationAlphaBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
        t0 = CFAbsoluteTimeGetCurrent();
        id<MTLRenderPipelineState> blend = [d newRenderPipelineStateWithDescriptor:pd error:&err];
        printf("pipeline blend    %s %.1f ms\n", blend ? "ok" : err.localizedDescription.UTF8String, (CFAbsoluteTimeGetCurrent() - t0) * 1e3);
        check(blend != nil, @"pipeline blend");
        MTLRenderPipelineDescriptor *cd = [MTLRenderPipelineDescriptor new];
        cd.vertexFunction = vf; cd.fragmentFunction = ff; cd.vertexDescriptor = vertex_descriptor();
        cd.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;
        cd.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float;
        t0 = CFAbsoluteTimeGetCurrent();
        id<MTLRenderPipelineState> cube = [d newRenderPipelineStateWithDescriptor:cd error:&err];
        printf("pipeline cube     %s %.1f ms\n", cube ? "ok" : err.localizedDescription.UTF8String, (CFAbsoluteTimeGetCurrent() - t0) * 1e3);
        check(cube != nil, @"pipeline cube");
        MTLDepthStencilDescriptor *dsd = [MTLDepthStencilDescriptor new];
        dsd.depthCompareFunction = MTLCompareFunctionLess; dsd.depthWriteEnabled = YES;
        id<MTLDepthStencilState> less = [d newDepthStencilStateWithDescriptor:dsd];
        dsd.depthCompareFunction = MTLCompareFunctionAlways; dsd.depthWriteEnabled = NO;
        id<MTLDepthStencilState> always = [d newDepthStencilStateWithDescriptor:dsd];
        dsd.depthWriteEnabled = YES;
        id<MTLDepthStencilState> always_w = [d newDepthStencilStateWithDescriptor:dsd];   /* cube-zwrite: the depth the GPU computes */
        check(less && always && always_w, @"depth-stencil states");

        const float identity[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };
        const float white[4] = { 1, 1, 1, 1 };

        /* ---- triangle ---- */
        if (tri && blend) {
            const struct vtx T[3] = { { 0.5f, -0.5f, 0.5f, 1, 1, 0, 0, 1 }, { -0.5f, -0.5f, 0.5f, 1, 1, 0, 0, 1 }, { 0, 0.5f, 0.5f, 1, 1, 0, 0, 1 } };
            id<MTLBuffer> vb = [d newBufferWithBytes:T length:sizeof T options:MTLResourceStorageModeShared];
            for (int mode = 0; mode < 3; mode++) {   /* depth Less; culling + Always; culling + Always with write */
                id<MTLTexture> rt = target(d, MTLPixelFormatRGBA8Unorm, 64, 64);
                check(rt != nil, @"triangle target");
                if (!rt) break;
                MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
                rp.colorAttachments[0].texture = rt; rp.colorAttachments[0].loadAction = MTLLoadActionClear;
                rp.colorAttachments[0].storeAction = MTLStoreActionStore;
                rp.colorAttachments[0].clearColor = mode ? MTLClearColorMake(0, 0, 1, 1) : MTLClearColorMake(0, 0, 0, 1);
                id<MTLCommandBuffer> cb = [q commandBuffer];
                id<MTLRenderCommandEncoder> e = [cb renderCommandEncoderWithDescriptor:rp];
                check(e != nil, @"triangle encoder");
                [e setRenderPipelineState:mode ? blend : tri];
                [e setVertexBuffer:vb offset:0 atIndex:0];
                [e setVertexBytes:identity length:sizeof identity atIndex:1];
                const float half[4] = { 1, 1, 1, 0.5f };
                [e setFragmentBytes:mode ? half : white length:sizeof white atIndex:0];
                [e setCullMode:MTLCullModeBack];
                [e setFrontFacingWinding:MTLWindingClockwise];   /* T is clockwise in Metal's y-up clip space */
                [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
                [e endEncoding];
                NSString *name = mode ? @"triangle-blend" : @"triangle";
                if (!commit(cb, name)) continue;
                id<MTLBuffer> rb = readback(q, rt, name);
                if (!rb) continue;
                const uint32_t *px = rb.contents;
                unsigned in_r = mode ? 128 : 255, in_b = mode ? 128 : 0, in_a = mode ? 255 : 255;   /* 0.5 red over blue */
                unsigned bad = 0, inside = 0;
                for (int y = 0; y < 64; y++)
                    for (int x = 0; x < 64; x++) {
                        /* the triangle in pixels: apex (32, 16), base row 48 from x 16 to 48; edge pixels skipped */
                        float fx = x + 0.5f, fy = y + 0.5f;
                        float half_w = (fy - 16) * 0.5f;   /* the half width at row fy */
                        int in = fy > 16 && fy < 48 && fabsf(fx - 32) < half_w;
                        int edge = fabsf(fy - 16) < 1.5f || fabsf(fy - 48) < 1.5f || fabsf(fabsf(fx - 32) - half_w) < 1.5f;
                        if (edge) continue;
                        uint32_t p = px[y * 64 + x];
                        int ok = in ? near_rgba(p, in_r, 0, in_b, in_a) : near_rgba(p, 0, 0, mode ? 255 : 0, 255);
                        inside += in;
                        if (!ok) { if (bad < 4) printf("  %s (%d,%d) = %08x (%s)\n", name.UTF8String, x, y, p, in ? "inside" : "outside"); bad++; }
                    }
                printf("%-14s %u wrong, %u inside\n", name.UTF8String, bad, inside);
                check(!bad && inside > 300, [NSString stringWithFormat:@"%@: %u pixels wrong", name, bad]);
            }
        }

        /* ---- cube ---- */
        if (cube && less && always) {
            struct vtx V[24];
            uint16_t I[36];
            static const float corner[6][4][3] = {
                { { .5f, -.5f, .5f }, { .5f, -.5f, -.5f }, { .5f, .5f, -.5f }, { .5f, .5f, .5f } },       /* +x */
                { { -.5f, -.5f, -.5f }, { -.5f, -.5f, .5f }, { -.5f, .5f, .5f }, { -.5f, .5f, -.5f } },   /* -x */
                { { -.5f, .5f, .5f }, { .5f, .5f, .5f }, { .5f, .5f, -.5f }, { -.5f, .5f, -.5f } },       /* +y */
                { { -.5f, -.5f, -.5f }, { .5f, -.5f, -.5f }, { .5f, -.5f, .5f }, { -.5f, -.5f, .5f } },   /* -y */
                { { -.5f, -.5f, .5f }, { .5f, -.5f, .5f }, { .5f, .5f, .5f }, { -.5f, .5f, .5f } },       /* +z */
                { { .5f, -.5f, -.5f }, { -.5f, -.5f, -.5f }, { -.5f, .5f, -.5f }, { .5f, .5f, -.5f } } }; /* -z */
            for (int f = 0; f < 6; f++) {   /* each face counter-clockwise seen from outside */
                for (int k = 0; k < 4; k++)
                    V[f * 4 + k] = (struct vtx){ corner[f][k][0], corner[f][k][1], corner[f][k][2], 1, FACE_RGB[f][0], FACE_RGB[f][1], FACE_RGB[f][2], 1 };
                const uint16_t q6[6] = { 0, 1, 2, 0, 2, 3 };
                for (int k = 0; k < 6; k++) I[f * 6 + k] = (uint16_t)(f * 4 + q6[k]);
            }
            float R[3][3];
            rotation(0.45f, 0.6f, R);
            /* mvp (column-major): x' = s (R p).x, y' = s (R p).y, z' = 0.5 - 0.5 (R p).z (nearer is smaller), w' = 1 */
            float mvp[16] = { 0 };
            for (int c = 0; c < 3; c++) { mvp[c * 4 + 0] = CUBE_SCALE * R[0][c]; mvp[c * 4 + 1] = CUBE_SCALE * R[1][c]; mvp[c * 4 + 2] = -0.5f * R[2][c]; }
            mvp[14] = 0.5f; mvp[15] = 1;
            id<MTLBuffer> vb = [d newBufferWithBytes:V length:sizeof V options:MTLResourceStorageModeShared];
            id<MTLBuffer> ib = [d newBufferWithBytes:I length:sizeof I options:MTLResourceStorageModeShared];
            for (int mode = 0; mode < 3; mode++) {   /* depth Less; culling + Always; culling + Always with write */
                id<MTLTexture> rt = target(d, MTLPixelFormatBGRA8Unorm, 128, 128), dt = target(d, MTLPixelFormatDepth32Float, 128, 128);
                check(rt && dt, @"cube targets");
                if (!rt || !dt) break;
                MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
                rp.colorAttachments[0].texture = rt; rp.colorAttachments[0].loadAction = MTLLoadActionClear;
                rp.colorAttachments[0].storeAction = MTLStoreActionStore; rp.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 1);
                rp.depthAttachment.texture = dt; rp.depthAttachment.loadAction = MTLLoadActionClear;
                rp.depthAttachment.storeAction = MTLStoreActionStore; rp.depthAttachment.clearDepth = 1;   /* read back below */
                id<MTLCommandBuffer> cb = [q commandBuffer];
                id<MTLRenderCommandEncoder> e = [cb renderCommandEncoderWithDescriptor:rp];
                check(e != nil, @"cube encoder");
                [e setRenderPipelineState:cube];
                [e setDepthStencilState:mode == 2 ? always_w : mode ? always : less];
                [e setCullMode:mode ? MTLCullModeBack : MTLCullModeNone];
                [e setFrontFacingWinding:MTLWindingCounterClockwise];
                [e setVertexBuffer:vb offset:0 atIndex:0];
                [e setVertexBytes:mvp length:sizeof mvp atIndex:1];
                [e setFragmentBytes:white length:sizeof white atIndex:0];
                [e drawIndexedPrimitives:MTLPrimitiveTypeTriangle indexCount:36 indexType:MTLIndexTypeUInt16 indexBuffer:ib indexBufferOffset:0];
                [e endEncoding];
                NSString *name = mode == 2 ? @"cube-zwrite" : mode ? @"cube-cull" : @"cube-depth";
                if (!commit(cb, name)) continue;
                id<MTLBuffer> rb = readback(q, rt, name);
                if (!rb) continue;
                const uint32_t *px = rb.contents;
                unsigned bad = 0, compared = 0, seen[6] = { 0 };
                for (int y = 0; y < 128; y++)
                    for (int x = 0; x < 128; x++) {
                        int f = cube_face((x + 0.5f) / 64 - 1, 1 - (y + 0.5f) / 64, R);
                        int edge = 0;   /* a neighbour (half a pixel away) on another face: rasterization may go either way */
                        for (int k = 0; k < 4 && !edge; k++) {
                            float dx = k == 0 ? -1 : k == 1 ? 1 : 0, dy = k == 2 ? -1 : k == 3 ? 1 : 0;
                            edge = cube_face((x + 0.5f + dx) / 64 - 1, 1 - (y + 0.5f + dy) / 64, R) != f;
                        }
                        if (edge) continue;
                        compared++;
                        uint32_t p = px[y * 128 + x];   /* BGRA8: b in the low byte */
                        unsigned r = 0, g = 0, b = 0;
                        if (f >= 0) { r = FACE_RGB[f][0] ? 255 : 0; g = FACE_RGB[f][1] ? 255 : 0; b = FACE_RGB[f][2] ? 255 : 0; seen[f]++; }
                        if (!near_rgba(p, b, g, r, 255)) {
                            if (bad < 4) printf("  %s (%d,%d) = %08x, want face %d\n", name.UTF8String, x, y, p, f);
                            bad++;
                        }
                    }
                printf("%-14s %u wrong of %u compared; faces seen %u %u %u %u %u %u\n", name.UTF8String, bad, compared,
                       seen[0], seen[1], seen[2], seen[3], seen[4], seen[5]);
                id<MTLBuffer> zb = readback(q, dt, [name stringByAppendingString:@" depth"]);
                if (zb) {   /* what the depth attachment holds: the clear (1) outside, the nearest face inside */
                    const float *zv = zb.contents;
                    float lo = INFINITY, hi = -INFINITY;
                    unsigned ones = 0;
                    for (int k = 0; k < 128 * 128; k++) { lo = fminf(lo, zv[k]); hi = fmaxf(hi, zv[k]); ones += zv[k] == 1.0f; }
                    printf("%-14s depth: min %.6g max %.6g, %u texels at 1, centre %.6g, corner %.6g\n", name.UTF8String, lo, hi, ones,
                           zv[128 * 64 + 64], zv[0]);
                }
                check(!bad && compared > 10000, [NSString stringWithFormat:@"%@: %u pixels wrong", name, bad]);
            }
        }
        /* ---- depth, one thing at a time ---- */
        MTLRenderPipelineDescriptor *zd = [MTLRenderPipelineDescriptor new];
        zd.vertexFunction = vf; zd.fragmentFunction = ff; zd.vertexDescriptor = vertex_descriptor();
        zd.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA8Unorm;
        zd.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float;
        id<MTLRenderPipelineState> zp = [d newRenderPipelineStateWithDescriptor:zd error:&err];
        printf("pipeline depth    %s\n", zp ? "ok" : err.localizedDescription.UTF8String);
        check(zp != nil, @"pipeline depth");
        if (zp) {
            depth_sections(d, q, zp, 64, 0);
            /* 14th K1: every 64x64 section passed while cube-depth (128x128, BGRA8) drew nothing: the size (the
             * driver's memory kind, compression or fast clear of a larger depth image) or the colour format */
            depth_sections(d, q, zp, 128, 0);
            depth_sections(d, q, zp, 256, 0);
            /* ---- memoryless (M15), primitive restart (M22), dynamic vertex strides (M7): 64x64, depth Less ---- */
            const float ident[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };
            for (int which = 0; which < 3; which++) @autoreleasepool {
                NSString *name = which == 0 ? @"memoryless" : which == 1 ? @"restart" : @"dynamic-stride";
                id<MTLRenderPipelineState> sp = zp;
                if (which == 2) {   /* the same pipeline with the buffer's stride left to the encoder */
                    MTLRenderPipelineDescriptor *sd = [zd copy];
                    MTLVertexDescriptor *v = vertex_descriptor(); v.layouts[0].stride = MTLBufferLayoutStrideDynamic;
                    sd.vertexDescriptor = v;
                    sp = [d newRenderPipelineStateWithDescriptor:sd error:&err];
                    printf("pipeline dstride  %s\n", sp ? "ok" : err.localizedDescription.UTF8String);
                    check(sp != nil, @"pipeline dynamic-stride");
                    if (!sp) continue;
                }
                id<MTLTexture> rt = target(d, MTLPixelFormatRGBA8Unorm, 64, 64);
                MTLTextureDescriptor *dd = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatDepth32Float width:64 height:64 mipmapped:NO];
                dd.usage = MTLTextureUsageRenderTarget; dd.storageMode = which == 0 ? MTLStorageModeMemoryless : MTLStorageModePrivate;
                id<MTLTexture> dt = [d newTextureWithDescriptor:dd];
                check(rt && dt, [name stringByAppendingString:@" targets"]);
                if (!rt || !dt) continue;
                MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
                rp.colorAttachments[0].texture = rt; rp.colorAttachments[0].loadAction = MTLLoadActionClear;
                rp.colorAttachments[0].storeAction = MTLStoreActionStore; rp.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 1);
                rp.depthAttachment.texture = dt; rp.depthAttachment.loadAction = MTLLoadActionClear; rp.depthAttachment.clearDepth = 1;
                rp.depthAttachment.storeAction = which == 0 ? MTLStoreActionDontCare : MTLStoreActionStore;
                id<MTLCommandBuffer> cb = [q commandBuffer];
                id<MTLRenderCommandEncoder> e = [cb renderCommandEncoderWithDescriptor:rp];
                [e setRenderPipelineState:sp]; [e setCullMode:MTLCullModeNone];
                [e setDepthStencilState:zstate(d, MTLCompareFunctionLess, YES)];
                [e setVertexBytes:ident length:sizeof ident atIndex:1];
                const float red[4] = { 1, 0, 0, 1 }, green[4] = { 0, 1, 0, 1 };
                if (which == 0) {   /* red at z 0.5, then green at 0.75 behind it: the memoryless depth hides the green */
                    for (int k = 0; k < 2; k++) {
                        const float z = k ? 0.75f : 0.5f;
                        const struct vtx Q[6] = { { -1, -1, z, 1, 1, 1, 1, 1 }, { -1, 1, z, 1, 1, 1, 1, 1 }, { 1, 1, z, 1, 1, 1, 1, 1 },
                                                  { -1, -1, z, 1, 1, 1, 1, 1 }, { 1, 1, z, 1, 1, 1, 1, 1 }, { 1, -1, z, 1, 1, 1, 1, 1 } };
                        [e setVertexBytes:Q length:sizeof Q atIndex:0];
                        [e setFragmentBytes:k ? green : red length:16 atIndex:0];
                        [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6];
                    }
                } else if (which == 1) {   /* a strip of two triangles cut by 0xffff: nothing between them (x near 0) */
                    const struct vtx V[6] = { { -1, -1, 0.5f, 1, 1, 1, 1, 1 }, { -1, 1, 0.5f, 1, 1, 1, 1, 1 }, { -0.25f, -1, 0.5f, 1, 1, 1, 1, 1 },
                                              { 0.25f, -1, 0.5f, 1, 1, 1, 1, 1 }, { 1, 1, 0.5f, 1, 1, 1, 1, 1 }, { 1, -1, 0.5f, 1, 1, 1, 1, 1 } };
                    const uint16_t I[7] = { 0, 1, 2, 0xffff, 3, 4, 5 };
                    id<MTLBuffer> ib = [d newBufferWithBytes:I length:sizeof I options:MTLResourceStorageModeShared];
                    [e setVertexBytes:V length:sizeof V atIndex:0];
                    [e setFragmentBytes:red length:16 atIndex:0];
                    [e drawIndexedPrimitives:MTLPrimitiveTypeTriangleStrip indexCount:7 indexType:MTLIndexTypeUInt16 indexBuffer:ib indexBufferOffset:0];
                } else {   /* the quad's vertices 64 bytes apart (32 of padding): the stride comes with the buffer */
                    float V[6][16]; memset(V, 0x7f, sizeof V);   /* padding that would draw garbage if read */
                    const float P[6][2] = { { -1, -1 }, { -1, 1 }, { 1, 1 }, { -1, -1 }, { 1, 1 }, { 1, -1 } };
                    for (int k = 0; k < 6; k++) { const float x[8] = { P[k][0], P[k][1], 0.5f, 1, 1, 1, 1, 1 }; memcpy(V[k], x, sizeof x); }
                    id<MTLBuffer> vb = [d newBufferWithBytes:V length:sizeof V options:MTLResourceStorageModeShared];
                    [e setVertexBuffer:vb offset:0 attributeStride:64 atIndex:0];
                    [e setFragmentBytes:red length:16 atIndex:0];
                    [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6];
                }
                [e endEncoding];
                if (!commit(cb, name)) continue;
                id<MTLBuffer> rb = readback(q, rt, name);
                if (!rb) continue;
                const uint32_t *px = rb.contents;
                unsigned bad = 0;
                for (int y = 0; y < 64; y++)
                    for (int x = 0; x < 64; x++) {
                        const uint32_t v = px[y * 64 + x];
                        if (which == 1) {   /* the left triangle covers x < -0.25 at the bottom, the right x > 0.25: centre column black */
                            if (x >= 30 && x <= 33) bad += !near_rgba(v, 0, 0, 0, 255);
                            else if (y == 62 && (x < 8 || x > 56)) bad += !near_rgba(v, 255, 0, 0, 255);
                        } else bad += !near_rgba(v, 255, 0, 0, 255);
                    }
                printf("%s: centre 0x%08x, corner 0x%08x; %u wrong\n", name.UTF8String, px[32 * 64 + 32], px[62 * 64 + 2], bad);
                check(!bad, [NSString stringWithFormat:@"%@: %u wrong", name, bad]);
            }
        }
        if (cube) depth_sections(d, q, cube, 128, 1);   /* cube's own pipeline: BGRA8 + Depth32Float */
        /* ---- vertex-levels: the heap's storage images in a vertex function, at a level chosen at run time ---- */
        {
            MTLRenderPipelineDescriptor *vd = [MTLRenderPipelineDescriptor new];
            vd.vertexFunction = [lib newFunctionWithName:@"probe_vertex_levels"]; vd.fragmentFunction = [lib newFunctionWithName:@"probe_fragment_pass"];
            vd.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA8Unorm;
            id<MTLRenderPipelineState> vp = vd.vertexFunction ? [d newRenderPipelineStateWithDescriptor:vd error:&err] : nil;
            printf("pipeline vlevels  %s\n", vp ? "ok" : err.localizedDescription.UTF8String);
            check(vp != nil, @"pipeline vertex-levels");
            if (vp) {
                MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatR32Uint width:16 height:16 mipmapped:YES];
                td.usage = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite; td.storageMode = MTLStorageModePrivate;
                id<MTLTexture> t = [d newTextureWithDescriptor:td];
                /* each level from its own buffer: value 40 + 50 l in every texel */
                id<MTLCommandBuffer> cb = [q commandBuffer];
                id<MTLBlitCommandEncoder> bl = [cb blitCommandEncoder];
                for (NSUInteger l = 0; l < 5; l++) {
                    NSUInteger w = 16 >> l;
                    id<MTLBuffer> lb = [d newBufferWithLength:w * w * 4 options:MTLResourceStorageModeShared];
                    for (NSUInteger i = 0; i < w * w; i++) ((uint32_t *)lb.contents)[i] = (uint32_t)(40 + 50 * l);
                    [bl copyFromBuffer:lb sourceOffset:0 sourceBytesPerRow:w * 4 sourceBytesPerImage:w * w * 4 sourceSize:MTLSizeMake(w, w, 1)
                             toTexture:t destinationSlice:0 destinationLevel:l destinationOrigin:MTLOriginMake(0, 0, 0)];
                }
                [bl endEncoding];
                id<MTLTexture> rt = target(d, MTLPixelFormatRGBA8Unorm, 64, 64);
                MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
                rp.colorAttachments[0].texture = rt; rp.colorAttachments[0].loadAction = MTLLoadActionClear;
                rp.colorAttachments[0].storeAction = MTLStoreActionStore;
                id<MTLRenderCommandEncoder> e = [cb renderCommandEncoderWithDescriptor:rp];
                const uint32_t lod = 2;
                [e setRenderPipelineState:vp]; [e setVertexTexture:t atIndex:0]; [e setVertexBytes:&lod length:4 atIndex:0];
                [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
                [e endEncoding];
                if (commit(cb, @"vertex-levels")) {
                    id<MTLBuffer> rb = readback(q, rt, @"vertex-levels");
                    unsigned bad = 0;
                    const uint32_t *px = rb.contents;
                    for (int i = 0; rb && i < 64 * 64; i++) bad += (px[i] & 0xff) != 140;
                    printf("vertex-levels: %u of 4096 pixels not red 140 (first 0x%08x)\n", bad, rb ? px[0] : 0);
                    check(rb && !bad, [NSString stringWithFormat:@"vertex-levels: %u pixels wrong", bad]);
                }
            }
        }
        /* ---- vertex-writes: stores to a device buffer and a write texture from a vertex function ---- */
        {
            MTLRenderPipelineDescriptor *vd = [MTLRenderPipelineDescriptor new];
            vd.vertexFunction = [lib newFunctionWithName:@"probe_vertex_writes"]; vd.fragmentFunction = [lib newFunctionWithName:@"probe_fragment_pass"];
            vd.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA8Unorm;
            id<MTLRenderPipelineState> vp = vd.vertexFunction ? [d newRenderPipelineStateWithDescriptor:vd error:&err] : nil;
            printf("pipeline vwrites  %s\n", vp ? "ok" : err.localizedDescription.UTF8String);
            check(vp != nil, @"pipeline vertex-writes");
            if (vp) {
                MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatR32Uint width:4 height:1 mipmapped:NO];
                td.usage = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite; td.storageMode = MTLStorageModePrivate;
                id<MTLTexture> t = [d newTextureWithDescriptor:td];
                id<MTLBuffer> ob = [d newBufferWithLength:16 options:MTLResourceStorageModeShared];
                memset(ob.contents, 0, 16);
                id<MTLBuffer> tb = [d newBufferWithLength:16 options:MTLResourceStorageModeShared];
                id<MTLTexture> rt = target(d, MTLPixelFormatRGBA8Unorm, 16, 16);
                id<MTLCommandBuffer> cb = [q commandBuffer];
                MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
                rp.colorAttachments[0].texture = rt; rp.colorAttachments[0].loadAction = MTLLoadActionClear;
                rp.colorAttachments[0].storeAction = MTLStoreActionStore;
                id<MTLRenderCommandEncoder> e = [cb renderCommandEncoderWithDescriptor:rp];
                const uint32_t base = 100;
                [e setRenderPipelineState:vp]; [e setVertexBuffer:ob offset:0 atIndex:0]; [e setVertexBytes:&base length:4 atIndex:1];
                [e setVertexTexture:t atIndex:0];
                [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
                [e endEncoding];
                id<MTLBlitCommandEncoder> bl = [cb blitCommandEncoder];
                [bl copyFromTexture:t sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(4, 1, 1)
                           toBuffer:tb destinationOffset:0 destinationBytesPerRow:16 destinationBytesPerImage:16];
                [bl endEncoding];
                if (commit(cb, @"vertex-writes")) {
                    const uint32_t *b = ob.contents, *x = tb.contents;
                    unsigned bad = 0;
                    for (uint32_t v = 0; v < 3; v++) bad += (b[v] != 100 + v) + (x[v] != 200 + v);
                    printf("vertex-writes: buffer %u %u %u, texture %u %u %u (want 100 101 102, 200 201 202)\n",
                           b[0], b[1], b[2], x[0], x[1], x[2]);
                    check(!bad, [NSString stringWithFormat:@"vertex-writes: %u values wrong", bad]);
                }
            }
        }
        /* ---- store-only (M43): vertex stores with no device load, a fragment that only reads a storage texture ---- */
        {
            MTLRenderPipelineDescriptor *vd = [MTLRenderPipelineDescriptor new];
            vd.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA8Unorm;
            vd.vertexFunction = [lib newFunctionWithName:@"probe_vertex_store"]; vd.fragmentFunction = [lib newFunctionWithName:@"probe_fragment_pass"];
            id<MTLRenderPipelineState> sp = vd.vertexFunction ? [d newRenderPipelineStateWithDescriptor:vd error:&err] : nil;
            printf("pipeline vstore   %s\n", sp ? "ok" : err.localizedDescription.UTF8String);
            check(sp != nil, @"pipeline vstore");
            vd.vertexFunction = [lib newFunctionWithName:@"probe_vertex_texstore"];
            id<MTLRenderPipelineState> tp = vd.vertexFunction ? [d newRenderPipelineStateWithDescriptor:vd error:&err] : nil;
            printf("pipeline vtexstore %s\n", tp ? "ok" : err.localizedDescription.UTF8String);
            check(tp != nil, @"pipeline vtexstore");
            vd.vertexFunction = [lib newFunctionWithName:@"probe_vertex_big"]; vd.fragmentFunction = [lib newFunctionWithName:@"probe_fragment_texread"];
            id<MTLRenderPipelineState> fp = vd.fragmentFunction ? [d newRenderPipelineStateWithDescriptor:vd error:&err] : nil;
            printf("pipeline ftexread %s\n", fp ? "ok" : err.localizedDescription.UTF8String);
            check(fp != nil, @"pipeline ftexread");
            if (sp && tp && fp) {
                MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatR32Uint width:4 height:1 mipmapped:NO];
                td.usage = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite; td.storageMode = MTLStorageModePrivate;
                id<MTLTexture> t = [d newTextureWithDescriptor:td];
                MTLTextureDescriptor *rd = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatR32Uint width:16 height:16 mipmapped:NO];
                rd.usage = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite; rd.storageMode = MTLStorageModeShared;
                id<MTLTexture> rtex = [d newTextureWithDescriptor:rd];
                uint32_t fill[256]; for (int i = 0; i < 256; i++) fill[i] = 255;
                [rtex replaceRegion:MTLRegionMake2D(0, 0, 16, 16) mipmapLevel:0 withBytes:fill bytesPerRow:64];
                id<MTLBuffer> ob = [d newBufferWithLength:16 options:MTLResourceStorageModeShared];
                memset(ob.contents, 0, 16);
                id<MTLBuffer> tb = [d newBufferWithLength:16 options:MTLResourceStorageModeShared];
                id<MTLTexture> rt = target(d, MTLPixelFormatRGBA8Unorm, 16, 16);
                id<MTLCommandBuffer> cb = [q commandBuffer];
                MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
                rp.colorAttachments[0].texture = rt; rp.colorAttachments[0].loadAction = MTLLoadActionClear;
                rp.colorAttachments[0].storeAction = MTLStoreActionStore;
                id<MTLRenderCommandEncoder> e = [cb renderCommandEncoderWithDescriptor:rp];
                [e setRenderPipelineState:sp]; [e setVertexBuffer:ob offset:0 atIndex:0];
                [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
                [e setRenderPipelineState:tp]; [e setVertexTexture:t atIndex:0];
                [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
                [e setRenderPipelineState:fp]; [e setFragmentTexture:rtex atIndex:0];
                [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
                [e endEncoding];
                id<MTLBlitCommandEncoder> bl = [cb blitCommandEncoder];
                [bl copyFromTexture:t sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(4, 1, 1)
                           toBuffer:tb destinationOffset:0 destinationBytesPerRow:16 destinationBytesPerImage:16];
                [bl endEncoding];
                if (commit(cb, @"store-only")) {
                    const uint32_t *b = ob.contents, *x = tb.contents;
                    unsigned bad = 0;
                    for (uint32_t v = 0; v < 3; v++) bad += (b[v] != 500 + v) + (x[v] != 600 + v);
                    id<MTLBuffer> px = readback(q, rt, @"store-only");
                    unsigned pbad = 0;
                    const uint32_t *pp = px.contents;
                    for (int i = 0; px && i < 256; i++) pbad += pp[i] != 0xff00ff00u;
                    printf("store-only: buffer %u %u %u, texture %u %u %u (want 500 501 502, 600 601 602); ftexread %u of 256 pixels not green (first 0x%08x)\n",
                           b[0], b[1], b[2], x[0], x[1], x[2], pbad, px ? pp[0] : 0);
                    check(!bad && px && !pbad, [NSString stringWithFormat:@"store-only: %u values, %u pixels wrong", bad, pbad]);
                }
            }
        }
        /* ---- stencil-export: [[stencil]] (no VK_EXT_shader_stencil_export: the encoder draws once per write-mask bit) ---- */
        {
            MTLRenderPipelineDescriptor *sd = [MTLRenderPipelineDescriptor new];
            sd.vertexFunction = [lib newFunctionWithName:@"probe_vertex_big"]; sd.fragmentFunction = [lib newFunctionWithName:@"probe_fragment_stencil"];
            sd.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA8Unorm; sd.stencilAttachmentPixelFormat = MTLPixelFormatStencil8;
            id<MTLRenderPipelineState> sp = sd.fragmentFunction ? [d newRenderPipelineStateWithDescriptor:sd error:&err] : nil;
            printf("pipeline stencil  %s\n", sp ? "ok" : err.localizedDescription.UTF8String);
            check(sp != nil, @"pipeline stencil-export");
            sd.fragmentFunction = [lib newFunctionWithName:@"probe_fragment_green"];
            id<MTLRenderPipelineState> gp = sp ? [d newRenderPipelineStateWithDescriptor:sd error:&err] : nil;
            check(!sp || gp != nil, @"pipeline stencil-export green");
            if (sp && gp) {
                id<MTLTexture> rt = target(d, MTLPixelFormatRGBA8Unorm, 64, 64);
                MTLTextureDescriptor *std_ = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatStencil8 width:64 height:64 mipmapped:NO];
                std_.usage = MTLTextureUsageRenderTarget; std_.storageMode = MTLStorageModePrivate;
                id<MTLTexture> st = [d newTextureWithDescriptor:std_];
                MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
                rp.colorAttachments[0].texture = rt; rp.colorAttachments[0].loadAction = MTLLoadActionClear;
                rp.colorAttachments[0].clearColor = MTLClearColorMake(1, 0, 0, 1); rp.colorAttachments[0].storeAction = MTLStoreActionStore;
                rp.stencilAttachment.texture = st; rp.stencilAttachment.loadAction = MTLLoadActionClear; rp.stencilAttachment.clearStencil = 0xff;
                rp.stencilAttachment.storeAction = MTLStoreActionDontCare;
                MTLDepthStencilDescriptor *wd = [MTLDepthStencilDescriptor new];
                MTLStencilDescriptor *ws = [MTLStencilDescriptor new];
                ws.stencilCompareFunction = MTLCompareFunctionAlways; ws.depthStencilPassOperation = MTLStencilOperationReplace;
                ws.readMask = 0xff; ws.writeMask = 0xff;
                wd.frontFaceStencil = ws; wd.backFaceStencil = ws;
                MTLDepthStencilDescriptor *ed = [MTLDepthStencilDescriptor new];
                MTLStencilDescriptor *es = [MTLStencilDescriptor new];
                es.stencilCompareFunction = MTLCompareFunctionEqual; es.readMask = 0xff; es.writeMask = 0;
                ed.frontFaceStencil = es; ed.backFaceStencil = es;
                id<MTLCommandBuffer> cb = [q commandBuffer];
                id<MTLRenderCommandEncoder> e = [cb renderCommandEncoderWithDescriptor:rp];
                [e setRenderPipelineState:sp]; [e setDepthStencilState:[d newDepthStencilStateWithDescriptor:wd]];
                [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
                [e setRenderPipelineState:gp]; [e setDepthStencilState:[d newDepthStencilStateWithDescriptor:ed]];
                [e setStencilReferenceValue:5];
                [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
                [e endEncoding];
                if (commit(cb, @"stencil-export")) {
                    id<MTLBuffer> rb = readback(q, rt, @"stencil-export");
                    unsigned bad = 0;
                    const uint32_t *px = rb.contents;
                    for (int y = 0; rb && y < 64; y++)
                        for (int x = 0; x < 64; x++) {
                            int g = x / 4 == 5;
                            if (!near_rgba(px[y * 64 + x], 0, g ? 255 : 0, 0, 255)) {
                                if (bad < 4) printf("  stencil-export (%d,%d) = %08x, want %s\n", x, y, px[y * 64 + x], g ? "green" : "black");
                                bad++;
                            }
                        }
                    printf("stencil-export: %u of 4096 pixels wrong\n", bad);
                    check(rb && !bad, [NSString stringWithFormat:@"stencil-export: %u pixels wrong", bad]);
                }
            }
        }
        /* ---- rog: raster order groups (VK_EXT_fragment_shader_interlock, pixel ordered) ---- */
        {
            MTLRenderPipelineDescriptor *od = [MTLRenderPipelineDescriptor new];
            od.vertexFunction = [lib newFunctionWithName:@"probe_vertex_big"]; od.fragmentFunction = [lib newFunctionWithName:@"probe_fragment_rog"];
            od.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA8Unorm;
            id<MTLRenderPipelineState> op = od.fragmentFunction ? [d newRenderPipelineStateWithDescriptor:od error:&err] : nil;
            printf("pipeline rog      %s (areRasterOrderGroupsSupported %d)\n", op ? "ok" : err.localizedDescription.UTF8String,
                   (int)d.areRasterOrderGroupsSupported);
            check(op != nil, @"pipeline rog");
            if (op) {
                MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatR32Uint width:64 height:64 mipmapped:NO];
                td.usage = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite; td.storageMode = MTLStorageModePrivate;
                id<MTLTexture> t = [d newTextureWithDescriptor:td];
                id<MTLBuffer> zb = [d newBufferWithLength:64 * 64 * 4 options:MTLResourceStorageModeShared];
                memset(zb.contents, 0, 64 * 64 * 4);
                id<MTLBuffer> ob = [d newBufferWithLength:64 * 64 * 4 options:MTLResourceStorageModeShared];
                id<MTLCommandBuffer> cb = [q commandBuffer];
                id<MTLBlitCommandEncoder> bl = [cb blitCommandEncoder];
                [bl copyFromBuffer:zb sourceOffset:0 sourceBytesPerRow:256 sourceBytesPerImage:64 * 256 sourceSize:MTLSizeMake(64, 64, 1)
                         toTexture:t destinationSlice:0 destinationLevel:0 destinationOrigin:MTLOriginMake(0, 0, 0)];
                [bl endEncoding];
                id<MTLTexture> rt = target(d, MTLPixelFormatRGBA8Unorm, 64, 64);
                MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
                rp.colorAttachments[0].texture = rt; rp.colorAttachments[0].loadAction = MTLLoadActionClear;
                rp.colorAttachments[0].storeAction = MTLStoreActionDontCare;
                id<MTLRenderCommandEncoder> e = [cb renderCommandEncoderWithDescriptor:rp];
                [e setRenderPipelineState:op]; [e setFragmentTexture:t atIndex:0];
                [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3 instanceCount:8];
                [e endEncoding];
                bl = [cb blitCommandEncoder];
                [bl copyFromTexture:t sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(64, 64, 1)
                           toBuffer:ob destinationOffset:0 destinationBytesPerRow:256 destinationBytesPerImage:64 * 256];
                [bl endEncoding];
                if (commit(cb, @"rog")) {
                    unsigned bad = 0;
                    const uint32_t *v = ob.contents;
                    for (int i = 0; i < 64 * 64; i++) bad += v[i] != 8;
                    printf("rog: %u of 4096 texels not 8 (first %u)\n", bad, v[0]);
                    check(!bad, [NSString stringWithFormat:@"rog: %u texels wrong", bad]);
                }
            }
        }
        /* ---- rogbuf: raster order groups on a device buffer ---- */
        {
            MTLRenderPipelineDescriptor *od = [MTLRenderPipelineDescriptor new];
            od.vertexFunction = [lib newFunctionWithName:@"probe_vertex_big"]; od.fragmentFunction = [lib newFunctionWithName:@"probe_fragment_rogbuf"];
            od.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA8Unorm;
            id<MTLRenderPipelineState> op = od.fragmentFunction ? [d newRenderPipelineStateWithDescriptor:od error:&err] : nil;
            printf("pipeline rogbuf   %s\n", op ? "ok" : err.localizedDescription.UTF8String);
            check(op != nil, @"pipeline rogbuf");
            if (op) {
                id<MTLBuffer> b = [d newBufferWithLength:64 * 64 * 4 options:MTLResourceStorageModeShared];
                memset(b.contents, 0, 64 * 64 * 4);
                id<MTLCommandBuffer> cb = [q commandBuffer];
                id<MTLTexture> rt = target(d, MTLPixelFormatRGBA8Unorm, 64, 64);
                MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
                rp.colorAttachments[0].texture = rt; rp.colorAttachments[0].loadAction = MTLLoadActionClear;
                rp.colorAttachments[0].storeAction = MTLStoreActionDontCare;
                id<MTLRenderCommandEncoder> e = [cb renderCommandEncoderWithDescriptor:rp];
                [e setRenderPipelineState:op]; [e setFragmentBuffer:b offset:0 atIndex:0];
                [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3 instanceCount:8];
                [e endEncoding];
                if (commit(cb, @"rogbuf")) {
                    unsigned bad = 0;
                    const uint32_t *v = b.contents;
                    for (int i = 0; i < 64 * 64; i++) bad += v[i] != 8;
                    printf("rogbuf: %u of 4096 words not 8 (first %u)\n", bad, v[0]);
                    check(!bad, [NSString stringWithFormat:@"rogbuf: %u words wrong", bad]);
                }
            }
        }
        /* ---- barycentrics: [[barycentric_coord]] in a fragment (VK_KHR_fragment_shader_barycentric) ---- */
        {
            MTLRenderPipelineDescriptor *bd = [MTLRenderPipelineDescriptor new];
            bd.vertexFunction = [lib newFunctionWithName:@"probe_vertex_big"]; bd.fragmentFunction = [lib newFunctionWithName:@"probe_fragment_bary"];
            bd.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA8Unorm;
            id<MTLRenderPipelineState> bp = bd.fragmentFunction ? [d newRenderPipelineStateWithDescriptor:bd error:&err] : nil;
            printf("pipeline bary     %s (supportsShaderBarycentricCoordinates %d)\n", bp ? "ok" : err.localizedDescription.UTF8String,
                   (int)d.supportsShaderBarycentricCoordinates);
            check(bp != nil, @"pipeline barycentrics");
            if (bp) {
                id<MTLTexture> rt = target(d, MTLPixelFormatRGBA8Unorm, 64, 64);
                MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
                rp.colorAttachments[0].texture = rt; rp.colorAttachments[0].loadAction = MTLLoadActionClear;
                rp.colorAttachments[0].storeAction = MTLStoreActionStore;
                id<MTLCommandBuffer> cb = [q commandBuffer];
                id<MTLRenderCommandEncoder> e = [cb renderCommandEncoderWithDescriptor:rp];
                [e setRenderPipelineState:bp];
                [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
                [e endEncoding];
                if (commit(cb, @"barycentrics")) {
                    id<MTLBuffer> rb = readback(q, rt, @"barycentrics");
                    unsigned bad = 0;
                    const uint32_t *px = rb.contents;
                    /* vertices (-1,-1) (3,-1) (-1,3): at NDC (x, y), b1 = (x + 1) / 4, b2 = (y + 1) / 4, b0 = 1 - b1 - b2 */
                    for (int y = 0; rb && y < 64; y++)
                        for (int x = 0; x < 64; x++) {
                            float nx = (x + 0.5f) / 32 - 1, ny = 1 - (y + 0.5f) / 32;
                            float b1 = (nx + 1) / 4, b2 = (ny + 1) / 4, b0 = 1 - b1 - b2;
                            if (!near_rgba(px[y * 64 + x], (unsigned)lroundf(b0 * 255), (unsigned)lroundf(b1 * 255), (unsigned)lroundf(b2 * 255), 255)) {
                                if (bad < 4) printf("  barycentrics (%d,%d) = %08x, want %.3f %.3f %.3f\n", x, y, px[y * 64 + x], b0, b1, b2);
                                bad++;
                            }
                        }
                    printf("barycentrics: %u of 4096 pixels wrong\n", bad);
                    check(rb && !bad, [NSString stringWithFormat:@"barycentrics: %u pixels wrong", bad]);
                }
            }
        }
        /* ---- sample-positions: MTLRenderPassDescriptor setSamplePositions (VK_EXT_sample_locations, M9) ---- */
        {
            MTLRenderPipelineDescriptor *sd = [MTLRenderPipelineDescriptor new];
            sd.vertexFunction = [lib newFunctionWithName:@"probe_vertex_pos"]; sd.fragmentFunction = [lib newFunctionWithName:@"probe_fragment_green"];
            sd.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA8Unorm; sd.rasterSampleCount = 4;
            id<MTLRenderPipelineState> sp = sd.vertexFunction ? [d newRenderPipelineStateWithDescriptor:sd error:&err] : nil;
            printf("pipeline spos     %s (areProgrammableSamplePositionsSupported %d)\n", sp ? "ok" : err.localizedDescription.UTF8String,
                   (int)d.areProgrammableSamplePositionsSupported);
            check(sp != nil, @"pipeline sample-positions");
            const float xr = 32.5f / 32.0f - 1.0f;   /* NDC of x = 32.5 pixels */
            const float quad[12] = { -1, -1, xr, -1, -1, 1, xr, -1, xr, 1, -1, 1 };
            id<MTLBuffer> qb = [d newBufferWithBytes:quad length:sizeof quad options:MTLResourceStorageModeShared];
            for (int pass = 0; sp && pass < 2; pass++) {
                MTLTextureDescriptor *md = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:64 height:64 mipmapped:NO];
                md.textureType = MTLTextureType2DMultisample; md.sampleCount = 4; md.usage = MTLTextureUsageRenderTarget; md.storageMode = MTLStorageModePrivate;
                id<MTLTexture> ms = [d newTextureWithDescriptor:md];
                id<MTLTexture> rt = target(d, MTLPixelFormatRGBA8Unorm, 64, 64);
                MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
                rp.colorAttachments[0].texture = ms; rp.colorAttachments[0].resolveTexture = rt;
                rp.colorAttachments[0].loadAction = MTLLoadActionClear; rp.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 1);
                rp.colorAttachments[0].storeAction = MTLStoreActionMultisampleResolve;
                const float sx = pass ? 0.75f : 0.25f;
                MTLSamplePosition pos[4] = { { sx, 0.125f }, { sx, 0.375f }, { sx, 0.625f }, { sx, 0.875f } };
                [rp setSamplePositions:pos count:4];
                id<MTLCommandBuffer> cb = [q commandBuffer];
                id<MTLRenderCommandEncoder> e = [cb renderCommandEncoderWithDescriptor:rp];
                [e setRenderPipelineState:sp]; [e setVertexBuffer:qb offset:0 atIndex:0];
                [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6];
                [e endEncoding];
                NSString *nm = pass ? @"sample-positions 0.75" : @"sample-positions 0.25";
                if (!commit(cb, nm)) continue;
                id<MTLBuffer> rb = readback(q, rt, nm);
                const uint32_t *px = rb.contents;
                unsigned bad = 0;
                for (int y = 0; rb && y < 64; y++)
                    for (int x = 30; x < 35; x++) {   /* 30, 31 green; 32 by the positions; 33, 34 clear */
                        int green = x < 32 || (x == 32 && !pass);
                        if (!near_rgba(px[y * 64 + x], 0, green ? 255 : 0, 0, 255)) {
                            if (bad < 4) printf("  %s (%d,%d) = %08x, want %s\n", nm.UTF8String, x, y, px[y * 64 + x], green ? "green" : "black");
                            bad++;
                        }
                    }
                printf("%s: %u of 320 pixels wrong\n", nm.UTF8String, bad);
                check(rb && !bad, [NSString stringWithFormat:@"%@: %u pixels wrong", nm, bad]);
            }
        }
        /* ---- amplification: setVertexAmplificationCount 2 as a multiview pass (M10) ---- */
        {
            MTLRenderPipelineDescriptor *ad = [MTLRenderPipelineDescriptor new];
            ad.vertexFunction = [lib newFunctionWithName:@"probe_vertex_amp"]; ad.fragmentFunction = [lib newFunctionWithName:@"probe_fragment_amp"];
            ad.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA8Unorm;
            ad.inputPrimitiveTopology = MTLPrimitiveTopologyClassTriangle;
            ad.maxVertexAmplificationCount = 2;
            id<MTLRenderPipelineState> ap = ad.vertexFunction ? [d newRenderPipelineStateWithDescriptor:ad error:&err] : nil;
            printf("pipeline amp      %s (supportsVertexAmplificationCount:2 %d)\n", ap ? "ok" : err.localizedDescription.UTF8String,
                   (int)[d supportsVertexAmplificationCount:2]);
            check(ap != nil, @"pipeline amplification");
            if (ap) {
                MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:64 height:64 mipmapped:NO];
                td.textureType = MTLTextureType2DArray; td.arrayLength = 2;
                td.usage = MTLTextureUsageRenderTarget; td.storageMode = MTLStorageModePrivate;
                id<MTLTexture> rt = [d newTextureWithDescriptor:td];
                MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
                rp.colorAttachments[0].texture = rt; rp.colorAttachments[0].loadAction = MTLLoadActionClear;
                rp.colorAttachments[0].storeAction = MTLStoreActionStore;
                rp.renderTargetArrayLength = 2;
                id<MTLCommandBuffer> cb = [q commandBuffer];
                id<MTLRenderCommandEncoder> e = [cb renderCommandEncoderWithDescriptor:rp];
                MTLVertexAmplificationViewMapping vm[2] = { { 0, 0 }, { 0, 1 } };   /* { viewport offset, render target offset } */
                [e setVertexAmplificationCount:2 viewMappings:vm];
                [e setRenderPipelineState:ap];
                [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
                [e endEncoding];
                if (commit(cb, @"amplification")) {
                    id<MTLBuffer> rb = [d newBufferWithLength:2 * 64 * 64 * 4 options:MTLResourceStorageModeShared];
                    memset(rb.contents, 0xee, rb.length);
                    id<MTLCommandBuffer> bc = [q commandBuffer];
                    id<MTLBlitCommandEncoder> be = [bc blitCommandEncoder];
                    for (NSUInteger sl = 0; sl < 2; sl++)
                        [be copyFromTexture:rt sourceSlice:sl sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(64, 64, 1)
                                   toBuffer:rb destinationOffset:sl * 64 * 64 * 4 destinationBytesPerRow:64 * 4 destinationBytesPerImage:64 * 64 * 4];
                    [be endEncoding];
                    if (commit(bc, @"amplification readback")) {
                        unsigned bad = 0;
                        const uint32_t *px = rb.contents;
                        for (int sl = 0; sl < 2; sl++)
                            for (int i = 0; i < 64 * 64; i++)
                                if (!near_rgba(px[sl * 4096 + i], sl ? 0 : 255, sl ? 255 : 0, sl ? 128 : 0, 255)) {
                                    if (bad < 4) printf("  amplification slice %d pixel %d = %08x\n", sl, i, px[sl * 4096 + i]);
                                    bad++;
                                }
                        printf("amplification: %u of 8192 pixels wrong\n", bad);
                        check(!bad, [NSString stringWithFormat:@"amplification: %u pixels wrong", bad]);
                    }
                }
            }
        }
        /* ---- mesh-resources: buffers and textures (sampled, heap storage at a level, write) in a mesh function ---- */
        /* mesh pipelines exist without the Metal 3 family (object functions and indirect mesh draws are missing): tried
         * whenever the device answers the selector; a device made without the mesh stage refuses the pipeline: skipped */
        if ([d respondsToSelector:@selector(newRenderPipelineStateWithMeshDescriptor:options:reflection:error:)]) {
            MTLMeshRenderPipelineDescriptor *md = [MTLMeshRenderPipelineDescriptor new];
            md.meshFunction = [lib newFunctionWithName:@"probe_mesh_resources"]; md.fragmentFunction = [lib newFunctionWithName:@"probe_mesh_fragment"];
            md.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA8Unorm;
            id<MTLRenderPipelineState> mp = md.meshFunction ? [d newRenderPipelineStateWithMeshDescriptor:md options:MTLPipelineOptionNone
                                                                                                 reflection:nil error:&err] : nil;
            printf("pipeline mesh     %s\n", mp ? "ok" : err.localizedDescription.UTF8String);
            if (!mp && [err.localizedDescription containsString:@"mesh stage (NVG_MESH=1"]) printf("mesh-resources: skipped (device without the mesh stage: NVG_MESH=1)\n");
            else check(mp != nil, @"pipeline mesh-resources");
            if (mp) {
                id<MTLBuffer> col = [d newBufferWithLength:16 options:MTLResourceStorageModeShared];
                ((float *)col.contents)[0] = 0.2f;
                id<MTLBuffer> ob = [d newBufferWithLength:16 options:MTLResourceStorageModeShared];
                memset(ob.contents, 0, 16);
                MTLTextureDescriptor *sd = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:4 height:4 mipmapped:NO];
                sd.storageMode = MTLStorageModeManaged;
                id<MTLTexture> st = [d newTextureWithDescriptor:sd];
                uint32_t px16[16]; for (int i = 0; i < 16; i++) px16[i] = 0xff009900u;   /* green 0x99 = 0.6 */
                [st replaceRegion:MTLRegionMake2D(0, 0, 4, 4) mipmapLevel:0 withBytes:px16 bytesPerRow:16];
                MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatR32Uint width:16 height:16 mipmapped:YES];
                td.usage = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite; td.storageMode = MTLStorageModePrivate;
                id<MTLTexture> lt = [d newTextureWithDescriptor:td];
                MTLTextureDescriptor *wd = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatR32Uint width:4 height:1 mipmapped:NO];
                wd.usage = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite; wd.storageMode = MTLStorageModePrivate;
                id<MTLTexture> wt = [d newTextureWithDescriptor:wd];
                id<MTLBuffer> tb = [d newBufferWithLength:16 options:MTLResourceStorageModeShared];
                id<MTLCommandBuffer> cb = [q commandBuffer];
                id<MTLBlitCommandEncoder> bl = [cb blitCommandEncoder];
                for (NSUInteger l = 0; l < 5; l++) {
                    NSUInteger w = 16 >> l;
                    id<MTLBuffer> lb = [d newBufferWithLength:w * w * 4 options:MTLResourceStorageModeShared];
                    for (NSUInteger i = 0; i < w * w; i++) ((uint32_t *)lb.contents)[i] = (uint32_t)(40 + 50 * l);
                    [bl copyFromBuffer:lb sourceOffset:0 sourceBytesPerRow:w * 4 sourceBytesPerImage:w * w * 4 sourceSize:MTLSizeMake(w, w, 1)
                             toTexture:lt destinationSlice:0 destinationLevel:l destinationOrigin:MTLOriginMake(0, 0, 0)];
                }
                [bl endEncoding];
                id<MTLTexture> rt = target(d, MTLPixelFormatRGBA8Unorm, 64, 64);
                MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
                rp.colorAttachments[0].texture = rt; rp.colorAttachments[0].loadAction = MTLLoadActionClear;
                rp.colorAttachments[0].storeAction = MTLStoreActionStore;
                id<MTLRenderCommandEncoder> e = [cb renderCommandEncoderWithDescriptor:rp];
                const uint32_t lod = 2;
                [e setRenderPipelineState:mp];
                [e setMeshBuffer:col offset:0 atIndex:0]; [e setMeshBuffer:ob offset:0 atIndex:1]; [e setMeshBytes:&lod length:4 atIndex:2];
                [e setMeshTexture:st atIndex:0]; [e setMeshTexture:lt atIndex:1]; [e setMeshTexture:wt atIndex:2];
                /* the draw is an indirect one (M11): its threadgroup counts { 1, 1, 1 } come from a buffer */
                const uint32_t ind[3] = { 1, 1, 1 };
                id<MTLBuffer> ib = [d newBufferWithBytes:ind length:sizeof ind options:MTLResourceStorageModeShared];
                [e drawMeshThreadgroupsWithIndirectBuffer:ib indirectBufferOffset:0 threadsPerObjectThreadgroup:MTLSizeMake(1, 1, 1)
                                threadsPerMeshThreadgroup:MTLSizeMake(32, 1, 1)];
                [e endEncoding];
                bl = [cb blitCommandEncoder];
                [bl copyFromTexture:wt sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(4, 1, 1)
                           toBuffer:tb destinationOffset:0 destinationBytesPerRow:16 destinationBytesPerImage:16];
                [bl endEncoding];
                if (commit(cb, @"mesh-resources")) {
                    id<MTLBuffer> rb = readback(q, rt, @"mesh-resources");
                    const uint32_t *px = rb.contents, *b = ob.contents, *x = tb.contents;
                    unsigned bad = 0;
                    for (int i = 0; rb && i < 64 * 64; i++) {
                        int r = px[i] & 0xff, g = (px[i] >> 8) & 0xff, bl2 = (px[i] >> 16) & 0xff;
                        bad += abs(r - 51) > 1 || abs(g - 153) > 1 || bl2 != 140;
                    }
                    for (uint32_t v = 0; v < 3; v++) bad += (b[v] != 300 + v) + (x[v] != 400 + v);
                    printf("mesh-resources: first pixel 0x%08x (want ff8c9933), buffer %u %u %u, texture %u %u %u; %u wrong\n",
                           rb ? px[0] : 0, b[0], b[1], b[2], x[0], x[1], x[2], bad);
                    check(rb && !bad, [NSString stringWithFormat:@"mesh-resources: %u wrong", bad]);
                }
            }
        }
        /* ---- mesh-object-const (M11): the same without resources (bisects a hang: launch and payload alone) ---- */
        if ([d respondsToSelector:@selector(newRenderPipelineStateWithMeshDescriptor:options:reflection:error:)]) {
            MTLMeshRenderPipelineDescriptor *md = [MTLMeshRenderPipelineDescriptor new];
            md.objectFunction = [lib newFunctionWithName:@"probe_object_const"];
            md.meshFunction = [lib newFunctionWithName:@"probe_object_mesh"]; md.fragmentFunction = [lib newFunctionWithName:@"probe_mesh_fragment"];
            md.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA8Unorm;
            id<MTLRenderPipelineState> op = md.objectFunction && md.meshFunction
                ? [d newRenderPipelineStateWithMeshDescriptor:md options:MTLPipelineOptionNone reflection:nil error:&err] : nil;
            printf("pipeline objconst %s\n", op ? "ok" : err.localizedDescription.UTF8String);
            if (!op && ([err.localizedDescription containsString:@"mesh stage (NVG_MESH=1"] || [err.localizedDescription containsString:@"task stage"]))
                printf("mesh-object-const: skipped (device without the mesh or task stage)\n");
            else check(op != nil, @"pipeline mesh-object-const");
            if (op) {
                id<MTLTexture> rt = target(d, MTLPixelFormatRGBA8Unorm, 64, 64);
                MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
                rp.colorAttachments[0].texture = rt; rp.colorAttachments[0].loadAction = MTLLoadActionClear;
                rp.colorAttachments[0].storeAction = MTLStoreActionStore;
                id<MTLCommandBuffer> cb = [q commandBuffer];
                id<MTLRenderCommandEncoder> e = [cb renderCommandEncoderWithDescriptor:rp];
                [e setRenderPipelineState:op];
                [e drawMeshThreadgroups:MTLSizeMake(2, 1, 1) threadsPerObjectThreadgroup:MTLSizeMake(4, 1, 1)
                  threadsPerMeshThreadgroup:MTLSizeMake(8, 1, 1)];
                [e endEncoding];
                if (commit(cb, @"mesh-object-const")) {
                    id<MTLBuffer> rb = readback(q, rt, @"mesh-object-const");
                    const uint32_t *px = rb.contents;
                    unsigned bad = 0;
                    for (int y = 0; rb && y < 64; y++)
                        for (int x = 0; x < 64; x++) {
                            const uint32_t v = px[y * 64 + x], want = x < 32 ? 0xff996633u : 0xff0099ccu;
                            int dr = (int)(v & 0xff) - (int)(want & 0xff), dg = (int)((v >> 8) & 0xff) - (int)((want >> 8) & 0xff),
                                db = (int)((v >> 16) & 0xff) - (int)((want >> 16) & 0xff);
                            bad += abs(dr) > 1 || abs(dg) > 1 || abs(db) > 1;
                        }
                    printf("mesh-object-const: left 0x%08x (want ff996633), right 0x%08x (want ff0099cc); %u wrong\n",
                           rb ? px[32 * 64 + 8] : 0, rb ? px[32 * 64 + 56] : 0, bad);
                    check(rb && !bad, [NSString stringWithFormat:@"mesh-object-const: %u wrong", bad]);
                }
            }
        }
        /* ---- mesh-object (M11): an object function (task stage, set 3) feeds two mesh threadgroups through its payload ---- */
        if ([d respondsToSelector:@selector(newRenderPipelineStateWithMeshDescriptor:options:reflection:error:)]) {
            MTLMeshRenderPipelineDescriptor *md = [MTLMeshRenderPipelineDescriptor new];
            md.objectFunction = [lib newFunctionWithName:@"probe_object"];
            md.meshFunction = [lib newFunctionWithName:@"probe_object_mesh"]; md.fragmentFunction = [lib newFunctionWithName:@"probe_mesh_fragment"];
            md.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA8Unorm;
            id<MTLRenderPipelineState> op = md.objectFunction && md.meshFunction
                ? [d newRenderPipelineStateWithMeshDescriptor:md options:MTLPipelineOptionNone reflection:nil error:&err] : nil;
            printf("pipeline object   %s\n", op ? "ok" : err.localizedDescription.UTF8String);
            if (!op && ([err.localizedDescription containsString:@"mesh stage (NVG_MESH=1"] || [err.localizedDescription containsString:@"task stage"]))
                printf("mesh-object: skipped (device without the mesh or task stage)\n");
            else check(op != nil, @"pipeline mesh-object");
            if (op) {
                const float cols[8] = { 0.2f, 0.4f, 0.6f, 1, 0.8f, 0.6f, 0.0f, 1 };
                id<MTLBuffer> cb0 = [d newBufferWithBytes:cols length:sizeof cols options:MTLResourceStorageModeShared];
                id<MTLTexture> rt = target(d, MTLPixelFormatRGBA8Unorm, 64, 64);
                MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
                rp.colorAttachments[0].texture = rt; rp.colorAttachments[0].loadAction = MTLLoadActionClear;
                rp.colorAttachments[0].storeAction = MTLStoreActionStore;
                id<MTLCommandBuffer> cb = [q commandBuffer];
                id<MTLRenderCommandEncoder> e = [cb renderCommandEncoderWithDescriptor:rp];
                [e setRenderPipelineState:op];
                [e setObjectBuffer:cb0 offset:0 atIndex:0];
                [e drawMeshThreadgroups:MTLSizeMake(2, 1, 1) threadsPerObjectThreadgroup:MTLSizeMake(4, 1, 1)
                  threadsPerMeshThreadgroup:MTLSizeMake(8, 1, 1)];
                [e endEncoding];
                if (commit(cb, @"mesh-object")) {
                    id<MTLBuffer> rb = readback(q, rt, @"mesh-object");
                    const uint32_t *px = rb.contents;
                    unsigned bad = 0;
                    for (int y = 0; rb && y < 64; y++)
                        for (int x = 0; x < 64; x++) {
                            const uint32_t v = px[y * 64 + x], want = x < 32 ? 0xff996633u : 0xff0099ccu;
                            int dr = (int)(v & 0xff) - (int)(want & 0xff), dg = (int)((v >> 8) & 0xff) - (int)((want >> 8) & 0xff),
                                db = (int)((v >> 16) & 0xff) - (int)((want >> 16) & 0xff);
                            bad += abs(dr) > 1 || abs(dg) > 1 || abs(db) > 1;
                        }
                    printf("mesh-object: left 0x%08x (want ff996633), right 0x%08x (want ff0099cc); %u wrong\n",
                           rb ? px[32 * 64 + 8] : 0, rb ? px[32 * 64 + 56] : 0, bad);
                    check(rb && !bad, [NSString stringWithFormat:@"mesh-object: %u wrong", bad]);
                }
            }
        }
        {   /* ---- texenv (ronda 59): a fragment that keeps its texture and sampler in private memory (ANGLE's pattern) ---- */
            MTLRenderPipelineDescriptor *td = [MTLRenderPipelineDescriptor new];
            td.vertexFunction = [lib newFunctionWithName:@"probe_vertex_big"]; td.fragmentFunction = [lib newFunctionWithName:@"probe_fragment_texenv"];
            td.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA8Unorm;
            id<MTLRenderPipelineState> tp = td.fragmentFunction ? [d newRenderPipelineStateWithDescriptor:td error:&err] : nil;
            printf("pipeline texenv %s\n", tp ? "ok" : err.localizedDescription.UTF8String);
            check(tp != nil, @"pipeline texenv");
            if (tp) {
                MTLTextureDescriptor *sd = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:64 height:64 mipmapped:NO];
                sd.usage = MTLTextureUsageShaderRead;
                id<MTLTexture> src = [d newTextureWithDescriptor:sd];
                static uint32_t px[64 * 64];
                for (unsigned i = 0; i < 64 * 64; i++) px[i] = 0xff000000u | (i % 64) << 2 | (i / 64) << 10 | 0x40 << 16;
                [src replaceRegion:MTLRegionMake2D(0, 0, 64, 64) mipmapLevel:0 withBytes:px bytesPerRow:256];
                MTLSamplerDescriptor *smd = [MTLSamplerDescriptor new]; smd.minFilter = smd.magFilter = MTLSamplerMinMagFilterNearest;
                id<MTLTexture> rt = target(d, MTLPixelFormatRGBA8Unorm, 64, 64);
                MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
                rp.colorAttachments[0].texture = rt; rp.colorAttachments[0].loadAction = MTLLoadActionClear; rp.colorAttachments[0].storeAction = MTLStoreActionStore;
                id<MTLCommandBuffer> cb = [q commandBuffer];
                id<MTLRenderCommandEncoder> e = [cb renderCommandEncoderWithDescriptor:rp];
                [e setRenderPipelineState:tp]; [e setFragmentTexture:src atIndex:0]; [e setFragmentSamplerState:[d newSamplerStateWithDescriptor:smd] atIndex:0];
                [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
                [e endEncoding];
                if (commit(cb, @"texenv")) {
                    id<MTLBuffer> rb = readback(q, rt, @"texenv");
                    unsigned bad = 0; const uint32_t *v = rb.contents;
                    for (unsigned i = 0; rb && i < 64 * 64; i++) if (v[i] != px[i]) { if (bad < 4) printf("  texenv [%u] = 0x%08x (want 0x%08x)\n", i, v[i], px[i]); bad++; }
                    printf("texenv: first pixel 0x%08x (want %08x); %u wrong\n", rb ? v[0] : 0, px[0], bad);
                    check(rb && !bad, [NSString stringWithFormat:@"texenv: %u wrong", bad]);
                }
            }
        }
        /* ---- mesh-object-tg (M11): the same with the object function's threadgroup memory (setObjectThreadgroupMemoryLength) ---- */
        if ([d respondsToSelector:@selector(newRenderPipelineStateWithMeshDescriptor:options:reflection:error:)]) {
            MTLMeshRenderPipelineDescriptor *md = [MTLMeshRenderPipelineDescriptor new];
            md.objectFunction = [lib newFunctionWithName:@"probe_object_tg"];
            md.meshFunction = [lib newFunctionWithName:@"probe_object_mesh"]; md.fragmentFunction = [lib newFunctionWithName:@"probe_mesh_fragment"];
            md.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA8Unorm;
            id<MTLRenderPipelineState> op = md.objectFunction && md.meshFunction
                ? [d newRenderPipelineStateWithMeshDescriptor:md options:MTLPipelineOptionNone reflection:nil error:&err] : nil;
            printf("pipeline objecttg %s\n", op ? "ok" : err.localizedDescription.UTF8String);
            if (!op && ([err.localizedDescription containsString:@"mesh stage (NVG_MESH=1"] || [err.localizedDescription containsString:@"task stage"]))
                printf("mesh-object-tg: skipped (device without the mesh or task stage)\n");
            else check(op != nil, @"pipeline mesh-object-tg");
            if (op) {
                const float cols[8] = { 0.2f, 0.4f, 0.6f, 1, 0.8f, 0.6f, 0.0f, 1 };
                id<MTLBuffer> cb0 = [d newBufferWithBytes:cols length:sizeof cols options:MTLResourceStorageModeShared];
                id<MTLTexture> rt = target(d, MTLPixelFormatRGBA8Unorm, 64, 64);
                MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
                rp.colorAttachments[0].texture = rt; rp.colorAttachments[0].loadAction = MTLLoadActionClear;
                rp.colorAttachments[0].storeAction = MTLStoreActionStore;
                id<MTLCommandBuffer> cb = [q commandBuffer];
                id<MTLRenderCommandEncoder> e = [cb renderCommandEncoderWithDescriptor:rp];
                [e setRenderPipelineState:op];
                [e setObjectBuffer:cb0 offset:0 atIndex:0];
                [e setObjectThreadgroupMemoryLength:64 atIndex:0];
                [e drawMeshThreadgroups:MTLSizeMake(2, 1, 1) threadsPerObjectThreadgroup:MTLSizeMake(4, 1, 1)
                  threadsPerMeshThreadgroup:MTLSizeMake(8, 1, 1)];
                [e endEncoding];
                if (commit(cb, @"mesh-object-tg")) {
                    id<MTLBuffer> rb = readback(q, rt, @"mesh-object-tg");
                    const uint32_t *px = rb.contents;
                    unsigned bad = 0;
                    for (int y = 0; rb && y < 64; y++)
                        for (int x = 0; x < 64; x++) {
                            const uint32_t v = px[y * 64 + x], want = x < 32 ? 0xff996633u : 0xff0099ccu;
                            int dr = (int)(v & 0xff) - (int)(want & 0xff), dg = (int)((v >> 8) & 0xff) - (int)((want >> 8) & 0xff),
                                db = (int)((v >> 16) & 0xff) - (int)((want >> 16) & 0xff);
                            bad += abs(dr) > 1 || abs(dg) > 1 || abs(db) > 1;
                        }
                    printf("mesh-object-tg: left 0x%08x (want ff996633), right 0x%08x (want ff0099cc); %u wrong\n",
                           rb ? px[32 * 64 + 8] : 0, rb ? px[32 * 64 + 56] : 0, bad);
                    check(rb && !bad, [NSString stringWithFormat:@"mesh-object-tg: %u wrong", bad]);
                }
            }
        }
        /* ---- mesh-object-tex (M11, 17-dic): the colours from the object function's texture (read and sample) ---- */
        if ([d respondsToSelector:@selector(newRenderPipelineStateWithMeshDescriptor:options:reflection:error:)]) {
            MTLMeshRenderPipelineDescriptor *md = [MTLMeshRenderPipelineDescriptor new];
            md.objectFunction = [lib newFunctionWithName:@"probe_object_tex"];
            md.meshFunction = [lib newFunctionWithName:@"probe_object_mesh"]; md.fragmentFunction = [lib newFunctionWithName:@"probe_mesh_fragment"];
            md.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA8Unorm;
            id<MTLRenderPipelineState> op = md.objectFunction && md.meshFunction
                ? [d newRenderPipelineStateWithMeshDescriptor:md options:MTLPipelineOptionNone reflection:nil error:&err] : nil;
            printf("pipeline objecttex %s\n", op ? "ok" : err.localizedDescription.UTF8String);
            if (!op && ([err.localizedDescription containsString:@"mesh stage (NVG_MESH=1"] || [err.localizedDescription containsString:@"task stage"]))
                printf("mesh-object-tex: skipped (device without the mesh or task stage)\n");
            else check(op != nil, @"pipeline mesh-object-tex");
            if (op) {
                MTLTextureDescriptor *xd = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:2 height:1 mipmapped:NO];
                xd.usage = MTLTextureUsageShaderRead;
                id<MTLTexture> ot = [d newTextureWithDescriptor:xd];
                const uint32_t texels[2] = { 0xff996633u, 0xff0099ccu };
                [ot replaceRegion:MTLRegionMake2D(0, 0, 2, 1) mipmapLevel:0 withBytes:texels bytesPerRow:8];
                MTLSamplerDescriptor *od = [MTLSamplerDescriptor new]; od.minFilter = od.magFilter = MTLSamplerMinMagFilterNearest;
                id<MTLTexture> rt = target(d, MTLPixelFormatRGBA8Unorm, 64, 64);
                MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
                rp.colorAttachments[0].texture = rt; rp.colorAttachments[0].loadAction = MTLLoadActionClear;
                rp.colorAttachments[0].storeAction = MTLStoreActionStore;
                id<MTLCommandBuffer> cb = [q commandBuffer];
                id<MTLRenderCommandEncoder> e = [cb renderCommandEncoderWithDescriptor:rp];
                [e setRenderPipelineState:op];
                [e setObjectTexture:ot atIndex:0];
                [e setObjectSamplerState:[d newSamplerStateWithDescriptor:od] atIndex:0];
                [e drawMeshThreadgroups:MTLSizeMake(2, 1, 1) threadsPerObjectThreadgroup:MTLSizeMake(4, 1, 1)
                  threadsPerMeshThreadgroup:MTLSizeMake(8, 1, 1)];
                [e endEncoding];
                if (commit(cb, @"mesh-object-tex")) {
                    id<MTLBuffer> rb = readback(q, rt, @"mesh-object-tex");
                    const uint32_t *px = rb.contents;
                    unsigned bad = 0;
                    for (int y = 0; rb && y < 64; y++)
                        for (int x = 0; x < 64; x++) {
                            const uint32_t v = px[y * 64 + x], want = x < 32 ? 0xff996633u : 0xff0099ccu;
                            int dr = (int)(v & 0xff) - (int)(want & 0xff), dg = (int)((v >> 8) & 0xff) - (int)((want >> 8) & 0xff),
                                db = (int)((v >> 16) & 0xff) - (int)((want >> 16) & 0xff);
                            bad += abs(dr) > 1 || abs(dg) > 1 || abs(db) > 1;
                        }
                    printf("mesh-object-tex: left 0x%08x (want ff996633), right 0x%08x (want ff0099cc); %u wrong\n",
                           rb ? px[32 * 64 + 8] : 0, rb ? px[32 * 64 + 56] : 0, bad);
                    check(rb && !bad, [NSString stringWithFormat:@"mesh-object-tex: %u wrong", bad]);
                }
                /* diagnosis (no check): the same draw with a mesh texture and sampler bound too (green | blue); if the
                 * object reads those, the driver hands the task stage the mesh stage's set (as with its dynamic UBO) */
                id<MTLTexture> mt = [d newTextureWithDescriptor:xd];
                const uint32_t mtexels[2] = { 0xff00ff00u, 0xffff0000u };
                [mt replaceRegion:MTLRegionMake2D(0, 0, 2, 1) mipmapLevel:0 withBytes:mtexels bytesPerRow:8];
                id<MTLCommandBuffer> cb2 = [q commandBuffer];
                id<MTLRenderCommandEncoder> e2 = [cb2 renderCommandEncoderWithDescriptor:rp];
                [e2 setRenderPipelineState:op];
                [e2 setObjectTexture:ot atIndex:0];
                [e2 setObjectSamplerState:[d newSamplerStateWithDescriptor:od] atIndex:0];
                [e2 setMeshTexture:mt atIndex:0];
                [e2 setMeshSamplerState:[d newSamplerStateWithDescriptor:od] atIndex:0];
                [e2 drawMeshThreadgroups:MTLSizeMake(2, 1, 1) threadsPerObjectThreadgroup:MTLSizeMake(4, 1, 1)
                  threadsPerMeshThreadgroup:MTLSizeMake(8, 1, 1)];
                [e2 endEncoding];
                if (commit(cb2, @"mesh-object-tex-diag")) {
                    id<MTLBuffer> rb = readback(q, rt, @"mesh-object-tex-diag");
                    const uint32_t *px = rb.contents;
                    printf("mesh-object-tex-diag: left 0x%08x right 0x%08x (object texture ff996633|ff0099cc, mesh texture ff00ff00|ffff0000)\n",
                           rb ? px[32 * 64 + 8] : 0, rb ? px[32 * 64 + 56] : 0);
                }
                /* mesh-object-tex-both (M11, 21-dic): the mesh function reads its own texture(0) too; with the object's slots
                 * mirrored in the mesh's set, each stage reads its own: the colours stay the object's */
                md.meshFunction = [lib newFunctionWithName:@"probe_object_mesh_tex"];
                id<MTLRenderPipelineState> bp = md.meshFunction ? [d newRenderPipelineStateWithMeshDescriptor:md options:MTLPipelineOptionNone reflection:nil error:&err] : nil;
                printf("pipeline objecttexboth %s\n", bp ? "ok" : err.localizedDescription.UTF8String);
                check(bp != nil, @"pipeline mesh-object-tex-both");
                id<MTLCommandBuffer> cb3 = bp ? [q commandBuffer] : nil;
                if (cb3) {
                    id<MTLRenderCommandEncoder> e3 = [cb3 renderCommandEncoderWithDescriptor:rp];
                    [e3 setRenderPipelineState:bp];
                    [e3 setObjectTexture:ot atIndex:0];
                    [e3 setObjectSamplerState:[d newSamplerStateWithDescriptor:od] atIndex:0];
                    [e3 setMeshTexture:mt atIndex:0];
                    [e3 drawMeshThreadgroups:MTLSizeMake(2, 1, 1) threadsPerObjectThreadgroup:MTLSizeMake(4, 1, 1)
                      threadsPerMeshThreadgroup:MTLSizeMake(8, 1, 1)];
                    [e3 endEncoding];
                }
                if (cb3 && commit(cb3, @"mesh-object-tex-both")) {
                    id<MTLBuffer> rb = readback(q, rt, @"mesh-object-tex-both");
                    const uint32_t *px = rb.contents;
                    unsigned bad = 0;
                    for (int y = 0; rb && y < 64; y++)
                        for (int x = 0; x < 64; x++) {
                            const uint32_t v = px[y * 64 + x], want = x < 32 ? 0xff996633u : 0xff0099ccu;
                            for (int k = 0; k < 24; k += 8) bad += abs((int)((v >> k) & 0xff) - (int)((want >> k) & 0xff)) > 1;
                        }
                    printf("mesh-object-tex-both: left 0x%08x (want ff996633), right 0x%08x (want ff0099cc); %u wrong\n",
                           rb ? px[32 * 64 + 8] : 0, rb ? px[32 * 64 + 56] : 0, bad);
                    check(rb && !bad, [NSString stringWithFormat:@"mesh-object-tex-both: %u wrong", bad]);
                }
            }
        }
        /* ---- mesh-object-icb (M11, 17-dic): mesh-object-tg as a mesh draw of an indirect command buffer (its object buffer,
         *      threadgroup memory and object threadgroup size set on the command) ---- */
        if ([d respondsToSelector:@selector(newRenderPipelineStateWithMeshDescriptor:options:reflection:error:)]) {
            MTLMeshRenderPipelineDescriptor *md = [MTLMeshRenderPipelineDescriptor new];
            md.objectFunction = [lib newFunctionWithName:@"probe_object_tg"];
            md.meshFunction = [lib newFunctionWithName:@"probe_object_mesh"]; md.fragmentFunction = [lib newFunctionWithName:@"probe_mesh_fragment"];
            md.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA8Unorm;
            md.supportIndirectCommandBuffers = YES;
            id<MTLRenderPipelineState> op = md.objectFunction && md.meshFunction
                ? [d newRenderPipelineStateWithMeshDescriptor:md options:MTLPipelineOptionNone reflection:nil error:&err] : nil;
            printf("pipeline objecticb %s\n", op ? "ok" : err.localizedDescription.UTF8String);
            if (!op && ([err.localizedDescription containsString:@"mesh stage (NVG_MESH=1"] || [err.localizedDescription containsString:@"task stage"]))
                printf("mesh-object-icb: skipped (device without the mesh or task stage)\n");
            else check(op != nil, @"pipeline mesh-object-icb");
            MTLIndirectCommandBufferDescriptor *idd = [MTLIndirectCommandBufferDescriptor new];
            idd.commandTypes = MTLIndirectCommandTypeDrawMeshThreadgroups;
            idd.inheritPipelineState = YES; idd.inheritBuffers = NO;
            idd.maxObjectBufferBindCount = 1; idd.maxMeshBufferBindCount = 0; idd.maxFragmentBufferBindCount = 0;
            id<MTLIndirectCommandBuffer> icb = op ? [d newIndirectCommandBufferWithDescriptor:idd maxCommandCount:1 options:0] : nil;
            if (op) check(icb != nil, @"mesh-object-icb: indirect command buffer");
            if (op && icb) {
                const float cols[8] = { 0.2f, 0.4f, 0.6f, 1, 0.8f, 0.6f, 0.0f, 1 };
                id<MTLBuffer> cb0 = [d newBufferWithBytes:cols length:sizeof cols options:MTLResourceStorageModeShared];
                id<MTLIndirectRenderCommand> ic = [icb indirectRenderCommandAtIndex:0];
                [ic setObjectBuffer:cb0 offset:0 atIndex:0];
                [ic setObjectThreadgroupMemoryLength:64 atIndex:0];
                [ic drawMeshThreadgroups:MTLSizeMake(2, 1, 1) threadsPerObjectThreadgroup:MTLSizeMake(4, 1, 1)
                  threadsPerMeshThreadgroup:MTLSizeMake(8, 1, 1)];
                id<MTLTexture> rt = target(d, MTLPixelFormatRGBA8Unorm, 64, 64);
                MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
                rp.colorAttachments[0].texture = rt; rp.colorAttachments[0].loadAction = MTLLoadActionClear;
                rp.colorAttachments[0].storeAction = MTLStoreActionStore;
                id<MTLCommandBuffer> cb = [q commandBuffer];
                id<MTLRenderCommandEncoder> e = [cb renderCommandEncoderWithDescriptor:rp];
                [e setRenderPipelineState:op];
                [e useResource:cb0 usage:MTLResourceUsageRead stages:MTLRenderStageObject];
                [e executeCommandsInBuffer:icb withRange:NSMakeRange(0, 1)];
                [e endEncoding];
                if (commit(cb, @"mesh-object-icb")) {
                    id<MTLBuffer> rb = readback(q, rt, @"mesh-object-icb");
                    const uint32_t *px = rb.contents;
                    unsigned bad = 0;
                    for (int y = 0; rb && y < 64; y++)
                        for (int x = 0; x < 64; x++) {
                            const uint32_t v = px[y * 64 + x], want = x < 32 ? 0xff996633u : 0xff0099ccu;
                            int dr = (int)(v & 0xff) - (int)(want & 0xff), dg = (int)((v >> 8) & 0xff) - (int)((want >> 8) & 0xff),
                                db = (int)((v >> 16) & 0xff) - (int)((want >> 16) & 0xff);
                            bad += abs(dr) > 1 || abs(dg) > 1 || abs(db) > 1;
                        }
                    printf("mesh-object-icb: left 0x%08x (want ff996633), right 0x%08x (want ff0099cc); %u wrong\n",
                           rb ? px[32 * 64 + 8] : 0, rb ? px[32 * 64 + 56] : 0, bad);
                    check(rb && !bad, [NSString stringWithFormat:@"mesh-object-icb: %u wrong", bad]);
                }
            }
        }
        /* ---- visibility: an offset used twice accumulates, in a Private and in a Shared buffer ---- */
        for (int shared = 0; tri && shared < 2; shared++) {
            NSString *name = shared ? @"visibility-shared" : @"visibility-private";
            const struct vtx Q[6] = { { -1, -1, 0.5f, 1, 1, 0, 0, 1 }, { 1, -1, 0.5f, 1, 1, 0, 0, 1 }, { -1, 1, 0.5f, 1, 1, 0, 0, 1 },
                                      { -1, 1, 0.5f, 1, 1, 0, 0, 1 }, { 1, -1, 0.5f, 1, 1, 0, 0, 1 }, { 1, 1, 0.5f, 1, 1, 0, 0, 1 } };
            id<MTLBuffer> vb = [d newBufferWithBytes:Q length:sizeof Q options:MTLResourceStorageModeShared];
            id<MTLBuffer> vis = [d newBufferWithLength:16 options:shared ? MTLResourceStorageModeShared : MTLResourceStorageModePrivate];
            id<MTLBuffer> out = [d newBufferWithLength:16 options:MTLResourceStorageModeShared];
            id<MTLTexture> rt = target(d, MTLPixelFormatRGBA8Unorm, 64, 64);
            MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
            rp.colorAttachments[0].texture = rt; rp.colorAttachments[0].loadAction = MTLLoadActionClear;
            rp.colorAttachments[0].storeAction = MTLStoreActionStore;
            rp.visibilityResultBuffer = vis;
            id<MTLCommandBuffer> cb = [q commandBuffer];
            id<MTLRenderCommandEncoder> e = [cb renderCommandEncoderWithDescriptor:rp];
            [e setRenderPipelineState:tri];
            [e setVertexBuffer:vb offset:0 atIndex:0];
            [e setVertexBytes:identity length:sizeof identity atIndex:1];
            [e setFragmentBytes:white length:sizeof white atIndex:0];
            [e setVisibilityResultMode:MTLVisibilityResultModeCounting offset:0];
            [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6];
            [e setVisibilityResultMode:MTLVisibilityResultModeCounting offset:8];
            [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6];
            [e setVisibilityResultMode:MTLVisibilityResultModeCounting offset:0];
            [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6];
            [e setVisibilityResultMode:MTLVisibilityResultModeDisabled offset:0];
            [e endEncoding];
            id<MTLBlitCommandEncoder> b = [cb blitCommandEncoder];
            [b copyFromBuffer:vis sourceOffset:0 toBuffer:out destinationOffset:0 size:16];
            [b endEncoding];
            if (!commit(cb, name)) continue;
            const uint64_t *r = out.contents;
            printf("%s: offset 0 = %llu (want 8192), offset 8 = %llu (want 4096)\n", name.UTF8String,
                   (unsigned long long)r[0], (unsigned long long)r[1]);
            check(r[0] == 8192 && r[1] == 4096, [NSString stringWithFormat:@"%@: %llu %llu", name, (unsigned long long)r[0], (unsigned long long)r[1]]);
        }
        printf("NVGMETAL_RENDER %s %d/%d\n", failed ? "FAIL" : "PASS", checks - failed, checks);
        return failed ? 1 : 0;
    }
}
