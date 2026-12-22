#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <IOKit/IOKitLib.h>
#include <time.h>
#include <unistd.h>
#include <stdlib.h>
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }
int main(int argc, char **argv) {
  @autoreleasepool {
    if (argc < 3) { fprintf(stderr, "usage: rtcost bundle k.metallib\n"); return 2; }
    NSError *err = nil; double t0 = now();
    NSBundle *b = [NSBundle bundleWithPath:@(argv[1])];
    if (![b loadAndReturnError:&err]) { printf("FAIL bundle\n"); return 1; }
    double t1 = now();
    io_service_t svc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("NVGAccelerator"));
    id<MTLDevice> d = [[b.principalClass alloc] performSelector:@selector(initWithAcceleratorPort:) withObject:(__bridge id)(void *)(uintptr_t)svc];
    double t2 = now();
    if (!d) { printf("FAIL device\n"); return 1; }
    id<MTLLibrary> lib = [d newLibraryWithURL:[NSURL fileURLWithPath:@(argv[2])] error:&err];
    id<MTLComputePipelineState> p = [d newComputePipelineStateWithFunction:[lib newFunctionWithName:@"fill"] error:&err];
    double t3 = now();
    id<MTLBuffer> o = [d newBufferWithLength:256 options:MTLResourceStorageModeShared];
    id<MTLCommandQueue> q = [d newCommandQueue]; id<MTLCommandBuffer> cb = [q commandBuffer];
    id<MTLComputeCommandEncoder> e = [cb computeCommandEncoder]; [e setComputePipelineState:p]; [e setBuffer:o offset:0 atIndex:0];
    [e dispatchThreads:MTLSizeMake(64,1,1) threadsPerThreadgroup:MTLSizeMake(64,1,1)]; [e endEncoding]; [cb commit]; [cb waitUntilCompleted];
    double t4 = now(); const uint32_t *v = o.contents;
    printf("RTCOST pid=%d rt=%s bundle_ms=%.1f device_ms=%.1f pipeline_ms=%.1f dispatch_ms=%.1f ok=%d supportsRaytracing=%d\n", getpid(),
           getenv("NVGMETAL_RAYTRACING") ? getenv("NVGMETAL_RAYTRACING") : "0", t1 - t0, t2 - t1, t3 - t2, t4 - t3, p && v[63] == 190, (int)d.supportsRaytracing);
    fflush(stdout); sleep(getenv("RTCOST_SLEEP") ? atoi(getenv("RTCOST_SLEEP")) : 5);
  }
  return 0;
}
