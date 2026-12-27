// SPDX-License-Identifier: GPL-3.0-only
// gameprio BUNDLE [all|0]: M33 Game Mode on the GPU. Sets NVG_GAME_GPU_PRIORITY before loading NVGMetal (default "all"),
// creates the device, runs 64 compute dispatches and checks the results. NVGMetal's stderr line says which queue
// priority the driver gave ("nvg: Game Mode: queue priority N") or that it refused it ("not permitted").
// Ends with GAMEPRIO PASS|FAIL.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <IOKit/IOKitLib.h>
#include <stdlib.h>

static NSString *const src = @"#include <metal_stdlib>\nusing namespace metal;\n"
    "kernel void k(device uint *o [[buffer(0)]], uint i [[thread_position_in_grid]]) { o[i] = o[i] * 3u + i; }\n";

int main(int argc, char **argv) { @autoreleasepool {
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (argc < 2) { printf("usage: gameprio BUNDLE [all|0]\nGAMEPRIO FAIL usage\n"); return 2; }
    setenv("NVG_GAME_GPU_PRIORITY", argc > 2 ? argv[2] : "all", 1);
    NSBundle *b = [NSBundle bundleWithPath:@(argv[1])]; NSError *e = nil;
    if (![b loadAndReturnError:&e]) { printf("GAMEPRIO FAIL bundle: %s\n", e.localizedDescription.UTF8String); return 1; }
    io_service_t svc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("NVGAccelerator"));
    id<MTLDevice> d = svc ? [[b.principalClass alloc] performSelector:@selector(initWithAcceleratorPort:) withObject:(__bridge id)(void *)(uintptr_t)svc] : nil;
    if (!d) { printf("GAMEPRIO FAIL no NVGMTLDevice\n"); return 1; }
    id<MTLLibrary> lib = [d newLibraryWithSource:src options:nil error:&e];
    id<MTLComputePipelineState> p = lib ? [d newComputePipelineStateWithFunction:[lib newFunctionWithName:@"k"] error:&e] : nil;
    if (!p) { printf("GAMEPRIO FAIL pipeline: %s\n", e.localizedDescription.UTF8String); return 1; }
    const NSUInteger N = 1 << 16, R = 64; id<MTLCommandQueue> q = [d newCommandQueue];
    id<MTLBuffer> o = [d newBufferWithLength:N * 4 options:MTLResourceStorageModeShared]; memset(o.contents, 0, N * 4);
    id<MTLCommandBuffer> last = nil; NSDate *t0 = [NSDate date];
    for (NSUInteger r = 0; r < R; r++) {
        id<MTLCommandBuffer> cb = [q commandBuffer]; id<MTLComputeCommandEncoder> c = [cb computeCommandEncoder];
        [c setComputePipelineState:p]; [c setBuffer:o offset:0 atIndex:0];
        [c dispatchThreads:MTLSizeMake(N, 1, 1) threadsPerThreadgroup:MTLSizeMake(64, 1, 1)]; [c endEncoding];
        [cb commit]; last = cb;
    }
    [last waitUntilCompleted];
    const double ms = -[t0 timeIntervalSinceNow] * 1e3;
    if (last.status != MTLCommandBufferStatusCompleted) { printf("GAMEPRIO FAIL command buffer: %s\n", last.error.localizedDescription.UTF8String); return 1; }
    const uint32_t *r = o.contents; NSUInteger wrong = 0;
    for (NSUInteger i = 0; i < N; i++) { uint32_t want = 0; for (NSUInteger k = 0; k < R; k++) want = want * 3u + (uint32_t)i; wrong += r[i] != want; }
    printf("NVG_GAME_GPU_PRIORITY=%s: %lu dispatches in %.2f ms, %lu of %lu wrong\n", getenv("NVG_GAME_GPU_PRIORITY"),
           (unsigned long)R, ms, (unsigned long)wrong, (unsigned long)N);
    printf("GAMEPRIO %s\n", wrong ? "FAIL" : "PASS");
    return wrong ? 1 : 0;
} }
