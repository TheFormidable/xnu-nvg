/* Phase a of rt_probe: the rest of the CUDA driver API an application leans on, each result checked by the CPU.
 *   attrs    driver version, device attributes, UUID, function attribute, pointer attributes, address range
 *   ptx      the PTX compiled by the driver's own JIT (whatever NVG_CUDA_CUBIN says), kernel checked
 *   link     cuLinkCreate + cuLinkAddData(PTX) + cuLinkComplete, the linked image loaded and run
 *   ctx      two more contexts (cuCtxCreate) besides the primary one, push/pop, a kernel and memory in each
 *   streams  four streams with interleaved launches, cuStreamQuery, cuStreamWaitEvent, events, a stream callback
 *   threads  four host threads, each making the context current and launching on a stream of its own
 *   hostreg  cuMemHostRegister on memory of the program's own, asynchronous copies through it
 *   async    cuMemAllocAsync / cuMemFreeAsync on a stream (the stream-ordered allocator)
 *   graph    a CUDA graph of two dependent kernel nodes, instantiated and launched twice
 *   big      1 GiB of device memory filled and read back at both ends; free memory returns
 *   errors   an impossible allocation, a missing function and an invalid PTX give CUDA's own errors and nothing breaks
 *   ipc      cuIpcGetMemHandle on a device allocation (the handle another process would open)
 * A subtest the driver refuses is reported (REFUSED) and the rest still run. */
#include <pthread.h>
typedef unsigned long long a_dptr;
typedef int (*a_lk)(void *, unsigned, unsigned, unsigned, unsigned, unsigned, unsigned, unsigned, void *, void **, void **);
struct a_thr { void *ctx, *fn; a_dptr d; uint32_t base; int err; int (*setcur)(void *); a_lk launch; int (*sc)(void **, unsigned); int (*ss)(void *); int (*sd)(void *); };
static void *a_thread(void *p)
{
    struct a_thr *t = p; void *st = NULL; void *params[2] = { &t->d, &t->base };
    t->err = t->setcur(t->ctx);
    if (!t->err) t->err = t->sc(&st, 0);
    for (int i = 0; i < 16 && !t->err; i++) t->err = t->launch(t->fn, 4, 1, 1, 256, 1, 1, 0, st, params, NULL);
    if (!t->err) t->err = t->ss(st);
    if (st) (void)t->sd(st);
    (void)t->setcur(NULL);
    return NULL;
}
static volatile int a_cb_hits; static volatile int a_cb_status = -1;
static void a_stream_cb(void *stream, int status, void *user) { (void)stream; a_cb_status = status; if (user == (void *)&a_cb_hits) __sync_fetch_and_add(&a_cb_hits, 1); }

static int cuda_api_phase(void)
{
    if (!g_dlopen || !g_dlsym) { printf("RT_PROBE CUDA_API FAIL facade without guest dlopen\n"); return 2; }
    void *h = g_dlopen("libcuda.so.1");
    if (!h) { printf("RT_PROBE CUDA_API REFUSED dlopen %s\n", g_dlerror ? g_dlerror() : "?"); return 4; }
    typedef a_dptr dptr;
    typedef int (*f_u)(unsigned); typedef int (*f_dg)(int *, int); typedef int (*f_pr)(void **, int); typedef int (*f_d)(int);
    typedef int (*f_p)(void *); typedef int (*f_pp)(void **); typedef int (*f_ml)(void **, const void *); typedef int (*f_mf)(void **, void *, const char *);
    typedef int (*f_ma)(dptr *, size_t); typedef int (*f_ull)(dptr); typedef int (*f_en)(int, const char **);
    typedef int (*f_sc)(void **, unsigned); typedef int (*f_dh)(void *, dptr, size_t); typedef int (*f_dha)(void *, dptr, size_t, void *);
    typedef int (*f_hda)(dptr, const void *, size_t, void *); typedef int (*f_ms)(dptr, unsigned, size_t); typedef int (*f_gi)(size_t *, size_t *);
    typedef int (*f_i)(int *); typedef int (*f_da)(int *, int, int); typedef int (*f_uu)(unsigned char *, int); typedef int (*f_fa)(int *, int, void *);
    typedef int (*f_pa)(void *, int, dptr); typedef int (*f_ar)(dptr *, size_t *, dptr); typedef int (*f_cc)(void **, unsigned, int);
    typedef int (*f_av)(void *, unsigned *); typedef int (*f_swe)(void *, void *, unsigned); typedef int (*f_er)(void *, void *);
    typedef int (*f_cb)(void *, void (*)(void *, int, void *), void *, unsigned); typedef int (*f_hr)(void *, size_t, unsigned);
    typedef int (*f_aa)(dptr *, size_t, void *); typedef int (*f_fa2)(dptr, void *);
    typedef int (*f_lc)(unsigned, int *, void **, void **); typedef int (*f_la)(void *, int, void *, size_t, const char *, unsigned, int *, void **);
    typedef int (*f_lf)(void *, void **, size_t *); typedef int (*f_gc)(void **, unsigned);
    typedef int (*f_gk)(void **, void *, const void **, size_t, const void *); typedef int (*f_gin)(void **, void *, unsigned long long);
    typedef int (*f_gl)(void *, void *); typedef int (*f_ipc)(void *, dptr); typedef int (*f_v)(void);
#define G(T, n) T n = (T)g_dlsym(h, #n); if (!n) { printf("RT_PROBE CUDA_API FAIL missing %s\n", #n); return 2; }
    G(f_u, cuInit) G(f_dg, cuDeviceGet) G(f_pr, cuDevicePrimaryCtxRetain) G(f_d, cuDevicePrimaryCtxRelease_v2) G(f_p, cuCtxSetCurrent)
    G(f_ml, cuModuleLoadData) G(f_mf, cuModuleGetFunction) G(f_p, cuModuleUnload) G(f_ma, cuMemAlloc_v2) G(f_ull, cuMemFree_v2)
    G(a_lk, cuLaunchKernel) G(f_en, cuGetErrorName) G(f_sc, cuStreamCreate) G(f_p, cuStreamDestroy_v2) G(f_p, cuStreamSynchronize)
    G(f_p, cuStreamQuery) G(f_dh, cuMemcpyDtoH_v2) G(f_dha, cuMemcpyDtoHAsync_v2) G(f_hda, cuMemcpyHtoDAsync_v2) G(f_ms, cuMemsetD32_v2)
    G(f_gi, cuMemGetInfo_v2) G(f_i, cuDriverGetVersion) G(f_da, cuDeviceGetAttribute) G(f_uu, cuDeviceGetUuid_v2) G(f_fa, cuFuncGetAttribute)
    G(f_pa, cuPointerGetAttribute) G(f_ar, cuMemGetAddressRange_v2) G(f_cc, cuCtxCreate_v2) G(f_p, cuCtxDestroy_v2) G(f_p, cuCtxPushCurrent_v2)
    G(f_pp, cuCtxPopCurrent_v2) G(f_pp, cuCtxGetCurrent) G(f_av, cuCtxGetApiVersion) G(f_v, cuCtxSynchronize) G(f_swe, cuStreamWaitEvent)
    G(f_sc, cuEventCreate) G(f_er, cuEventRecord) G(f_p, cuEventQuery) G(f_p, cuEventSynchronize) G(f_p, cuEventDestroy_v2)
    G(f_cb, cuStreamAddCallback) G(f_hr, cuMemHostRegister_v2) G(f_p, cuMemHostUnregister) G(f_aa, cuMemAllocAsync) G(f_fa2, cuMemFreeAsync)
    G(f_lc, cuLinkCreate_v2) G(f_la, cuLinkAddData_v2) G(f_lf, cuLinkComplete) G(f_p, cuLinkDestroy) G(f_gc, cuGraphCreate)
    G(f_gk, cuGraphAddKernelNode_v2) G(f_gin, cuGraphInstantiateWithFlags) G(f_gl, cuGraphLaunch) G(f_p, cuGraphExecDestroy) G(f_p, cuGraphDestroy)
    G(f_ipc, cuIpcGetMemHandle)
#undef G
#define CU(call) do { int e_ = (call); if (e_) { const char *n_ = "?"; cuGetErrorName(e_, &n_); \
        printf("RT_PROBE CUDA_API REFUSED %s = %d (%s)\n", #call, e_, n_); fflush(stdout); return 4; } } while (0)
#define TRY(call) do { if (!err) { err = (call); if (err) step = #call; } } while (0)
#define REPORT(name) do { if (err) { const char *n_ = "?"; cuGetErrorName(err, &n_); \
        printf("RT_PROBE CUDA_API %s REFUSED %s = %d (%s)\n", name, step, err, n_); if (rc < 4) rc = 4; } fflush(stdout); } while (0)
#define VERDICT(name, ok, ...) do { printf("RT_PROBE CUDA_API %s %s ", name, (ok) ? "PASS" : "FAIL"); printf(__VA_ARGS__); printf("\n"); if (!(ok) && rc < 1) rc = 1; } while (0)
/* each subtest starts with the resource count the previous one left (RES before_api_NAME): a leak names its subtest */
#define STEP(name) do { res_mark_fwd("before_api_" name); printf("cuda api: %s\n", name); fflush(stdout); } while (0)
    int rc = 0, dev = -1; void *ctx = NULL, *mod = NULL, *fn = NULL;
    CU(cuInit(0)); CU(cuDeviceGet(&dev, 0)); CU(cuDevicePrimaryCtxRetain(&ctx, dev)); CU(cuCtxSetCurrent(ctx));
    const int cubin = getenv("NVG_CUDA_CUBIN") && !strcmp(getenv("NVG_CUDA_CUBIN"), "1");
    CU(cuModuleLoadData(&mod, cubin ? (const void *)k_sm120_cubin : (const void *)k_ptx)); CU(cuModuleGetFunction(&fn, mod, "nvg_store"));
    enum { N = 1024 }; static uint32_t words[N];
#define CHECK(d_, base_) ({ int g_ = 0; memset(words, 0xff, sizeof words); int e_ = cuMemcpyDtoH_v2(words, (d_), sizeof words); \
        if (!e_) { for (uint32_t i_ = 0; i_ < N; i_++) g_ += words[i_] == (i_ ^ (uint32_t)(base_)); } \
        e_ ? -e_ : g_; })
    STEP("attrs");
    {
        int err = 0; const char *step = ""; int ver = 0, thr = 0, maj = 0, min = 0, uva = 0, man = 0, fthr = 0; unsigned char uuid[16] = { 0 };
        dptr d = 0, rb = 0; size_t rs = 0; unsigned mt = 0, api = 0; void *pctx = NULL;
        TRY(cuDriverGetVersion(&ver)); TRY(cuDeviceGetAttribute(&thr, 1, dev)); TRY(cuDeviceGetAttribute(&maj, 75, dev)); TRY(cuDeviceGetAttribute(&min, 76, dev));
        TRY(cuDeviceGetAttribute(&uva, 41, dev)); TRY(cuDeviceGetAttribute(&man, 83, dev)); TRY(cuDeviceGetUuid_v2(uuid, dev));
        TRY(cuFuncGetAttribute(&fthr, 0, fn)); TRY(cuCtxGetApiVersion(ctx, &api)); TRY(cuMemAlloc_v2(&d, 3 * 4096));
        TRY(cuMemGetAddressRange_v2(&rb, &rs, d + 4096)); TRY(cuPointerGetAttribute(&mt, 2, d)); TRY(cuPointerGetAttribute(&pctx, 1, d));
        if (!err) { int nz = 0; for (int i = 0; i < 16; i++) nz += uuid[i] != 0;
            VERDICT("attrs", ver >= 12000 && thr == 1024 && maj == 12 && uva == 1 && nz && fthr > 0 && rb == d && rs == 3 * 4096 && mt == 2 && pctx == ctx,
                    "driver %d, sm_%d%d, threads/block %d, uva %d, managed %d, func threads %d, api %u, range %zu, memtype %u", ver, maj, min, thr, uva, man, fthr, api, rs, mt); }
        REPORT("attrs");
        if (d) (void)cuMemFree_v2(d);
    }
    STEP("ptx");
    {
        int err = 0; const char *step = ""; void *m2 = NULL, *f2 = NULL; dptr d = 0; uint32_t base = 0x97c00000u; void *params[2] = { &d, &base }; double t0 = now_ms();
        TRY(cuModuleLoadData(&m2, k_ptx)); TRY(cuModuleGetFunction(&f2, m2, "nvg_store")); const double jit = now_ms() - t0;
        TRY(cuMemAlloc_v2(&d, sizeof words)); TRY(cuLaunchKernel(f2, 4, 1, 1, 256, 1, 1, 0, NULL, params, NULL)); TRY(cuCtxSynchronize());
        if (!err) { const int g = CHECK(d, base); VERDICT("ptx", g == N, "words %d/%d, JIT in %.1f ms", g, N, jit); }
        REPORT("ptx");
        if (d) (void)cuMemFree_v2(d);
        if (m2) (void)cuModuleUnload(m2);
    }
    STEP("link");
    {
        int err = 0; const char *step = ""; void *ls = NULL, *img = NULL, *m2 = NULL, *f2 = NULL; size_t isz = 0; dptr d = 0; uint32_t base = 0x11c00000u; void *params[2] = { &d, &base };
        TRY(cuLinkCreate_v2(0, NULL, NULL, &ls)); TRY(cuLinkAddData_v2(ls, 1 /* CU_JIT_INPUT_PTX */, (void *)(uintptr_t)k_ptx, sizeof k_ptx, "nvg_store.ptx", 0, NULL, NULL));
        TRY(cuLinkComplete(ls, &img, &isz)); TRY(cuModuleLoadData(&m2, img)); TRY(cuModuleGetFunction(&f2, m2, "nvg_store"));
        TRY(cuMemAlloc_v2(&d, sizeof words)); TRY(cuLaunchKernel(f2, 4, 1, 1, 256, 1, 1, 0, NULL, params, NULL)); TRY(cuCtxSynchronize());
        if (!err) { const int g = CHECK(d, base); VERDICT("link", g == N && isz > 0, "words %d/%d, linked image %zu bytes", g, N, isz); }
        REPORT("link");
        if (d) (void)cuMemFree_v2(d);
        if (m2) (void)cuModuleUnload(m2);
        if (ls) (void)cuLinkDestroy(ls);
    }
    STEP("ctx");
    {
        int err = 0; const char *step = ""; void *c[2] = { NULL, NULL }, *m2[2] = { NULL, NULL }, *f2[2] = { NULL, NULL }, *cur = NULL, *pop = NULL; dptr d[2] = { 0, 0 }; int g[2] = { 0, 0 }, back = 0;
        for (int i = 0; i < 2; i++) {   /* cuCtxCreate makes the new context current (pushes it) */
            uint32_t base = 0xc7000000u + (uint32_t)i; void *params[2] = { &d[i], &base };
            TRY(cuCtxCreate_v2(&c[i], 0, dev)); TRY(cuCtxGetCurrent(&cur)); if (!err && cur != c[i]) { err = 999; step = "cuCtxCreate did not make its context current"; }
            TRY(cuModuleLoadData(&m2[i], cubin ? (const void *)k_sm120_cubin : (const void *)k_ptx)); TRY(cuModuleGetFunction(&f2[i], m2[i], "nvg_store"));
            TRY(cuMemAlloc_v2(&d[i], sizeof words)); TRY(cuLaunchKernel(f2[i], 4, 1, 1, 256, 1, 1, 0, NULL, params, NULL)); TRY(cuCtxSynchronize());
            if (!err) g[i] = CHECK(d[i], base);
            TRY(cuCtxPopCurrent_v2(&pop)); if (!err && pop != c[i]) { err = 999; step = "cuCtxPopCurrent returned another context"; }
        }
        TRY(cuCtxGetCurrent(&cur)); back = cur == ctx;
        for (int i = 0; i < 2; i++) if (c[i]) {   /* free each context's memory inside it, then destroy it */
            if (!cuCtxPushCurrent_v2(c[i])) { if (d[i]) (void)cuMemFree_v2(d[i]); if (m2[i]) (void)cuModuleUnload(m2[i]); (void)cuCtxPopCurrent_v2(&pop); }
            const int e = cuCtxDestroy_v2(c[i]); if (!err && e) { err = e; step = "cuCtxDestroy_v2"; }
        }
        if (!err) VERDICT("ctx", g[0] == N && g[1] == N && back, "two created contexts: words %d/%d and %d/%d, primary current again %d", g[0], N, g[1], N, back);
        REPORT("ctx");
        (void)cuCtxSetCurrent(ctx);
    }
    STEP("streams");
    {
        enum { S = 4 }; int err = 0; const char *step = ""; void *st[S] = { 0 }, *ev[S] = { 0 }; dptr d[S] = { 0 }; uint32_t base[S]; int g[S] = { 0 }, all = 1, q = -1;
        for (int i = 0; i < S; i++) { base[i] = 0x57000000u + (uint32_t)i * 0x1111u; TRY(cuStreamCreate(&st[i], i & 1 /* CU_STREAM_NON_BLOCKING on odd ones */)); TRY(cuEventCreate(&ev[i], 0)); TRY(cuMemAlloc_v2(&d[i], sizeof words)); }
        for (int r = 0; r < 8; r++) for (int i = 0; i < S; i++) { void *params[2] = { &d[i], &base[i] }; TRY(cuLaunchKernel(fn, 4, 1, 1, 256, 1, 1, 0, st[i], params, NULL)); }
        for (int i = 0; i < S; i++) TRY(cuEventRecord(ev[i], st[i]));
        /* stream 0 waits for the events of the other three, then a callback runs after everything queued on it */
        for (int i = 1; i < S; i++) TRY(cuStreamWaitEvent(st[0], ev[i], 0));
        a_cb_hits = 0; a_cb_status = -1; TRY(cuStreamAddCallback(st[0], a_stream_cb, (void *)&a_cb_hits, 0)); TRY(cuStreamSynchronize(st[0]));
        for (int i = 0; i < S; i++) TRY(cuEventSynchronize(ev[i]));
        if (!err) { q = cuStreamQuery(st[1]); if (q) { err = q; step = "cuStreamQuery after its event completed"; } }
        if (!err) { q = cuEventQuery(ev[2]); if (q) { err = q; step = "cuEventQuery after cuEventSynchronize"; } }
        if (!err) { for (int i = 0; i < S; i++) { g[i] = CHECK(d[i], base[i]); all &= g[i] == N; }
            VERDICT("streams", all && a_cb_hits == 1 && a_cb_status == 0, "4 streams x 8 launches: words %d %d %d %d of %d, callback hits %d status %d", g[0], g[1], g[2], g[3], N, a_cb_hits, a_cb_status); }
        REPORT("streams");
        for (int i = 0; i < S; i++) { if (ev[i]) (void)cuEventDestroy_v2(ev[i]); if (st[i]) (void)cuStreamDestroy_v2(st[i]); if (d[i]) (void)cuMemFree_v2(d[i]); }
    }
    STEP("threads");
    {
        enum { T = 4 }; int err = 0; const char *step = ""; struct a_thr t[T]; pthread_t th[T]; int started = 0, g[T] = { 0 }, all = 1;
        memset(t, 0, sizeof t);
        for (int i = 0; i < T; i++) { t[i].ctx = ctx; t[i].fn = fn; t[i].base = 0x74000000u + (uint32_t)i * 0x101u; t[i].setcur = cuCtxSetCurrent; t[i].launch = cuLaunchKernel;
            t[i].sc = cuStreamCreate; t[i].ss = cuStreamSynchronize; t[i].sd = cuStreamDestroy_v2; TRY(cuMemAlloc_v2(&t[i].d, sizeof words)); }
        if (!err) for (; started < T; started++) if (pthread_create(&th[started], NULL, a_thread, &t[started])) { err = 999; step = "pthread_create"; break; }
        for (int i = 0; i < started; i++) pthread_join(th[i], NULL);
        for (int i = 0; i < T && !err; i++) if (t[i].err) { err = t[i].err; step = "a CUDA call on a second thread"; }
        if (!err) { for (int i = 0; i < T; i++) { g[i] = CHECK(t[i].d, t[i].base); all &= g[i] == N; }
            VERDICT("threads", all, "4 threads x 16 launches: words %d %d %d %d of %d", g[0], g[1], g[2], g[3], N); }
        REPORT("threads");
        for (int i = 0; i < T; i++) if (t[i].d) (void)cuMemFree_v2(t[i].d);
    }
    STEP("hostreg");
    {
        int err = 0; const char *step = ""; void *mem = NULL; uint32_t *p = NULL; dptr d = 0, d2 = 0; void *st = NULL; uint32_t base = 0x4e600000u; void *params[2] = { &d, &base }; int g = 0, g2 = 0, reg = 0;
        const size_t bytes = 2 * sizeof words;   /* two halves: one receives the kernel's output, the other is sent to the device */
        if (posix_memalign(&mem, 16384, bytes)) { err = 999; step = "posix_memalign"; } else { p = mem; memset(p, 0xff, sizeof words); for (int i = 0; i < N; i++) p[N + i] = 0x85ebca6bu * (uint32_t)(i + 3); }
        TRY(cuMemHostRegister_v2(mem, bytes, 0)); reg = !err && mem;
        TRY(cuStreamCreate(&st, 0)); TRY(cuMemAlloc_v2(&d, sizeof words)); TRY(cuMemAlloc_v2(&d2, sizeof words));
        TRY(cuLaunchKernel(fn, 4, 1, 1, 256, 1, 1, 0, st, params, NULL)); TRY(cuMemcpyDtoHAsync_v2(p, d, sizeof words, st));
        TRY(cuMemcpyHtoDAsync_v2(d2, p + N, sizeof words, st)); TRY(cuStreamSynchronize(st));
        memset(words, 0, sizeof words); TRY(cuMemcpyDtoH_v2(words, d2, sizeof words));
        if (!err) { for (uint32_t i = 0; i < N; i++) { g += p[i] == (i ^ base); g2 += words[i] == 0x85ebca6bu * (i + 3); }
            VERDICT("hostreg", g == N && g2 == N, "kernel->registered %d/%d, registered->device %d/%d", g, N, g2, N); }
        REPORT("hostreg");
        if (st) (void)cuStreamDestroy_v2(st);
        if (reg) { const int e = cuMemHostUnregister(mem); if (e) { printf("RT_PROBE CUDA_API hostreg FAIL cuMemHostUnregister = %d\n", e); if (rc < 1) rc = 1; } }
        if (d) (void)cuMemFree_v2(d);
        if (d2) (void)cuMemFree_v2(d2);
        free(mem);
    }
    STEP("async");
    {
        int err = 0; const char *step = ""; void *st = NULL; dptr d = 0; uint32_t base = 0xa5c00000u; void *params[2] = { &d, &base }; int g = 0;
        TRY(cuStreamCreate(&st, 0)); TRY(cuMemAllocAsync(&d, sizeof words, st)); TRY(cuLaunchKernel(fn, 4, 1, 1, 256, 1, 1, 0, st, params, NULL)); TRY(cuStreamSynchronize(st));
        if (!err) g = CHECK(d, base);
        if (d) TRY(cuMemFreeAsync(d, st));
        TRY(cuStreamSynchronize(st));
        if (!err) VERDICT("async", g == N, "stream-ordered allocation: words %d/%d", g, N);
        REPORT("async");
        if (st) (void)cuStreamDestroy_v2(st);
        /* cuMemAllocAsync takes its memory from the device's default pool, which is the device's and not the
         * context's: what it keeps after the free is the library's own. Trimmed to nothing here so the resource
         * count shows whether anything else stays (RES after_api_async_trim). */
        { void *pool = NULL; int (*getpool)(void **, int) = (int (*)(void **, int))g_dlsym(h, "cuDeviceGetDefaultMemPool");
          int (*trim)(void *, size_t) = (int (*)(void *, size_t))g_dlsym(h, "cuMemPoolTrimTo");
          const int e1 = getpool ? getpool(&pool, dev) : -1, e2 = !e1 && trim ? trim(pool, 0) : -1;
          printf("cuda api: default pool trim: get %d trim %d\n", e1, e2); res_mark_fwd("after_api_async_trim"); }
    }
    STEP("graph");
    {
        /* CUDA_KERNEL_NODE_PARAMS_v2: func, grid xyz, block xyz, shared bytes, kernelParams, extra, kern, ctx */
        struct { void *func; unsigned gx, gy, gz, bx, by, bz, shared; void **params; void **extra; void *kern; void *kctx; } np[2];
        int err = 0; const char *step = ""; void *gr = NULL, *ex = NULL, *n0 = NULL, *n1 = NULL; dptr a = 0, b = 0; uint32_t ba = 0x6a000000u, bb = 0x6b000000u; int ga = 0, gb = 0;
        void *pa[2] = { &a, &ba }, *pb[2] = { &b, &bb };
        TRY(cuMemAlloc_v2(&a, sizeof words)); TRY(cuMemAlloc_v2(&b, sizeof words)); TRY(cuMemsetD32_v2(a, 0, N)); TRY(cuMemsetD32_v2(b, 0, N));
        memset(np, 0, sizeof np);
        np[0].func = fn; np[0].gx = 4; np[0].gy = np[0].gz = 1; np[0].bx = 256; np[0].by = np[0].bz = 1; np[0].params = pa;
        np[1] = np[0]; np[1].params = pb;
        TRY(cuGraphCreate(&gr, 0)); TRY(cuGraphAddKernelNode_v2(&n0, gr, NULL, 0, &np[0])); TRY(cuGraphAddKernelNode_v2(&n1, gr, (const void **)&n0, 1, &np[1]));
        TRY(cuGraphInstantiateWithFlags(&ex, gr, 0)); TRY(cuGraphLaunch(ex, NULL)); TRY(cuCtxSynchronize());
        if (!err) { ga = CHECK(a, ba); gb = CHECK(b, bb); }
        TRY(cuMemsetD32_v2(a, 0, N)); TRY(cuGraphLaunch(ex, NULL)); TRY(cuCtxSynchronize());   /* replay */
        if (!err) { const int ga2 = CHECK(a, ba); VERDICT("graph", ga == N && gb == N && ga2 == N, "two kernel nodes: words %d/%d and %d/%d, replay %d/%d", ga, N, gb, N, ga2, N); }
        REPORT("graph");
        if (ex) (void)cuGraphExecDestroy(ex);
        if (gr) (void)cuGraphDestroy(gr);
        if (a) (void)cuMemFree_v2(a);
        if (b) (void)cuMemFree_v2(b);
    }
    STEP("big");
    {
        int err = 0; const char *step = ""; const size_t big = (size_t)1 << 30; dptr d = 0; size_t f0 = 0, f1 = 0, f2 = 0, tot = 0; uint32_t head[16], tail[16]; int g = 0; double t0 = now_ms();
        TRY(cuMemGetInfo_v2(&f0, &tot));
        if (!err && f0 < big + ((size_t)256 << 20)) { printf("RT_PROBE CUDA_API big SKIP only %zu MiB free\n", f0 >> 20); }
        else {
            TRY(cuMemAlloc_v2(&d, big)); TRY(cuMemGetInfo_v2(&f1, &tot)); TRY(cuMemsetD32_v2(d, 0xb16b00b5u, big / 4));
            TRY(cuMemcpyDtoH_v2(head, d, sizeof head)); TRY(cuMemcpyDtoH_v2(tail, d + big - sizeof tail, sizeof tail));
            if (d) { const int e = cuMemFree_v2(d); if (!err && e) { err = e; step = "cuMemFree_v2"; } }
            TRY(cuMemGetInfo_v2(&f2, &tot));
            if (!err) { for (int i = 0; i < 16; i++) g += (head[i] == 0xb16b00b5u) + (tail[i] == 0xb16b00b5u);
                VERDICT("big", g == 32 && f0 - f1 >= big && f2 + ((size_t)64 << 20) >= f0, "1 GiB filled, ends %d/32, free %zu -> %zu -> %zu MiB in %.1f ms", g, f0 >> 20, f1 >> 20, f2 >> 20, now_ms() - t0); }
            REPORT("big");
        }
    }
    STEP("errors");
    {
        dptr d = 0; void *f2 = NULL, *m2 = NULL; dptr ok = 0; uint32_t base = 0xe4400000u; void *params[2] = { &ok, &base };
        const int e1 = cuMemAlloc_v2(&d, (size_t)1 << 46);                       /* 64 TiB: CUDA_ERROR_OUT_OF_MEMORY (2) */
        const int e2 = cuModuleGetFunction(&f2, mod, "nvg_not_there");           /* CUDA_ERROR_NOT_FOUND (500) */
        const int e3 = cuModuleLoadData(&m2, ".version 7.0\n.target sm_70\n.address_size 64\nthis is not ptx\n");   /* CUDA_ERROR_INVALID_PTX (218) */
        int after = -1; int e4 = cuMemAlloc_v2(&ok, sizeof words);              /* and the context still works */
        if (!e4) e4 = cuLaunchKernel(fn, 4, 1, 1, 256, 1, 1, 0, NULL, params, NULL);
        if (!e4) e4 = cuCtxSynchronize();
        if (!e4) after = CHECK(ok, base);
        VERDICT("errors", e1 == 2 && e2 == 500 && e3 != 0 && !m2 && after == N, "64 TiB alloc = %d, missing function = %d, invalid PTX = %d, kernel afterwards %d/%d (rc %d)", e1, e2, e3, after, N, e4);
        if (d) (void)cuMemFree_v2(d);
        if (ok) (void)cuMemFree_v2(ok);
        if (m2) (void)cuModuleUnload(m2);
        fflush(stdout);
    }
    STEP("ipc");
    {
        int err = 0; const char *step = ""; dptr d = 0; unsigned char hnd[64]; int nz = 0;
        memset(hnd, 0, sizeof hnd);
        TRY(cuMemAlloc_v2(&d, (size_t)2 << 20)); TRY(cuIpcGetMemHandle(hnd, d));
        if (!err) { for (int i = 0; i < 64; i++) nz += hnd[i] != 0; VERDICT("ipc", nz > 0, "memory handle with %d non-zero bytes", nz); }
        REPORT("ipc");
        if (d) (void)cuMemFree_v2(d);
    }
    CU(cuModuleUnload(mod)); CU(cuCtxSetCurrent(NULL)); CU(cuDevicePrimaryCtxRelease_v2(dev));
#undef CU
#undef TRY
#undef REPORT
#undef VERDICT
#undef STEP
#undef CHECK
    res_mark_fwd("after_cuda_api");
    return rc;
}
