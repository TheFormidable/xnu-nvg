/* SPDX-License-Identifier: GPL-3.0-only */
/* Host test of native/inproc/rt_probe_optix.h (phase o of rt_probe: OptiX on libcuda's context). The phase itself is
 * the real file; libcuda, libnvoptix and the resource marks are stand-ins that keep just enough state for it: device
 * memory that is host memory, a launch that traces the triangle on the CPU, a denoiser that returns a flat image, and
 * counts that go up and down as they did on the RTX 5050 (reinicio28, 25-dic-2026: 49 RM connections before the phase,
 * +30 with a CUDA context, +1 with an OptiX device context, and 4 that stay once OptiX has been used, with 2 sockets).
 * As on the card, the library keeps a retain of the primary context from the first denoiser on. No GPU and no NVIDIA
 * code: only the OptiX SDK's headers (8.0.0), for the types.
 *   test_rt_probe_optix same        the second use, on a new CUDA context, has the count the first had
 *   test_rt_probe_optix leak        OptiX leaves 4 connections more on every new CUDA context
 *   test_rt_probe_optix refused2    optixDeviceContextCreate fails in the second use
 *   test_rt_probe_optix refused1    it fails in the first use: there is no second
 *   test_rt_probe_optix noweights   the denoiser's weights are missing (optixDenoiserCreate = 7990, as on reinicio28)
 *   test_rt_probe_optix wrong2      the second use's trace gives one wrong pixel
 * The phase's result is this program's exit status; native/tests/test_rt_probe_optix.sh checks the lines. */
#define _POSIX_C_SOURCE 200809L
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* ---- what test_rt_probe.c gives the phase ---- */
static double now_ms(void) { static double t; return t += 0.125; }
static void *(*g_dlopen)(const char *); static void *(*g_dlsym)(void *, const char *); static const char *(*g_dlerror)(void);
static void show_optional(const char *when) { (void)when; }
struct res { int fds, sockets, threads; long long rm_live; double rss_mb; };
static struct res res_mark(const char *label);
static void res_mark_fwd(const char *label) { (void)res_mark(label); }
static int no_sleep(const struct timespec *t, struct timespec *left) { (void)t; (void)left; return 0; }
#define nanosleep no_sleep   /* the phase lets the counts settle for a second: nothing to wait for here */

#include "rt_probe_optix.h"

/* ---- the stand-ins ---- */
#define H(type, id) ((type)(uintptr_t)(id))
enum { SAME, LEAK, REFUSED2, REFUSED1, NOWEIGHTS, WRONG2 };
static struct {
    int scenario;
    int ours, theirs;                  /* retains of the primary context: the probe's, and the library's from its first denoiser on */
    int cuda_contexts;                 /* primary contexts created */
    int device_contexts, live;         /* OptiX device contexts: created, and alive now */
    int kept, kept_for;                /* connections OptiX keeps for the process, and the CUDA context that last added to them */
    int launches, denoisers;
    OptixLogCallback log;
    const float *tri;                  /* the triangle's vertices, from the build input */
} w;
static int alive(void) { return w.ours + w.theirs > 0; }
static struct res res_mark(const char *label) {
    struct res r = { 29 + 15 * alive() + 2 * (w.kept > 0) + 5 * w.live, 5 + 9 * alive() + 2 * (w.kept > 0), 4 + 3 * alive(),
                     49 + 30 * alive() + w.kept + w.live, 700.0 };
    printf("RES %s fds=%d sockets=%d rm_live=%lld threads=%d rss_mb=%.1f\n", label, r.fds, r.sockets, r.rm_live, r.threads, r.rss_mb);
    return r;
}

static int c_Init(unsigned f) { (void)f; return 0; }
static int c_DeviceGet(int *d, int n) { (void)n; *d = 0; return 0; }
static int c_PrimaryCtxGetState(int d, unsigned *fl, int *active) { (void)d; *fl = 0; *active = alive(); return 0; }
static int c_PrimaryCtxRetain(void **c, int d) { (void)d; if (!alive()) w.cuda_contexts++; w.ours++; *c = &w; return 0; }
static int c_PrimaryCtxRelease(int d) { (void)d; w.ours--; return 0; }
static int c_Pointer(void *p) { (void)p; return 0; }                                   /* cuCtxSetCurrent, cuStreamSynchronize */
static int c_MemAlloc(unsigned long long *p, size_t n) { void *m = calloc(1, n ? n : 1); if (!m) return 2; *p = (unsigned long long)(uintptr_t)m; return 0; }
static int c_MemFree(unsigned long long p) { free((void *)(uintptr_t)p); return 0; }
static int c_MemcpyDtoH(void *dst, unsigned long long src, size_t n) { memcpy(dst, (const void *)(uintptr_t)src, n); return 0; }
static int c_MemcpyHtoD(unsigned long long dst, const void *src, size_t n) { memcpy((void *)(uintptr_t)dst, src, n); return 0; }
static int c_GetErrorName(int e, const char **n) { (void)e; *n = "CUDA_ERROR_UNKNOWN"; return 0; }

static const char *o_GetErrorName(OptixResult r) { return (int)r == 7990 ? "OPTIX_ERROR_INTERNAL_ERROR" : "OPTIX_ERROR_INVALID_VALUE"; }
static OptixResult o_DeviceContextCreate(CUcontext from, const OptixDeviceContextOptions *o, OptixDeviceContext *out) {
    (void)from; w.device_contexts++;
    if ((w.scenario == REFUSED1 && w.device_contexts == 1) || (w.scenario == REFUSED2 && w.device_contexts == 2)) return (OptixResult)7001;
    if (w.kept_for != w.cuda_contexts) { if (!w.kept || w.scenario == LEAK) w.kept += 4; w.kept_for = w.cuda_contexts; }
    w.live++; w.log = o->logCallbackFunction; *out = H(OptixDeviceContext, 0x100 + w.device_contexts);
    return OPTIX_SUCCESS;
}
static OptixResult o_DeviceContextDestroy(OptixDeviceContext c) { (void)c; w.live--; return OPTIX_SUCCESS; }
static OptixResult o_DeviceContextGetProperty(OptixDeviceContext c, OptixDeviceProperty p, void *v, size_t n) { (void)c; (void)p; memset(v, 0, n); return OPTIX_SUCCESS; }
static OptixResult o_SetCacheEnabled(OptixDeviceContext c, int on) { (void)c; (void)on; return OPTIX_SUCCESS; }
static OptixResult o_SetCacheLocation(OptixDeviceContext c, const char *dir) { (void)c; (void)dir; return OPTIX_SUCCESS; }
static OptixResult o_AccelComputeMemoryUsage(OptixDeviceContext c, const OptixAccelBuildOptions *o, const OptixBuildInput *in, unsigned n, OptixAccelBufferSizes *sz) {
    (void)c; (void)o; (void)in; (void)n; memset(sz, 0, sizeof *sz); sz->tempSizeInBytes = 2048; sz->outputSizeInBytes = 1024; return OPTIX_SUCCESS;
}
static OptixResult o_AccelBuild(OptixDeviceContext c, CUstream s, const OptixAccelBuildOptions *o, const OptixBuildInput *in, unsigned n, CUdeviceptr temp,
                                size_t temp_n, CUdeviceptr outb, size_t out_n, OptixTraversableHandle *h, const OptixAccelEmitDesc *e, unsigned en) {
    (void)c; (void)s; (void)o; (void)temp; (void)temp_n; (void)outb; (void)out_n; (void)e; (void)en;
    if (n != 1 || in[0].type != OPTIX_BUILD_INPUT_TYPE_TRIANGLES || in[0].triangleArray.numVertices != 3) return (OptixResult)7001;
    w.tri = (const float *)(uintptr_t)in[0].triangleArray.vertexBuffers[0]; *h = 0x7000;
    return OPTIX_SUCCESS;
}
static OptixResult o_ModuleCreate(OptixDeviceContext c, const OptixModuleCompileOptions *m, const OptixPipelineCompileOptions *p, const char *in, size_t n,
                                  char *log, size_t *log_n, OptixModule *out) {
    (void)c; (void)m; (void)p; (void)in; (void)n; (void)log; (void)log_n; *out = H(OptixModule, 0x200); return OPTIX_SUCCESS;
}
static OptixResult o_ModuleDestroy(OptixModule m) { (void)m; return OPTIX_SUCCESS; }
static OptixResult o_ProgramGroupCreate(OptixDeviceContext c, const OptixProgramGroupDesc *d, unsigned n, const OptixProgramGroupOptions *o, char *log,
                                        size_t *log_n, OptixProgramGroup *out) {
    (void)c; (void)d; (void)o; (void)log; (void)log_n; for (unsigned i = 0; i < n; i++) out[i] = H(OptixProgramGroup, 0x300 + i); return OPTIX_SUCCESS;
}
static OptixResult o_ProgramGroupDestroy(OptixProgramGroup g) { (void)g; return OPTIX_SUCCESS; }
static OptixResult o_ProgramGroupGetStackSize(OptixProgramGroup g, OptixStackSizes *ss, OptixPipeline p) { (void)g; (void)p; memset(ss, 0, sizeof *ss); return OPTIX_SUCCESS; }
static OptixResult o_PipelineCreate(OptixDeviceContext c, const OptixPipelineCompileOptions *pc, const OptixPipelineLinkOptions *pl, const OptixProgramGroup *g,
                                    unsigned n, char *log, size_t *log_n, OptixPipeline *out) {
    (void)c; (void)pc; (void)pl; (void)g; (void)n; (void)log; (void)log_n; *out = H(OptixPipeline, 0x400); return OPTIX_SUCCESS;
}
static OptixResult o_PipelineDestroy(OptixPipeline p) { (void)p; return OPTIX_SUCCESS; }
static OptixResult o_PipelineSetStackSize(OptixPipeline p, unsigned a, unsigned b, unsigned c, unsigned d) { (void)p; (void)a; (void)b; (void)c; (void)d; return OPTIX_SUCCESS; }
static OptixResult o_SbtRecordPackHeader(OptixProgramGroup g, void *header) { (void)g; memset(header, 0, OPTIX_SBT_RECORD_HEADER_SIZE); return OPTIX_SUCCESS; }
/* what the probe's programs do: one ray per pixel towards the triangle, 0x100 where it hits and 1 where it misses */
static OptixResult o_Launch(OptixPipeline p, CUstream s, CUdeviceptr params, size_t params_n, const OptixShaderBindingTable *sbt, unsigned width, unsigned height, unsigned depth) {
    (void)p; (void)s; (void)sbt; (void)depth;
    struct { unsigned long long out; unsigned w, h; unsigned long long gas; } q;
    if (params_n != sizeof q || !w.tri) return (OptixResult)7001;
    memcpy(&q, (const void *)(uintptr_t)params, sizeof q);
    if (q.w != width || q.h != height || q.gas != 0x7000) return (OptixResult)7001;
    uint32_t *out = (uint32_t *)(uintptr_t)q.out;
    for (unsigned y = 0; y < height; y++) for (unsigned x = 0; x < width; x++) {
        const double px = (x + 0.5) / width * 2 - 1, py = (y + 0.5) / height * 2 - 1; int inside = 1;
        for (int e = 0; e < 3; e++) {
            const double ax = w.tri[3 * e], ay = w.tri[3 * e + 1], bx = w.tri[3 * ((e + 1) % 3)], by = w.tri[3 * ((e + 1) % 3) + 1];
            if ((bx - ax) * (py - ay) - (by - ay) * (px - ax) < 0) inside = 0;
        }
        out[y * width + x] = inside ? 0x100u : 1u;
    }
    if (w.scenario == WRONG2 && ++w.launches == 2) out[0] = 0x100u;
    return OPTIX_SUCCESS;
}
static OptixResult o_DenoiserCreate(OptixDeviceContext c, OptixDenoiserModelKind k, const OptixDenoiserOptions *o, OptixDenoiser *out) {
    (void)c; (void)k; (void)o;
    if (w.scenario == NOWEIGHTS) {
        if (w.log) w.log(2, "DENOISER", "Unable to load denoiser weights: Could not open optix denoiser weights file /usr/share/nvidia/nvoptix.bin", NULL);
        return (OptixResult)7990;
    }
    w.denoisers++; w.theirs = 1; *out = H(OptixDenoiser, 0x500);
    return OPTIX_SUCCESS;
}
static OptixResult o_DenoiserDestroy(OptixDenoiser d) { (void)d; return OPTIX_SUCCESS; }
static OptixResult o_DenoiserComputeMemoryResources(const OptixDenoiser d, unsigned width, unsigned height, OptixDenoiserSizes *sz) {
    (void)d; (void)width; (void)height; memset(sz, 0, sizeof *sz); sz->stateSizeInBytes = sz->withoutOverlapScratchSizeInBytes = 11721056; return OPTIX_SUCCESS;
}
static OptixResult o_DenoiserSetup(OptixDenoiser d, CUstream s, unsigned width, unsigned height, CUdeviceptr st, size_t st_n, CUdeviceptr sc, size_t sc_n) {
    (void)d; (void)s; (void)width; (void)height; (void)st; (void)st_n; (void)sc; (void)sc_n; return OPTIX_SUCCESS;
}
static OptixResult o_DenoiserInvoke(OptixDenoiser d, CUstream s, const OptixDenoiserParams *p, CUdeviceptr st, size_t st_n, const OptixDenoiserGuideLayer *g,
                                    const OptixDenoiserLayer *ly, unsigned n, unsigned ox, unsigned oy, CUdeviceptr sc, size_t sc_n) {
    (void)d; (void)s; (void)p; (void)st; (void)st_n; (void)g; (void)ox; (void)oy; (void)sc; (void)sc_n;
    if (n != 1 || ly[0].output.format != OPTIX_PIXEL_FORMAT_FLOAT4) return (OptixResult)7001;
    float *out = (float *)(uintptr_t)ly[0].output.data;
    for (unsigned i = 0; i < ly[0].output.width * ly[0].output.height; i++) { out[4 * i] = out[4 * i + 1] = out[4 * i + 2] = 0.5f; out[4 * i + 3] = 1.f; }
    return OPTIX_SUCCESS;
}
static OptixResult o_Query(int abi, unsigned n, void *a, const void **b, void *table, size_t size) {
    (void)n; (void)a; (void)b;
    if (abi != OPTIX_ABI_VERSION || size != sizeof(OptixFunctionTable)) return (OptixResult)7001;
    OptixFunctionTable *t = table; memset(t, 0, sizeof *t);
    t->optixGetErrorName = o_GetErrorName; t->optixDeviceContextCreate = o_DeviceContextCreate; t->optixDeviceContextDestroy = o_DeviceContextDestroy;
    t->optixDeviceContextGetProperty = o_DeviceContextGetProperty; t->optixDeviceContextSetCacheEnabled = o_SetCacheEnabled;
    t->optixDeviceContextSetCacheLocation = o_SetCacheLocation; t->optixAccelComputeMemoryUsage = o_AccelComputeMemoryUsage; t->optixAccelBuild = o_AccelBuild;
    t->optixModuleCreate = o_ModuleCreate; t->optixModuleDestroy = o_ModuleDestroy; t->optixProgramGroupCreate = o_ProgramGroupCreate;
    t->optixProgramGroupDestroy = o_ProgramGroupDestroy; t->optixProgramGroupGetStackSize = o_ProgramGroupGetStackSize; t->optixPipelineCreate = o_PipelineCreate;
    t->optixPipelineDestroy = o_PipelineDestroy; t->optixPipelineSetStackSize = o_PipelineSetStackSize; t->optixSbtRecordPackHeader = o_SbtRecordPackHeader;
    t->optixLaunch = o_Launch; t->optixDenoiserCreate = o_DenoiserCreate; t->optixDenoiserDestroy = o_DenoiserDestroy;
    t->optixDenoiserComputeMemoryResources = o_DenoiserComputeMemoryResources; t->optixDenoiserSetup = o_DenoiserSetup; t->optixDenoiserInvoke = o_DenoiserInvoke;
    return OPTIX_SUCCESS;
}

static void *f_dlopen(const char *name) { return strcmp(name, "libcuda.so.1") && strcmp(name, "libnvoptix.so.1") ? NULL : (void *)&w; }
static const char *f_dlerror(void) { return "stand-in"; }
static void *f_dlsym(void *h, const char *name) {
    (void)h;
#define C(n, f) if (!strcmp(name, #n)) return (void *)(uintptr_t)f;
    C(cuInit, c_Init) C(cuDeviceGet, c_DeviceGet) C(cuDevicePrimaryCtxRetain, c_PrimaryCtxRetain) C(cuDevicePrimaryCtxRelease_v2, c_PrimaryCtxRelease)
    C(cuDevicePrimaryCtxGetState, c_PrimaryCtxGetState) C(cuCtxSetCurrent, c_Pointer) C(cuStreamSynchronize, c_Pointer) C(cuMemAlloc_v2, c_MemAlloc)
    C(cuMemFree_v2, c_MemFree) C(cuMemcpyDtoH_v2, c_MemcpyDtoH) C(cuMemcpyHtoD_v2, c_MemcpyHtoD) C(cuGetErrorName, c_GetErrorName)
    C(optixQueryFunctionTable, o_Query)
#undef C
    return NULL;
}

int main(int argc, char **argv) {
    static const char *const names[] = { "same", "leak", "refused2", "refused1", "noweights", "wrong2" };
    w.scenario = -1; w.kept_for = -1;
    for (int i = 0; i < 6; i++) if (argc == 2 && !strcmp(argv[1], names[i])) w.scenario = i;
    if (w.scenario < 0) { fprintf(stderr, "usage: %s same|leak|refused2|refused1|noweights|wrong2\n", argv[0]); return 64; }
    g_dlopen = f_dlopen; g_dlsym = f_dlsym; g_dlerror = f_dlerror;
    res_mark_fwd("after_cuda_vk_2");
    int rc = optix_phase();
    res_mark_fwd("done");
    printf("STANDIN cuda_contexts=%d device_contexts=%d denoisers=%d\n", w.cuda_contexts, w.device_contexts, w.denoisers);
    printf("RT_PROBE DONE rc=%d\n", rc);
    return rc;
}
