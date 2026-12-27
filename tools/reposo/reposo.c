/* SPDX-License-Identifier: GPL-3.0-only
 * reposo: a CUDA program that works for a while and then stays idle with its context alive, the case where libcuda's
 * boost used to keep the card at high clocks.   reposo <work seconds> <idle seconds> */
#include <stdio.h>
#include <stdlib.h>
#include <sys/time.h>
#include <unistd.h>
#include "reposo_ptx.h"
typedef unsigned long long dptr;
int cuInit(unsigned); int cuDeviceGet(int *, int); int cuDevicePrimaryCtxRetain(void **, int); int cuCtxSetCurrent(void *);
int cuCtxSynchronize(void); int cuModuleLoadData(void **, const void *); int cuModuleGetFunction(void **, void *, const char *);
int cuMemAlloc_v2(dptr *, size_t); int cuGetErrorName(int, const char **);
int cuLaunchKernel(void *, unsigned, unsigned, unsigned, unsigned, unsigned, unsigned, unsigned, void *, void **, void **);
#define CU(c) do { int e_ = (c); if (e_) { const char *n_ = "?"; cuGetErrorName(e_, &n_); printf("REPOSO FAIL %s = %d (%s)\n", #c, e_, n_); return 4; } } while (0)
static double now(void) { struct timeval t; gettimeofday(&t, NULL); return t.tv_sec + t.tv_usec / 1e6; }
int main(int argc, char **argv)
{
    const int work = argc > 1 ? atoi(argv[1]) : 8, idle = argc > 2 ? atoi(argv[2]) : 30;
    setvbuf(stdout, NULL, _IOLBF, 0);
    int dev = 0; void *ctx = NULL, *mod = NULL, *fn = NULL; dptr d = 0; unsigned rounds = 20000; void *params[2] = { &d, &rounds };
    CU(cuInit(0)); CU(cuDeviceGet(&dev, 0)); CU(cuDevicePrimaryCtxRetain(&ctx, dev)); CU(cuCtxSetCurrent(ctx));
    CU(cuModuleLoadData(&mod, reposo_ptx)); CU(cuModuleGetFunction(&fn, mod, "spin")); CU(cuMemAlloc_v2(&d, 1024));
    printf("REPOSO work\n");
    long launches = 0; const double t0 = now();
    while (now() - t0 < work) { CU(cuLaunchKernel(fn, 2048, 1, 1, 256, 1, 1, 0, NULL, params, NULL)); CU(cuCtxSynchronize()); launches++; }
    printf("REPOSO rate %.1f launches/s\n", launches / (now() - t0));
    printf("REPOSO idle\n");
    sleep((unsigned)idle);
    return 0;
}
