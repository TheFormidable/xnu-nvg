// SPDX-License-Identifier: GPL-3.0-only AND MIT
// The list of driver API areas, and the idea of checking each one by the CPU, follow nvdriver's
// tools/cuda_parity_suite.c (https://github.com/nvdriver/nvdriver, commit a91d49e4).
// Copyright (c) 2026 QuixiAI / Eric Hartford, MIT License (LICENSES/nvdriver-MIT.txt).
/* Parts of the CUDA driver API that no other test here calls on the card, through libcuda.dylib. Every result is
 * checked word by word by the CPU. Nothing is provoked: no GPU fault is expected.
 * No argument: every section, each in a process of its own, so that one that dies does not take the others' results.
 * With the name of a section: that one, in this process. */
#include <cuda.h>
#include <spawn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
extern char **environ;

/* a refused call ends the section: NOT_SUPPORTED is a SKIP (the driver says it has no such thing), the rest a FAIL */
#define CU(call) do { CUresult e_ = (call); if (e_) { const char *n_ = "?"; cuGetErrorName(e_, &n_); \
    printf("CUDA_PARIDAD %s %s %s = %d (%s)\n", g_name, e_ == CUDA_ERROR_NOT_SUPPORTED ? "SKIP" : "FAIL", #call, (int)e_, n_); return e_ == CUDA_ERROR_NOT_SUPPORTED ? 3 : 1; } } while (0)
static const char *g_name = "?";
static CUdevice dev;
static CUcontext ctx;
static CUmodule mod;
enum { N = 4096, B = N * 4 };
static uint32_t in[N], out[N];

#define HEAD ".version 7.0\n.target sm_70\n.address_size 64\n"
static const char PTX[] = HEAD
    ".visible .global .align 4 .u32 g_bias = 0;\n"
    /* dst[i] = src[i] + g_bias */
    ".visible .entry bias(.param .u64 p_dst, .param .u64 p_src, .param .u32 p_count) {\n"
    " .reg .u32 %r<8>; .reg .u64 %rd<8>; .reg .pred %p<2>;\n"
    " ld.param.u64 %rd1, [p_dst]; ld.param.u64 %rd2, [p_src]; ld.param.u32 %r1, [p_count];\n"
    " mov.u32 %r3, %ctaid.x; mov.u32 %r4, %ntid.x; mov.u32 %r5, %tid.x; mad.lo.u32 %r6, %r3, %r4, %r5;\n"
    " setp.ge.u32 %p1, %r6, %r1; @%p1 bra DONE;\n"
    " mul.wide.u32 %rd3, %r6, 4; add.u64 %rd4, %rd1, %rd3; add.u64 %rd5, %rd2, %rd3;\n"
    " ld.global.u32 %r2, [%rd5]; ld.global.u32 %r7, [g_bias]; add.u32 %r2, %r2, %r7; st.global.u32 [%rd4], %r2;\n"
    "DONE: ret; }\n";

static void pattern(uint32_t seed) { for (uint32_t i = 0; i < N; i++) in[i] = i * 2654435761u ^ seed; memset(out, 0, sizeof out); }
static int count_plus(uint32_t add) { int good = 0; for (uint32_t i = 0; i < N; i++) good += out[i] == in[i] + add; return good; }
static int result(int good, int want, const char *what)
{
    printf("CUDA_PARIDAD %s %s %s %d/%d\n", g_name, good == want ? "PASS" : "FAIL", what, good, want);
    return good != want;
}
/* dst[i] = src[i] + g_bias on the card, on a stream */
static CUresult launch(CUdeviceptr dst, CUdeviceptr src, CUstream st)
{
    CUfunction f; unsigned n = N; void *par[] = { &dst, &src, &n };
    CUresult e = cuModuleGetFunction(&f, mod, "bias");
    return e ? e : cuLaunchKernel(f, N / 256, 1, 1, 256, 1, 1, 0, st, par, NULL);
}

static int s_memset(void)
{
    CUdeviceptr d; CUstream st; static uint8_t h[B]; int good = 0;
    CU(cuMemAlloc(&d, B)); CU(cuStreamCreate(&st, 0));
    for (int async = 0; async < 2; async++) {
        if (async) { CU(cuMemsetD8Async(d, 0x5a, B, st)); CU(cuStreamSynchronize(st)); } else CU(cuMemsetD8(d, 0x5a, B));
        CU(cuMemcpyDtoH(h, d, B)); for (int i = 0; i < B; i++) good += h[i] == 0x5a;
        if (async) { CU(cuMemsetD16Async(d, 0x1234, B / 2, st)); CU(cuStreamSynchronize(st)); } else CU(cuMemsetD16(d, 0x1234, B / 2));
        CU(cuMemcpyDtoH(h, d, B)); for (int i = 0; i < B / 2; i++) good += ((uint16_t *)h)[i] == 0x1234;
        if (async) { CU(cuMemsetD32Async(d, 0xcafef00du, N, st)); CU(cuStreamSynchronize(st)); } else CU(cuMemsetD32(d, 0xcafef00du, N));
        CU(cuMemcpyDtoH(h, d, B)); for (int i = 0; i < N; i++) good += ((uint32_t *)h)[i] == 0xcafef00du;
    }
    CU(cuStreamDestroy(st)); CU(cuMemFree(d));
    return result(good, 2 * (B + B / 2 + N), "8, 16 and 32 bits, at once and on a stream:");
}

/* a 2D rectangle of host memory to pitched device memory and back, both ways with an offset */
static int s_pitch(void)
{
    enum { W = 100, H = 32, X = 7, Y = 3 };
    CUdeviceptr d; size_t pitch = 0; static uint32_t src[(W + X) * (H + Y)], dst[(W + X) * (H + Y)];
    CU(cuMemAllocPitch(&d, &pitch, (W + X) * 4, H + Y, 4));
    CU(cuMemsetD8(d, 0, pitch * (H + Y)));
    for (int i = 0; i < (W + X) * (H + Y); i++) src[i] = 0x01010000u + (uint32_t)i;
    CUDA_MEMCPY2D c; memset(&c, 0, sizeof c);
    c.srcMemoryType = CU_MEMORYTYPE_HOST; c.srcHost = src; c.srcPitch = (W + X) * 4; c.srcXInBytes = X * 4; c.srcY = Y;
    c.dstMemoryType = CU_MEMORYTYPE_DEVICE; c.dstDevice = d; c.dstPitch = pitch; c.dstXInBytes = X * 4; c.dstY = Y;
    c.WidthInBytes = W * 4; c.Height = H;
    CU(cuMemcpy2D(&c));
    c.srcMemoryType = CU_MEMORYTYPE_DEVICE; c.srcDevice = d; c.srcPitch = pitch;
    c.dstMemoryType = CU_MEMORYTYPE_HOST; c.dstHost = dst; c.dstPitch = (W + X) * 4;
    memset(dst, 0, sizeof dst); CU(cuMemcpy2D(&c));
    int good = 0;
    for (int y = 0; y < H + Y; y++) for (int x = 0; x < W + X; x++) {
        const int i = y * (W + X) + x; good += dst[i] == (x >= X && y >= Y ? src[i] : 0);
    }
    CU(cuMemFree(d));
    return result(good, (W + X) * (H + Y), "2D copy through pitched memory:");
}

/* a 3D array written from host memory and read back */
static int s_array3d(void)
{
    enum { W = 32, H = 16, Z = 8, T = W * H * Z };
    CUarray a; CUDA_ARRAY3D_DESCRIPTOR ad; memset(&ad, 0, sizeof ad);
    ad.Width = W; ad.Height = H; ad.Depth = Z; ad.Format = CU_AD_FORMAT_UNSIGNED_INT32; ad.NumChannels = 1;
    CU(cuArray3DCreate(&a, &ad));
    pattern(3);
    CUDA_MEMCPY3D c; memset(&c, 0, sizeof c);
    c.srcMemoryType = CU_MEMORYTYPE_HOST; c.srcHost = in; c.srcPitch = W * 4; c.srcHeight = H;
    c.dstMemoryType = CU_MEMORYTYPE_ARRAY; c.dstArray = a; c.WidthInBytes = W * 4; c.Height = H; c.Depth = Z;
    CU(cuMemcpy3D(&c));
    memset(&c, 0, sizeof c);
    c.srcMemoryType = CU_MEMORYTYPE_ARRAY; c.srcArray = a;
    c.dstMemoryType = CU_MEMORYTYPE_HOST; c.dstHost = out; c.dstPitch = W * 4; c.dstHeight = H; c.WidthInBytes = W * 4; c.Height = H; c.Depth = Z;
    CU(cuMemcpy3D(&c));
    int good = 0; for (int i = 0; i < T; i++) good += out[i] == in[i];
    CU(cuArrayDestroy(a));
    return result(good, T, "3D array there and back:");
}

/* a module's global written by the host and read by the kernel */
static int s_global(void)
{
    CUdeviceptr g, s, d; size_t size = 0; uint32_t bias = 0x11111u, back = 0;
    CU(cuModuleGetGlobal(&g, &size, mod, "g_bias"));
    CU(cuMemcpyHtoD(g, &bias, 4)); CU(cuMemcpyDtoH(&back, g, 4));
    CU(cuMemAlloc(&s, B)); CU(cuMemAlloc(&d, B)); pattern(4); CU(cuMemcpyHtoD(s, in, B));
    CU(launch(d, s, NULL)); CU(cuCtxSynchronize()); CU(cuMemcpyDtoH(out, d, B));
    const int good = count_plus(bias) + (size == 4) + (back == bias);
    CU(cuMemFree(s)); CU(cuMemFree(d));
    return result(good, N + 2, "global of a module:");
}

/* copies on a stream held until another stream writes the value they wait for */
static int s_stream_values(void)
{
    CUdeviceptr flag, s, d; CUstream waiter, writer;
    CU(cuMemAlloc(&flag, 4)); CU(cuMemsetD32(flag, 0, 1)); CU(cuMemAlloc(&s, B)); CU(cuMemAlloc(&d, B));
    CU(cuStreamCreate(&waiter, CU_STREAM_NON_BLOCKING)); CU(cuStreamCreate(&writer, CU_STREAM_NON_BLOCKING));
    pattern(5); CU(cuMemcpyHtoD(s, in, B)); CU(cuMemsetD32(d, 0, N));
    CU(cuStreamWaitValue32(waiter, flag, 1, CU_STREAM_WAIT_VALUE_GEQ));
    CU(cuMemcpyDtoDAsync(d, s, B, waiter));
    usleep(100000);
    const int held = cuStreamQuery(waiter) == CUDA_ERROR_NOT_READY;
    CU(cuStreamWriteValue32(writer, flag, 1, 0));
    CU(cuStreamSynchronize(waiter)); CU(cuStreamSynchronize(writer)); CU(cuMemcpyDtoH(out, d, B));
    const int good = count_plus(0) + held;
    CU(cuStreamDestroy(waiter)); CU(cuStreamDestroy(writer)); CU(cuMemFree(flag)); CU(cuMemFree(s)); CU(cuMemFree(d));
    return result(good, N + 1, "a stream waits for another's write:");
}

static int s_priority(void)
{
    int lo = 0, hi = 0, per = 0, got = 99; CUstream st; CUfunction f; unsigned flags = 0; int active = 0; CUuuid u; void *h = NULL; CUdeviceptr hd = 0;
    CU(cuCtxGetStreamPriorityRange(&lo, &hi));
    CU(cuStreamCreateWithPriority(&st, CU_STREAM_NON_BLOCKING, hi)); CU(cuStreamGetPriority(st, &got));
    CU(cuModuleGetFunction(&f, mod, "bias")); CU(cuOccupancyMaxActiveBlocksPerMultiprocessor(&per, f, 256, 0));
    CU(cuDevicePrimaryCtxGetState(dev, &flags, &active)); CU(cuDeviceGetUuid(&u, dev));
    CU(cuMemAllocHost(&h, B)); CU(cuMemHostGetDevicePointer(&hd, h, 0));
    int zero = 1; for (size_t i = 0; i < sizeof u.bytes; i++) zero &= !u.bytes[i];
    const int good = (got == hi) + (per > 0) + (active == 0) + !zero + (hd != 0);
    CU(cuMemFreeHost(h)); CU(cuStreamDestroy(st));
    return result(good, 5, "priority, occupancy, primary context, UUID, host pointer:");
}

/* graph: memset -> kernel -> child graph (a copy to host memory), launched twice */
static int s_graph(void)
{
    CUdeviceptr s, d; CUgraph g, sub; CUgraphNode nm, nk, nc, ns; CUgraphExec ex; CUfunction f; unsigned n = N; CUstream st;
    CU(cuMemAlloc(&s, B)); CU(cuMemAlloc(&d, B)); CU(cuStreamCreate(&st, 0));
    CU(cuGraphCreate(&g, 0)); CU(cuGraphCreate(&sub, 0));
    CUDA_MEMSET_NODE_PARAMS ms; memset(&ms, 0, sizeof ms); ms.dst = s; ms.value = 0x33000007u; ms.elementSize = 4; ms.width = N; ms.height = 1;
    CU(cuGraphAddMemsetNode(&nm, g, NULL, 0, &ms, ctx));
    void *par[] = { &d, &s, &n };
    CUDA_KERNEL_NODE_PARAMS kp; memset(&kp, 0, sizeof kp);
    CU(cuModuleGetFunction(&f, mod, "bias"));
    kp.func = f; kp.gridDimX = N / 256; kp.gridDimY = 1; kp.gridDimZ = 1; kp.blockDimX = 256; kp.blockDimY = 1; kp.blockDimZ = 1; kp.kernelParams = par;
    CU(cuGraphAddKernelNode(&nk, g, &nm, 1, &kp));
    CUDA_MEMCPY3D c; memset(&c, 0, sizeof c);
    c.srcMemoryType = CU_MEMORYTYPE_DEVICE; c.srcDevice = d; c.dstMemoryType = CU_MEMORYTYPE_HOST; c.dstHost = out; c.WidthInBytes = B; c.Height = 1; c.Depth = 1;
    CU(cuGraphAddMemcpyNode(&nc, sub, NULL, 0, &c, ctx));
    CU(cuGraphAddChildGraphNode(&ns, g, &nk, 1, sub));
    CU(cuGraphInstantiate(&ex, g, 0));
    int good = 0;
    for (int r = 0; r < 2; r++) {
        memset(out, 0, sizeof out);
        CU(cuGraphLaunch(ex, st)); CU(cuStreamSynchronize(st));
        for (int i = 0; i < N; i++) good += out[i] == 0x33000007u;
    }
    CU(cuGraphExecDestroy(ex)); CU(cuGraphDestroy(g)); CU(cuGraphDestroy(sub)); CU(cuStreamDestroy(st)); CU(cuMemFree(s)); CU(cuMemFree(d));
    return result(good, 2 * N, "memset, kernel and child graph:");
}

/* virtual memory management: two physical allocations mapped one after the other into one reserved range, which a
 * kernel then reads and writes across the join (what PyTorch's expandable segments do) */
static int s_vmm(void)
{
    size_t gran = 0; CUdeviceptr va = 0; CUmemGenericAllocationHandle h[2]; CUmemAllocationProp p; CUmemAccessDesc a;
    memset(&p, 0, sizeof p); p.type = CU_MEM_ALLOCATION_TYPE_PINNED; p.location.type = CU_MEM_LOCATION_TYPE_DEVICE; p.location.id = dev;
    CU(cuMemGetAllocationGranularity(&gran, &p, CU_MEM_ALLOC_GRANULARITY_MINIMUM));
    if (gran < B) { printf("CUDA_PARIDAD %s FAIL granularity %zu\n", g_name, gran); return 1; }
    CU(cuMemAddressReserve(&va, 2 * gran, 0, 0, 0));
    memset(&a, 0, sizeof a); a.location = p.location; a.flags = CU_MEM_ACCESS_FLAGS_PROT_READWRITE;
    for (int i = 0; i < 2; i++) {
        CU(cuMemCreate(&h[i], gran, &p, 0)); CU(cuMemMap(va + (size_t)i * gran, gran, 0, h[i], 0)); CU(cuMemSetAccess(va + (size_t)i * gran, gran, &a, 1));
    }
    const CUdeviceptr across = va + gran - B / 2;
    CUdeviceptr d; uint32_t zero = 0, got = 0; CUdeviceptr g; size_t size = 0; int good = 0;
    CU(cuModuleGetGlobal(&g, &size, mod, "g_bias")); CU(cuMemcpyHtoD(g, &zero, 4));
    CU(cuMemAlloc(&d, B));
    for (uint32_t r = 0; r < 3; r++) {
        pattern(8 + r); CU(cuMemcpyHtoD(across, in, B));
        CU(launch(d, across, NULL)); CU(cuCtxSynchronize()); CU(cuMemcpyDtoH(out, d, B)); good += count_plus(0);
    }
    CU(cuMemcpyDtoH(&got, va + gran, 4)); good += got == in[N / 2];   /* the second half is in the second allocation */
    CU(cuMemUnmap(va, 2 * gran)); CU(cuMemRelease(h[0])); CU(cuMemRelease(h[1])); CU(cuMemAddressFree(va, 2 * gran)); CU(cuMemFree(d));
    return result(good, 3 * N + 1, "two mappings in one range, kernel across the join:");
}

/* unified memory with advice and explicit prefetches to the card and back */
static int s_advise(void)
{
    CUdeviceptr m, d; int good = 0;
    CU(cuMemAllocManaged(&m, B, CU_MEM_ATTACH_GLOBAL)); CU(cuMemAlloc(&d, B));
    uint32_t *p = (uint32_t *)(uintptr_t)m;
    CU(cuMemAdvise(m, B, CU_MEM_ADVISE_SET_PREFERRED_LOCATION, dev));
    CU(cuMemAdvise(m, B, CU_MEM_ADVISE_SET_ACCESSED_BY, dev));
    for (int r = 0; r < 3; r++) {
        pattern(20u + (uint32_t)r); memcpy(p, in, B);
        CU(cuMemPrefetchAsync(m, B, dev, NULL)); CU(launch(d, m, NULL)); CU(cuMemPrefetchAsync(m, B, CU_DEVICE_CPU, NULL));
        CU(cuCtxSynchronize()); CU(cuMemcpyDtoH(out, d, B));
        good += count_plus(0);
        int same = 0; for (int i = 0; i < N; i++) same += p[i] == in[i];
        good += same;
        if (r == 1) CU(cuMemAdvise(m, B, CU_MEM_ADVISE_SET_READ_MOSTLY, dev));
    }
    CU(cuMemFree(m)); CU(cuMemFree(d));
    return result(good, 6 * N, "advice and prefetch both ways:");
}

static int s_cooperative(void)
{
    CUdeviceptr s, d, g; size_t size = 0; CUfunction f; unsigned n = N; uint32_t zero = 0;
    CU(cuModuleGetGlobal(&g, &size, mod, "g_bias")); CU(cuMemcpyHtoD(g, &zero, 4));
    CU(cuMemAlloc(&s, B)); CU(cuMemAlloc(&d, B)); pattern(6); CU(cuMemcpyHtoD(s, in, B));
    void *par[] = { &d, &s, &n };
    CU(cuModuleGetFunction(&f, mod, "bias"));
    CU(cuLaunchCooperativeKernel(f, N / 256, 1, 1, 256, 1, 1, 0, NULL, par));
    CU(cuCtxSynchronize()); CU(cuMemcpyDtoH(out, d, B));
    const int good = count_plus(0);
    CU(cuMemFree(s)); CU(cuMemFree(d));
    return result(good, N, "cooperative launch:");
}

static volatile int g_calls;
static void CUDA_CB host_fn(void *p) { g_calls += *(int *)p; }
/* functions of the program called by CUDA's own thread, in the stream's order */
static int s_hostfunc(void)
{
    CUstream st; static int one = 1, ten = 10; CUdeviceptr d;
    CU(cuStreamCreate(&st, 0)); CU(cuMemAlloc(&d, B));
    for (int i = 0; i < 20; i++) { CU(cuMemsetD32Async(d, (unsigned)i, N, st)); CU(cuLaunchHostFunc(st, host_fn, i & 1 ? &ten : &one)); }
    CU(cuStreamSynchronize(st)); CU(cuMemcpyDtoH(out, d, B));
    int good = 0; for (int i = 0; i < N; i++) good += out[i] == 19;
    good += g_calls == 110;
    CU(cuStreamDestroy(st)); CU(cuMemFree(d));
    return result(good, N + 1, "20 host functions on a stream:");
}

static const struct { const char *name; int (*fn)(void); } S[] = {
    { "memset", s_memset }, { "pitch", s_pitch }, { "array3d", s_array3d }, { "global", s_global }, { "stream-values", s_stream_values },
    { "priority", s_priority }, { "graph", s_graph }, { "cooperative", s_cooperative }, { "advise", s_advise }, { "hostfunc", s_hostfunc },
    { "vmm", s_vmm },
};
enum { NS = sizeof S / sizeof *S };

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (argc > 1) {
        if (!strcmp(argv[1], "-ptx")) { fputs(PTX, stdout); return 0; }
        for (int i = 0; i < NS; i++) if (!strcmp(argv[1], S[i].name)) {
            g_name = S[i].name;
            alarm(120);
            CU(cuInit(0)); CU(cuDeviceGet(&dev, 0)); CU(cuDevicePrimaryCtxGetState(dev, &(unsigned){ 0 }, &(int){ 0 }));
            CU(cuCtxCreate(&ctx, 0, dev)); CU(cuModuleLoadData(&mod, PTX));
            const int k = S[i].fn();
            if (!k) CU(cuCtxDestroy(ctx));
            return k;
        }
        printf("usage: %s [", argv[0]); for (int i = 0; i < NS; i++) printf("%s%s", i ? " | " : "", S[i].name); printf("]\n");
        return 2;
    }
    int failed = 0, skipped = 0;
    for (int i = 0; i < NS; i++) {
        pid_t pid; int st = 0; char *av[] = { argv[0], (char *)S[i].name, NULL };
        if (posix_spawn(&pid, argv[0], NULL, NULL, av, environ) || waitpid(pid, &st, 0) != pid) { printf("CUDA_PARIDAD %s FAIL could not run\n", S[i].name); failed++; continue; }
        if (WIFSIGNALED(st)) { printf("CUDA_PARIDAD %s FAIL the process died with signal %d\n", S[i].name, WTERMSIG(st)); failed++; }
        else if (WEXITSTATUS(st) == 3) skipped++;
        else if (WEXITSTATUS(st)) { failed++; if (WEXITSTATUS(st) != 1) printf("CUDA_PARIDAD %s FAIL exit %d\n", S[i].name, WEXITSTATUS(st)); }
    }
    printf("CUDA_PARIDAD total %s %d sections, %d failed, %d not offered by the driver\n", failed ? "FAIL" : "PASS", NS, failed, skipped);
    return failed != 0;
}
