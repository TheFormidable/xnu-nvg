/* Host test of libcuda.dylib's trampolines with a stand-in runtime (test_cuda_fake_runtime.c): arguments in integer
 * and vector registers and on the stack arrive untouched, results come back, slots are bound once, and a missing
 * runtime gives CUDA_ERROR_NO_DEVICE. No GPU. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int cuInit(unsigned);
int cuLaunchKernel(void *, unsigned, unsigned, unsigned, unsigned, unsigned, unsigned, unsigned, void *, void **, void **);
int cuEventElapsedTime(float *, void *, void *);
int cuDriverGetVersion(int *);
/* the stand-in gives this vendor name a floating-point signature, to see the vector registers pass */
double cuMemGetInfo_v2(double, double, double, double, double, double, double, double, long, long, long, long, long, long, long, long, double);
const char *nvg_cuda_dylib_status_v1(void);
extern int fake_resolved(void);
int main(int argc, char **argv)
{
    const int absent = argc > 1 && !strcmp(argv[1], "absent");
    int fail = 0, v = 0; float ms = 0;
    if (absent) {
        const int a = cuInit(0), b = cuDriverGetVersion(&v);
        printf("CUDA_DYLIB absent %s (cuInit %d, cuDriverGetVersion %d, status \"%s\")\n", a == 100 && b == 100 && nvg_cuda_dylib_status_v1()[0] ? "PASS" : "FAIL", a, b, nvg_cuda_dylib_status_v1());
        return !(a == 100 && b == 100);
    }
    void *p[2] = { &v, &ms }, *e[1] = { &fail };
    const int a = cuInit(7);
    const int l = cuLaunchKernel((void *)0x1111, 2, 3, 4, 5, 6, 7, 8, (void *)0x9999, p, e);
    const int l2 = cuLaunchKernel((void *)0x1111, 2, 3, 4, 5, 6, 7, 8, (void *)0x9999, p, e);   /* bound slot */
    const int t = cuEventElapsedTime(&ms, (void *)0xa, (void *)0xb);
    const double d = cuMemGetInfo_v2(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17.5);
    const int ok = a == 7 + 1000 && l == 11 && l2 == 11 && t == 0 && ms == 1.5f && d == 36 + 100 + 17.5 && fake_resolved() == 4 && !nvg_cuda_dylib_status_v1()[0];
    printf("CUDA_DYLIB forward %s (cuInit %d, launch %d %d, event %d %.1f, mixed %.1f, resolved %d)\n", ok ? "PASS" : "FAIL", a, l, l2, t, ms, d, fake_resolved());
    return !ok;
}
