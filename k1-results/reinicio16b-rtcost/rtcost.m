// rtcost: an app that uses no ray tracing: system default device + one compute pipeline; prints times, then sleeps for footprint
#import <Metal/Metal.h>
#include <mach/mach_time.h>
#include <dlfcn.h>
static double ms(uint64_t a, uint64_t b) { mach_timebase_info_data_t t; mach_timebase_info(&t); return (b - a) * t.numer / t.denom / 1e6; }
int main(int argc, char **argv) { @autoreleasepool {
    uint64_t t0 = mach_absolute_time();
    id<MTLDevice> d = MTLCreateSystemDefaultDevice();
    uint64_t t1 = mach_absolute_time();
    NSError *e = nil;
    id<MTLLibrary> l = [d newLibraryWithURL:[NSURL fileURLWithPath:@(argv[1])] error:&e];
    id<MTLFunction> f = [l newFunctionWithName:@"k"];
    id<MTLComputePipelineState> p = f ? [d newComputePipelineStateWithFunction:f error:&e] : nil;
    uint64_t t2 = mach_absolute_time();
    void *cu = dlopen("libcuda.so.1", RTLD_NOLOAD);
    printf("RTCOST device=%s device_ms=%.1f pipeline_ms=%.1f pipeline=%s supportsRaytracing=%d libcuda=%d\n", d.name.UTF8String,
           ms(t0, t1), ms(t1, t2), p ? "ok" : (e ? e.localizedDescription.UTF8String : "nil"), (int)d.supportsRaytracing, cu != NULL);
    fflush(stdout); sleep(6);
} return 0; }
