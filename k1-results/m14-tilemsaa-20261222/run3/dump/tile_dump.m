/* Tile shading: a tile function inverts the colour a pass cleared, then adds the value of a tile buffer; the result must
 * come back through the attachment (BGRA8 with and without ShaderWrite, and BGRA8 sRGB, each a different path).
 * clang -fobjc-arc -framework Metal -framework Foundation -framework IOKit nvgmetal_tile.m
 * run: ./nvgmetal_tile NVGMetal.bundle   (the bundle as in nvgmetal_rt) */
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <IOKit/IOKitLib.h>
#include <stdlib.h>

static NSString *const SRC = @"#include <metal_stdlib>\nusing namespace metal;\n"
    "struct P { half4 c [[color(0)]]; };\n"
    "kernel void tile_inv(imageblock<P, imageblock_layout_implicit> ib, ushort2 tid [[thread_position_in_threadgroup]],\n"
    "                     constant float &add [[buffer(0)]])\n"
    "{ P p = ib.read(tid); p.c = half4(1.0h - p.c.r + half(add), 1.0h - p.c.g, 1.0h - p.c.b, 1.0h); ib.write(p, tid); }\n";

static NSString *const SRC_MS = @"#include <metal_stdlib>\nusing namespace metal;\n"
    "struct P { half4 c [[color(0)]]; };\n"
    "kernel void tile_inv(imageblock<P, imageblock_layout_implicit> ib, ushort2 tid [[thread_position_in_threadgroup]],\n"
    "                     constant float &add [[buffer(0)]])\n"
    "{ for (ushort s = 0; s < ib.get_num_samples(); s++) { P p = ib.read(tid, s, imageblock_data_rate::sample);\n"
    "  p.c = half4(half(s) * 0.125h + half(add), 1.0h - p.c.g, 1.0h - p.c.b, 1.0h); ib.write(p, tid, s, imageblock_data_rate::sample); } }\n"
    "kernel void read_ms(texture2d_ms<half> t [[texture(0)]], device uchar4 *o [[buffer(0)]], uint2 g [[thread_position_in_grid]])\n"
    "{ for (uint s = 0; s < t.get_num_samples(); s++) o[(g.y * t.get_width() + g.x) * t.get_num_samples() + s] = uchar4(round(t.read(g, s) * 255.0h)); }\n";

enum { W = 100, H = 70 };   /* not a multiple of the tile */

int main(int argc, char **argv)
{
    @autoreleasepool {
        if (argc < 2) { printf("usage: nvgmetal_tile NVGMetal.bundle\n"); return 2; }
        NSBundle *bundle = [NSBundle bundleWithPath:@(argv[1])];
        NSError *err = nil;
        if (![bundle loadAndReturnError:&err]) { printf("bundle: %s\n", err.description.UTF8String); return 2; }
        io_service_t svc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("NVGAccelerator"));
        if (!svc) { printf("no NVGAccelerator service\n"); return 2; }
        id<MTLDevice> dev = [[bundle.principalClass alloc] performSelector:@selector(initWithAcceleratorPort:)
                                                                withObject:(__bridge id)(void *)(uintptr_t)svc];
        IOObjectRelease(svc);
        if (!dev) { printf("no device\n"); return 2; }
        id<MTLCommandQueue> q = [dev newCommandQueue];
        id<MTLLibrary> lib = [dev newLibraryWithSource:SRC options:nil error:&err];
        if (!lib) { printf("library: %s\n", err.description.UTF8String); return 1; }
        id<MTLBuffer> back = [dev newBufferWithLength:W * H * 4 options:0];
        const struct { const char *name; MTLPixelFormat f; MTLTextureUsage u; } cases[] = {
            { "bgra8 twin", MTLPixelFormatBGRA8Unorm, MTLTextureUsageRenderTarget },
            { "bgra8 direct", MTLPixelFormatBGRA8Unorm, MTLTextureUsageRenderTarget | MTLTextureUsageShaderWrite },
            { "srgb", MTLPixelFormatBGRA8Unorm_sRGB, MTLTextureUsageRenderTarget },
            { "bgra8 4x", MTLPixelFormatBGRA8Unorm, MTLTextureUsageRenderTarget },
            { "bgra8 8x", MTLPixelFormatBGRA8Unorm, MTLTextureUsageRenderTarget },
        };
        int bad = 0;
        for (int k = 0; k < 5; k++) {
            const int ms = k >= 3, n = k == 4 ? 8 : 4;
            if (ms && !(lib = [dev newLibraryWithSource:SRC_MS options:nil error:&err])) { printf("msaa library: %s\n", err.description.UTF8String); return 1; }
            MTLTileRenderPipelineDescriptor *pd = [MTLTileRenderPipelineDescriptor new];
            pd.tileFunction = [lib newFunctionWithName:@"tile_inv"];
            pd.colorAttachments[0].pixelFormat = cases[k].f;
            if (ms) pd.rasterSampleCount = n;
            id<MTLRenderPipelineState> ps = [dev newRenderPipelineStateWithTileDescriptor:pd options:0 reflection:nil error:&err];
            if (!ps) { printf("%s: pipeline: %s\n", cases[k].name, err.localizedDescription.UTF8String); return 1; }
            MTLTextureDescriptor *d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:cases[k].f width:W height:H mipmapped:NO];
            d.usage = cases[k].u; d.storageMode = MTLStorageModePrivate;
            id<MTLTexture> t = [dev newTextureWithDescriptor:d], multi = nil;
            if (ms) { d.textureType = MTLTextureType2DMultisample; d.sampleCount = n; d.usage |= MTLTextureUsageShaderRead; multi = [dev newTextureWithDescriptor:d]; }
            MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor new];
            rp.colorAttachments[0].texture = multi ?: t;
            if (ms) rp.colorAttachments[0].resolveTexture = t;
            rp.colorAttachments[0].loadAction = MTLLoadActionClear;
            rp.colorAttachments[0].storeAction = ms ? (getenv("KEEP") ? MTLStoreActionStoreAndMultisampleResolve : MTLStoreActionMultisampleResolve) : MTLStoreActionStore;
            rp.colorAttachments[0].clearColor = MTLClearColorMake(0.25, 0.5, 0.75, 1);
            id<MTLCommandBuffer> cb = [q commandBuffer];
            id<MTLRenderCommandEncoder> e = [cb renderCommandEncoderWithDescriptor:rp];
            const float add = 0.125f;
            [e setRenderPipelineState:ps];
            [e setTileBytes:&add length:sizeof add atIndex:0];
            [e dispatchThreadsPerTile:MTLSizeMake(e.tileWidth, e.tileHeight, 1)];
            [e endEncoding];
            id<MTLBlitCommandEncoder> bl = [cb blitCommandEncoder];
            [bl copyFromTexture:t sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(W, H, 1)
                       toBuffer:back destinationOffset:0 destinationBytesPerRow:W * 4 destinationBytesPerImage:W * H * 4];
            [bl endEncoding];
            id<MTLBuffer> sm = nil;
            if (ms) {
                id<MTLComputePipelineState> rd = [dev newComputePipelineStateWithFunction:[lib newFunctionWithName:@"read_ms"] error:&err];
                if (!rd) { printf("read_ms: %s\n", err.localizedDescription.UTF8String); return 1; }
                sm = [dev newBufferWithLength:W * H * n * 4 options:0];
                id<MTLComputeCommandEncoder> ce = [cb computeCommandEncoder];
                [ce setComputePipelineState:rd]; [ce setTexture:multi atIndex:0]; [ce setBuffer:sm offset:0 atIndex:0];
                [ce dispatchThreads:MTLSizeMake(W, H, 1) threadsPerThreadgroup:MTLSizeMake(8, 8, 1)];
                [ce endEncoding];
            }
            [cb commit]; [cb waitUntilCompleted];
            /* linear values: r = 0.875, g = 0.5, b = 0.25; the sRGB target stores them encoded */
            const int srgb = cases[k].f == MTLPixelFormatBGRA8Unorm_sRGB;
            /* several samples: red = s / 8 + 0.125, so the resolve averages it */
            const int want[3] = { srgb ? 137 : 64, srgb ? 188 : 128, srgb ? 240 : ms ? (n == 8 ? 143 : 80) : 223 };   /* b, g, r */
            const uint8_t *p = back.contents;
            int wrong = 0;
            for (int i = 0; i < W * H; i++)
                for (int c = 0; c < 3; c++)
                    if (abs((int)p[i * 4 + c] - want[c]) > 2) { wrong++; break; }
            if (ms) {   /* sample by sample, with the hardware's numbering (read_ms swaps nothing: rgba) */
                const uint8_t *q4 = sm.contents;
                for (int i = 0; i < W * H * n; i++)
                    if (abs((int)q4[i * 4] - (int)(((i % n) * 0.125 + 0.125) * 255 + 0.5)) > 2) { wrong++; break; }
                { int bads[8] = {0}; for (int i = 0; i < W * H * n; i++) if (abs((int)q4[i * 4] - (int)(((i % n) * 0.125 + 0.125) * 255 + 0.5)) > 2) bads[i % n]++;
                  const int px[3] = { 0, 35 * W + 50, W * H - 1 };
                  for (int j = 0; j < 3; j++) { printf("  pixel %d:", px[j]); for (int t = 0; t < n; t++) { const uint8_t *v = q4 + (px[j] * n + t) * 4; printf(" s%d=%u,%u,%u,%u", t, v[0], v[1], v[2], v[3]); } printf("\n"); }
                  printf("  wrong per sample index (of %d pixels):", W * H); for (int t = 0; t < n; t++) printf(" s%d=%d", t, bads[t]); printf("  want red s*32+32\n"); }
            }
            printf("%s: %s %d/%d wrong, first pixel %u %u %u, status %ld %s\n", cases[k].name, wrong ? "FAIL" : "PASS", wrong, W * H,
                   p[0], p[1], p[2], (long)cb.status, cb.error.localizedDescription.UTF8String ?: "");
            bad += wrong || cb.status != MTLCommandBufferStatusCompleted;
        }
        printf("NVGMETAL_TILE %s\n", bad ? "FAIL" : "PASS");
        return bad != 0;
    }
}
