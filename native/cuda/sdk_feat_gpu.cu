// GPU check, one device feature per run, of code compiled by clang (-x cuda) on this Mac and JIT-compiled by NVIDIA's
// PTX compiler for the card: `sdk_feat_gpu N` runs test N alone (a kernel fault resets the channel, so one process
// each) and checks the result by CPU. `sdk_feat_gpu list` prints the names. The features are the ones a real program
// (llama.cpp's quantized matrix kernels) uses beyond plain arithmetic.
#include <cuda_runtime.h>
#include <cuda_fp16.h>
#include <cuda/atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdint>
#include <cmath>
#include <utility>
#include <vector>
#define RT(call) do { cudaError_t e_ = (call); if (e_ != cudaSuccess) { printf("CUDA_FEAT REFUSED %s: %s = %d (%s)\n", g_name, #call, (int)e_, cudaGetErrorString(e_)); return 4; } } while (0)
static const char *g_name = "";
enum feat_type { FEAT_T_F32 = 0, FEAT_T_BF16 = 30 };
struct feat_fusion { const void *a, *b, *c, *d, *e; int op; float lim; const void *f, *g; void *h; uint32_t s; feat_type t; };  // 80 bytes
template <typename K, typename... A> static void launch(K k, dim3 g, dim3 b, size_t sh, A &&... a) { k<<<g, b, sh, 0>>>(std::forward<A>(a)...); }

__global__ void k_base(const float *x, float *y, int n) { int i = blockIdx.x * blockDim.x + threadIdx.x; if (i < n) y[i] = 2.0f * x[i] + 1.0f; }
__global__ void k_trap(const float *x, float *y, int n, int flag) { int i = blockIdx.x * blockDim.x + threadIdx.x; if (flag) asm volatile("trap;"); if (i < n) y[i] = x[i]; }
// the shape of llama.cpp's mul_mat_vec_q arguments: every value the kernel receives goes back to the host
template <int tag> __launch_bounds__(128, 1) static __global__ void k_args(const void *vx, const void *vy, const int32_t *ids, const feat_fusion fu, void *dst,
    const feat_type type_dst, const uint32_t p6, const uint32_t p7, const uint3 u8, const uint32_t p9, const uint32_t p10, uint32_t p11, const uint3 u12,
    const uint32_t p13, const uint32_t p14, const uint32_t p15, const uint3 u16, const uint32_t p17, const uint32_t p18, const uint32_t p19, const uint32_t p20)
{
    if (blockIdx.x || threadIdx.x || threadIdx.y) return;
    uint64_t *o = (uint64_t *)dst; int n = 0;
    o[n++] = (uint64_t)vx; o[n++] = (uint64_t)vy; o[n++] = (uint64_t)ids;
    o[n++] = (uint64_t)fu.a; o[n++] = (uint64_t)fu.e; o[n++] = (uint64_t)fu.op; o[n++] = (uint64_t)(fu.lim * 16.0f); o[n++] = (uint64_t)fu.h; o[n++] = fu.s; o[n++] = (uint64_t)fu.t;
    o[n++] = (uint64_t)type_dst; o[n++] = p6; o[n++] = p7; o[n++] = u8.x; o[n++] = u8.y; o[n++] = u8.z; o[n++] = p9; o[n++] = p10; o[n++] = p11;
    o[n++] = u12.x; o[n++] = u12.y; o[n++] = u12.z; o[n++] = p13; o[n++] = p14; o[n++] = p15; o[n++] = u16.x; o[n++] = u16.y; o[n++] = u16.z;
    o[n++] = p17; o[n++] = p18; o[n++] = p19; o[n++] = p20; o[n++] = (uint64_t)tag;
}
// 2D block under __launch_bounds__(threads, 1), shared memory, barrier: llama.cpp's reduction over warps
template <int nwarps> __launch_bounds__(nwarps * 32, 1) static __global__ void k_shared(const float *x, float *y, int n)
{
    __shared__ float tmp[nwarps][32];
    const int tid = 32 * threadIdx.y + threadIdx.x; float s = 0.0f;
    for (int i = tid; i < n; i += 32 * nwarps) s += x[blockIdx.x * n + i];
    tmp[threadIdx.y][threadIdx.x] = s; __syncthreads();
    if (threadIdx.y) return;
    for (int w = 1; w < nwarps; w++) s += tmp[w][threadIdx.x];
    for (int off = 16; off > 0; off >>= 1) s += __shfl_xor_sync(0xffffffff, s, off, 32);
    if (threadIdx.x == 0) y[blockIdx.x] = s;
}
__global__ void k_dp4a(const int *a, const int *b, int *y, int n) { int i = blockIdx.x * blockDim.x + threadIdx.x; if (i < n) y[i] = __dp4a(a[i], b[i], 7); }
__global__ void k_shfl(const float *x, float *y, int n)
{
    int i = blockIdx.x * blockDim.x + threadIdx.x; float s = i < n ? x[i] : 0.0f;
    for (int off = 16; off > 0; off >>= 1) s += __shfl_xor_sync(0xffffffff, s, off, 32);
    if (i < n) y[i] = s;
}
__global__ void k_half(const float *x, float *y, uint16_t *h, int n)
{
    int i = blockIdx.x * blockDim.x + threadIdx.x; if (i >= n) return;
    const half a = __float2half(x[i]); const half2 p = __hadd2(make_half2(a, a), make_half2(a, a));
    y[i] = __half2float(__low2half(p)) + __half2float(__high2half(p)); h[i] = __half_as_ushort(a);
}
#if !defined(__CUDA_ARCH__) || __CUDA_ARCH__ >= 900   // a launch that starts before the last one ends: sm_90 and later
#define GRID_DEPENDENCE(op) asm volatile("griddepcontrol." op ";")
#else
#define GRID_DEPENDENCE(op) (void)0
#endif
__global__ void k_wait(const float *x, float *y, int n) { GRID_DEPENDENCE("wait"); int i = blockIdx.x * blockDim.x + threadIdx.x; if (i < n) y[i] = x[i] + 3.0f; GRID_DEPENDENCE("launch_dependents"); }
static __device__ __noinline__ float pick(int k, float v)
{
    switch (k) { case 0: return v + 1.0f; case 1: return v * 3.0f; case 2: return v - 5.0f; case 3: return v * v; case 4: return -v; case 5: return v + 0.5f; case 6: return v * 0.25f; default: return 0.0f; }
}
static const float g_table[16] = { 1, 2, 3, 5, 8, 13, 21, 34, 55, 89, 144, 233, 377, 610, 987, 1597 };
__global__ void k_switch(const float *x, float *y, int n) { int i = blockIdx.x * blockDim.x + threadIdx.x; if (i < n) y[i] = pick(i % 8, x[i]) + g_table[i & 15]; }
__global__ void k_bits(const uint32_t *x, uint32_t *y, int n)
{
    int i = blockIdx.x * blockDim.x + threadIdx.x; if (i >= n) return;
    __syncwarp(); y[i] = __byte_perm(x[i], x[i] >> 3, 0x6420) + (uint32_t)__popc(x[i]) + (uint32_t)__clz((int)(x[i] | 1));
}
__global__ void k_redux(const uint32_t *x, uint32_t *y, int n)   // warp reductions (redux.sync) from sm_80 on; an older card adds them up by shuffles
{
    int i = blockIdx.x * blockDim.x + threadIdx.x; const uint32_t v = i < n ? x[i] & 0xffff : 0;
#if !defined(__CUDA_ARCH__) || __CUDA_ARCH__ >= 800
    const uint32_t s = __reduce_add_sync(0xffffffff, v), m = __reduce_max_sync(0xffffffff, v); const int lo = __reduce_min_sync(0xffffffff, (int)v - 40000);
#else
    uint32_t s = v, m = v; int lo = (int)v - 40000;
    for (int k = 16; k; k >>= 1) { s += __shfl_xor_sync(0xffffffff, s, k); m = max(m, __shfl_xor_sync(0xffffffff, m, k)); lo = min(lo, __shfl_xor_sync(0xffffffff, lo, k)); }
#endif
    if (i < n) y[i] = s + 3 * m + (uint32_t)lo;
}
// the last two need atomic functions that only nvcc and clang from 23 on have: with an older clang they are not in the list
#if !defined(__clang__) || __clang_major__ >= 23
#define FEAT_ATOMICS 1
#endif
#ifdef FEAT_ATOMICS
// what nvcc gives and clang does not: compat/nvg_cuda_clang_fix.h and nvg_cuda_before.h write it. One bit of y for each thing that is right
struct alignas(16) feat_pair { uint64_t a, b; };
__global__ void k_given(feat_pair *p, uint32_t *u, float *f, uint32_t *y)
{
    uint32_t ok = 0; int b = 0;
    auto is = [&](bool v) { ok |= (uint32_t)v << b++; };
    is(__float_as_uint(nanf("")) == 0x7fc00000u && __double_as_longlong(nan("")) == 0x7ff8000000000000ll);
    is(__nv_bswap32(u[0]) == 0x04030201u && __nv_bswap16((unsigned short)u[0]) == 0x0403u && __nv_bswap64(0x0102030405060708ull + u[1]) == 0x0807060504030201ull);
    is(!__isGridConstant(u));
    void *m = __nv_aligned_device_malloc(64, 256); is(m && !((uint64_t)m & 255)); free(m);
    int *n = new int[4]; is(n != nullptr); delete[] n;
#if !defined(__CUDA_ARCH__) || __CUDA_ARCH__ >= 900   // 16 bytes at once: sm_90 and later
    const feat_pair one = { 1, 2 }, two = { 3, 4 }; feat_pair r = atomicCAS(p, one, two); is(r.a == 1 && r.b == 2 && p->a == 3 && p->b == 4);
    r = atomicCAS(p, one, one); is(r.a == 3 && r.b == 4 && p->a == 3); r = atomicExch(p, one); is(r.a == 3 && r.b == 4 && p->a == 1 && p->b == 2);
#else
    (void)p; is(true); is(true);
#endif
    u[2] = 7; is(atomicAdd(&u[2], 3u) == 7 && atomicInc(&u[2], 10u) == 10 && atomicDec(&u[2], 5u) == 0 && u[2] == 5);
    is(atomicCAS(&u[2], 5u, 9u) == 5 && atomicMax(&u[2], 12u) == 9 && atomicExch(&u[2], 1u) == 12 && u[2] == 1);
    f[0] = 1.5f; is(atomicAdd(&f[0], 2.25f) == 1.5f && f[0] == 3.75f);
    *y = ok;
}
// the atomic functions with an order and a scope, which cuda::atomic is made of and that header writes too: every thread at once
__global__ void k_atomic(const uint32_t *x, uint32_t *y, int n)
{
    const int i = blockIdx.x * blockDim.x + threadIdx.x; if (i >= n) return;
    __nv_atomic_fetch_add(&y[0], 1u, __NV_ATOMIC_RELAXED, __NV_THREAD_SCOPE_DEVICE);
    __nv_atomic_fetch_max(&y[1], (uint32_t)i, __NV_ATOMIC_SEQ_CST, __NV_THREAD_SCOPE_SYSTEM);
    __nv_atomic_fetch_add((uint64_t *)&y[2], (uint64_t)x[i], __NV_ATOMIC_ACQ_REL, __NV_THREAD_SCOPE_DEVICE);
    cuda::atomic_ref<uint32_t, cuda::thread_scope_device>(y[4]).fetch_add(3, cuda::memory_order_relaxed);
    if (i % 16 == 0) {
        uint32_t old = __nv_atomic_load_n(&y[5], __NV_ATOMIC_RELAXED, __NV_THREAD_SCOPE_DEVICE);
        while (!__nv_atomic_compare_exchange_n(&y[5], &old, old + 1, false, __NV_ATOMIC_ACQ_REL, __NV_ATOMIC_ACQUIRE, __NV_THREAD_SCOPE_DEVICE)) {}
    }
    if (threadIdx.x == 0) __nv_atomic_store_n(&y[16 + blockIdx.x], blockIdx.x + 1, __NV_ATOMIC_RELEASE, __NV_THREAD_SCOPE_DEVICE);
    else while (__nv_atomic_load_n(&y[16 + blockIdx.x], __NV_ATOMIC_ACQUIRE, __NV_THREAD_SCOPE_DEVICE) != blockIdx.x + 1) {}
}
#endif
static float pick_cpu(int k, float v) { switch (k) { case 0: return v + 1.0f; case 1: return v * 3.0f; case 2: return v - 5.0f; case 3: return v * v; case 4: return -v; case 5: return v + 0.5f; case 6: return v * 0.25f; default: return 0.0f; } }
static uint32_t perm_cpu(uint32_t a, uint32_t b, uint32_t s) { uint64_t v = ((uint64_t)b << 32) | a; uint32_t r = 0; for (int k = 0; k < 4; k++) r |= (uint32_t)((v >> (8 * ((s >> (4 * k)) & 7))) & 0xff) << (8 * k); return r; }

static const char *names[] = { "base", "args", "shared", "dp4a", "shfl", "half", "wait", "pdl", "switch", "bits", "redux", "trap",
#ifdef FEAT_ATOMICS
    "given", "atomic"
#endif
};
int main(int argc, char **argv)
{
    const int N = (int)(sizeof names / sizeof names[0]); const int n = 1 << 16; int t = -1, bad = 0;
    setvbuf(stdout, nullptr, _IOLBF, 0);
    if (argc > 1 && !strcmp(argv[1], "list")) { for (int i = 0; i < N; i++) printf("%d %s\n", i, names[i]); return 0; }
    for (int i = 0; i < N && argc > 1; i++) if (!strcmp(argv[1], names[i]) || atoi(argv[1]) == i + 1000) t = i;
    if (t < 0) { printf("uso: sdk_feat_gpu list | NAME\n"); return 2; }
    g_name = names[t];
    std::vector<float> x(n), r(n); std::vector<uint32_t> xi(n), yi(n), ri(n); float *dx = nullptr, *dy = nullptr; uint32_t *da = nullptr, *db = nullptr, *dc = nullptr;
    for (int i = 0; i < n; i++) { x[i] = (float)(i % 251) * 0.5f - 20.0f; xi[i] = (uint32_t)i * 2654435761u; yi[i] = (uint32_t)i * 40503u + 17u; }
    RT(cudaMalloc(&dx, n * 4)); RT(cudaMalloc(&dy, n * 4)); RT(cudaMalloc(&da, n * 4)); RT(cudaMalloc(&db, n * 4)); RT(cudaMalloc(&dc, n * 4));
    RT(cudaMemcpy(dx, x.data(), n * 4, cudaMemcpyHostToDevice)); RT(cudaMemset(dy, 0, n * 4)); RT(cudaMemset(dc, 0, n * 4));
    RT(cudaMemcpy(da, xi.data(), n * 4, cudaMemcpyHostToDevice)); RT(cudaMemcpy(db, yi.data(), n * 4, cudaMemcpyHostToDevice));
    const dim3 g((n + 255) / 256), b(256);
    if (t == 0) { k_base<<<g, b>>>(dx, dy, n); }
    if (t == 1) {
        feat_fusion fu = { (void *)0x1111, (void *)0x2222, (void *)0x3333, (void *)0x4444, (void *)0x5555, 6, 2.5f, (void *)0x7777, (void *)0x8888, (void *)0x9999, 77u, FEAT_T_BF16 };
        const uint3 u8 = { 101, 102, 103 }, u12 = { 201, 202, 203 }, u16 = { 301, 302, 303 };
        launch(k_args<5>, dim3(2, 1, 1), dim3(32, 4, 1), 0, (const void *)0xa0a0, (const void *)0xb0b0, (const int32_t *)nullptr, fu, (void *)dc, FEAT_T_F32, 6u, 7u, u8, 9u, 10u, 11u, u12, 13u, 14u, 15u, u16, 17u, 18u, 19u, 20u);
    }
    if (t == 2) { launch(k_shared<4>, dim3(64, 1, 1), dim3(32, 4, 1), 0, (const float *)dx, dy, 1024); }
    if (t == 3) { k_dp4a<<<g, b>>>((const int *)da, (const int *)db, (int *)dc, n); }
    if (t == 4) { k_shfl<<<g, b>>>(dx, dy, n); }
    if (t == 5) { k_half<<<g, b>>>(dx, dy, (uint16_t *)dc, n); }
    if (t == 6) { k_wait<<<g, b>>>(dx, dy, n); }
    if (t == 7) {   // programmatic dependent launch: the second kernel may start before the first ends and waits inside
        cudaLaunchAttribute at; memset(&at, 0, sizeof at); at.id = cudaLaunchAttributeProgrammaticStreamSerialization; at.val.programmaticStreamSerializationAllowed = 1;
        cudaLaunchConfig_t cf; memset(&cf, 0, sizeof cf); cf.gridDim = g; cf.blockDim = b; cf.attrs = &at;
        int major = 0; RT(cudaDeviceGetAttribute(&major, cudaDevAttrComputeCapabilityMajor, 0)); cf.numAttrs = major >= 9;   // an older card runs them one after the other
        RT(cudaLaunchKernelEx(&cf, k_wait, (const float *)dx, dy, n)); RT(cudaLaunchKernelEx(&cf, k_wait, (const float *)dy, (float *)dc, n));
    }
    if (t == 8) { k_switch<<<g, b>>>(dx, dy, n); }
    if (t == 9) { k_bits<<<g, b>>>(da, dc, n); }
    if (t == 10) { k_redux<<<g, b>>>(da, dc, n); }
    if (t == 11) { printf("CUDA_FEAT trap: the kernel executes a trap on purpose; a launch failure and its kernel log lines are the result\n"); k_trap<<<g, b>>>(dx, dy, n, 1); }
#ifdef FEAT_ATOMICS
    if (t == 12) {
        const uint64_t one[2] = { 1, 2 }; const uint32_t u[3] = { 0x01020304u, 0, 0 };
        RT(cudaMemcpy(da, one, 16, cudaMemcpyHostToDevice)); RT(cudaMemcpy(db, u, 12, cudaMemcpyHostToDevice)); k_given<<<1, 1>>>((feat_pair *)da, db, dy, dc);
    }
    if (t == 13) { k_atomic<<<g, b>>>(da, dc, n); }
#endif
    RT(cudaGetLastError()); RT(cudaDeviceSynchronize());
    RT(cudaMemcpy(r.data(), dy, n * 4, cudaMemcpyDeviceToHost)); RT(cudaMemcpy(ri.data(), dc, n * 4, cudaMemcpyDeviceToHost));
    if (t == 0) for (int i = 0; i < n; i++) bad += r[i] != 2.0f * x[i] + 1.0f;
    if (t == 1) {
        const uint64_t want[] = { 0xa0a0, 0xb0b0, 0, 0x1111, 0x5555, 6, 40, 0x9999, 77, 30, 0, 6, 7, 101, 102, 103, 9, 10, 11, 201, 202, 203, 13, 14, 15, 301, 302, 303, 17, 18, 19, 20, 5 };
        const uint64_t *got = (const uint64_t *)ri.data();
        for (size_t i = 0; i < sizeof want / sizeof want[0]; i++) if (got[i] != want[i]) { bad++; printf("CUDA_FEAT args: value %zu is 0x%llx, expected 0x%llx\n", i, (unsigned long long)got[i], (unsigned long long)want[i]); }
    }
    if (t == 2) for (int k = 0; k < 64; k++) { float s = 0.0f; for (int i = 0; i < 1024; i++) s += x[k * 1024 + i]; bad += std::fabs(r[k] - s) > 0.05f * (1.0f + std::fabs(s)); }
    if (t == 3) for (int i = 0; i < n; i++) { int s = 7; for (int k = 0; k < 4; k++) s += (int)(int8_t)(xi[i] >> (8 * k)) * (int)(int8_t)(yi[i] >> (8 * k)); bad += (int)ri[i] != s; }
    if (t == 4) for (int i = 0; i < n; i += 32) { float s = 0.0f; for (int k = 0; k < 32; k++) s += x[i + k]; for (int k = 0; k < 32; k++) bad += std::fabs(r[i + k] - s) > 0.01f * (1.0f + std::fabs(s)); }
    if (t == 5) for (int i = 0; i < n; i++) bad += r[i] != 4.0f * x[i];
    if (t == 6) for (int i = 0; i < n; i++) bad += r[i] != x[i] + 3.0f;
    if (t == 7) { const float *q = (const float *)ri.data(); for (int i = 0; i < n; i++) bad += q[i] != x[i] + 6.0f; }
    if (t == 8) for (int i = 0; i < n; i++) bad += r[i] != pick_cpu(i % 8, x[i]) + g_table[i & 15];
    if (t == 9) for (int i = 0; i < n; i++) bad += ri[i] != perm_cpu(xi[i], xi[i] >> 3, 0x6420) + (uint32_t)__builtin_popcount(xi[i]) + (uint32_t)__builtin_clz(xi[i] | 1);
    if (t == 10) for (int i = 0; i < n; i += 32) { uint32_t sm = 0, mx = 0; int lo = 0x7fffffff; for (int k = 0; k < 32; k++) { const uint32_t v = xi[i + k] & 0xffff; sm += v; mx = v > mx ? v : mx; lo = (int)v - 40000 < lo ? (int)v - 40000 : lo; }
        for (int k = 0; k < 32; k++) bad += ri[i + k] != sm + 3 * mx + (uint32_t)lo; }
    if (t == 12) for (int k = 0; k < 11; k++) if (!(ri[0] >> k & 1)) { bad++; printf("CUDA_FEAT given: number %d is not as with nvcc\n", k); }
    if (t == 13) {
        uint64_t sum = 0, got; for (int i = 0; i < n; i++) sum += xi[i]; memcpy(&got, &ri[2], 8);
        bad = (ri[0] != (uint32_t)n) + (ri[1] != (uint32_t)n - 1) + (got != sum) + (ri[4] != 3u * (uint32_t)n) + (ri[5] != (uint32_t)n / 16);
        for (uint32_t k = 0; k < g.x; k++) bad += ri[16 + k] != k + 1;
    }
    printf("CUDA_FEAT %s %s: %d wrong\n", bad ? "FAIL" : "PASS", g_name, bad);
    return bad != 0;
}
