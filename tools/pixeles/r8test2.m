// Compilar y correr (con el cerrojo de la GPU): xcrun clang -fobjc-arc -O2 -Wall -Werror -framework Metal -framework Foundation tools/pixeles/r8test2.m -o build/r8test2 && build/r8test2
// r8test2: como r8test pero más cerca del pase 061 de NMS. Seis salidas float4 en color(0..5) (en R8/R16F solo cuenta x),
// 5 pipelines distintos dibujados uno tras otro en el mismo pase, 4 cuadros seguidos con las mismas texturas, y cada
// combinación de: mezcla en los R8/R16F (off, alpha 1, alpha 0.5), writeMask (todo, solo rojo) y loadAction (Clear, Load).
// El valor esperado se calcula en CPU paso a paso. Dice, por combinación y adjunto, si sale exacto.
#import <Metal/Metal.h>
#include <stdio.h>
#include <math.h>
enum { W = 1280, H = 720, NC = 6, NP = 5, NF = 4 };
static const MTLPixelFormat F[NC] = { MTLPixelFormatRG11B10Float, MTLPixelFormatR8Unorm, MTLPixelFormatRG11B10Float,
                                      MTLPixelFormatR8Unorm, MTLPixelFormatRG11B10Float, MTLPixelFormatR16Float };
static const char *FN[NC] = { "RG11B10F", "R8", "RG11B10F", "R8", "RG11B10F", "R16F" };
static int small(int i) { return F[i] == MTLPixelFormatR8Unorm || F[i] == MTLPixelFormatR16Float; }
static float src(int i, int k, int x, int y) { float g = ((x * 3 + y * 7 + k * 13) & 255) / 255.0f;
    switch (i) { case 0: return g * 0.5f + 0.25f; case 1: return g; case 2: return 1.0f - g * 0.5f; case 3: return 1.0f - g; case 4: return g; default: return g * 0.5f + 0.25f; } }
static int bpp(MTLPixelFormat f) { return f == MTLPixelFormatR8Unorm ? 1 : f == MTLPixelFormatR16Float ? 2 : 4; }
static float half2f(uint16_t h) { int e = (h >> 10) & 31, m = h & 1023; float v = e ? ldexpf(1024 + m, e - 25) : ldexpf(m, -24); return (h & 0x8000) ? -v : v; }
static float uf11(uint32_t x) { int e = (x >> 6) & 31, m = x & 63; return e ? ldexpf(64 + m, e - 21) : ldexpf(m, -20); }
static float texel_r(MTLPixelFormat f, const uint8_t *p) {
    if (f == MTLPixelFormatR8Unorm) return p[0] / 255.0f;
    if (f == MTLPixelFormatR16Float) return half2f(*(const uint16_t *)p);
    return uf11(*(const uint32_t *)p & 0x7ff);
}
int main(void) { @autoreleasepool {
    id<MTLDevice> dev = MTLCreateSystemDefaultDevice();
    printf("device %s\n", dev.name.UTF8String);
    NSString *s = @"#include <metal_stdlib>\nusing namespace metal;\n"
        "struct O { float4 c0 [[color(0)]]; float4 c1 [[color(1)]]; float4 c2 [[color(2)]]; float4 c3 [[color(3)]]; float4 c4 [[color(4)]]; float4 c5 [[color(5)]]; };\n"
        "vertex float4 vs(uint v [[vertex_id]]) { float2 p = float2((v << 1) & 2, v & 2); return float4(p * 2 - 1, 0.5, 1); }\n"
        "constant uint K [[function_constant(0)]]; constant float A [[function_constant(1)]];\n"
        "fragment O fs(float4 p [[position]]) { uint x = uint(p.x), y = uint(p.y); float g = float((x * 3 + y * 7 + K * 13) & 255) / 255.0;\n"
        "  O o; o.c0 = float4(g * 0.5 + 0.25, 0.1, 0.2, A); o.c1 = float4(g, 0.3, 0.6, A); o.c2 = float4(1.0 - g * 0.5, 0.4, 0.1, A);\n"
        "  o.c3 = float4(1.0 - g, 0.9, 0.2, A); o.c4 = float4(g, 0.2, 0.3, A); o.c5 = float4(g * 0.5 + 0.25, 0.7, 0.8, A); return o; }\n";
    NSError *e = nil;
    id<MTLLibrary> lib = [dev newLibraryWithSource:s options:nil error:&e];
    if (!lib) { printf("library: %s\n", e.description.UTF8String); return 1; }
    id<MTLCommandQueue> q = [dev newCommandQueue];
    const float AL[3] = { 1.0f, 1.0f, 0.5f };   /* blend off, on with alpha 1, on with alpha 0.5 */
    const char *BN[3] = { "mezcla-off", "mezcla-a1", "mezcla-a0.5" };
    int bad_total = 0;
    float *exp = malloc(sizeof(float) * W * H * NC);
    for (int bm = 0; bm < 3; bm++) for (int mk = 0; mk < 2; mk++) for (int ld = 0; ld < 2; ld++) {
        id<MTLRenderPipelineState> ps[NP];
        for (int k = 0; k < NP; k++) {
            MTLFunctionConstantValues *cv = [MTLFunctionConstantValues new];
            uint32_t kk = k; float a = AL[bm];
            [cv setConstantValue:&kk type:MTLDataTypeUInt atIndex:0]; [cv setConstantValue:&a type:MTLDataTypeFloat atIndex:1];
            MTLRenderPipelineDescriptor *pd = [MTLRenderPipelineDescriptor new];
            pd.vertexFunction = [lib newFunctionWithName:@"vs"];
            pd.fragmentFunction = [lib newFunctionWithName:@"fs" constantValues:cv error:&e];
            for (int i = 0; i < NC; i++) {
                MTLRenderPipelineColorAttachmentDescriptor *c = pd.colorAttachments[i]; c.pixelFormat = F[i];
                c.writeMask = mk ? MTLColorWriteMaskRed : MTLColorWriteMaskAll;
                if (bm && small(i)) { c.blendingEnabled = YES; c.sourceRGBBlendFactor = c.sourceAlphaBlendFactor = MTLBlendFactorSourceAlpha;
                    c.destinationRGBBlendFactor = c.destinationAlphaBlendFactor = MTLBlendFactorOneMinusSourceAlpha; }
            }
            pd.depthAttachmentPixelFormat = pd.stencilAttachmentPixelFormat = MTLPixelFormatDepth32Float_Stencil8;
            ps[k] = [dev newRenderPipelineStateWithDescriptor:pd error:&e];
            if (!ps[k]) { printf("pipeline: %s\n", e.description.UTF8String); return 1; }
        }
        id<MTLTexture> t[NC + 1];
        for (int i = 0; i <= NC; i++) {
            MTLTextureDescriptor *d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:i < NC ? F[i] : MTLPixelFormatDepth32Float_Stencil8 width:W height:H mipmapped:NO];
            d.storageMode = MTLStorageModePrivate; d.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead; t[i] = [dev newTextureWithDescriptor:d];
        }
        for (size_t j = 0; j < (size_t)W * H * NC; j++) exp[j] = 0;   /* frame 0 always starts from a clear to 0 */
        for (int f = 0; f < NF; f++) {
            MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
            for (int i = 0; i < NC; i++) { rp.colorAttachments[i].texture = t[i];
                rp.colorAttachments[i].loadAction = (ld && f) ? MTLLoadActionLoad : MTLLoadActionClear;
                rp.colorAttachments[i].clearColor = MTLClearColorMake(0, 0, 0, 0); rp.colorAttachments[i].storeAction = MTLStoreActionStore; }
            rp.depthAttachment.texture = t[NC]; rp.depthAttachment.clearDepth = 1; rp.depthAttachment.storeAction = MTLStoreActionStore;
            rp.stencilAttachment.texture = t[NC]; rp.stencilAttachment.storeAction = MTLStoreActionStore;
            id<MTLCommandBuffer> cb = [q commandBuffer];
            id<MTLRenderCommandEncoder> re = [cb renderCommandEncoderWithDescriptor:rp];
            for (int k = 0; k < NP; k++) { [re setRenderPipelineState:ps[k]]; [re drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3]; }
            [re endEncoding]; [cb commit];
            if (!(ld && f)) for (size_t j = 0; j < (size_t)W * H * NC; j++) exp[j] = 0;
            for (int i = 0; i < NC; i++) for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
                float *v = &exp[((size_t)i * H + y) * W + x];
                for (int k = 0; k < NP; k++) {
                    float sv = src(i, k, x, y);
                    *v = (bm && small(i)) ? AL[bm] * sv + (1 - AL[bm]) * *v : sv;
                    if (F[i] == MTLPixelFormatR8Unorm) *v = roundf(*v * 255) / 255;
                }
            }
            [cb waitUntilCompleted];
            if (cb.status != MTLCommandBufferStatusCompleted) printf("cb status %ld\n", (long)cb.status);
        }
        id<MTLBuffer> bf[NC]; id<MTLCommandBuffer> cb = [q commandBuffer]; id<MTLBlitCommandEncoder> bl = [cb blitCommandEncoder];
        for (int i = 0; i < NC; i++) {
            bf[i] = [dev newBufferWithLength:(NSUInteger)W * H * bpp(F[i]) options:MTLResourceStorageModeShared];
            [bl copyFromTexture:t[i] sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(W, H, 1)
                       toBuffer:bf[i] destinationOffset:0 destinationBytesPerRow:(NSUInteger)W * bpp(F[i]) destinationBytesPerImage:(NSUInteger)W * H * bpp(F[i])];
        }
        [bl endEncoding]; [cb commit]; [cb waitUntilCompleted];
        printf("%-11s %-10s %-5s:", BN[bm], mk ? "mask-rojo" : "mask-todo", ld ? "Load" : "Clear");
        for (int i = 0; i < NC; i++) {
            int bad = 0; const uint8_t *b = bf[i].contents; float fv = 0, fe = 0; int fx = 0, fy = 0;
            for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
                float v = texel_r(F[i], b + ((size_t)y * W + x) * bpp(F[i])), w = exp[((size_t)i * H + y) * W + x];
                if (fabsf(v - w) > 0.03f * (w + 0.05f) + 0.006f) { if (!bad) { fv = v; fe = w; fx = x; fy = y; } bad++; }
            }
            if (bad) { printf(" t%d %s WRONG %d (%d,%d: %.3f want %.3f);", i, FN[i], bad, fx, fy, fv, fe); bad_total++; }
            else printf(" t%d ok", i);
        }
        printf("\n");
    }
    printf("RESULT %s\n", bad_total ? "WRONG" : "ALL_EXACT");
    return 0;
} }
