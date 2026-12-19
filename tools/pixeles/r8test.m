// Compilar y correr (con el cerrojo de la GPU): xcrun clang -fobjc-arc -O1 -Wall -Werror -framework Metal -framework Foundation tools/pixeles/r8test.m -o build/r8test && build/r8test
// r8test: un render pass 1280x720 con los 7 adjuntos del G-buffer de NMS (RG11B10F, R8, RG11B10F, R8, RG11B10F, R16F,
// D32S8), Private, RenderTarget|ShaderRead; un fragment escribe una constante por adjunto. Variantes: texturas sueltas y
// en un MTLHeap; lecturas: (a) blit a textura Shared + getBytes, (b) blit a buffer Shared. Dice qué adjunto sale exacto.
#import <Metal/Metal.h>
#include <stdio.h>
#include <math.h>
enum { W = 1280, H = 720, NC = 6 };
static const MTLPixelFormat F[NC] = { MTLPixelFormatRG11B10Float, MTLPixelFormatR8Unorm, MTLPixelFormatRG11B10Float,
                                      MTLPixelFormatR8Unorm, MTLPixelFormatRG11B10Float, MTLPixelFormatR16Float };
static const char *FN[NC] = { "RG11B10F", "R8", "RG11B10F", "R8", "RG11B10F", "R16F" };
static float want(int i, int x, int y) { float g = ((x * 3 + y * 7) & 255) / 255.0f;
    switch (i) { case 0: return g * 0.5f + 0.25f; case 1: return g; case 2: return 1.0f - g * 0.5f; case 3: return 1.0f - g; case 4: return g; default: return g * 0.5f + 0.25f; } }
static int bpp(MTLPixelFormat f) { return f == MTLPixelFormatR8Unorm ? 1 : f == MTLPixelFormatR16Float ? 2 : 4; }
static float half2f(uint16_t h) { int e = (h >> 10) & 31, m = h & 1023; float v = e ? ldexpf(1024 + m, e - 25) : ldexpf(m, -24); return (h & 0x8000) ? -v : v; }
static float uf11(uint32_t x) { int e = (x >> 6) & 31, m = x & 63; return e ? ldexpf(64 + m, e - 21) : ldexpf(m, -20); }
static float uf10(uint32_t x) { int e = (x >> 5) & 31, m = x & 31; return e ? ldexpf(32 + m, e - 20) : ldexpf(m, -19); }
static float texel_r(MTLPixelFormat f, const uint8_t *p) {
    if (f == MTLPixelFormatR8Unorm) return p[0] / 255.0f;
    if (f == MTLPixelFormatR16Float) return half2f(*(const uint16_t *)p);
    uint32_t w = *(const uint32_t *)p; (void)uf10; return uf11(w & 0x7ff);
}
static void check(const char *tag, int i, const uint8_t *b, size_t row) {
    MTLPixelFormat f = F[i]; int n = bpp(f), bad = 0; float first = -1;
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
        float v = texel_r(f, b + y * row + x * n);
        if (fabsf(v - want(i, x, y)) > 0.02f * (want(i, x, y) + 0.05f) + 0.003f) { if (!bad) first = v; bad++; }
    }
    printf("%-14s t%d %-8s pattern: %s", tag, i, FN[i], bad ? "WRONG" : "EXACT");
    if (bad) printf(" (%d of %d texels, first %.4f)", bad, W * H, first);
    printf("\n");
}
int main(void) { @autoreleasepool {
    id<MTLDevice> dev = MTLCreateSystemDefaultDevice();
    printf("device %s\n", dev.name.UTF8String);
    NSString *src = @"#include <metal_stdlib>\nusing namespace metal;\n"
        "struct O { float4 c0 [[color(0)]]; float c1 [[color(1)]]; float4 c2 [[color(2)]]; float c3 [[color(3)]]; float4 c4 [[color(4)]]; float c5 [[color(5)]]; };\n"
        "vertex float4 vs(uint v [[vertex_id]]) { float2 p = float2((v << 1) & 2, v & 2); return float4(p * 2 - 1, 0.5, 1); }\n"
        "fragment O fs(float4 p [[position]]) { uint x = uint(p.x), y = uint(p.y); float g = float((x * 3 + y * 7) & 255) / 255.0;\n"
        "  O o; o.c0 = float4(g * 0.5 + 0.25); o.c1 = g; o.c2 = float4(1.0 - g * 0.5); o.c3 = 1.0 - g; o.c4 = float4(g); o.c5 = g * 0.5 + 0.25; return o; }\n";
    NSError *e = nil;
    id<MTLLibrary> lib = [dev newLibraryWithSource:src options:nil error:&e];
    if (!lib) { printf("library: %s\n", e.description.UTF8String); return 1; }
    MTLRenderPipelineDescriptor *pd = [MTLRenderPipelineDescriptor new];
    pd.vertexFunction = [lib newFunctionWithName:@"vs"]; pd.fragmentFunction = [lib newFunctionWithName:@"fs"];
    for (int i = 0; i < NC; i++) pd.colorAttachments[i].pixelFormat = F[i];
    pd.depthAttachmentPixelFormat = pd.stencilAttachmentPixelFormat = MTLPixelFormatDepth32Float_Stencil8;
    id<MTLRenderPipelineState> ps = [dev newRenderPipelineStateWithDescriptor:pd error:&e];
    if (!ps) { printf("pipeline: %s\n", e.description.UTF8String); return 1; }
    id<MTLCommandQueue> q = [dev newCommandQueue];
    for (int heapv = 0; heapv < 2; heapv++) {
        id<MTLHeap> heap = nil;
        MTLTextureDescriptor *td[NC + 1];
        for (int i = 0; i <= NC; i++) {
            td[i] = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:i < NC ? F[i] : MTLPixelFormatDepth32Float_Stencil8 width:W height:H mipmapped:NO];
            td[i].storageMode = MTLStorageModePrivate; td[i].usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
        }
        if (heapv) {
            MTLHeapDescriptor *hd = [MTLHeapDescriptor new]; hd.storageMode = MTLStorageModePrivate; NSUInteger sz = 0;
            for (int i = 0; i <= NC; i++) { MTLSizeAndAlign sa = [dev heapTextureSizeAndAlignWithDescriptor:td[i]]; sz += (sa.size + sa.align - 1) / sa.align * sa.align + sa.align; }
            hd.size = sz; heap = [dev newHeapWithDescriptor:hd];
            if (!heap) { printf("no heap\n"); continue; }
        }
        id<MTLTexture> t[NC + 1];
        for (int i = 0; i <= NC; i++) t[i] = heap ? [heap newTextureWithDescriptor:td[i]] : [dev newTextureWithDescriptor:td[i]];
        MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
        for (int i = 0; i < NC; i++) { rp.colorAttachments[i].texture = t[i]; rp.colorAttachments[i].loadAction = MTLLoadActionClear;
            rp.colorAttachments[i].clearColor = MTLClearColorMake(0, 0, 0, 0); rp.colorAttachments[i].storeAction = MTLStoreActionStore; }
        rp.depthAttachment.texture = t[NC]; rp.depthAttachment.clearDepth = 1; rp.depthAttachment.storeAction = MTLStoreActionStore;
        rp.stencilAttachment.texture = t[NC]; rp.stencilAttachment.storeAction = MTLStoreActionStore;
        id<MTLCommandBuffer> cb = [q commandBuffer];
        id<MTLRenderCommandEncoder> re = [cb renderCommandEncoderWithDescriptor:rp];
        [re setRenderPipelineState:ps]; [re drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3]; [re endEncoding];
        id<MTLTexture> sh[NC]; id<MTLBuffer> bf[NC];
        id<MTLBlitCommandEncoder> bl = [cb blitCommandEncoder];
        for (int i = 0; i < NC; i++) {
            MTLTextureDescriptor *d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:F[i] width:W height:H mipmapped:NO];
            d.storageMode = MTLStorageModeShared; sh[i] = [dev newTextureWithDescriptor:d];
            [bl copyFromTexture:t[i] toTexture:sh[i]];
            bf[i] = [dev newBufferWithLength:(NSUInteger)W * H * bpp(F[i]) options:MTLResourceStorageModeShared];
            [bl copyFromTexture:t[i] sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(W, H, 1)
                       toBuffer:bf[i] destinationOffset:0 destinationBytesPerRow:(NSUInteger)W * bpp(F[i]) destinationBytesPerImage:(NSUInteger)W * H * bpp(F[i])];
        }
        [bl endEncoding]; [cb commit]; [cb waitUntilCompleted];
        printf("== %s: cb status %ld %s\n", heapv ? "heap" : "sueltas", (long)cb.status, cb.error ? cb.error.description.UTF8String : "");
        for (int i = 0; i < NC; i++) {
            size_t row = (size_t)W * bpp(F[i]); NSMutableData *m = [NSMutableData dataWithLength:row * H];
            [sh[i] getBytes:m.mutableBytes bytesPerRow:row fromRegion:MTLRegionMake2D(0, 0, W, H) mipmapLevel:0];
            check(heapv ? "heap/getBytes" : "suelta/getBytes", i, m.bytes, row);
            check(heapv ? "heap/buffer" : "suelta/buffer", i, bf[i].contents, row);
        }
    }
    return 0;
} }
