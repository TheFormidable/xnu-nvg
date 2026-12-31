/* libcuda.dylib (and, built from this same file, the CUDA toolkit's libraries: libcudart.dylib, ...): the CUDA
 * driver API for programs of this system.
 *
 * NVIDIA's own libcuda.so runs inside the in-process runtime (libnvg_vulkan.dylib and its libnvg_abi), over the RM and
 * nvidia-uvm of this machine. This library only connects a native program to it: each exported cu* function is a
 * trampoline (nvg_cuda_stubs.S, generated from the vendor library's export list) that jumps to the vendor function of
 * the same name, resolved here on first use. Nothing of CUDA is implemented or answered here.
 *
 * The runtime is looked for, in this order: NVG_CUDA_RUNTIME (a path to libnvg_vulkan.dylib), next to this library
 * (the file itself, whatever link it was reached through), and the installed one. When it cannot be loaded, or the
 * vendor library is refused, there is no device a program could use: every function returns its library's error for
 * that (CUDA_ERROR_NO_DEVICE, 100, for CUDA's), the ones that turn an error into text give the reason, and the reason
 * goes to the system's log. */
#ifndef __APPLE__
#define _GNU_SOURCE   /* dladdr on the Linux test build */
#endif
#include <dlfcn.h>
#include <limits.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nvg_cuda_names.h"
#include "../nvg_stderr.h"
#ifdef __APPLE__
#include "../../include/nvg_log.h"
#endif

#define HIDDEN __attribute__((visibility("hidden")))
#ifdef __APPLE__
#define RUNTIME_NAME "libnvg_vulkan.dylib"
#else
#define RUNTIME_NAME "libnvg_vulkan.so"
#endif
#ifndef NVG_GUEST_SONAME          /* the vendor library this one forwards to, and the name it reports itself by */
#define NVG_GUEST_SONAME "libcuda.so.1"
#define NVG_DYLIB_NAME "libcuda.dylib"
#endif
#define RUNTIME_INSTALLED "/Library/GPUBundles/NVGMetal.bundle/Contents/MacOS/" RUNTIME_NAME

HIDDEN extern void *nvg_cuda_slots[NVG_CUDA_COUNT];
static pthread_once_t g_once = PTHREAD_ONCE_INIT;
static void *g_guest;                                  /* the vendor library's handle in the runtime */
static void *(*g_dlsym)(void *, const char *);
static char g_why[512];

static const char *text(void)                          /* why, for the functions that return or write a text */
{
    static char t[sizeof g_why + 64];
    snprintf(t, sizeof t, "NVIDIA's driver is not available to this program: %s", g_why[0] ? g_why : "it has no such function");
    return t;
}
static int no_device(void) { return 100; }             /* CUDA_ERROR_NO_DEVICE, cudaErrorNoDevice; an error in cuBLAS and the rest too */
static int no_driver(void) { return 9; }               /* NVML_ERROR_DRIVER_NOT_LOADED */
static int no_npp(void) { return -2; }                 /* NPP_ERROR: NPP's positive codes are warnings */
static int no_video_api(void) { return 1; }            /* NV_ENC_ERR_NO_ENCODE_DEVICE, NV_OF_ERR_OF_NOT_AVAILABLE */
static int no_cl_platform(void) { return -1001; }      /* CL_PLATFORM_NOT_FOUND_KHR */
static void *nothing(void) { return NULL; }            /* the calls that return a handle or a pointer */
static int writes_text(int error, const char **out) { (void)error; if (out) *out = text(); return 0; }   /* cuGetErrorString and the like */
static int starts(const char *n, const char *with) { return !strncmp(n, with, strlen(with)); }
static void *unavailable(const char *n)
{
    if (starts(n, "cuGetError") || starts(n, "cuptiGetResultString") || starts(n, "cuptiGetErrorMessage")) return (void *)writes_text;
    if (strstr(n, "ErrorName") || strstr(n, "ErrorString") || strstr(n, "StatusName") || strstr(n, "StatusString")) return (void *)text;
    if (starts(n, "nvml")) return (void *)no_driver;
    if (starts(n, "npp")) return strstr(n, "Malloc") || starts(n, "nppGetLibVersion") || starts(n, "nppGetGpuName") ? (void *)nothing : (void *)no_npp;
    if (starts(n, "fftw")) return (void *)nothing;
    if (starts(n, "NvEncodeAPI") || starts(n, "NvOF")) return (void *)no_video_api;
    if (starts(n, "cl") && n[2] >= 'A' && n[2] <= 'Z')   /* cuda* names have a lower case letter there */
        return starts(n, "clCreate") || starts(n, "clEnqueueMap") || starts(n, "clSVMAlloc") || strstr(n, "ExtensionFunctionAddress") ? (void *)nothing : (void *)no_cl_platform;
    return (void *)no_device;
}

/* The path of NAME next to this library: next to the file itself, whatever link it was reached through. */
static int beside(const char *name, char *p, size_t cap)
{
    char self[PATH_MAX]; Dl_info info;
    if (!dladdr((const void *)beside, &info) || !info.dli_fname || !realpath(info.dli_fname, self)) return 0;
    const char *s = strrchr(self, '/'); int w = s ? snprintf(p, cap, "%.*s/%s", (int)(s - self), self, name) : -1;
    return w > 0 && (size_t)w < cap;
}

#ifdef NVG_BARE_NAMES                                  /* libcuda and libcudart: what a program that uses CUDA starts from */
/* Programs written for Linux open NVIDIA's driver libraries by a bare name, dlopen("libnvidia-ml.so.1"). For one of those
 * macOS looks in the program's own rpath and among what it has loaded as @rpath/NAME, and nowhere else (dyld, Loader::getLoader;
 * /usr/local/lib only for programs built with an SDK older than macOS 13). So the two they ask for are loaded under that name
 * with this library: files next to it that are the real libraries under another name, and that weigh nothing until used. */
__attribute__((constructor)) static void bare_names(void)
{
    static const char *const names[] = { "libcuda.so.1", "libnvidia-ml.so.1" };
    char p[PATH_MAX];
    for (size_t i = 0; i < sizeof names / sizeof *names; i++) if (beside(names[i], p, sizeof p)) dlopen(p, RTLD_LAZY | RTLD_LOCAL);
}
#endif

static void *open_runtime(char *tried, size_t cap)
{
    char near[PATH_MAX]; const char *e = getenv("NVG_CUDA_RUNTIME");
    const char *cand[3] = { e && *e ? e : NULL, beside(RUNTIME_NAME, near, sizeof near) ? near : NULL, RUNTIME_INSTALLED };
    for (int i = 0; i < 3; i++) {
        if (!cand[i]) continue;
        void *h = dlopen(cand[i], RTLD_NOW | RTLD_LOCAL);
        if (h) return h;
        const size_t n = strlen(tried);
        if (n < cap) snprintf(tried + n, cap - n, "%s%s", n ? ", " : "", cand[i]);
        if (i == 0) break;                             /* an explicit path is the only one tried */
    }
    return NULL;
}

static void start(void)
{
    char tried[400] = "";
    void *rt = open_runtime(tried, sizeof tried);
    if (!rt) { snprintf(g_why, sizeof g_why, "the runtime was not found (%s)", tried); goto out; }
    void *(*gopen)(const char *) = (void *(*)(const char *))dlsym(rt, "nvg_backend_guest_dlopen_v1");
    const char *(*gerr)(void) = (const char *(*)(void))dlsym(rt, "nvg_backend_guest_dlerror_v1");
    const char *(*berr)(void) = (const char *(*)(void))dlsym(rt, "nvg_backend_error_v1");
    g_dlsym = (void *(*)(void *, const char *))dlsym(rt, "nvg_backend_guest_dlsym_v1");
    if (!gopen || !g_dlsym) { snprintf(g_why, sizeof g_why, "the runtime has no guest dlopen"); goto out; }
    g_guest = gopen(NVG_GUEST_SONAME);
    if (!g_guest) {
        const char *a = gerr ? gerr() : NULL, *b = berr ? berr() : NULL;
        snprintf(g_why, sizeof g_why, "the runtime refused " NVG_GUEST_SONAME ": %s%s%s", a && *a ? a : "no reason given", b && *b ? "; " : "", b && *b ? b : "");
    }
out:
    if (g_guest) return;
    if (nvg_stderr_on()) fprintf(stderr, NVG_DYLIB_NAME ": %s\n", text());
#ifdef __APPLE__
    nvg_log(NVG_DYLIB_NAME ": %s", text());
#endif
}

/* Called by a lazy entry with the slot's index; returns where to jump and remembers it in the slot. */
HIDDEN void *nvg_cuda_resolve(unsigned long idx)
{
    pthread_once(&g_once, start);
    void *p = NULL;
    if (idx < NVG_CUDA_COUNT && g_guest) p = g_dlsym(g_guest, nvg_cuda_names[idx]);
    if (!p) return unavailable(idx < NVG_CUDA_COUNT ? nvg_cuda_names[idx] : "");   /* not remembered: the slot stays lazy */
    __atomic_store_n(&nvg_cuda_slots[idx], p, __ATOMIC_RELEASE);
    return p;
}

/* Why CUDA is unavailable ("" when it is available or nothing was called yet): for diagnostics and the tests. */
__attribute__((visibility("default"))) const char *nvg_cuda_dylib_status_v1(void) { return g_why; }
