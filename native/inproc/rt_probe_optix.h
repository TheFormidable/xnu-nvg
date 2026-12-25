/* rt_probe phase o: OptiX (the RTX 5050's RT cores through libnvoptix + libnvidia-rtcore, on libcuda's context).
 *   trace     one triangle, one orthographic ray per pixel of a 32x32 launch; every pixel is checked against the CPU's
 *             own point-in-triangle test (pixels whose centre lies within 1e-4 of an edge are not judged)
 *   denoise   the HDR denoiser on a flat image with noise; the CPU checks that the mean stayed and the variance fell
 *   again     OptiX is used twice in this process: the first use traces on a CUDA context and releases it, the second
 *             traces on a new CUDA context and then runs the denoiser. With its tracing context destroyed, the second
 *             use must have the RM connections that the first had there
 * The first use leaves 4 connections more than a CUDA context costs (reinicio28, 25-dic-2026: 83 = 49 + 30 + 4 with
 * the context alive and 53 = 49 + 4 once it is released), and no memory that the phase asks the RM for stays unfreed.
 * That is the library's state for the process, not a leak, only if using OptiX again on a new CUDA context adds
 * nothing: this is what the second use checks. The denoiser is in the second use only: after a denoiser has run, the
 * primary context stays active past the probe's only release (the library holds a retain of its own), so the first
 * use's context could not be destroyed. The first use's lines and marks keep their names; the second use's are
 * "RT_PROBE OPTIX2_..." and "RES <mark>_2 ...".
 * Built only with NVG_HAVE_OPTIX: the OptiX SDK headers (8.0.0, ABI 87) are not kept in this repository. */
#ifdef NVG_HAVE_OPTIX
#include <optix_function_table.h>
#include "rt_probe_optix_ptx.h"
static void optix_log(unsigned level, const char *tag, const char *msg, void *data) {
    (void)data; fprintf(stderr, "OPTIX_LOG %u %s: %s\n", level, tag ? tag : "", msg ? msg : "");
}
/* again: 0 the first use, 1 the second. at_trace: the resources with the CUDA context alive and the tracing context
 * destroyed, when the pass gets that far. */
static int optix_pass(int again, struct res *at_trace) {
    const char *const tag = again ? "OPTIX2" : "OPTIX";
#define MARK(l) res_mark_fwd(again ? l "_2" : l)
#define SHOW(l) show_optional(again ? l "_2" : l)
    if (!g_dlopen || !g_dlsym) { printf("RT_PROBE FAIL facade without guest dlopen\n"); return 2; }
    void *h = g_dlopen("libcuda.so.1");
    if (!h) { printf("RT_PROBE %s_REFUSED dlopen libcuda %s\n", tag, g_dlerror ? g_dlerror() : "?"); return 4; }
    typedef int (*f_u)(unsigned); typedef int (*f_dg)(int *, int); typedef int (*f_pr)(void **, int); typedef int (*f_d)(int);
    typedef int (*f_p)(void *); typedef int (*f_ma)(unsigned long long *, size_t); typedef int (*f_ull)(unsigned long long);
    typedef int (*f_dh)(void *, unsigned long long, size_t); typedef int (*f_hd)(unsigned long long, const void *, size_t);
    typedef int (*f_en)(int, const char **);
#define G(T, n) T n = (T)g_dlsym(h, #n); if (!n) { printf("RT_PROBE %s_FAIL missing %s\n", tag, #n); return 2; }
    G(f_u, cuInit) G(f_dg, cuDeviceGet) G(f_pr, cuDevicePrimaryCtxRetain) G(f_d, cuDevicePrimaryCtxRelease_v2) G(f_p, cuCtxSetCurrent)
    G(f_ma, cuMemAlloc_v2) G(f_ull, cuMemFree_v2) G(f_dh, cuMemcpyDtoH_v2) G(f_hd, cuMemcpyHtoD_v2) G(f_p, cuStreamSynchronize)
    G(f_en, cuGetErrorName)
    typedef int (*f_gs)(int, unsigned *, int *); G(f_gs, cuDevicePrimaryCtxGetState)
#undef G
#define CU(call) do { int e_ = (call); if (e_) { const char *n_ = "?"; cuGetErrorName(e_, &n_); \
        printf("RT_PROBE %s_REFUSED %s = %d (%s)\n", tag, #call, e_, n_); fflush(stdout); return 4; } } while (0)
    static char log[4096]; size_t ls;
#define OX(call) do { ls = sizeof log; log[0] = 0; OptixResult r_ = (call); if (r_) { \
        printf("RT_PROBE %s_REFUSED %s = %d (%s) log: %.600s\n", tag, #call, (int)r_, t.optixGetErrorName ? t.optixGetErrorName(r_) : "?", log); \
        fflush(stdout); if (oc && !failing) { failing = 1; t.optixDeviceContextDestroy(oc); } return 4; } } while (0)
    OptixFunctionTable t; memset(&t, 0, sizeof t); OptixDeviceContext oc = NULL; int failing = 0;   /* a refusal still destroys the context */
    double t0 = now_ms();
    CU(cuInit(0));
    int dev = -1; void *ctx = NULL; CU(cuDeviceGet(&dev, 0));
    { unsigned fl_ = 0; int act_ = -1; CU(cuDevicePrimaryCtxGetState(dev, &fl_, &act_)); printf("RT_PROBE %s_PRIMARY_CTX before_retain active=%d\n", tag, act_); }
    CU(cuDevicePrimaryCtxRetain(&ctx, dev)); CU(cuCtxSetCurrent(ctx));
    void *ho = g_dlopen("libnvoptix.so.1");
    SHOW("after_optix_dlopen");
    if (!ho) { printf("RT_PROBE %s_REFUSED dlopen libnvoptix %s\n", tag, g_dlerror ? g_dlerror() : "?"); return 4; }
    typedef OptixResult (*f_q)(int, unsigned, void *, const void **, void *, size_t);
    f_q query = (f_q)g_dlsym(ho, "optixQueryFunctionTable");
    if (!query) { printf("RT_PROBE %s_FAIL missing optixQueryFunctionTable\n", tag); return 2; }
    { OptixResult r = query(OPTIX_ABI_VERSION, 0, NULL, NULL, &t, sizeof t);
      if (r) { printf("RT_PROBE %s_REFUSED optixQueryFunctionTable(abi %d) = %d\n", tag, OPTIX_ABI_VERSION, (int)r); return 4; } }
    printf("optix function table abi %d in %.1f ms\n", OPTIX_ABI_VERSION, now_ms() - t0);
    OptixDeviceContextOptions dco; memset(&dco, 0, sizeof dco); dco.logCallbackFunction = optix_log; dco.logCallbackLevel = 3;
    OX(t.optixDeviceContextCreate((CUcontext)ctx, &dco, &oc));
    /* On-disk cache: in the directory NVG_OPTIX_CACHE_DIR names (the run's own), else off. */
    { const char *cd = getenv("NVG_OPTIX_CACHE_DIR");
      if (cd && *cd) { OX(t.optixDeviceContextSetCacheLocation(oc, cd)); OX(t.optixDeviceContextSetCacheEnabled(oc, 1)); printf("optix disk cache at %s\n", cd); }
      else OX(t.optixDeviceContextSetCacheEnabled(oc, 0)); }
    unsigned rtcore = 0; OX(t.optixDeviceContextGetProperty(oc, OPTIX_DEVICE_PROPERTY_RTCORE_VERSION, &rtcore, sizeof rtcore));
    printf("optix device context, rtcore version 0x%x, in %.1f ms\n", rtcore, now_ms() - t0);
    SHOW("after_optix_context");

    /* acceleration structure: one triangle */
    static const float tri[9] = { -0.6f, -0.5f, 0.f, 0.7f, -0.4f, 0.f, 0.1f, 0.8f, 0.f };
    unsigned long long dv = 0, dtemp = 0, dgas = 0; CU(cuMemAlloc_v2(&dv, sizeof tri)); CU(cuMemcpyHtoD_v2(dv, tri, sizeof tri));
    OptixAccelBuildOptions abo; memset(&abo, 0, sizeof abo); abo.buildFlags = OPTIX_BUILD_FLAG_NONE; abo.operation = OPTIX_BUILD_OPERATION_BUILD;
    OptixBuildInput bi; memset(&bi, 0, sizeof bi); const unsigned gflags = OPTIX_GEOMETRY_FLAG_NONE; CUdeviceptr vb = dv;
    bi.type = OPTIX_BUILD_INPUT_TYPE_TRIANGLES; bi.triangleArray.vertexFormat = OPTIX_VERTEX_FORMAT_FLOAT3; bi.triangleArray.numVertices = 3;
    bi.triangleArray.vertexBuffers = &vb; bi.triangleArray.flags = &gflags; bi.triangleArray.numSbtRecords = 1;
    OptixAccelBufferSizes sz; memset(&sz, 0, sizeof sz);
    OX(t.optixAccelComputeMemoryUsage(oc, &abo, &bi, 1, &sz));
    CU(cuMemAlloc_v2(&dtemp, sz.tempSizeInBytes)); CU(cuMemAlloc_v2(&dgas, sz.outputSizeInBytes));
    OptixTraversableHandle gas = 0;
    OX(t.optixAccelBuild(oc, NULL, &abo, &bi, 1, dtemp, sz.tempSizeInBytes, dgas, sz.outputSizeInBytes, &gas, NULL, 0));
    CU(cuStreamSynchronize(NULL));
    printf("optix GAS built (temp %zu, output %zu bytes) handle 0x%llx in %.1f ms\n", sz.tempSizeInBytes, sz.outputSizeInBytes,
           (unsigned long long)gas, now_ms() - t0);
    SHOW("after_optix_accel");

    /* module, program groups, pipeline */
    OptixModuleCompileOptions mco; memset(&mco, 0, sizeof mco);
    OptixPipelineCompileOptions pco; memset(&pco, 0, sizeof pco);
    pco.traversableGraphFlags = OPTIX_TRAVERSABLE_GRAPH_FLAG_ALLOW_SINGLE_GAS; pco.numPayloadValues = 1; pco.numAttributeValues = 2;
    pco.pipelineLaunchParamsVariableName = "params"; pco.usesPrimitiveTypeFlags = OPTIX_PRIMITIVE_TYPE_FLAGS_TRIANGLE;
    OptixModule mod = NULL;
    OX(t.optixModuleCreate(oc, &mco, &pco, k_optix_ptx, sizeof k_optix_ptx - 1, log, &ls, &mod));
    printf("optix module compiled in %.1f ms\n", now_ms() - t0);
    OptixProgramGroupDesc pd[3]; memset(pd, 0, sizeof pd); OptixProgramGroupOptions pgo; memset(&pgo, 0, sizeof pgo);
    pd[0].kind = OPTIX_PROGRAM_GROUP_KIND_RAYGEN; pd[0].raygen.module = mod; pd[0].raygen.entryFunctionName = "__raygen__rg";
    pd[1].kind = OPTIX_PROGRAM_GROUP_KIND_MISS; pd[1].miss.module = mod; pd[1].miss.entryFunctionName = "__miss__ms";
    pd[2].kind = OPTIX_PROGRAM_GROUP_KIND_HITGROUP; pd[2].hitgroup.moduleCH = mod; pd[2].hitgroup.entryFunctionNameCH = "__closesthit__ch";
    OptixProgramGroup pg[3] = { NULL, NULL, NULL };
    OX(t.optixProgramGroupCreate(oc, pd, 3, &pgo, log, &ls, pg));
    OptixPipelineLinkOptions plo; memset(&plo, 0, sizeof plo); plo.maxTraceDepth = 1;
    OptixPipeline pipe = NULL;
    OX(t.optixPipelineCreate(oc, &pco, &plo, pg, 3, log, &ls, &pipe));
    unsigned css_rg = 0, css_other = 0;
    for (int i = 0; i < 3; i++) { OptixStackSizes ss; memset(&ss, 0, sizeof ss); OX(t.optixProgramGroupGetStackSize(pg[i], &ss, pipe));
        if (ss.cssRG > css_rg) css_rg = ss.cssRG;
        if (ss.cssMS > css_other) css_other = ss.cssMS;
        if (ss.cssCH > css_other) css_other = ss.cssCH; }
    OX(t.optixPipelineSetStackSize(pipe, 0, 0, css_rg + css_other, 1));
    printf("optix pipeline linked (continuation stack %u) in %.1f ms\n", css_rg + css_other, now_ms() - t0);
    SHOW("after_optix_pipeline");

    /* shader binding table: three header-only records */
    _Alignas(OPTIX_SBT_RECORD_ALIGNMENT) static char rec[3][OPTIX_SBT_RECORD_HEADER_SIZE];
    for (int i = 0; i < 3; i++) OX(t.optixSbtRecordPackHeader(pg[i], rec[i]));
    unsigned long long dsbt = 0; CU(cuMemAlloc_v2(&dsbt, sizeof rec)); CU(cuMemcpyHtoD_v2(dsbt, rec, sizeof rec));
    OptixShaderBindingTable sbt; memset(&sbt, 0, sizeof sbt);
    sbt.raygenRecord = dsbt; sbt.missRecordBase = dsbt + OPTIX_SBT_RECORD_HEADER_SIZE; sbt.missRecordStrideInBytes = OPTIX_SBT_RECORD_HEADER_SIZE;
    sbt.missRecordCount = 1; sbt.hitgroupRecordBase = dsbt + 2 * OPTIX_SBT_RECORD_HEADER_SIZE;
    sbt.hitgroupRecordStrideInBytes = OPTIX_SBT_RECORD_HEADER_SIZE; sbt.hitgroupRecordCount = 1;

    enum { W = 32, H = 32 };
    struct { unsigned long long out; unsigned w, h; unsigned long long gas; } params;
    unsigned long long dout = 0, dparams = 0; static uint32_t out[W * H];
    memset(out, 0xee, sizeof out);
    CU(cuMemAlloc_v2(&dout, sizeof out)); CU(cuMemcpyHtoD_v2(dout, out, sizeof out));
    params.out = dout; params.w = W; params.h = H; params.gas = gas;
    CU(cuMemAlloc_v2(&dparams, sizeof params)); CU(cuMemcpyHtoD_v2(dparams, &params, sizeof params));
    double t1 = now_ms();
    OX(t.optixLaunch(pipe, NULL, dparams, sizeof params, &sbt, W, H, 1));
    CU(cuStreamSynchronize(NULL));
    double launch_ms = now_ms() - t1;
    CU(cuMemcpyDtoH_v2(out, dout, sizeof out));
    int good = 0, judged = 0, hits = 0, misses = 0;
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
        const double px = (x + 0.5) / W * 2 - 1, py = (y + 0.5) / H * 2 - 1; int inside = 1, near = 0;
        for (int e = 0; e < 3; e++) {
            const double ax = tri[3 * e], ay = tri[3 * e + 1], bx = tri[3 * ((e + 1) % 3)], by = tri[3 * ((e + 1) % 3) + 1];
            const double c = (bx - ax) * (py - ay) - (by - ay) * (px - ax), len = sqrt((bx - ax) * (bx - ax) + (by - ay) * (by - ay));
            if (c < 0) inside = 0;
            if (fabs(c) / len < 1e-4) near = 1;
        }
        if (near) continue;
        judged++; const uint32_t want = inside ? 0x100u : 1u; good += out[y * W + x] == want; hits += inside; misses += !inside;
    }
    printf("RT_PROBE %s_TRACE %s pixels %d/%d (hits %d, misses %d) launch %.3f ms, first 0x%x centre 0x%x\n", tag,
           good == judged && hits > 0 && misses > 0 ? "PASS" : "FAIL", good, judged, hits, misses, launch_ms, out[0], out[(H / 2) * W + W / 2]);
    fflush(stdout);
    const int rc = good == judged && hits > 0 && misses > 0 ? 0 : 1;
    /* The tracing context goes first and the denoiser gets one of its own, so the resource marks tell the two apart. */
    OX(t.optixPipelineDestroy(pipe)); for (int i = 0; i < 3; i++) OX(t.optixProgramGroupDestroy(pg[i]));
    OX(t.optixModuleDestroy(mod)); { OptixDeviceContext dc_ = oc; oc = NULL; OX(t.optixDeviceContextDestroy(dc_)); }
    *at_trace = res_mark(again ? "after_optix_trace_ctx_destroy_2" : "after_optix_trace_ctx_destroy");
    /* denoiser (HDR model, no guide layers), in the second use only: a flat 0.5 image with +-0.2 of deterministic noise;
     * the CPU checks that every output value is finite, that the mean stayed and that the variance fell. A refusal is
     * reported, not fatal. */
    if (again) {
        OX(t.optixDeviceContextCreate((CUcontext)ctx, &dco, &oc));
        OX(t.optixDeviceContextSetCacheEnabled(oc, 0));
        MARK("after_optix_denoise_ctx_create");
        enum { DW = 64, DH = 64 }; static float in[DW * DH * 4], dn[DW * DH * 4];
        uint32_t seed = 12345u; double vin = 0;
        for (int i = 0; i < DW * DH; i++) for (int ch = 0; ch < 4; ch++) {
            seed = seed * 1664525u + 1013904223u; float n = ch < 3 ? ((seed >> 8) / 16777216.0f - 0.5f) * 0.4f : 0.5f;
            in[4 * i + ch] = ch < 3 ? 0.5f + n : 1.f; if (ch < 3) vin += (double)n * n; }
        vin /= DW * DH * 3;
        OptixDenoiserOptions dopt; memset(&dopt, 0, sizeof dopt); OptixDenoiser den = NULL; OptixDenoiserSizes ds; memset(&ds, 0, sizeof ds);
        unsigned long long dst = 0, dsc = 0, din = 0, dno = 0; const char *step = "optixDenoiserCreate"; double td = now_ms();
        OptixResult r = t.optixDenoiserCreate(oc, OPTIX_DENOISER_MODEL_KIND_HDR, &dopt, &den);
        if (!r) { step = "optixDenoiserComputeMemoryResources"; r = t.optixDenoiserComputeMemoryResources(den, DW, DH, &ds); }
        if (!r) {
            CU(cuMemAlloc_v2(&dst, ds.stateSizeInBytes)); CU(cuMemAlloc_v2(&dsc, ds.withoutOverlapScratchSizeInBytes));
            CU(cuMemAlloc_v2(&din, sizeof in)); CU(cuMemAlloc_v2(&dno, sizeof dn)); CU(cuMemcpyHtoD_v2(din, in, sizeof in));
            step = "optixDenoiserSetup"; r = t.optixDenoiserSetup(den, NULL, DW, DH, dst, ds.stateSizeInBytes, dsc, ds.withoutOverlapScratchSizeInBytes);
        }
        if (!r) {
            OptixDenoiserParams dp; memset(&dp, 0, sizeof dp); OptixDenoiserGuideLayer gl; memset(&gl, 0, sizeof gl);
            OptixDenoiserLayer ly; memset(&ly, 0, sizeof ly);
            ly.input.data = din; ly.input.width = DW; ly.input.height = DH; ly.input.rowStrideInBytes = DW * 16; ly.input.pixelStrideInBytes = 16;
            ly.input.format = OPTIX_PIXEL_FORMAT_FLOAT4; ly.output = ly.input; ly.output.data = dno;
            step = "optixDenoiserInvoke";
            r = t.optixDenoiserInvoke(den, NULL, &dp, dst, ds.stateSizeInBytes, &gl, &ly, 1, 0, 0, dsc, ds.withoutOverlapScratchSizeInBytes);
        }
        if (!r) {
            CU(cuStreamSynchronize(NULL)); CU(cuMemcpyDtoH_v2(dn, dno, sizeof dn));
            double mean = 0, vout = 0; int finite = 1;
            for (int i = 0; i < DW * DH; i++) for (int ch = 0; ch < 3; ch++) { float v = dn[4 * i + ch]; if (!(v == v) || v > 1e6f || v < -1e6f) finite = 0; mean += v; }
            mean /= DW * DH * 3;
            for (int i = 0; i < DW * DH; i++) for (int ch = 0; ch < 3; ch++) { double d = dn[4 * i + ch] - mean; vout += d * d; }
            vout /= DW * DH * 3;
            const int ok = finite && fabs(mean - 0.5) < 0.05 && vout < vin * 0.5;
            printf("RT_PROBE %s_DENOISE %s mean %.4f variance %.6f -> %.6f (state %zu, scratch %zu bytes) in %.1f ms\n", tag, ok ? "PASS" : "FAIL",
                   mean, vin, vout, ds.stateSizeInBytes, ds.withoutOverlapScratchSizeInBytes, now_ms() - td);
        } else printf("RT_PROBE %s_DENOISE REFUSED %s = %d (%s)\n", tag, step, (int)r, t.optixGetErrorName ? t.optixGetErrorName(r) : "?");
        fflush(stdout);
        if (den) OX(t.optixDenoiserDestroy(den));
        if (dno) CU(cuMemFree_v2(dno));
        if (din) CU(cuMemFree_v2(din));
        if (dsc) CU(cuMemFree_v2(dsc));
        if (dst) CU(cuMemFree_v2(dst));
        SHOW("after_optix_denoise");
        MARK("after_optix_denoise");
        if (oc) { OptixDeviceContext dc_ = oc; oc = NULL; OX(t.optixDeviceContextDestroy(dc_)); }
        MARK("after_optix_ctx_destroy");
    }
    CU(cuMemFree_v2(dparams)); CU(cuMemFree_v2(dout)); CU(cuMemFree_v2(dsbt)); CU(cuMemFree_v2(dgas)); CU(cuMemFree_v2(dtemp)); CU(cuMemFree_v2(dv));
    CU(cuCtxSetCurrent(NULL)); CU(cuDevicePrimaryCtxRelease_v2(dev));
    /* Still active after our only release: someone else in the process holds a retain of the primary context. */
    { unsigned fl_ = 0; int act_ = -1; CU(cuDevicePrimaryCtxGetState(dev, &fl_, &act_)); printf("RT_PROBE %s_PRIMARY_CTX after_release active=%d\n", tag, act_); }
#undef CU
#undef OX
    SHOW("after_optix");
    MARK("after_optix");
    { struct timespec ts_ = { 1, 0 }; nanosleep(&ts_, NULL); }
    MARK("after_optix_settle");
#undef MARK
#undef SHOW
    return rc;
}
static int optix_phase(void) {
    struct res first = { -1, -1, -1, -1, -1 }, second = first;
    int rc = optix_pass(0, &first);
    if (rc) { printf("RT_PROBE OPTIX again SKIP the first time ended with %d\n", rc); fflush(stdout); return rc; }
    int k = optix_pass(1, &second);
    if (k) printf("RT_PROBE OPTIX again FAIL the second time ended with %d\n", k);
    else {
        const int same = first.rm_live >= 0 && first.rm_live == second.rm_live;
        printf("RT_PROBE OPTIX again %s rm_live %lld -> %lld, fds %d -> %d, sockets %d -> %d, threads %d -> %d\n", same ? "PASS" : "LEAK",
               first.rm_live, second.rm_live, first.fds, second.fds, first.sockets, second.sockets, first.threads, second.threads);
        if (!same) k = 1;
    }
    fflush(stdout);
    return k;
}
#else
static int optix_phase(void) { printf("RT_PROBE OPTIX_SKIP built without the OptiX SDK headers (NVG_OPTIX_INCLUDE)\n"); return 0; }
#endif
