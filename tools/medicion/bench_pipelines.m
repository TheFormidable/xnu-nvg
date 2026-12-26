// SPDX-License-Identifier: GPL-3.0-only
// bench_pipelines: cuánto tarda NVGMetal en compilar N pipelines de compute y M de render, uno a uno frente a todos a la
// vez (asíncronos), y si cada uno calcula lo correcto mientras las compilaciones se solapan. Cada pasada lleva una sal
// distinta en el código fuente, así que ninguna caché (la nuestra ni la de NVIDIA) responde por adelantado.
// uso: bench_pipelines [kernels] [render]        (por defecto 32 y 16)
#import <Metal/Metal.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

static double ms(void) { return clock_gettime_nsec_np(CLOCK_UPTIME_RAW) / 1e6; }
static NSString *kernel_src(uint32_t salt, int i)
{
    return [NSString stringWithFormat:@"#include <metal_stdlib>\nusing namespace metal;\n"
            "kernel void k%d(device uint *o [[buffer(0)]], uint t [[thread_position_in_grid]]) {\n"
            "  uint v = t * %uu + %du; for (int j = 0; j < 8; j++) v = (v ^ (v >> 7)) * 2654435761u + %uu; o[t] = v; }\n", i, salt | 1, i, salt];
}
static uint32_t expect(uint32_t salt, int i, uint32_t t)
{
    uint32_t v = t * (salt | 1) + (uint32_t)i;
    for (int j = 0; j < 8; j++) v = (v ^ (v >> 7)) * 2654435761u + salt;
    return v;
}
static NSString *frag_src(uint32_t salt, int i)
{
    return [NSString stringWithFormat:@"#include <metal_stdlib>\nusing namespace metal;\n"
            "struct V { float4 p [[position]]; };\n"
            "vertex V vs(uint id [[vertex_id]]) { V o; float2 q = float2((id << 1) & 2, id & 2); o.p = float4(q * 2 - 1, 0, 1); return o; }\n"
            "fragment float4 f%d(V in [[stage_in]]) { return float4(%u.0 / 4294967295.0, %d.0 / 64.0, 0.5, 1); }\n", i, salt, i];
}
int main(int argc, char **argv)
{
    @autoreleasepool {
        const int nk = argc > 1 ? atoi(argv[1]) : 32, nr = argc > 2 ? atoi(argv[2]) : 16;
        id<MTLDevice> d = MTLCreateSystemDefaultDevice();
        if (!d) { printf("bench_pipelines: no hay dispositivo Metal\n"); return 2; }
        id<MTLCommandQueue> q = [d newCommandQueue];
        printf("dispositivo: %s\n", d.name.UTF8String);
        for (int pass = 0; pass < 2; pass++) {            // 0: uno a uno, 1: todos a la vez
            const uint32_t salt = (uint32_t)arc4random();
            NSMutableArray<id<MTLFunction>> *kf = [NSMutableArray array], *ff = [NSMutableArray array];
            id<MTLFunction> vs = nil;
            NSError *err = nil;
            double t0 = ms();
            for (int i = 0; i < nk; i++) {
                id<MTLLibrary> l = [d newLibraryWithSource:kernel_src(salt, i) options:nil error:&err];
                if (!l) { printf("FAIL biblioteca kernel %d: %s\n", i, err.localizedDescription.UTF8String); return 1; }
                [kf addObject:[l newFunctionWithName:[NSString stringWithFormat:@"k%d", i]]];
            }
            for (int i = 0; i < nr; i++) {
                id<MTLLibrary> l = [d newLibraryWithSource:frag_src(salt, i) options:nil error:&err];
                if (!l) { printf("FAIL biblioteca render %d: %s\n", i, err.localizedDescription.UTF8String); return 1; }
                if (!vs) vs = [l newFunctionWithName:@"vs"];
                [ff addObject:[l newFunctionWithName:[NSString stringWithFormat:@"f%d", i]]];
            }
            const double t_lib = ms() - t0;
            __block NSMutableArray *kp = [NSMutableArray arrayWithCapacity:nk], *rp = [NSMutableArray arrayWithCapacity:nr];
            for (int i = 0; i < nk; i++) [kp addObject:[NSNull null]];
            for (int i = 0; i < nr; i++) [rp addObject:[NSNull null]];
            __block int failed = 0;
            t0 = ms();
            dispatch_group_t g = dispatch_group_create();
            for (int i = 0; i < nk; i++) {
                if (!pass) { id p = [d newComputePipelineStateWithFunction:kf[i] error:&err]; if (p) kp[i] = p; else failed++; continue; }
                dispatch_group_enter(g);
                [d newComputePipelineStateWithFunction:kf[i] completionHandler:^(id<MTLComputePipelineState> p, NSError *e) {
                    (void)e; @synchronized(kp) { if (p) kp[i] = p; else failed++; } dispatch_group_leave(g); }];
            }
            for (int i = 0; i < nr; i++) {
                MTLRenderPipelineDescriptor *rd = [MTLRenderPipelineDescriptor new];
                rd.vertexFunction = vs; rd.fragmentFunction = ff[i]; rd.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;
                if (!pass) { id p = [d newRenderPipelineStateWithDescriptor:rd error:&err]; if (p) rp[i] = p; else failed++; continue; }
                dispatch_group_enter(g);
                [d newRenderPipelineStateWithDescriptor:rd completionHandler:^(id<MTLRenderPipelineState> p, NSError *e) {
                    (void)e; @synchronized(kp) { if (p) rp[i] = p; else failed++; } dispatch_group_leave(g); }];
            }
            dispatch_group_wait(g, DISPATCH_TIME_FOREVER);
            const double t_pipe = ms() - t0;
            // every kernel computes its own exact answer (integers: the CPU knows it)
            const NSUInteger N = 4096; int wrong = 0;
            id<MTLBuffer> o = [d newBufferWithLength:N * 4 options:MTLResourceStorageModeShared];
            for (int i = 0; i < nk; i++) {
                if (kp[i] == [NSNull null]) continue;
                id<MTLCommandBuffer> cb = [q commandBuffer]; id<MTLComputeCommandEncoder> e = [cb computeCommandEncoder];
                [e setComputePipelineState:kp[i]]; [e setBuffer:o offset:0 atIndex:0];
                [e dispatchThreads:MTLSizeMake(N, 1, 1) threadsPerThreadgroup:MTLSizeMake(64, 1, 1)]; [e endEncoding];
                [cb commit]; [cb waitUntilCompleted];
                const uint32_t *r = o.contents;
                for (NSUInteger t = 0; t < N; t++) if (r[t] != expect(salt, i, (uint32_t)t)) { wrong++; break; }
            }
            printf("%-11s bibliotecas %.1f ms; %d compute + %d render: %.1f ms (%.2f ms por pipeline); fallidos %d, kernels con resultado mal %d\n",
                   pass ? "a la vez" : "uno a uno", t_lib, nk, nr, t_pipe, t_pipe / (nk + nr), failed, wrong);
            if (failed || wrong) { printf("BENCH_PIPELINES FAIL\n"); return 1; }
        }
        printf("BENCH_PIPELINES PASS\n");
    }
    return 0;
}
