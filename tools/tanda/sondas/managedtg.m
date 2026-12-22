// managedtg: three small checks on an NVGMetal device, no MPS (PB7: MPSGraph's ndArrayConvolution2D read back zeros).
//  1/3 managed: a Managed output the CPU fills (didModifyRange) and the kernel partly keeps, rewrites, reads back and
//      combines with a Managed input the CPU wrote; read without and with a blit synchronizeResource
//  2 tg: 128 threads, threadgroup memory set at dispatch to 2304 B (past the 2048 B default), threadgroup_barrier,
//      reads of other threads' entries and simd_shuffle, against values known on the CPU
// build: clang -fobjc-arc -O1 -framework Foundation -framework Metal -framework IOKit managedtg.m -o managedtg
// usage: managedtg BUNDLE      prints MTG lines and MANAGEDTG PASS|FAIL
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <IOKit/IOKitLib.h>

static NSString *src = @
"#include <metal_stdlib>\n"
"using namespace metal;\n"
"kernel void wr(device half *o [[buffer(0)]], device const half *in [[buffer(1)]], uint t [[thread_position_in_grid]]) {\n"
"  switch (t & 3) { case 0: break; case 1: o[t] = half(t); break; case 2: o[t] = o[t] + half(1); break; default: o[t] = in[t] * half(2); }\n"
"}\n"
"kernel void tg(device uint *o [[buffer(0)]], threadgroup uint *s [[threadgroup(0)]], uint l [[thread_position_in_threadgroup]],\n"
"               uint g [[threadgroup_position_in_grid]], uint lane [[thread_index_in_simdgroup]]) {\n"
"  for (uint k = 0; k < 4; k++) s[l + 128 * k] = l * 7 + k + g * 1000;\n"
"  if (l < 64) s[512 + l] = l + 5000;\n"
"  threadgroup_barrier(mem_flags::mem_threadgroup);\n"
"  uint i = (g * 128 + l) * 3;\n"
"  o[i] = s[(l ^ 64) + 128 * ((l >> 5) & 3)];\n"
"  o[i + 1] = s[512 + ((l + 1) & 63)];\n"
"  o[i + 2] = simd_shuffle(l, (lane + 1) & 31);\n"
"}\n";

int main(int argc, char **argv) { @autoreleasepool {
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (argc < 2) { printf("usage: managedtg BUNDLE\nMANAGEDTG FAIL usage\n"); return 2; }
    NSBundle *bu = [NSBundle bundleWithPath:@(argv[1])]; NSError *e = nil;
    if (![bu loadAndReturnError:&e]) { printf("MANAGEDTG FAIL bundle: %s\n", e.localizedDescription.UTF8String); return 1; }
    io_service_t svc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("NVGAccelerator"));
    id<MTLDevice> d = svc ? [[bu.principalClass alloc] performSelector:@selector(initWithAcceleratorPort:) withObject:(__bridge id)(void *)(uintptr_t)svc] : nil;
    if (!d) { printf("MANAGEDTG FAIL no NVGMTLDevice\n"); return 1; }
    id<MTLLibrary> lib = [d newLibraryWithSource:src options:[MTLCompileOptions new] error:&e];
    if (!lib) { printf("MANAGEDTG FAIL library: %s\n", e.localizedDescription.UTF8String); return 1; }
    id<MTLComputePipelineState> pw = [d newComputePipelineStateWithFunction:[lib newFunctionWithName:@"wr"] error:&e];
    id<MTLComputePipelineState> pt = [d newComputePipelineStateWithFunction:[lib newFunctionWithName:@"tg"] error:&e];
    if (!pw || !pt) { printf("MANAGEDTG FAIL pipeline: %s\n", e.localizedDescription.UTF8String); return 1; }
    id<MTLCommandQueue> q = [d newCommandQueue];
    int fails = 0;

    // 1/3: Managed
    enum { N = 256 };
    id<MTLBuffer> o = [d newBufferWithLength:2 * N options:MTLResourceStorageModeManaged];
    id<MTLBuffer> in = [d newBufferWithLength:2 * N options:MTLResourceStorageModeManaged];
    __fp16 *po = o.contents, *pi = in.contents;
    for (unsigned t = 0; t < N; t++) { po[t] = (__fp16)(t * 0.25f); pi[t] = (__fp16)(t * 0.5f); }
    [o didModifyRange:NSMakeRange(0, 2 * N)]; [in didModifyRange:NSMakeRange(0, 2 * N)];
    id<MTLCommandBuffer> cb = [q commandBuffer];
    id<MTLComputeCommandEncoder> ce = [cb computeCommandEncoder];
    [ce setComputePipelineState:pw]; [ce setBuffer:o offset:0 atIndex:0]; [ce setBuffer:in offset:0 atIndex:1];
    [ce dispatchThreads:MTLSizeMake(N, 1, 1) threadsPerThreadgroup:MTLSizeMake(64, 1, 1)];
    [ce endEncoding]; [cb commit]; [cb waitUntilCompleted];
    printf("MTG wr status %ld error %s\n", (long)cb.status, cb.error ? cb.error.localizedDescription.UTF8String : "-");
    for (int pass = 0; pass < 2; pass++) {
        if (pass) {   // the blit a Managed resource needs before the CPU reads what the GPU wrote
            id<MTLCommandBuffer> b = [q commandBuffer]; id<MTLBlitCommandEncoder> be = [b blitCommandEncoder];
            [be synchronizeResource:o]; [be endEncoding]; [b commit]; [b waitUntilCompleted];
        }
        unsigned bad[4] = {0}; float first[4] = {0};
        for (unsigned t = 0; t < N; t++) {
            float want = (t & 3) == 0 ? t * 0.25f : (t & 3) == 1 ? (float)t : (t & 3) == 2 ? t * 0.25f + 1 : t * 0.5f * 2;
            float got = (float)po[t];
            if (fabsf(got - want) > 0.01f * (1 + fabsf(want))) { if (!bad[t & 3]) first[t & 3] = got; bad[t & 3]++; }
        }
        printf("MTG managed %s: kept(cpu) bad %u/64, gpu-write bad %u/64, gpu-reads-cpu-output bad %u/64, gpu-reads-cpu-input bad %u/64"
               " (first bad: %g %g %g %g) [t1=%g t2=%g t3=%g]\n", pass ? "after synchronizeResource" : "no blit",
               bad[0], bad[1], bad[2], bad[3], first[0], first[1], first[2], first[3], (float)po[1], (float)po[2], (float)po[3]);
        if (bad[0] || bad[1] || bad[2] || bad[3]) fails++;
    }

    // 2: threadgroup memory 2304 B, barrier, cross-thread reads, simd_shuffle
    enum { G = 2, T = 128 };
    id<MTLBuffer> r = [d newBufferWithLength:4 * G * T * 3 options:MTLResourceStorageModeShared];
    memset(r.contents, 0xff, r.length);
    cb = [q commandBuffer]; ce = [cb computeCommandEncoder];
    [ce setComputePipelineState:pt]; [ce setBuffer:r offset:0 atIndex:0]; [ce setThreadgroupMemoryLength:2304 atIndex:0];
    [ce dispatchThreadgroups:MTLSizeMake(G, 1, 1) threadsPerThreadgroup:MTLSizeMake(T, 1, 1)];
    [ce endEncoding]; [cb commit]; [cb waitUntilCompleted];
    printf("MTG tg status %ld error %s tew %lu\n", (long)cb.status, cb.error ? cb.error.localizedDescription.UTF8String : "-",
           (unsigned long)pt.threadExecutionWidth);
    unsigned *pr = r.contents, tb[3] = {0}; unsigned fg[3][2] = {{0}};
    for (unsigned g = 0; g < G; g++) for (unsigned l = 0; l < T; l++) {
        unsigned w[3] = { (l ^ 64) * 7 + ((l >> 5) & 3) + g * 1000, ((l + 1) & 63) + 5000, (l & ~31u) | ((l + 1) & 31) };
        for (int i = 0; i < 3; i++) if (pr[(g * T + l) * 3 + i] != w[i]) { if (!tb[i]) { fg[i][0] = pr[(g * T + l) * 3 + i]; fg[i][1] = w[i]; } tb[i]++; }
    }
    printf("MTG tg2304: cross-thread bad %u/256 (got %u want %u), entries past 2048 B bad %u/256 (got %u want %u), simd_shuffle bad %u/256 (got %u want %u)\n",
           tb[0], fg[0][0], fg[0][1], tb[1], fg[1][0], fg[1][1], tb[2], fg[2][0], fg[2][1]);
    if (tb[0] || tb[1] || tb[2]) fails++;
    printf(fails ? "MANAGEDTG FAIL\n" : "MANAGEDTG PASS\n");
    return fails != 0;
} }
