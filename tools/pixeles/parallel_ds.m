// SPDX-License-Identifier: GPL-3.0-only
// Compilar y correr (con el cerrojo de la GPU):
//   xcrun clang -fobjc-arc -O1 -Wall -Werror -framework Metal -framework Foundation tools/pixeles/parallel_ds.m -o build/parallel_ds && build/parallel_ds
// parallel_ds: el estado de profundidad no se pierde entre los sub-encoders de un parallel render encoder. Un pase
// 64x64 (RGBA8 + Depth32Float, Clear 1.0) y dos sub-encoders con el MISMO pipeline y el MISMO MTLDepthStencilState
// (Less, con escritura): el 1.º dibuja un quad rojo a z=0.2 y el 2.º, después, uno verde a z=0.8. Con la prueba de
// profundidad el centro sale rojo; si el 2.º sub-encoder la perdió (se saltó un set repetido), sale verde.
// Variantes: "parallel" (el 2.º sub-encoder pone otra vez el mismo pipeline y estado, como las apps), "parallel-set2"
// (control: el 2.º pone antes otro estado, Always, y luego el mismo) y "normal" (un render encoder, referencia). Salida: una línea por variante y PARALLEL_DS PASS/FAIL.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include <simd/simd.h>

static NSString *const kSrc =
    @"#include <metal_stdlib>\nusing namespace metal;\n"
     "struct V { float4 p [[position]]; };\n"
     "vertex V vq(uint vid [[vertex_id]], constant float &z [[buffer(0)]]) {\n"
     "  float2 c[6] = { {-0.5,-0.5}, {0.5,-0.5}, {-0.5,0.5}, {0.5,-0.5}, {0.5,0.5}, {-0.5,0.5} };\n"
     "  V o; o.p = float4(c[vid], z, 1.0); return o; }\n"
     "fragment float4 fq(constant float4 &col [[buffer(0)]]) { return col; }\n";

static void draw(id<MTLRenderCommandEncoder> e, id<MTLRenderPipelineState> p, id<MTLDepthStencilState> ds, float z,
                 vector_float4 col, BOOL set)
{
    if (set) { [e setRenderPipelineState:p]; [e setDepthStencilState:ds]; }
    [e setVertexBytes:&z length:sizeof z atIndex:0];
    [e setFragmentBytes:&col length:sizeof col atIndex:0];
    [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6];
}

int main(void)
{
    @autoreleasepool {
        id<MTLDevice> dev = MTLCreateSystemDefaultDevice();
        if (!dev) { printf("PARALLEL_DS SKIP no device\n"); return 2; }
        NSError *err = nil;
        id<MTLLibrary> lib = [dev newLibraryWithSource:kSrc options:nil error:&err];
        if (!lib) { printf("PARALLEL_DS FAIL library: %s\n", err.localizedDescription.UTF8String); return 1; }
        MTLRenderPipelineDescriptor *pd = [MTLRenderPipelineDescriptor new];
        pd.vertexFunction = [lib newFunctionWithName:@"vq"];
        pd.fragmentFunction = [lib newFunctionWithName:@"fq"];
        pd.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA8Unorm;
        pd.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float;
        id<MTLRenderPipelineState> p = [dev newRenderPipelineStateWithDescriptor:pd error:&err];
        if (!p) { printf("PARALLEL_DS FAIL pipeline: %s\n", err.localizedDescription.UTF8String); return 1; }
        MTLDepthStencilDescriptor *dd = [MTLDepthStencilDescriptor new];
        dd.depthCompareFunction = MTLCompareFunctionLess;
        dd.depthWriteEnabled = YES;
        id<MTLDepthStencilState> ds = [dev newDepthStencilStateWithDescriptor:dd];
        MTLDepthStencilDescriptor *da = [MTLDepthStencilDescriptor new];
        id<MTLDepthStencilState> dsAlways = [dev newDepthStencilStateWithDescriptor:da];
        id<MTLCommandQueue> q = [dev newCommandQueue];
        const NSUInteger W = 64;
        vector_float4 red = {1, 0, 0, 1}, green = {0, 1, 0, 1};
        int fails = 0;
        for (int v = 0; v < 3; v++) {
            const char *name = v == 0 ? "parallel" : v == 1 ? "parallel-set2" : "normal";
            MTLTextureDescriptor *cd = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                                                                          width:W height:W mipmapped:NO];
            cd.usage = MTLTextureUsageRenderTarget;
            cd.storageMode = MTLStorageModePrivate;
            id<MTLTexture> ct = [dev newTextureWithDescriptor:cd];
            MTLTextureDescriptor *zd = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatDepth32Float
                                                                                          width:W height:W mipmapped:NO];
            zd.usage = MTLTextureUsageRenderTarget;
            zd.storageMode = MTLStorageModePrivate;
            id<MTLTexture> zt = [dev newTextureWithDescriptor:zd];
            MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
            rp.colorAttachments[0].texture = ct;
            rp.colorAttachments[0].loadAction = MTLLoadActionClear;
            rp.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 1, 1);
            rp.colorAttachments[0].storeAction = MTLStoreActionStore;
            rp.depthAttachment.texture = zt;
            rp.depthAttachment.loadAction = MTLLoadActionClear;
            rp.depthAttachment.clearDepth = 1.0;
            rp.depthAttachment.storeAction = MTLStoreActionDontCare;
            id<MTLBuffer> out = [dev newBufferWithLength:W * W * 4 options:MTLResourceStorageModeShared];
            id<MTLCommandBuffer> cb = [q commandBuffer];
            if (v < 2) {
                id<MTLParallelRenderCommandEncoder> pe = [cb parallelRenderCommandEncoderWithDescriptor:rp];
                id<MTLRenderCommandEncoder> e1 = [pe renderCommandEncoder];
                id<MTLRenderCommandEncoder> e2 = [pe renderCommandEncoder];
                draw(e1, p, ds, 0.2f, red, YES);
                [e1 endEncoding];
                if (v == 1) [e2 setDepthStencilState:dsAlways];   /* control: a different state first, then the same one */
                draw(e2, p, ds, 0.8f, green, YES);   /* the same pipeline and state set again, as apps do */
                [e2 endEncoding];
                [pe endEncoding];
            } else {
                id<MTLRenderCommandEncoder> e = [cb renderCommandEncoderWithDescriptor:rp];
                draw(e, p, ds, 0.2f, red, YES);
                draw(e, p, ds, 0.8f, green, YES);
                [e endEncoding];
            }
            id<MTLBlitCommandEncoder> b = [cb blitCommandEncoder];
            [b copyFromTexture:ct sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0)
                    sourceSize:MTLSizeMake(W, W, 1) toBuffer:out destinationOffset:0 destinationBytesPerRow:W * 4
                    destinationBytesPerImage:W * W * 4];
            [b endEncoding];
            [cb commit];
            [cb waitUntilCompleted];
            if (cb.error) { printf("%s: command buffer error %s\n", name, cb.error.localizedDescription.UTF8String); fails++; continue; }
            const uint8_t *px = (const uint8_t *)out.contents + (W / 2 * W + W / 2) * 4;
            const char *got = px[0] > 200 && px[1] < 50 ? "ROJO" : px[1] > 200 && px[0] < 50 ? "VERDE" : "OTRO";
            BOOL ok = px[0] > 200 && px[1] < 50;
            printf("%s: centro %u,%u,%u,%u = %s (esperado ROJO) %s\n", name, px[0], px[1], px[2], px[3], got, ok ? "ok" : "FALLO");
            fails += !ok;
        }
        printf("PARALLEL_DS %s\n", fails ? "FAIL" : "PASS");
        return fails ? 1 : 0;
    }
}
