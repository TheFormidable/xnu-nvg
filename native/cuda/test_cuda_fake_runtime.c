/* Stand-in for libnvg_vulkan in test_cuda_dylib: its "vendor library" is four functions that check what they receive. */
#include <string.h>
static int resolved;
__attribute__((visibility("default"))) int fake_resolved(void) { return resolved; }
static int f_init(unsigned f) { return (int)f + 1000; }
static int f_launch(void *fn, unsigned a, unsigned b, unsigned c, unsigned d, unsigned e, unsigned f, unsigned g, void *st, void **p, void **x)
{ return fn == (void *)0x1111 && a == 2 && b == 3 && c == 4 && d == 5 && e == 6 && f == 7 && g == 8 && st == (void *)0x9999 && p && p[0] && p[1] && x && x[0] ? 11 : -1; }
static int f_elapsed(float *ms, void *a, void *b) { if (a != (void *)0xa || b != (void *)0xb) return 1; *ms = 1.5f; return 0; }
static double f_mixed(double a, double b, double c, double d, double e, double f, double g, double h, long i, long j, long k, long l, long m, long n, long o, long p, double q)
{ return a + b + c + d + e + f + g + h + (double)(i + j + k + l + m + n + o + p) + q; }
__attribute__((visibility("default"))) void *nvg_backend_guest_dlopen_v1(const char *name) { return strcmp(name, "libcuda.so.1") ? NULL : (void *)&resolved; }
__attribute__((visibility("default"))) void *nvg_backend_guest_dlsym_v1(void *h, const char *name)
{
    if (h != (void *)&resolved) return NULL;
    void *r = !strcmp(name, "cuInit") ? (void *)f_init : !strcmp(name, "cuLaunchKernel") ? (void *)f_launch :
              !strcmp(name, "cuEventElapsedTime") ? (void *)f_elapsed : !strcmp(name, "cuMemGetInfo_v2") ? (void *)f_mixed : NULL;
    if (r) resolved++;
    return r;
}
__attribute__((visibility("default"))) const char *nvg_backend_guest_dlerror_v1(void) { return ""; }
