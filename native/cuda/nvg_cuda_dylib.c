/* libcuda.dylib (and, built from this same file, the CUDA toolkit's libraries: libcudart.dylib, ...): the CUDA
 * driver API for programs of this system.
 *
 * NVIDIA's own libcuda.so runs inside the in-process runtime (libnvg_vulkan.dylib and its libnvg_abi), over the RM and
 * nvidia-uvm of this machine. This library only connects a native program to it: each exported cu* function is a
 * trampoline (nvg_cuda_stubs.S, generated from the vendor library's export list) that jumps to the vendor function of
 * the same name, resolved here on first use. Nothing of CUDA is implemented or answered here.
 *
 * The runtime is looked for, in this order: NVG_CUDA_RUNTIME (a path to libnvg_vulkan.dylib), next to this library,
 * and the installed one. When it cannot be loaded, or the vendor library is refused, every function returns
 * CUDA_ERROR_NO_DEVICE (100) and the reason is written once to stderr: there is no device a program could use. */
#ifndef __APPLE__
#define _GNU_SOURCE   /* dladdr on the Linux test build */
#endif
#include <dlfcn.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nvg_cuda_names.h"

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

static int no_device(void) { return 100; }             /* CUDA_ERROR_NO_DEVICE, cudaErrorNoDevice */
static int no_video_api(void) { return 1; }            /* NV_ENC_ERR_NO_ENCODE_DEVICE, NV_OF_ERR_OF_NOT_AVAILABLE */
static int no_cl_platform(void) { return -1001; }      /* CL_PLATFORM_NOT_FOUND_KHR */
static void *no_cl_object(void) { return NULL; }       /* OpenCL calls that return a handle or a pointer */
static const char *no_device_text(void) { return "CUDA is not available on this system (see stderr)"; }   /* the functions that return text */

static void *open_runtime(char *tried, size_t cap)
{
    char near[1024] = ""; Dl_info info; const char *e = getenv("NVG_CUDA_RUNTIME");
    if (dladdr((const void *)open_runtime, &info) && info.dli_fname) {
        const char *s = strrchr(info.dli_fname, '/');
        if (s && (size_t)(s - info.dli_fname) + sizeof "/" RUNTIME_NAME <= sizeof near) snprintf(near, sizeof near, "%.*s/%s", (int)(s - info.dli_fname), info.dli_fname, RUNTIME_NAME);
    }
    const char *cand[3] = { e && *e ? e : NULL, near[0] ? near : NULL, RUNTIME_INSTALLED };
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
    if (!g_guest) fprintf(stderr, NVG_DYLIB_NAME ": CUDA is not available: %s\n", g_why);
}

/* Called by a lazy entry with the slot's index; returns where to jump and remembers it in the slot. */
HIDDEN void *nvg_cuda_resolve(unsigned long idx)
{
    pthread_once(&g_once, start);
    void *p = NULL;
    if (idx < NVG_CUDA_COUNT && g_guest) p = g_dlsym(g_guest, nvg_cuda_names[idx]);
    if (!p) {
        const char *n = idx < NVG_CUDA_COUNT ? nvg_cuda_names[idx] : "";
        if (!strncmp(n, "NvEncodeAPI", 11) || !strncmp(n, "NvOF", 4)) return (void *)no_video_api;
        if (!strncmp(n, "cl", 2) && n[2] >= 'A' && n[2] <= 'Z')   /* cuda* names have a lower case letter there */
            return !strncmp(n, "clCreate", 8) || !strncmp(n, "clEnqueueMap", 12) || !strncmp(n, "clSVMAlloc", 10) ||
                   strstr(n, "ExtensionFunctionAddress") ? (void *)no_cl_object : (void *)no_cl_platform;
        return strstr(n, "GetErrorName") || strstr(n, "GetErrorString") ? (void *)no_device_text : (void *)no_device;
    }                  /* not remembered: nothing else can change, but the slot stays lazy */
    __atomic_store_n(&nvg_cuda_slots[idx], p, __ATOMIC_RELEASE);
    return p;
}

/* Why CUDA is unavailable ("" when it is available or nothing was called yet): for diagnostics and the tests. */
__attribute__((visibility("default"))) const char *nvg_cuda_dylib_status_v1(void) { return g_why; }
