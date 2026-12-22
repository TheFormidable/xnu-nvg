#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <IOKit/IOKitLib.h>
#include <mach/mach_time.h>
// M27: los kernels de una biblioteca nueva se compilan en segundo plano. Dos bibliotecas nuevas (fuente única por
// ejecución, caché fría): A pide sus pipelines al momento; B espera a que termine el segundo plano. B debe tardar mucho
// menos (lo que queda es el VkPipeline, que hace el driver), y los dos deben dar el mismo resultado al ejecutarse.
static NSString *src(unsigned salt, unsigned n) {
 NSMutableString *s = [NSMutableString stringWithString:@"#include <metal_stdlib>\nusing namespace metal;\n"];
 for (unsigned i = 0; i < n; i++)
  [s appendFormat:@"kernel void k%u(device uint *o [[buffer(0)]], uint t [[thread_position_in_grid]]) { o[t] = t * %uu + %uu; }\n", i, salt + i, i];
 return s;
}
static double ms(uint64_t a, uint64_t b) { mach_timebase_info_data_t tb; mach_timebase_info(&tb); return (double)(b - a) * tb.numer / tb.denom / 1e6; }
int main(int c, char **v) { @autoreleasepool {
 NSBundle *b = [NSBundle bundleWithPath:@(v[1])]; [b load];
 io_service_t s = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("NVGAccelerator"));
 id<MTLDevice> d = [[b.principalClass alloc] performSelector:@selector(initWithAcceleratorPort:) withObject:(__bridge id)(void *)(uintptr_t)s];
 if (!d) { printf("PRETRANS FAIL device nil\n"); return 1; }
 const unsigned N = 16, salt = (unsigned)arc4random() | 1u; int bad = 0;
 id<MTLCommandQueue> q = [d newCommandQueue];
 id<MTLBuffer> o = [d newBufferWithLength:64 * 4 options:MTLResourceStorageModeShared];
 double t[2];
 // w=0 is A; then B, waiting 3 s for the background and, only if that was not enough, again with a new library and 12 s
 const unsigned waits[] = { 0, 3, N / 2 + 4 };
 for (int k = 0; k < 3; k++) {
  const int w = k > 0;
  NSError *e = nil;
  id<MTLLibrary> lib = [d newLibraryWithSource:src(salt + k * 1000, N) options:nil error:&e];
  if (!lib) { printf("PRETRANS FAIL library: %s\n", e.localizedDescription.UTF8String); return 1; }
  if (w) sleep(waits[k]);   // B: deja trabajar al segundo plano
  uint64_t a = mach_absolute_time();
  NSMutableArray *ps = [NSMutableArray array];
  for (unsigned i = 0; i < N; i++) {
   id<MTLComputePipelineState> p = [d newComputePipelineStateWithFunction:[lib newFunctionWithName:[NSString stringWithFormat:@"k%u", i]] error:&e];
   if (!p) { printf("PRETRANS FAIL pipeline k%u: %s\n", i, e.localizedDescription.UTF8String); return 1; }
   [ps addObject:p];
  }
  t[w] = ms(a, mach_absolute_time());
  for (unsigned i = 0; i < N; i++) {
   id<MTLCommandBuffer> cb = [q commandBuffer]; id<MTLComputeCommandEncoder> ce = [cb computeCommandEncoder];
   [ce setComputePipelineState:ps[i]]; [ce setBuffer:o offset:0 atIndex:0];
   [ce dispatchThreads:MTLSizeMake(64, 1, 1) threadsPerThreadgroup:MTLSizeMake(32, 1, 1)]; [ce endEncoding];
   [cb commit]; [cb waitUntilCompleted];
   const uint32_t *r = o.contents; unsigned m = salt + k * 1000 + i;
   for (unsigned x = 0; x < 64; x++) if (r[x] != x * m + i) { bad = 1; printf("k%u (%s) mal en %u: %u\n", i, w ? "B" : "A", x, r[x]); break; }
  }
  if (w && t[1] * 3 < t[0] * 2) break;
 }
 printf("pipelines de %u kernels: A al momento %.1f ms, B tras el segundo plano %.1f ms\n", N, t[0], t[1]);
 // B tiene que ganar claramente a A (1,5x). Antes se pedía 2x, pero con NVG_COMPILE_PARALLEL=1 A ya no espera detrás del
 // segundo plano: final47 dio A 349 ms frente a 713, y B se quedó en unos 190 ms (lo que tarda el VkPipeline del driver)
 if (!(t[1] * 3 < t[0] * 2)) { printf("B no es 1,5 veces más rápida: ¿segundo plano apagado?\n"); bad = 1; }
 printf(bad ? "PRETRANS FAIL\n" : "PRETRANS PASS\n");
 return bad;
}}
