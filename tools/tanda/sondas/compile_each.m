// compile_each: compile one MSL library (newLibraryWithSource, safe math, as PolyStrata's engine/metal/src/mtl_rt.mm) on an
// NVGMetal.bundle loaded by path (like metal/frontal/tools/nvgmetal_render.m), then either list its functions or build the
// compute pipeline of one (empty MTLFunctionConstantValues when it has function constants; supportIndirectCommandBuffers).
//   compile_each NVGMetal.bundle LIB.msl            -> "LIB ms" and one "FN name" per kernel function
//   compile_each NVGMetal.bundle LIB.msl FUNCTION   -> "PIPE name lib_ms fn_ms pipe_ms max_threads" or "FAIL ..."
//   compile_each NVGMetal.bundle LIB.msl --from N   -> every kernel function from the N-th (functionNames order), one PIPE line
//                                                     each as it finishes ("START i name" before each), for a watchdog parent
#import <Metal/Metal.h>
#import <IOKit/IOKitLib.h>
#include <stdio.h>
#include <time.h>
#include <string.h>
#include <stdlib.h>
static double now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }
int main(int argc, char **argv) {
  setvbuf(stdout, NULL, _IOLBF, 0);
  @autoreleasepool {
    if (argc < 3) { fprintf(stderr, "usage: %s NVGMetal.bundle LIB.msl [FUNCTION]\n", argv[0]); return 2; }
    NSError *e = nil; NSBundle *bu = [NSBundle bundleWithPath:@(argv[1])];
    if (!bu || ![bu loadAndReturnError:&e]) { printf("FAIL bundle %s\n", e.localizedDescription.UTF8String); return 2; }
    io_service_t svc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("NVGAccelerator"));
    if (!svc) { printf("FAIL no NVGAccelerator\n"); return 2; }
    id<MTLDevice> d = [[bu.principalClass alloc] performSelector:@selector(initWithAcceleratorPort:) withObject:(__bridge id)(void *)(uintptr_t)svc];
    IOObjectRelease(svc); if (!d) { printf("FAIL NVGMTLDevice refused\n"); return 2; }
    NSString *src = [NSString stringWithContentsOfFile:@(argv[2]) encoding:NSUTF8StringEncoding error:&e];
    if (!src) { printf("FAIL read %s\n", argv[2]); return 2; }
    MTLCompileOptions *o = [MTLCompileOptions new];
    if (@available(macOS 15.0, *)) o.mathMode = MTLMathModeSafe; else o.fastMathEnabled = NO;
    double t0 = now_ms(); id<MTLLibrary> lib = [d newLibraryWithSource:src options:o error:&e]; double lib_ms = now_ms() - t0;
    if (!lib) { printf("FAIL library %.0f ms: %s\n", lib_ms, e.localizedDescription.UTF8String); return 1; }
    if (argc < 4) {
      printf("LIB %.0f\n", lib_ms);
      for (NSString *n in lib.functionNames) {
        id<MTLFunction> f = [lib newFunctionWithName:n];
        if (f.functionType == MTLFunctionTypeKernel) printf("FN %s\n", n.UTF8String);
      }
      return 0;
    }
    if (!strcmp(argv[3], "--from")) {
      int from = argc > 4 ? atoi(argv[4]) : 0, i = 0;
      for (NSString *n in lib.functionNames) {
        id<MTLFunction> f = [lib newFunctionWithName:n];
        if (f.functionType != MTLFunctionTypeKernel) continue;
        if (i++ < from) continue;
        printf("START %d %s\n", i - 1, n.UTF8String);
        double a = now_ms();
        if (f.functionConstantsDictionary.count > 0) f = [lib newFunctionWithName:n constantValues:[MTLFunctionConstantValues new] error:&e];
        double fm = now_ms() - a;
        MTLComputePipelineDescriptor *pd = [MTLComputePipelineDescriptor new]; pd.computeFunction = f; pd.supportIndirectCommandBuffers = YES;
        a = now_ms();
        id<MTLComputePipelineState> ps = f ? [d newComputePipelineStateWithDescriptor:pd options:MTLPipelineOptionNone reflection:nil error:&e] : nil;
        double pm = now_ms() - a;
        if (ps) printf("PIPE %s %.0f %.0f %.0f %lu\n", n.UTF8String, lib_ms, fm, pm, (unsigned long)ps.maxTotalThreadsPerThreadgroup);
        else printf("FAIL pipeline %s %.0f ms: %s\n", n.UTF8String, pm, e.localizedDescription.UTF8String);
      }
      printf("DONE %d\n", i);
      return 0;
    }
    NSString *name = @(argv[3]); t0 = now_ms();
    id<MTLFunction> f = [lib newFunctionWithName:name];
    if (f && f.functionConstantsDictionary.count > 0) f = [lib newFunctionWithName:name constantValues:[MTLFunctionConstantValues new] error:&e];
    double fn_ms = now_ms() - t0;
    if (!f) { printf("FAIL function %s: %s\n", argv[3], e.localizedDescription.UTF8String); return 1; }
    MTLComputePipelineDescriptor *pd = [MTLComputePipelineDescriptor new]; pd.computeFunction = f; pd.supportIndirectCommandBuffers = YES;
    t0 = now_ms();
    id<MTLComputePipelineState> ps = [d newComputePipelineStateWithDescriptor:pd options:MTLPipelineOptionNone reflection:nil error:&e];
    double pipe_ms = now_ms() - t0;
    if (!ps) { printf("FAIL pipeline %s %.0f ms: %s\n", argv[3], pipe_ms, e.localizedDescription.UTF8String); return 1; }
    printf("PIPE %s %.0f %.0f %.0f %lu\n", argv[3], lib_ms, fn_ms, pipe_ms, (unsigned long)ps.maxTotalThreadsPerThreadgroup);
    return 0;
  }
}
