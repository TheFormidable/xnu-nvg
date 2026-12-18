/* Phase m of rt_probe: the CUDA driver API beyond one kernel launch, each result checked by the CPU.
 *   info     device name, total memory and cuMemGetInfo (free <= total, total as the device reports)
 *   memset   cuMemsetD32 + cuMemcpyDtoD + cuMemcpyDtoH
 *   pinned   cuMemHostAlloc (page-locked host memory), a kernel on a stream of its own, asynchronous copies both ways
 *   managed  only with NVG_CUDA_MANAGED=1: cuMemAllocManaged written by the CPU, then by the kernel, then read by the CPU
 *            (unified memory: UVM migrates the pages on CPU and GPU faults)
 * A subtest the driver refuses is reported (REFUSED) and the rest still run. */
static int cuda_mem_phase(void)
{
    if (!g_dlopen || !g_dlsym) { printf("RT_PROBE CUDA_MEM FAIL facade without guest dlopen\n"); return 2; }
    void *h = g_dlopen("libcuda.so.1");
    if (!h) { printf("RT_PROBE CUDA_MEM REFUSED dlopen %s\n", g_dlerror ? g_dlerror() : "?"); return 4; }
    typedef unsigned long long dptr;
    typedef int (*f_u)(unsigned); typedef int (*f_dg)(int *, int); typedef int (*f_pr)(void **, int); typedef int (*f_d)(int);
    typedef int (*f_p)(void *); typedef int (*f_ml)(void **, const void *); typedef int (*f_mf)(void **, void *, const char *);
    typedef int (*f_ma)(dptr *, size_t); typedef int (*f_ull)(dptr); typedef int (*f_en)(int, const char **);
    typedef int (*f_lk)(void *, unsigned, unsigned, unsigned, unsigned, unsigned, unsigned, unsigned, void *, void **, void **);
    typedef int (*f_sc)(void **, unsigned); typedef int (*f_ha)(void **, size_t, unsigned);
    typedef int (*f_dh)(void *, dptr, size_t); typedef int (*f_dha)(void *, dptr, size_t, void *); typedef int (*f_hda)(dptr, const void *, size_t, void *);
    typedef int (*f_dd)(dptr, dptr, size_t); typedef int (*f_ms)(dptr, unsigned, size_t); typedef int (*f_mm)(dptr *, size_t, unsigned);
    typedef int (*f_gi)(size_t *, size_t *); typedef int (*f_tm)(size_t *, int); typedef int (*f_gn)(char *, int, int); typedef int (*f_v)(void);
#define G(T, n) T n = (T)g_dlsym(h, #n); if (!n) { printf("RT_PROBE CUDA_MEM FAIL missing %s\n", #n); return 2; }
    G(f_u, cuInit) G(f_dg, cuDeviceGet) G(f_pr, cuDevicePrimaryCtxRetain) G(f_d, cuDevicePrimaryCtxRelease_v2) G(f_p, cuCtxSetCurrent)
    G(f_ml, cuModuleLoadData) G(f_mf, cuModuleGetFunction) G(f_p, cuModuleUnload) G(f_ma, cuMemAlloc_v2) G(f_ull, cuMemFree_v2)
    G(f_lk, cuLaunchKernel) G(f_en, cuGetErrorName) G(f_sc, cuStreamCreate) G(f_p, cuStreamDestroy_v2) G(f_p, cuStreamSynchronize)
    G(f_ha, cuMemHostAlloc) G(f_p, cuMemFreeHost) G(f_dh, cuMemcpyDtoH_v2) G(f_dha, cuMemcpyDtoHAsync_v2) G(f_hda, cuMemcpyHtoDAsync_v2)
    G(f_dd, cuMemcpyDtoD_v2) G(f_ms, cuMemsetD32_v2) G(f_mm, cuMemAllocManaged) G(f_gi, cuMemGetInfo_v2) G(f_tm, cuDeviceTotalMem_v2)
    G(f_gn, cuDeviceGetName) G(f_v, cuCtxSynchronize)
#undef G
#define CU(call) do { int e_ = (call); if (e_) { const char *n_ = "?"; cuGetErrorName(e_, &n_); \
        printf("RT_PROBE CUDA_MEM REFUSED %s = %d (%s)\n", #call, e_, n_); fflush(stdout); return 4; } } while (0)
/* inside a subtest: remember the first refusal and skip the rest of that subtest */
#define TRY(call) do { if (!err) { err = (call); if (err) step = #call; } } while (0)
#define REPORT(name) do { if (err) { const char *n_ = "?"; cuGetErrorName(err, &n_); \
        printf("RT_PROBE CUDA_MEM %s REFUSED %s = %d (%s)\n", name, step, err, n_); if (rc < 4) rc = 4; } fflush(stdout); } while (0)
    int rc = 0, dev = -1; void *ctx = NULL, *mod = NULL, *fn = NULL;
    CU(cuInit(0)); CU(cuDeviceGet(&dev, 0)); CU(cuDevicePrimaryCtxRetain(&ctx, dev)); CU(cuCtxSetCurrent(ctx));
    const int cubin = getenv("NVG_CUDA_CUBIN") && !strcmp(getenv("NVG_CUDA_CUBIN"), "1");
    CU(cuModuleLoadData(&mod, cubin ? (const void *)k_sm120_cubin : (const void *)k_ptx)); CU(cuModuleGetFunction(&fn, mod, "nvg_store"));
    enum { N = 1024 }; static uint32_t words[N];
    {   /* info */
        int err = 0; const char *step = ""; char name[128] = ""; size_t total = 0, fr = 0, tot = 0;
        TRY(cuDeviceGetName(name, sizeof name, dev)); TRY(cuDeviceTotalMem_v2(&total, dev)); TRY(cuMemGetInfo_v2(&fr, &tot));
        if (!err) { const int ok = name[0] && total >= ((size_t)1 << 30) && fr > 0 && fr <= tot && tot <= total;
            printf("RT_PROBE CUDA_MEM info %s \"%s\" total %zu MiB, free %zu of %zu MiB\n", ok ? "PASS" : "FAIL", name, total >> 20, fr >> 20, tot >> 20);
            if (!ok && rc < 1) rc = 1; }
        REPORT("info");
    }
    {   /* memset + device-to-device copy */
        int err = 0; const char *step = ""; dptr a = 0, b = 0; int good = 0;
        TRY(cuMemAlloc_v2(&a, sizeof words)); TRY(cuMemAlloc_v2(&b, sizeof words));
        TRY(cuMemsetD32_v2(a, 0xc0dec0deu, N)); TRY(cuMemsetD32_v2(b, 0, N)); TRY(cuMemcpyDtoD_v2(b, a, sizeof words));
        memset(words, 0xff, sizeof words); TRY(cuMemcpyDtoH_v2(words, b, sizeof words));
        if (!err) { for (int i = 0; i < N; i++) good += words[i] == 0xc0dec0deu;
            printf("RT_PROBE CUDA_MEM memset %s words %d/%d\n", good == N ? "PASS" : "FAIL", good, N); if (good != N && rc < 1) rc = 1; }
        REPORT("memset");
        if (a) (void)cuMemFree_v2(a);
        if (b) (void)cuMemFree_v2(b);
    }
    {   /* pinned host memory, own stream, asynchronous copies */
        int err = 0; const char *step = ""; dptr d = 0, d2 = 0; void *st = NULL; uint32_t *pin = NULL, *pin2 = NULL; uint32_t base = 0x71a70000u; int good = 0, good2 = 0;
        void *params[2] = { &d, &base }; double t0 = now_ms();
        TRY(cuStreamCreate(&st, 0)); TRY(cuMemHostAlloc((void **)&pin, sizeof words, 0)); TRY(cuMemHostAlloc((void **)&pin2, sizeof words, 0));
        TRY(cuMemAlloc_v2(&d, sizeof words)); TRY(cuMemAlloc_v2(&d2, sizeof words));
        if (!err) { memset(pin, 0xff, sizeof words); for (int i = 0; i < N; i++) pin2[i] = 0x9e3779b9u * (uint32_t)(i + 1); }
        TRY(cuLaunchKernel(fn, 4, 1, 1, 256, 1, 1, 0, st, params, NULL)); TRY(cuMemcpyDtoHAsync_v2(pin, d, sizeof words, st));
        TRY(cuMemcpyHtoDAsync_v2(d2, pin2, sizeof words, st)); TRY(cuStreamSynchronize(st));
        memset(words, 0, sizeof words); TRY(cuMemcpyDtoH_v2(words, d2, sizeof words));
        if (!err) { for (uint32_t i = 0; i < N; i++) { good += pin[i] == (i ^ base); good2 += words[i] == 0x9e3779b9u * (i + 1); }
            printf("RT_PROBE CUDA_MEM pinned %s kernel->pinned %d/%d, pinned->device %d/%d in %.1f ms\n", good == N && good2 == N ? "PASS" : "FAIL", good, N, good2, N, now_ms() - t0);
            if ((good != N || good2 != N) && rc < 1) rc = 1; }
        REPORT("pinned");
        if (d) (void)cuMemFree_v2(d);
        if (d2) (void)cuMemFree_v2(d2);
        if (pin) (void)cuMemFreeHost(pin);
        if (pin2) (void)cuMemFreeHost(pin2);
        if (st) (void)cuStreamDestroy_v2(st);
    }
    if (getenv("NVG_CUDA_MANAGED") && !strcmp(getenv("NVG_CUDA_MANAGED"), "1")) {   /* unified memory */
        int err = 0; const char *step = ""; dptr m = 0; uint32_t base = 0x0a5e0000u; int good = 0; void *params[2] = { &m, &base }; double t0 = now_ms();
        TRY(cuMemAllocManaged(&m, sizeof words, 1 /* CU_MEM_ATTACH_GLOBAL */));
        if (!err) { printf("cuda managed at 0x%llx: CPU writes\n", m); fflush(stdout); volatile uint32_t *p = (volatile uint32_t *)(uintptr_t)m; for (int i = 0; i < N; i++) p[i] = 0xdeadbeefu;
            printf("cuda managed: kernel writes\n"); fflush(stdout); }
        TRY(cuLaunchKernel(fn, 4, 1, 1, 256, 1, 1, 0, NULL, params, NULL)); TRY(cuCtxSynchronize());
        if (!err) { printf("cuda managed: CPU reads\n"); fflush(stdout); volatile uint32_t *p = (volatile uint32_t *)(uintptr_t)m; for (uint32_t i = 0; i < N; i++) good += p[i] == (i ^ base);
            printf("RT_PROBE CUDA_MEM managed %s words %d/%d in %.1f ms\n", good == N ? "PASS" : "FAIL", good, N, now_ms() - t0); if (good != N && rc < 1) rc = 1; }
        REPORT("managed");
        if (m) (void)cuMemFree_v2(m);
    }
    CU(cuModuleUnload(mod)); CU(cuCtxSetCurrent(NULL)); CU(cuDevicePrimaryCtxRelease_v2(dev));
#undef CU
#undef TRY
#undef REPORT
    res_mark_fwd("after_cuda_mem");
    return rc;
}
