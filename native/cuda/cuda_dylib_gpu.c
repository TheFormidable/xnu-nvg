/* GPU check of libcuda.dylib from a plain native program: nothing here knows about the runtime. It links the
 * library like any CUDA program would, loads the kernel for the card (nvg_store_image.h: the sm_120 cubin on an RTX 50,
 * PTX on the others), runs it and checks every word by CPU.
 *   cuda_dylib_gpu            one pass
 *   cuda_dylib_gpu N          N passes (context retained and released each time) */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nvg_store_image.h"
typedef unsigned long long dptr;
int cuInit(unsigned); int cuDeviceGet(int *, int); int cuDeviceGetAttribute(int *, int, int); int cuDeviceGetName(char *, int, int); int cuDriverGetVersion(int *);
int cuDevicePrimaryCtxRetain(void **, int); int cuDevicePrimaryCtxRelease_v2(int); int cuCtxSetCurrent(void *); int cuCtxSynchronize(void);
int cuModuleLoadData(void **, const void *); int cuModuleGetFunction(void **, void *, const char *); int cuModuleUnload(void *);
int cuMemAlloc_v2(dptr *, size_t); int cuMemFree_v2(dptr); int cuMemcpyDtoH_v2(void *, dptr, size_t); int cuGetErrorName(int, const char **);
int cuLaunchKernel(void *, unsigned, unsigned, unsigned, unsigned, unsigned, unsigned, unsigned, void *, void **, void **);
#define CU(call) do { int e_ = (call); if (e_) { const char *n_ = "?"; cuGetErrorName(e_, &n_); printf("CUDA_DYLIB_GPU REFUSED %s = %d (%s)\n", #call, e_, n_); return 4; } } while (0)
int main(int argc, char **argv)
{
    const int passes = argc > 1 ? atoi(argv[1]) : 1; int dev = -1, ver = 0, good = 0; char name[128] = "";
    setvbuf(stdout, NULL, _IOLBF, 0);
    int ma = 0, mi = 0; const char *what = "";
    CU(cuInit(0)); CU(cuDriverGetVersion(&ver)); CU(cuDeviceGet(&dev, 0)); CU(cuDeviceGetName(name, sizeof name, dev));
    CU(cuDeviceGetAttribute(&ma, 75 /* COMPUTE_CAPABILITY_MAJOR */, dev)); CU(cuDeviceGetAttribute(&mi, 76 /* _MINOR */, dev));
    const void *image = nvg_store_image(ma, mi, &what);
    printf("libcuda.dylib: driver %d, device \"%s\", compute capability %d.%d, kernel: %s\n", ver, name, ma, mi, what);
    for (int p = 0; p < passes; p++) {
        void *ctx = NULL, *mod = NULL, *fn = NULL; dptr d = 0; uint32_t base = 0xd11b0000u + (uint32_t)p; void *params[2] = { &d, &base }; static uint32_t words[1024];
        CU(cuDevicePrimaryCtxRetain(&ctx, dev)); CU(cuCtxSetCurrent(ctx));
        CU(cuModuleLoadData(&mod, image)); CU(cuModuleGetFunction(&fn, mod, "nvg_store")); CU(cuMemAlloc_v2(&d, sizeof words));
        CU(cuLaunchKernel(fn, 4, 1, 1, 256, 1, 1, 0, NULL, params, NULL)); CU(cuCtxSynchronize()); CU(cuMemcpyDtoH_v2(words, d, sizeof words));
        good = 0; for (uint32_t i = 0; i < 1024; i++) good += words[i] == (i ^ base);
        CU(cuMemFree_v2(d)); CU(cuModuleUnload(mod)); CU(cuCtxSetCurrent(NULL)); CU(cuDevicePrimaryCtxRelease_v2(dev));
        if (good != 1024) break;
    }
    printf("CUDA_DYLIB_GPU %s words %d/1024, %d pass(es)\n", good == 1024 ? "PASS" : "FAIL", good, passes);
    return good != 1024;
}
