// accout (PB7): runs accout.metal (two float4 accumulators carried out of a loop whose trip count comes from a buffer,
// merged with zero where the guard skips the loop, then 8 guarded half stores) on 8 threadgroups of 128 and checks
// every output against the CPU, for rounds = 18 and rounds = 0.
// build: xcrun metal -c accout.metal -o accout.air && xcrun metallib accout.air -o accout.metallib
//        clang -fobjc-arc -O1 -framework Foundation -framework Metal -framework IOKit accout.m -o accout
// usage: accout BUNDLE accout.metallib        prints ACCOUT lines and ACCOUT PASS|FAIL
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <IOKit/IOKitLib.h>
#include <math.h>

struct P { uint32_t rounds, n, pad0, pad1; };

static void ref(const __fp16 *in, const float *w, float *out, struct P p) {
    for (uint32_t g = 0; g < 8; g++) {
        float tg[288 + 256];
        float a[128][8];
        memset(a, 0, sizeof a);
        for (uint32_t r = 0; r < p.rounds; r++) {
            for (uint32_t l = 0; l < 128; l++) tg[l] = (float)in[(g * 128 + l + r) % p.n];
            for (uint32_t l = 0; l < 64; l++) memcpy(&tg[288 + 4 * l], &w[4 * ((l + r) % 64)], 16);
            for (uint32_t l = 0; l < 128; l++)
                for (uint32_t k = 0; k < 8; k++) {
                    float x0 = tg[((l >> 3) + k * 36) % 128], x1 = tg[((l >> 3) + 16 + k * 36) % 128];
                    const float *v = &tg[288 + 4 * ((l & 7) + k * 8 % 64)];
                    for (int c = 0; c < 4; c++) { a[l][c] += x0 * v[c]; a[l][4 + c] += x1 * v[c]; }
                }
        }
        for (uint32_t l = 0; l < 128; l++)
            for (int c = 0; c < 8; c++) out[(g * 128 + l) * 8 + c] = a[l][c];
    }
}

int main(int argc, char **argv) { @autoreleasepool {
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (argc != 3) { printf("usage: accout BUNDLE accout.metallib\nACCOUT FAIL usage\n"); return 2; }
    NSBundle *bu = [NSBundle bundleWithPath:@(argv[1])]; NSError *e = nil;
    if (![bu loadAndReturnError:&e]) { printf("ACCOUT FAIL bundle: %s\n", e.localizedDescription.UTF8String); return 1; }
    io_service_t svc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("NVGAccelerator"));
    id<MTLDevice> d = svc ? [[bu.principalClass alloc] performSelector:@selector(initWithAcceleratorPort:) withObject:(__bridge id)(void *)(uintptr_t)svc] : nil;
    if (!d) { printf("ACCOUT FAIL no NVGMTLDevice\n"); return 1; }
    NSData *data = [NSData dataWithContentsOfFile:@(argv[2])];
    id<MTLLibrary> lib = data ? [d newLibraryWithData:dispatch_data_create(data.bytes, data.length, NULL, DISPATCH_DATA_DESTRUCTOR_DEFAULT) error:&e] : nil;
    id<MTLFunction> f = [lib newFunctionWithName:@"accout"];
    id<MTLComputePipelineState> ps = f ? [d newComputePipelineStateWithFunction:f error:&e] : nil;
    if (!ps) { printf("ACCOUT FAIL pipeline: %s\n", e.localizedDescription.UTF8String); return 1; }
    enum { N = 2048, OUT = N * 4 };
    id<MTLCommandQueue> q = [d newCommandQueue];
    id<MTLBuffer> bin = [d newBufferWithLength:N * 2 options:MTLResourceStorageModeShared];
    id<MTLBuffer> bw = [d newBufferWithLength:64 * 16 options:MTLResourceStorageModeShared];
    id<MTLBuffer> bout = [d newBufferWithLength:OUT * 2 options:MTLResourceStorageModeShared];
    __fp16 *in = bin.contents; float *w = bw.contents;
    srand(7);
    for (int i = 0; i < N; i++) in[i] = (__fp16)((rand() % 2001 - 1000) / 4000.0f);
    for (int i = 0; i < 256; i++) w[i] = (rand() % 2001 - 1000) / 4000.0f;
    int fails = 0;
    for (int t = 0; t < 2; t++) {
        struct P p = { t ? 0 : 18, N, 0, 0 };
        __fp16 *o = bout.contents;
        for (int i = 0; i < OUT; i++) o[i] = (__fp16)12345.0f;
        id<MTLCommandBuffer> cb = [q commandBuffer];
        id<MTLComputeCommandEncoder> ce = [cb computeCommandEncoder];
        [ce setComputePipelineState:ps];
        [ce setBuffer:bin offset:0 atIndex:0]; [ce setBuffer:bw offset:0 atIndex:1]; [ce setBuffer:bout offset:0 atIndex:2];
        [ce setBytes:&p length:sizeof p atIndex:3];
        [ce setThreadgroupMemoryLength:2304 atIndex:0];
        [ce dispatchThreadgroups:MTLSizeMake(8, 1, 1) threadsPerThreadgroup:MTLSizeMake(128, 1, 1)];
        [ce endEncoding]; [cb commit]; [cb waitUntilCompleted];
        if (cb.error) { printf("ACCOUT rounds %u FAIL gpu: %s\n", p.rounds, cb.error.localizedDescription.UTF8String); fails++; continue; }
        static float r[OUT];
        ref(in, w, r, p);
        int bad = 0; float maxerr = 0, maxref = 0;
        for (int i = 0; i < OUT; i++) {
            float g = (float)o[i], err = fabsf(g - r[i]);
            if (fabsf(r[i]) > maxref) maxref = fabsf(r[i]);
            if (err > maxerr) maxerr = err;
            if (!(err <= 2e-3f + 2e-3f * fabsf(r[i]))) bad++;
        }
        printf("ACCOUT rounds %u %s bad %d maxerr %g maxref %g got[0..3] %g %g %g %g ref %g %g %g %g\n", p.rounds, bad ? "FAIL" : "PASS",
               bad, maxerr, maxref, (float)o[0], (float)o[1], (float)o[2], (float)o[3], r[0], r[1], r[2], r[3]);
        fails += bad != 0;
    }
    printf("ACCOUT %s\n", fails ? "FAIL" : "PASS");
    return fails ? 1 : 0;
} }
