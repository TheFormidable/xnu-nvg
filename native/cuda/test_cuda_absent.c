/* Host test of what the libraries answer when NVIDIA's cannot be reached (no driver, or a runtime that refuses): each
 * family has its own idea of an error, and a program has to be able to tell, and to print why. No GPU.
 *   test_cuda_absent DIR SUFFIX    the built libraries, DIR/lib<name>SUFFIX; those that were not built are skipped */
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
static int fails, checks;
static const char *dir, *suffix;
static void *of(const char *lib, const char *name)
{
    char p[1200]; snprintf(p, sizeof p, "%s/lib%s%s", dir, lib, suffix);
    void *h = dlopen(p, RTLD_NOW | RTLD_LOCAL); if (!h) return NULL;
    void *f = dlsym(h, name); if (!f) printf("FAIL lib%s has no %s\n", lib, name), fails++;
    return f;
}
static void is(const char *name, intptr_t got, intptr_t want) { checks++; if (got != want) printf("FAIL %s: %ld and not %ld\n", name, (long)got, (long)want), fails++; }
static void says(const char *name, const char *s) { checks++; if (!s || s == (const char *)100 || !strstr(s, "not available") || !strstr(s, "/absent")) printf("FAIL %s does not say why: %s\n", name, s && s != (const char *)100 ? s : "(no text)"), fails++; }
#define STATUS(lib, name, want) do { int (*f)(void *, void *, void *, int) = (int (*)(void *, void *, void *, int))of(lib, name); if (f) is(name, f(0, 0, 0, 0), want); } while (0)
#define NOTHING(lib, name) do { void *(*f)(int, void *, void *) = (void *(*)(int, void *, void *))of(lib, name); if (f) is(name, (intptr_t)f(8, 0, 0), 0); } while (0)
#define TEXT(lib, name) do { const char *(*f)(int) = (const char *(*)(int))of(lib, name); if (f) says(name, f(100)); } while (0)
#define OUT(lib, name) do { int (*f)(int, const char **) = (int (*)(int, const char **))of(lib, name); const char *s = NULL; if (f) { is(name, f(100, &s), 0); says(name, s); } } while (0)
int main(int argc, char **argv)
{
    if (argc != 3) return 2;
    dir = argv[1]; suffix = argv[2];
    STATUS("cuda", "cuInit", 100); OUT("cuda", "cuGetErrorString"); OUT("cuda", "cuGetErrorName");
    STATUS("cudart", "cudaGetDeviceCount", 100); TEXT("cudart", "cudaGetErrorString"); TEXT("cudart", "cudaGetErrorName");
    STATUS("nvidia-ml", "nvmlInit_v2", 9); STATUS("nvidia-ml", "nvmlDeviceGetCount_v2", 9); TEXT("nvidia-ml", "nvmlErrorString");
    STATUS("cublas", "cublasCreate_v2", 100); TEXT("cublas", "cublasGetStatusString"); TEXT("cublasLt", "cublasLtGetStatusString");
    STATUS("nvrtc", "nvrtcVersion", 100); TEXT("nvrtc", "nvrtcGetErrorString"); TEXT("nvfatbin", "nvFatbinGetErrorString");
    STATUS("cufft", "cufftPlan1d", 100); NOTHING("cufftw", "fftw_plan_dft_1d"); NOTHING("cufftw", "fftwf_plan_dft_2d");
    TEXT("cusparse", "cusparseGetErrorString"); TEXT("cudnn", "cudnnGetErrorString"); OUT("cupti", "cuptiGetResultString");
    /* NPP's errors are negative: a positive code is a warning, and the program goes on with an image nobody wrote */
    STATUS("nppial", "nppiAddC_8u_C1RSfs_Ctx", -2); STATUS("npps", "nppsSet_8u_Ctx", -2); NOTHING("npps", "nppsMalloc_8u"); NOTHING("nppisu", "nppiMalloc_8u_C1"); NOTHING("nppc", "nppGetLibVersion");
    STATUS("OpenCL", "clGetPlatformIDs", -1001); NOTHING("OpenCL", "clCreateContext"); STATUS("nvidia-encode", "NvEncodeAPICreateInstance", 1);
    printf("CUDA_DYLIB absent %s %d of %d answers\n", fails ? "FAIL" : "PASS", checks - fails, checks);
    return fails != 0;
}
