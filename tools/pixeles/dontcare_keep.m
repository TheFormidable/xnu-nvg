// SPDX-License-Identifier: GPL-3.0-only
// Compilar y correr (con el cerrojo de la GPU):
//   xcrun clang -fobjc-arc -O1 -Wall -Werror -framework Metal -framework Foundation tools/pixeles/dontcare_keep.m -o build/dontcare_keep && build/dontcare_keep
// dontcare_keep: un adjunto con loadAction DontCare y storeAction DontCare que el pase no escribe conserva lo que tenía.
// En las GPU de baldosas para las que se hizo Metal no se carga ni se escribe nada, y las apps lo leen después (el 2.º
// pase de G-buffer de No Man's Sky deja así su RG16Float y otro pase lo muestrea).
// Pase 1: dibuja (0.25, 0.5) en A (RG16Float 256x256, Clear 0 y Store). Pase 2: c0 = B (RGBA8, Clear y Store) con un
// quad, y c1 = A con DontCare/DontCare y el pipeline sin escribir c1 (writeMask 0). Luego se copia A a un buffer.
// Formatos "rg16f" y "rgba8" (A RGBA8Unorm, valor 64/128/192/255). Salida: una línea por formato y DONTCARE_KEEP PASS/FAIL.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include <simd/simd.h>

static NSString *const kSrc =
    @"#include <metal_stdlib>\nusing namespace metal;\n"
     "struct V { float4 p [[position]]; };\n"
     "vertex V vq(uint vid [[vertex_id]]) {\n"
     "  float2 c[6] = { {-1,-1}, {1,-1}, {-1,1}, {1,-1}, {1,1}, {-1,1} };\n"
     "  V o; o.p = float4(c[vid], 0.5, 1.0); return o; }\n"
     "fragment float4 f1(constant float4 &col [[buffer(0)]]) { return col; }\n"
     "struct O2 { float4 c0 [[color(0)]]; float4 c1 [[color(1)]]; };\n"
     "fragment O2 f2() { O2 o; o.c0 = float4(1, 0, 0, 1); o.c1 = float4(9, 9, 9, 9); return o; }\n";

static uint16_t half_bits(float f)
{
    __fp16 h = (__fp16)f;
    uint16_t b;
    memcpy(&b, &h, 2);
    return b;
}

int main(void)
{
    @autoreleasepool {
        id<MTLDevice> dev = MTLCreateSystemDefaultDevice();
        if (!dev) { printf("DONTCARE_KEEP SKIP no device\n"); return 2; }
        NSError *err = nil;
        id<MTLLibrary> lib = [dev newLibraryWithSource:kSrc options:nil error:&err];
        if (!lib) { printf("DONTCARE_KEEP FAIL library: %s\n", err.localizedDescription.UTF8String); return 1; }
        id<MTLCommandQueue> q = [dev newCommandQueue];
        const NSUInteger W = 256;
        int fails = 0;
        for (int v = 0; v < 2; v++) {
            const MTLPixelFormat fa = v == 0 ? MTLPixelFormatRG16Float : MTLPixelFormatRGBA8Unorm;
            const NSUInteger bpp = 4;
            const vector_float4 val = v == 0 ? (vector_float4){0.25f, 0.5f, 0, 0} : (vector_float4){64 / 255.f, 128 / 255.f, 192 / 255.f, 1};
            uint32_t want;
            if (v == 0) want = (uint32_t)half_bits(0.25f) | (uint32_t)half_bits(0.5f) << 16;
            else want = 64u | 128u << 8 | 192u << 16 | 255u << 24;

            MTLRenderPipelineDescriptor *p1d = [MTLRenderPipelineDescriptor new];
            p1d.vertexFunction = [lib newFunctionWithName:@"vq"];
            p1d.fragmentFunction = [lib newFunctionWithName:@"f1"];
            p1d.colorAttachments[0].pixelFormat = fa;
            id<MTLRenderPipelineState> p1 = [dev newRenderPipelineStateWithDescriptor:p1d error:&err];
            MTLRenderPipelineDescriptor *p2d = [MTLRenderPipelineDescriptor new];
            p2d.vertexFunction = [lib newFunctionWithName:@"vq"];
            p2d.fragmentFunction = [lib newFunctionWithName:@"f2"];
            p2d.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA8Unorm;
            p2d.colorAttachments[1].pixelFormat = fa;
            p2d.colorAttachments[1].writeMask = MTLColorWriteMaskNone;
            id<MTLRenderPipelineState> p2 = [dev newRenderPipelineStateWithDescriptor:p2d error:&err];
            if (!p1 || !p2) { printf("DONTCARE_KEEP FAIL pipeline: %s\n", err.localizedDescription.UTF8String); return 1; }

            MTLTextureDescriptor *ad = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:fa width:W height:W mipmapped:NO];
            ad.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
            ad.storageMode = MTLStorageModePrivate;
            id<MTLTexture> a = [dev newTextureWithDescriptor:ad];
            MTLTextureDescriptor *bd = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                                                                          width:W height:W mipmapped:NO];
            bd.usage = MTLTextureUsageRenderTarget;
            bd.storageMode = MTLStorageModePrivate;
            id<MTLTexture> b = [dev newTextureWithDescriptor:bd];
            id<MTLBuffer> out = [dev newBufferWithLength:W * W * bpp options:MTLResourceStorageModeShared];

            id<MTLCommandBuffer> cb = [q commandBuffer];
            MTLRenderPassDescriptor *r1 = [MTLRenderPassDescriptor renderPassDescriptor];
            r1.colorAttachments[0].texture = a;
            r1.colorAttachments[0].loadAction = MTLLoadActionClear;
            r1.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 0);
            r1.colorAttachments[0].storeAction = MTLStoreActionStore;
            id<MTLRenderCommandEncoder> e = [cb renderCommandEncoderWithDescriptor:r1];
            [e setRenderPipelineState:p1];
            [e setFragmentBytes:&val length:sizeof val atIndex:0];
            [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6];
            [e endEncoding];

            MTLRenderPassDescriptor *r2 = [MTLRenderPassDescriptor renderPassDescriptor];
            r2.colorAttachments[0].texture = b;
            r2.colorAttachments[0].loadAction = MTLLoadActionClear;
            r2.colorAttachments[0].storeAction = MTLStoreActionStore;
            r2.colorAttachments[1].texture = a;
            r2.colorAttachments[1].loadAction = MTLLoadActionDontCare;
            r2.colorAttachments[1].storeAction = MTLStoreActionDontCare;
            e = [cb renderCommandEncoderWithDescriptor:r2];
            [e setRenderPipelineState:p2];
            [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6];
            [e endEncoding];

            id<MTLBlitCommandEncoder> be = [cb blitCommandEncoder];
            [be copyFromTexture:a sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(W, W, 1)
                       toBuffer:out destinationOffset:0 destinationBytesPerRow:W * bpp destinationBytesPerImage:W * W * bpp];
            [be endEncoding];
            [cb commit];
            [cb waitUntilCompleted];
            const char *name = v == 0 ? "rg16f" : "rgba8";
            if (cb.status != MTLCommandBufferStatusCompleted) {
                printf("%s: FAIL command buffer: %s\n", name, cb.error.localizedDescription.UTF8String);
                fails++;
                continue;
            }
            const uint32_t *px = out.contents;
            NSUInteger bad = 0, first = W * W;
            for (NSUInteger i = 0; i < W * W; i++)
                if (px[i] != want) { if (!bad) first = i; bad++; }
            if (bad) {
                printf("%s: FAIL %lu of %lu texels changed (first at %lu,%lu: %08x, want %08x)\n", name, (unsigned long)bad,
                       (unsigned long)(W * W), (unsigned long)(first % W), (unsigned long)(first / W), px[first], want);
                fails++;
            } else
                printf("%s: ok (kept %08x)\n", name, want);
        }
        printf("DONTCARE_KEEP %s\n", fails ? "FAIL" : "PASS");
        return fails ? 1 : 0;
    }
}
