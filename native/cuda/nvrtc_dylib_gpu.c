/* GPU check of libnvrtc.dylib (NVIDIA's run-time compiler, libnvrtc.so.12, behind trampolines) with libcuda.dylib,
 * from a native program: CUDA C++ source compiled to PTX here and now, loaded by the driver, run on the GPU and
 * every word checked by CPU. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef unsigned long long dptr;
int nvrtcVersion(int *, int *); const char *nvrtcGetErrorString(int);
int nvrtcCreateProgram(void **, const char *, const char *, int, const char *const *, const char *const *);
int nvrtcCompileProgram(void *, int, const char *const *); int nvrtcGetPTXSize(void *, size_t *); int nvrtcGetPTX(void *, char *);
int nvrtcGetProgramLogSize(void *, size_t *); int nvrtcGetProgramLog(void *, char *); int nvrtcDestroyProgram(void **);
int cuInit(unsigned); int cuDeviceGet(int *, int); int cuDeviceGetAttribute(int *, int, int); int cuDevicePrimaryCtxRetain(void **, int); int cuDevicePrimaryCtxRelease_v2(int);
int cuCtxSetCurrent(void *); int cuCtxSynchronize(void); int cuModuleLoadData(void **, const void *); int cuModuleGetFunction(void **, void *, const char *);
int cuModuleUnload(void *); int cuMemAlloc_v2(dptr *, size_t); int cuMemFree_v2(dptr); int cuMemcpyDtoH_v2(void *, dptr, size_t); int cuGetErrorName(int, const char **);
int cuLaunchKernel(void *, unsigned, unsigned, unsigned, unsigned, unsigned, unsigned, unsigned, void *, void **, void **);
static const char src[] =
    "extern \"C\" __global__ void nvg_mix(unsigned *out, unsigned base, float scale)\n"
    "{\n"
    "    unsigned i = blockIdx.x * blockDim.x + threadIdx.x;\n"
    "    out[i] = (i * 2654435761u) ^ base ^ (unsigned)(scale * (float)(i & 255u));\n"
    "}\n";
#define NV(call) do { int e_ = (call); if (e_) { printf("NVRTC_DYLIB_GPU REFUSED %s = %d (%s)\n", #call, e_, nvrtcGetErrorString(e_)); return 4; } } while (0)
#define CU(call) do { int e_ = (call); if (e_) { const char *n_ = "?"; cuGetErrorName(e_, &n_); printf("NVRTC_DYLIB_GPU REFUSED %s = %d (%s)\n", #call, e_, n_); return 4; } } while (0)
int main(void)
{
    enum { N = 4096 }; int maj = 0, min = 0, dev = -1, good = 0; void *prog = NULL, *ctx = NULL, *mod = NULL, *fn = NULL; size_t n = 0, ln = 0; dptr d = 0;
    uint32_t base = 0x7c7c0000u; float scale = 3.0f; void *params[3] = { &d, &base, &scale }; static uint32_t words[N];
    int ma = 0, mi = 0; char arch[40];
    setvbuf(stdout, NULL, _IOLBF, 0);
    /* for the card that answers, as a program asks NVRTC for it: sm_120 on an RTX 50, sm_75 to sm_89 on the others */
    CU(cuInit(0)); CU(cuDeviceGet(&dev, 0));
    CU(cuDeviceGetAttribute(&ma, 75 /* COMPUTE_CAPABILITY_MAJOR */, dev)); CU(cuDeviceGetAttribute(&mi, 76 /* _MINOR */, dev));
    snprintf(arch, sizeof arch, "--gpu-architecture=sm_%d%d", ma, mi);
    const char *opts[] = { arch, "--std=c++17" };
    NV(nvrtcVersion(&maj, &min)); printf("libnvrtc.dylib: NVRTC %d.%d, %s\n", maj, min, arch);
    NV(nvrtcCreateProgram(&prog, src, "nvg_mix.cu", 0, NULL, NULL));
    const int ce = nvrtcCompileProgram(prog, 2, opts);
    if (!nvrtcGetProgramLogSize(prog, &ln) && ln > 1) { char *log = malloc(ln); if (log && !nvrtcGetProgramLog(prog, log)) printf("nvrtc log: %s\n", log); free(log); }
    if (ce) { printf("NVRTC_DYLIB_GPU REFUSED nvrtcCompileProgram = %d (%s)\n", ce, nvrtcGetErrorString(ce)); return 4; }
    NV(nvrtcGetPTXSize(prog, &n)); char *ptx = malloc(n); if (!ptx) return 2; NV(nvrtcGetPTX(prog, ptx)); NV(nvrtcDestroyProgram(&prog));
    printf("nvrtc: %zu bytes of PTX\n", n);
    CU(cuDevicePrimaryCtxRetain(&ctx, dev)); CU(cuCtxSetCurrent(ctx));
    CU(cuModuleLoadData(&mod, ptx)); CU(cuModuleGetFunction(&fn, mod, "nvg_mix")); CU(cuMemAlloc_v2(&d, sizeof words));
    CU(cuLaunchKernel(fn, N / 256, 1, 1, 256, 1, 1, 0, NULL, params, NULL)); CU(cuCtxSynchronize()); CU(cuMemcpyDtoH_v2(words, d, sizeof words));
    for (uint32_t i = 0; i < N; i++) good += words[i] == ((i * 2654435761u) ^ base ^ (uint32_t)(scale * (float)(i & 255u)));
    CU(cuMemFree_v2(d)); CU(cuModuleUnload(mod)); CU(cuCtxSetCurrent(NULL)); CU(cuDevicePrimaryCtxRelease_v2(dev)); free(ptx);
    printf("NVRTC_DYLIB_GPU %s CUDA C++ compiled at run time (%zu bytes of PTX), words %d/%d\n", good == N ? "PASS" : "FAIL", n, good, N);
    return good != N;
}
