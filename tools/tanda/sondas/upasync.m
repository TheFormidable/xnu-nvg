#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <IOKit/IOKitLib.h>
#include <mach/mach_time.h>
// M28: replaceRegion sin espera. Cada subida debe verse en los command buffers enviados después, y en getBytes,
// aunque las ranuras de subida se reutilicen (64 subidas > 4 ranuras). Mide también lo que tarda replaceRegion.
static void fill(uint8_t *p, size_t n, unsigned k) { for (size_t i = 0; i < n; i++) p[i] = (uint8_t)(i * 31 + k * 97 + (i >> 8)); }
int main(int c, char **v) { @autoreleasepool {
 NSBundle *b = [NSBundle bundleWithPath:@(v[1])]; [b load];
 io_service_t s = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("NVGAccelerator"));
 id<MTLDevice> d = [[b.principalClass alloc] performSelector:@selector(initWithAcceleratorPort:) withObject:(__bridge id)(void *)(uintptr_t)s];
 if (!d) { printf("UPASYNC FAIL device nil\n"); return 1; }
 const NSUInteger W = 256, H = 256, R = W * 4, N = R * H, K = 64; int bad = 0;
 MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:W height:H mipmapped:NO];
 td.storageMode = MTLStorageModeManaged; td.usage = MTLTextureUsageShaderRead;
 id<MTLTexture> t = [d newTextureWithDescriptor:td];
 id<MTLBuffer> out = [d newBufferWithLength:N * K options:MTLResourceStorageModeShared];
 id<MTLCommandQueue> q = [d newCommandQueue];
 if (!t || !out || !q) { printf("UPASYNC FAIL texture/buffer/queue nil\n"); return 1; }
 uint8_t *src = malloc(N), *exp = malloc(N);
 // 1) subida -> copia en GPU enviada después, sin esperar entre medias
 id<MTLCommandBuffer> last = nil;
 for (unsigned k = 0; k < K; k++) {
  fill(src, N, k);
  [t replaceRegion:MTLRegionMake2D(0, 0, W, H) mipmapLevel:0 withBytes:src bytesPerRow:R];
  memset(src, 0xEE, N);   // la app reutiliza su memoria en cuanto vuelve replaceRegion
  id<MTLCommandBuffer> cb = [q commandBuffer]; id<MTLBlitCommandEncoder> be = [cb blitCommandEncoder];
  [be copyFromTexture:t sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(W, H, 1)
             toBuffer:out destinationOffset:k * N destinationBytesPerRow:R destinationBytesPerImage:N];
  [be endEncoding]; [cb commit]; last = cb;
 }
 [last waitUntilCompleted];
 unsigned wrong = 0;
 for (unsigned k = 0; k < K; k++) { fill(exp, N, k); if (memcmp((uint8_t *)out.contents + k * N, exp, N)) wrong++; }
 printf("orden subida->GPU (%u subidas): %s (%u mal)%s\n", (unsigned)K, wrong ? "FAIL" : "PASS", wrong,
        last.error ? last.error.localizedDescription.UTF8String : ""); bad |= wrong || last.error;
 // 2) subida -> getBytes inmediato
 fill(src, N, 200); [t replaceRegion:MTLRegionMake2D(0, 0, W, H) mipmapLevel:0 withBytes:src bytesPerRow:R];
 fill(exp, N, 200); memset(src, 0, N);
 [t getBytes:src bytesPerRow:R fromRegion:MTLRegionMake2D(0, 0, W, H) mipmapLevel:0];
 int gb = !memcmp(src, exp, N); printf("subida->getBytes: %s\n", gb ? "PASS" : "FAIL"); bad |= !gb;
 // 3) subregión con filas de la app más anchas (bytesPerRow 1536) y luego getBytes
 const NSUInteger SW = 100, SH = 50, SR = 1536; uint8_t *sub = malloc(SR * SH); fill(sub, SR * SH, 7);
 [t replaceRegion:MTLRegionMake2D(30, 40, SW, SH) mipmapLevel:0 withBytes:sub bytesPerRow:SR];
 uint8_t *rb = malloc(SW * 4 * SH); [t getBytes:rb bytesPerRow:SW * 4 fromRegion:MTLRegionMake2D(30, 40, SW, SH) mipmapLevel:0];
 int sr = 1; for (NSUInteger y = 0; y < SH; y++) if (memcmp(rb + y * SW * 4, sub + y * SR, SW * 4)) sr = 0;
 printf("subregión con filas anchas: %s\n", sr ? "PASS" : "FAIL"); bad |= !sr;
 // 4) tiempo por replaceRegion de 256 KiB (sin GPU entre medias)
 mach_timebase_info_data_t tb; mach_timebase_info(&tb);
 uint64_t t0 = mach_absolute_time();
 for (unsigned k = 0; k < 200; k++) [t replaceRegion:MTLRegionMake2D(0, 0, W, H) mipmapLevel:0 withBytes:exp bytesPerRow:R];
 double us = (double)(mach_absolute_time() - t0) * tb.numer / tb.denom / 1000.0 / 200;
 [t getBytes:src bytesPerRow:R fromRegion:MTLRegionMake2D(0, 0, W, H) mipmapLevel:0];
 int fin = !memcmp(src, exp, N);
 printf("replaceRegion 256 KiB: %.1f us de media; contenido final %s\n", us, fin ? "PASS" : "FAIL"); bad |= !fin;
 printf(bad ? "UPASYNC FAIL\n" : "UPASYNC PASS\n");
 return bad;
}}
