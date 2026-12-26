// SPDX-License-Identifier: GPL-3.0-only
// Compilar y correr (con el cerrojo de la GPU):
//   xcrun clang -fobjc-arc -O1 -Wall -Werror -framework Metal -framework Foundation tools/pixeles/ab_ring.m -o build/ab_ring && build/ab_ring
// ab_ring: constantes por cuadro en un anillo de 3 MTLBuffer Shared, alcanzadas por un argument buffer, con 3 cuadros en
// vuelo (semáforo + completed handler), como el PerFrameUniforms de No Man's Sky (1648 B; la reproyección de lo lejano lee
// gPrevViewProjectionMat4 en +256 y gInverseViewProjectionMat4 en +320). Si la GPU leyera el contenido de otro cuadro
// (señal de fin adelantada, copia hecha antes de tiempo o un argument buffer leído tarde), lo lejano bailaría al girar.
// Cada cuadro: la CPU escribe el número de cuadro en +256 y en +320 del PerFrame de su ranura; un pase pesado retrasa la
// GPU para que la CPU vaya por delante; un fragment lee los dos campos a través del argument buffer y los escribe en una
// RG32Uint 1x1 que se copia al buffer de lectura de la ranura; el completed handler lo comprueba.
// Modos: "t2" (argument buffer por ranura, gpuAddress escrito a mano), "t2-uno" (un argument buffer con las 3 ranuras,
// setFragmentBuffer con offset de ranura), "enc" (MTLArgumentEncoder). Salida: una línea por modo y AB_RING PASS/FAIL.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include <stdatomic.h>

static NSString *const kSrc =
    @"#include <metal_stdlib>\nusing namespace metal;\n"
     "struct V { float4 p [[position]]; };\n"
     "vertex V vq(uint vid [[vertex_id]]) {\n"
     "  float2 c[6] = { {-1,-1}, {1,-1}, {-1,1}, {1,-1}, {1,1}, {-1,1} };\n"
     "  V o; o.p = float4(c[vid], 0.5, 1.0); return o; }\n"
     "struct PF { uint pad0[64]; uint a; uint pad1[15]; uint b; uint pad2[331]; };\n"
     "struct AB { constant PF *pf [[id(0)]]; };\n"
     "fragment uint2 fr(constant AB &ab [[buffer(1)]]) { return uint2(ab.pf->a, ab.pf->b); }\n"
     "fragment float4 heavy(V in [[stage_in]], constant uint &n [[buffer(0)]]) {\n"
     "  float x = in.p.x * 0.001 + in.p.y * 0.002;\n"
     "  for (uint i = 0; i < n; i++) x = sin(x * 1.0001 + 0.37);\n"
     "  return float4(x, x, x, 1); }\n";

enum { SLOTS = 3, FRAMES = 600, PF_LEN = 1648, OFF_A = 256, OFF_B = 320 };
static _Atomic int bad, cberr;
static _Atomic uint32_t first_bad, first_a, first_b;

int main(void)
{
    @autoreleasepool {
        id<MTLDevice> dev = MTLCreateSystemDefaultDevice();
        if (!dev) { printf("AB_RING SKIP no device\n"); return 2; }
        NSError *err = nil;
        id<MTLLibrary> lib = [dev newLibraryWithSource:kSrc options:nil error:&err];
        if (!lib) { printf("AB_RING FAIL library: %s\n", err.localizedDescription.UTF8String); return 1; }
        id<MTLFunction> ffr = [lib newFunctionWithName:@"fr"];
        MTLRenderPipelineDescriptor *pd = [MTLRenderPipelineDescriptor new];
        pd.vertexFunction = [lib newFunctionWithName:@"vq"];
        pd.fragmentFunction = ffr;
        pd.colorAttachments[0].pixelFormat = MTLPixelFormatRG32Uint;
        id<MTLRenderPipelineState> pr = [dev newRenderPipelineStateWithDescriptor:pd error:&err];
        MTLRenderPipelineDescriptor *hd = [MTLRenderPipelineDescriptor new];
        hd.vertexFunction = [lib newFunctionWithName:@"vq"];
        hd.fragmentFunction = [lib newFunctionWithName:@"heavy"];
        hd.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA8Unorm;
        id<MTLRenderPipelineState> ph = [dev newRenderPipelineStateWithDescriptor:hd error:&err];
        if (!pr || !ph) { printf("AB_RING FAIL pipeline: %s\n", err.localizedDescription.UTF8String); return 1; }

        MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRG32Uint width:1 height:1 mipmapped:NO];
        td.usage = MTLTextureUsageRenderTarget;
        td.storageMode = MTLStorageModePrivate;
        MTLTextureDescriptor *hdsc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:512 height:512 mipmapped:NO];
        hdsc.usage = MTLTextureUsageRenderTarget;
        hdsc.storageMode = MTLStorageModePrivate;
        id<MTLTexture> busy = [dev newTextureWithDescriptor:hdsc];
        id<MTLCommandQueue> q = [dev newCommandQueue];
        const char *modes[] = { "t2", "t2-uno", "enc" };
        int fails = 0;
        setvbuf(stdout, NULL, _IOLBF, 0);   /* the lines reach the log even if the probe dies */
        printf("argumentBuffersSupport: tier %d\n", (int)dev.argumentBuffersSupport + 1);
        for (int m = 0; m < 3; m++) {
            id<MTLBuffer> pf[SLOTS], rb[SLOTS], ab[SLOTS];
            id<MTLTexture> rt[SLOTS];
            id<MTLArgumentEncoder> ae = m == 2 ? [ffr newArgumentEncoderWithBufferIndex:1] : nil;
            if (m == 2 && !ae) { printf("%s: FAIL no argument encoder\n", modes[m]); fails++; continue; }
            const NSUInteger ablen = ae ? ae.encodedLength : 8;
            id<MTLBuffer> ab1 = [dev newBufferWithLength:SLOTS * 256 options:MTLResourceStorageModeShared];
            for (int s = 0; s < SLOTS; s++) {
                pf[s] = [dev newBufferWithLength:PF_LEN options:MTLResourceStorageModeShared];
                rb[s] = [dev newBufferWithLength:8 options:MTLResourceStorageModeShared];
                ab[s] = [dev newBufferWithLength:ablen < 16 ? 16 : ablen options:MTLResourceStorageModeShared];
                rt[s] = [dev newTextureWithDescriptor:td];
                memset(pf[s].contents, 0xee, PF_LEN);
            }
            dispatch_semaphore_t sem = dispatch_semaphore_create(SLOTS);
            atomic_store(&bad, 0); atomic_store(&cberr, 0);
            id<MTLCommandBuffer> last = nil;
            for (uint32_t f = 1; f <= FRAMES; f++) {
                dispatch_semaphore_wait(sem, DISPATCH_TIME_FOREVER);
                const int s = (int)(f % SLOTS);
                uint8_t *p = pf[s].contents;
                memcpy(p + OFF_A, &f, 4);
                const uint32_t fb = f | 0x80000000u;
                memcpy(p + OFF_B, &fb, 4);
                id<MTLBuffer> abuf = ab[s];
                NSUInteger aboff = 0;
                if (m == 0) {
                    const uint64_t a = pf[s].gpuAddress;
                    memcpy(ab[s].contents, &a, 8);
                } else if (m == 1) {
                    const uint64_t a = pf[s].gpuAddress;
                    memcpy((uint8_t *)ab1.contents + s * 256, &a, 8);
                    abuf = ab1; aboff = (NSUInteger)s * 256;
                } else {
                    [ae setArgumentBuffer:ab[s] offset:0];
                    [ae setBuffer:pf[s] offset:0 atIndex:0];
                }
                id<MTLCommandBuffer> cb = [q commandBuffer];
                MTLRenderPassDescriptor *rh = [MTLRenderPassDescriptor renderPassDescriptor];
                rh.colorAttachments[0].texture = busy;
                rh.colorAttachments[0].loadAction = MTLLoadActionDontCare;
                rh.colorAttachments[0].storeAction = MTLStoreActionStore;
                id<MTLRenderCommandEncoder> e = [cb renderCommandEncoderWithDescriptor:rh];
                const uint32_t n = 64 + (f * 2654435761u >> 24);   /* uneven GPU time: frames overlap differently */
                [e setRenderPipelineState:ph];
                [e setFragmentBytes:&n length:4 atIndex:0];
                [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6];
                [e endEncoding];
                MTLRenderPassDescriptor *rr = [MTLRenderPassDescriptor renderPassDescriptor];
                rr.colorAttachments[0].texture = rt[s];
                rr.colorAttachments[0].loadAction = MTLLoadActionClear;
                rr.colorAttachments[0].storeAction = MTLStoreActionStore;
                e = [cb renderCommandEncoderWithDescriptor:rr];
                [e setRenderPipelineState:pr];
                [e setFragmentBuffer:abuf offset:aboff atIndex:1];
                [e useResource:pf[s] usage:MTLResourceUsageRead stages:MTLRenderStageFragment];
                [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6];
                [e endEncoding];
                id<MTLBlitCommandEncoder> be = [cb blitCommandEncoder];
                [be copyFromTexture:rt[s] sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(1, 1, 1)
                           toBuffer:rb[s] destinationOffset:0 destinationBytesPerRow:8 destinationBytesPerImage:8];
                [be endEncoding];
                id<MTLBuffer> r = rb[s];
                [cb addCompletedHandler:^(id<MTLCommandBuffer> c) {
                    if (c.status != MTLCommandBufferStatusCompleted) atomic_fetch_add(&cberr, 1);
                    else {
                        const uint32_t *v = r.contents;
                        if (v[0] != f || v[1] != fb) {
                            if (atomic_fetch_add(&bad, 1) == 0) { first_bad = f; first_a = v[0]; first_b = v[1]; }
                        }
                    }
                    dispatch_semaphore_signal(sem);
                }];
                [cb commit];
                last = cb;
                if (f % 7 == 0) usleep(300);   /* the CPU's own uneven pace */
            }
            [last waitUntilCompleted];
            for (int s = 0; s < SLOTS; s++) dispatch_semaphore_wait(sem, dispatch_time(DISPATCH_TIME_NOW, 5 * NSEC_PER_SEC));
            /* back to its initial value: libdispatch traps (SIGILL) on a semaphore freed below the value it was made with */
            for (int s = 0; s < SLOTS; s++) dispatch_semaphore_signal(sem);
            const int nb = atomic_load(&bad), ne = atomic_load(&cberr);
            if (nb || ne) {
                printf("%s: FAIL %d of %d frames read another frame's constants, %d command buffers failed", modes[m], nb, FRAMES, ne);
                if (nb) printf(" (first: frame %u read a=%u b=%08x)", first_bad, first_a, first_b);
                printf("\n");
                fails++;
            } else
                printf("%s: ok (%d frames, each read its own constants)\n", modes[m], FRAMES);
        }
        printf("AB_RING %s\n", fails ? "FAIL" : "PASS");
        return fails ? 1 : 0;
    }
}
