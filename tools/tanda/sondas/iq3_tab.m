// iq3_tab: IQ3_XXS in PolyStrata's gemv (k1-results/polystrata-repros/gemv_parity.metal), table and decoder alone.
// 1) tab_probe: load_tab<T_IQ3_XXS> into threadgroup uint tab[288] (threadgroup of 128), barrier, copy the 288 words out;
//    beside them the same words read straight from constant (iq3xxs_grid[0..255], ksigns_iq2xs packed 4 per word).
// 2) deq_probe: deq<T_IQ3_XXS> of every unit of NB blocks of random bytes (d = 1.0), s * q[j] out; compared with the CPU.
//   clang -fobjc-arc -framework Metal -framework Foundation -framework IOKit -I<polystrata>/engine/include/strata/quant iq3_tab.m
//   ./iq3_tab NVGMetal.bundle gemv_parity.metal        (NVG_DIAG_OPT=NONE with a bundle that reads it)
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <IOKit/IOKitLib.h>
#include <stdint.h>
#define GGML_COMMON_DECL_C
#define GGML_COMMON_IMPL_C
#include "strata-quant-common.h"

static NSString *const KERNELS = @"\n"
    "kernel void tab_probe(device uint* out [[buffer(0)]], device uint* ref [[buffer(1)]], ushort tid [[thread_index_in_threadgroup]]) {\n"
    "  threadgroup uint tab[288];\n"
    "  load_tab<T_IQ3_XXS>(tab, tid, 128);\n"
    "  threadgroup_barrier(mem_flags::mem_threadgroup);\n"
    "  for (int i = tid; i < 288; i += 128) {\n"
    "    out[i] = tab[i];\n"
    "    ref[i] = i < 256 ? iq3xxs_grid[i] : (uint(ksigns_iq2xs[4*(i-256)]) | uint(ksigns_iq2xs[4*(i-256)+1]) << 8 | uint(ksigns_iq2xs[4*(i-256)+2]) << 16 | uint(ksigns_iq2xs[4*(i-256)+3]) << 24);\n"
    "  }\n"
    "}\n"
    "kernel void tg_pattern(device uint* out [[buffer(0)]], ushort tid [[thread_index_in_threadgroup]]) {\n"
    "  threadgroup uint tab[288];\n"
    "  for (int i = tid; i < 288; i += 128) tab[i] = 0x5a000000u | uint(i);\n"
    "  threadgroup_barrier(mem_flags::mem_threadgroup);\n"
    "  for (int i = tid; i < 288; i += 128) out[i] = tab[i];\n"
    "}\n"
    "kernel void grid_direct(device uint* out [[buffer(0)]], ushort tid [[thread_index_in_threadgroup]]) {\n"
    "  for (int i = tid; i < 256; i += 128) out[i] = iq3xxs_grid[i];\n"
    "}\n"
    "kernel void grid_only(device uint* out [[buffer(0)]], ushort tid [[thread_index_in_threadgroup]]) {\n"
    "  threadgroup uint tab[288];\n"
    "  for (int i = tid; i < 288; i += 128) tab[i] = 0x5a000000u | uint(i);\n"
    "  threadgroup_barrier(mem_flags::mem_threadgroup);\n"
    "  for (int i = tid; i < 256; i += (ushort)128) tab[i] = iq3xxs_grid[i];\n"
    "  threadgroup_barrier(mem_flags::mem_threadgroup);\n"
    "  for (int i = tid; i < 288; i += 128) out[i] = tab[i];\n"
    "}\n"
    "kernel void signs_only(device uint* out [[buffer(0)]], ushort tid [[thread_index_in_threadgroup]]) {\n"
    "  threadgroup uint tab[288];\n"
    "  for (int i = tid; i < 288; i += 128) tab[i] = 0x5a000000u | uint(i);\n"
    "  threadgroup_barrier(mem_flags::mem_threadgroup);\n"
    "  load_signs(tab, 256, tid, 128);\n"
    "  threadgroup_barrier(mem_flags::mem_threadgroup);\n"
    "  for (int i = tid; i < 288; i += 128) out[i] = tab[i];\n"
    "}\n"
    "kernel void byte_store(device uint* out [[buffer(0)]], ushort tid [[thread_index_in_threadgroup]]) {\n"
    "  threadgroup uint tab[288];\n"
    "  for (int i = tid; i < 288; i += 128) tab[i] = 0x5a000000u | uint(i);\n"
    "  threadgroup_barrier(mem_flags::mem_threadgroup);\n"
    "  if (tid < 8) ((threadgroup uchar*)(tab + 256))[tid] = uchar(0xa0 + tid);\n"
    "  threadgroup_barrier(mem_flags::mem_threadgroup);\n"
    "  for (int i = tid; i < 288; i += 128) out[i] = tab[i];\n"
    "}\n"
    "kernel void deq_probe(device const uchar* blk [[buffer(0)]], device float* out [[buffer(1)]], ushort tid [[thread_index_in_threadgroup]], uint g [[threadgroup_position_in_grid]]) {\n"
    "  threadgroup uint tab[288];\n"
    "  load_tab<T_IQ3_XXS>(tab, tid, 128);\n"
    "  threadgroup_barrier(mem_flags::mem_threadgroup);\n"
    "  const uint b = g * 8 + tid / 16; const int ui = tid % 16;\n"
    "  float q[16];\n"
    "  const float s = deq<T_IQ3_XXS>(blk + 98 * b, ui, q, tab);\n"
    "  for (int j = 0; j < 16; ++j) out[256 * b + 16 * ui + j] = s * q[j];\n"
    "}\n";

enum { NB = 64 };
static float h2f(uint16_t h) { return (float)*(__fp16 *)&h; }
static void cpu_deq(const uint8_t *b, float *o) {   // the same arithmetic as quant.metal deq<T_IQ3_XXS>
    for (int ui = 0; ui < 16; ++ui) {
        const int ib = ui >> 1, h = ui & 1;
        uint32_t aux; memcpy(&aux, b + 2 + 64 + 4 * ib, 4);
        const uint8_t *qs = b + 2 + 8 * ib + 4 * h;
        const float s = h2f(*(const uint16_t *)b) * (0.5f + (float)(aux >> 28)) * 0.5f;
        for (int l2 = 0; l2 < 2; ++l2) {
            const int l = 2 * h + l2;
            const uint32_t sg = ksigns_iq2xs[(aux >> (7 * l)) & 127];
            for (int w = 0; w < 2; ++w) {
                const uint32_t gr = iq3xxs_grid[qs[2 * l2 + w]], ss = sg >> (4 * w);
                for (int k = 0; k < 4; ++k) { const float v = (float)((gr >> (8 * k)) & 255); o[16 * ui + 8 * l2 + 4 * w + k] = s * ((ss >> k) & 1 ? -v : v); }
            }
        }
    }
}

int main(int argc, char **argv) {
    @autoreleasepool {
        if (argc < 3) { printf("usage: iq3_tab NVGMetal.bundle gemv_parity.metal\n"); return 2; }
        NSError *e = nil; NSBundle *bu = [NSBundle bundleWithPath:@(argv[1])];
        if (![bu loadAndReturnError:&e]) { printf("bundle: %s\n", e.description.UTF8String); return 2; }
        io_service_t svc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("NVGAccelerator"));
        id<MTLDevice> dev = [[bu.principalClass alloc] performSelector:@selector(initWithAcceleratorPort:) withObject:(__bridge id)(void *)(uintptr_t)svc];
        IOObjectRelease(svc);
        if (!dev) { printf("no device\n"); return 2; }
        NSString *src = [[NSString stringWithContentsOfFile:@(argv[2]) encoding:NSUTF8StringEncoding error:&e] stringByAppendingString:KERNELS];
        MTLCompileOptions *o = [MTLCompileOptions new]; o.mathMode = MTLMathModeSafe;
        id<MTLLibrary> lib = [dev newLibraryWithSource:src options:o error:&e];
        if (!lib) { printf("library: %s\n", e.localizedDescription.UTF8String); return 1; }
        id<MTLCommandQueue> q = [dev newCommandQueue];
        id<MTLComputePipelineState> pt = [dev newComputePipelineStateWithFunction:[lib newFunctionWithName:@"tab_probe"] error:&e];
        if (!pt) { printf("tab_probe: %s\n", e.localizedDescription.UTF8String); return 1; }
        id<MTLComputePipelineState> pd = [dev newComputePipelineStateWithFunction:[lib newFunctionWithName:@"deq_probe"] error:&e];
        if (!pd) { printf("deq_probe: %s\n", e.localizedDescription.UTF8String); return 1; }
        id<MTLBuffer> out = [dev newBufferWithLength:288 * 4 options:0], ref = [dev newBufferWithLength:288 * 4 options:0];
        id<MTLBuffer> blk = [dev newBufferWithLength:98 * NB options:0], dq = [dev newBufferWithLength:256 * NB * 4 options:0];
        uint8_t *bp = blk.contents; srand(12345);
        for (int i = 0; i < 98 * NB; ++i) bp[i] = (uint8_t)rand();
        for (int b = 0; b < NB; ++b) { bp[98 * b] = 0x00; bp[98 * b + 1] = 0x3c; }   /* d = 1.0 */
        memset(out.contents, 0xee, 288 * 4); memset(ref.contents, 0xee, 288 * 4);
        id<MTLCommandBuffer> cb = [q commandBuffer];
        id<MTLComputeCommandEncoder> ce = [cb computeCommandEncoder];
        [ce setComputePipelineState:pt]; [ce setBuffer:out offset:0 atIndex:0]; [ce setBuffer:ref offset:0 atIndex:1];
        [ce dispatchThreadgroups:MTLSizeMake(1, 1, 1) threadsPerThreadgroup:MTLSizeMake(128, 1, 1)];
        [ce setComputePipelineState:pd]; [ce setBuffer:blk offset:0 atIndex:0]; [ce setBuffer:dq offset:0 atIndex:1];
        [ce dispatchThreadgroups:MTLSizeMake(NB / 8, 1, 1) threadsPerThreadgroup:MTLSizeMake(128, 1, 1)];
        [ce endEncoding]; [cb commit]; [cb waitUntilCompleted];
        printf("status %ld %s\n", (long)cb.status, cb.error.localizedDescription.UTF8String ?: "");
        const uint32_t *ot = out.contents, *rt = ref.contents;
        int bad_ref = 0, bad_cpu = 0, bad_dq = 0;
        for (int i = 0; i < 288; ++i) {
            uint32_t cpu = i < 256 ? iq3xxs_grid[i] : (ksigns_iq2xs[4*(i-256)] | ksigns_iq2xs[4*(i-256)+1] << 8 | ksigns_iq2xs[4*(i-256)+2] << 16 | (uint32_t)ksigns_iq2xs[4*(i-256)+3] << 24);
            if (rt[i] != cpu) { if (bad_cpu++ < 10) printf("  constant[%d] = 0x%08x, CPU 0x%08x\n", i, rt[i], cpu); }
            if (ot[i] != cpu) { if (bad_ref++ < 40) printf("  tab[%d] = 0x%08x, constant 0x%08x, CPU 0x%08x\n", i, ot[i], rt[i], cpu); }
        }
        { int st = -1; printf("tab_probe ranges wrong:"); for (int i = 0; i <= 288; ++i) { uint32_t cpu = i < 288 ? (i < 256 ? iq3xxs_grid[i] : (ksigns_iq2xs[4*(i-256)] | ksigns_iq2xs[4*(i-256)+1] << 8 | ksigns_iq2xs[4*(i-256)+2] << 16 | (uint32_t)ksigns_iq2xs[4*(i-256)+3] << 24)) : 0;
              int w = i < 288 && ot[i] != cpu; if (w && st < 0) st = i; if (!w && st >= 0) { printf(" [%d,%d)", st, i); st = -1; } } printf("\n"); }
        {
            id<MTLComputePipelineState> px = [dev newComputePipelineStateWithFunction:[lib newFunctionWithName:@"byte_store"] error:&e];
            id<MTLBuffer> ob = [dev newBufferWithLength:288 * 4 options:0]; memset(ob.contents, 0xee, 288 * 4);
            id<MTLCommandBuffer> c2 = [q commandBuffer]; id<MTLComputeCommandEncoder> e2 = [c2 computeCommandEncoder];
            [e2 setComputePipelineState:px]; [e2 setBuffer:ob offset:0 atIndex:0];
            [e2 dispatchThreadgroups:MTLSizeMake(1, 1, 1) threadsPerThreadgroup:MTLSizeMake(128, 1, 1)]; [e2 endEncoding]; [c2 commit]; [c2 waitUntilCompleted];
            const uint32_t *v = ob.contents; int nb = 0; printf("byte_store (8 bytes 0xa0..0xa7 at byte 1024; want words 256-257 = 0xa3a2a1a0 0xa7a6a5a4):");
            for (int i = 0; i < 288; ++i) { uint32_t want = i == 256 ? 0xa3a2a1a0u : i == 257 ? 0xa7a6a5a4u : (0x5a000000u | (uint32_t)i);
                if (v[i] != want) { if (nb++ < 24) printf(" [%d]=0x%08x", i, v[i]); } }
            printf("  (%d words differ)\n", nb);
        }
        for (int k = 2; k < 4; ++k) {
            id<MTLComputePipelineState> px = [dev newComputePipelineStateWithFunction:[lib newFunctionWithName:k == 2 ? @"grid_only" : @"signs_only"] error:&e];
            if (!px) { printf("extra %d: %s\n", k, e.localizedDescription.UTF8String); continue; }
            id<MTLBuffer> ob = [dev newBufferWithLength:288 * 4 options:0]; memset(ob.contents, 0xee, 288 * 4);
            id<MTLCommandBuffer> c2 = [q commandBuffer]; id<MTLComputeCommandEncoder> e2 = [c2 computeCommandEncoder];
            [e2 setComputePipelineState:px]; [e2 setBuffer:ob offset:0 atIndex:0];
            [e2 dispatchThreadgroups:MTLSizeMake(1, 1, 1) threadsPerThreadgroup:MTLSizeMake(128, 1, 1)]; [e2 endEncoding]; [c2 commit]; [c2 waitUntilCompleted];
            const uint32_t *v = ob.contents; int nb = 0, st = -1; printf("%s ranges wrong:", k == 2 ? "grid_only" : "signs_only");
            for (int i = 0; i <= 288; ++i) {
                uint32_t want = 0x5a000000u | (uint32_t)i;
                if (k == 2 && i < 256) want = iq3xxs_grid[i];
                if (k == 3 && i >= 256 && i < 288) want = ksigns_iq2xs[4*(i-256)] | ksigns_iq2xs[4*(i-256)+1] << 8 | ksigns_iq2xs[4*(i-256)+2] << 16 | (uint32_t)ksigns_iq2xs[4*(i-256)+3] << 24;
                int w = i < 288 && v[i] != want; nb += w;
                if (w && st < 0) st = i; if (!w && st >= 0) { printf(" [%d,%d) e.g. [%d]=0x%08x want 0x%08x", st, i, st, v[st], k == 2 && st < 256 ? iq3xxs_grid[st] : 0); st = -1; } }
            printf("  (%d wrong, status %ld)\n", nb, (long)c2.status);
        }
        for (int k = 0; k < 2; ++k) {
            id<MTLComputePipelineState> px = [dev newComputePipelineStateWithFunction:[lib newFunctionWithName:k ? @"grid_direct" : @"tg_pattern"] error:&e];
            if (!px) { printf("extra %d: %s\n", k, e.localizedDescription.UTF8String); continue; }
            id<MTLBuffer> ob = [dev newBufferWithLength:288 * 4 options:0]; memset(ob.contents, 0xee, 288 * 4);
            id<MTLCommandBuffer> c2 = [q commandBuffer]; id<MTLComputeCommandEncoder> e2 = [c2 computeCommandEncoder];
            [e2 setComputePipelineState:px]; [e2 setBuffer:ob offset:0 atIndex:0];
            [e2 dispatchThreadgroups:MTLSizeMake(1, 1, 1) threadsPerThreadgroup:MTLSizeMake(128, 1, 1)]; [e2 endEncoding]; [c2 commit]; [c2 waitUntilCompleted];
            const uint32_t *v = ob.contents; int nb = 0, st = -1; printf("%s ranges wrong:", k ? "grid_direct" : "tg_pattern");
            for (int i = 0; i <= (k ? 256 : 288); ++i) { int w = i < (k ? 256 : 288) && v[i] != (k ? iq3xxs_grid[i] : (0x5a000000u | (uint32_t)i)); nb += w;
                if (w && st < 0) st = i; if (!w && st >= 0) { printf(" [%d,%d) e.g. 0x%08x", st, i, v[st]); st = -1; } }
            printf("  (%d wrong, status %ld)\n", nb, (long)c2.status);
        }
        printf("tab_probe: %d of 288 words differ from the CPU (constant read: %d differ)\n", bad_ref, bad_cpu);
        float ref_dq[256]; const float *g = dq.contents; int first = -1;
        for (int b = 0; b < NB; ++b) { cpu_deq(bp + 98 * b, ref_dq);
            for (int j = 0; j < 256; ++j) if (fabsf(g[256 * b + j] - ref_dq[j]) > 1e-4f * (1 + fabsf(ref_dq[j]))) { if (bad_dq++ < 16) printf("  deq block %d value %d (unit %d): GPU %g, CPU %g\n", b, j, j / 16, g[256 * b + j], ref_dq[j]); if (first < 0) first = b; } }
        printf("deq_probe: %d of %d values differ\n", bad_dq, 256 * NB);
        printf("IQ3_TAB %s\n", bad_ref || bad_cpu || bad_dq || cb.status != MTLCommandBufferStatusCompleted ? "FAIL" : "PASS");
        return 0;
    }
}
