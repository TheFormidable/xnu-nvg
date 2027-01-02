/* SPDX-License-Identifier: GPL-3.0-only
 *
 * libnvg_vkpresent.dylib: NVIDIA's implicit layer VK_LAYER_NV_present (Smooth Motion, frame generation for Vulkan
 * games) for the Khronos loader on macOS. The layer is NVIDIA's unmodified libnvidia-present.so, mapped in the same
 * in-process runtime as the ICD (libnvg_vulkan.dylib); this library only hands its two entry points to the loader, which
 * does the chaining, over nvg_vkapps as over any driver. Enabled as on Linux: NVPRESENT_ENABLE_SMOOTH_MOTION=1
 * (nvg_vkpresent.json), which tools/vulkan-apps.sh sets for the session by default; without it the loader never opens
 * this library. NVPRESENT_LOG_LEVEL=4: the layer's own log.
 * If the layer cannot load, negotiation fails and the loader runs the app without it. */
#include <vulkan/vulkan.h>
#include <vulkan/vk_layer.h>
#include <dlfcn.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include "../nvg_note.h"   /* this runs inside a game: what fails goes to the system's log, not to the game's output */

#define EXPORT __attribute__((visibility("default")))
static PFN_vkGetInstanceProcAddr nv_gipa;
static PFN_vkGetDeviceProcAddr nv_gdpa;
static pthread_once_t once = PTHREAD_ONCE_INIT;

static void load(void)
{
    Dl_info di;
    char path[1024] = "";
    if (dladdr((void *)load, &di) && di.dli_fname) {
        const char *s = strrchr(di.dli_fname, '/');
        if (s && (size_t)(s - di.dli_fname) + 32 < sizeof path)
            snprintf(path, sizeof path, "%.*s/libnvg_vulkan.dylib", (int)(s - di.dli_fname), di.dli_fname);
    }
    /* the same file nvg_vkapps opens, so both share one runtime */
    void *h = path[0] ? dlopen(path, RTLD_NOW | RTLD_LOCAL) : NULL;
    if (!h) h = dlopen("/Library/GPUBundles/NVGMetal.bundle/Contents/MacOS/libnvg_vulkan.dylib", RTLD_NOW | RTLD_LOCAL);
    if (!h) { fprintf(stderr, "NVG_VKPRESENT_FAILED: no libnvg_vulkan.dylib: %s\n", dlerror()); return; }
    void *(*open_)(const char *) = (void *(*)(const char *))dlsym(h, "nvg_backend_guest_dlopen_v1");
    void *(*sym)(void *, const char *) = (void *(*)(void *, const char *))dlsym(h, "nvg_backend_guest_dlsym_v1");
    const char *(*err)(void) = (const char *(*)(void))dlsym(h, "nvg_backend_guest_dlerror_v1");
    void *m = open_ && sym ? open_("libnvidia-present.so." NVG_DRIVER) : NULL;
    if (!m) {
        const char *e = err ? err() : NULL;
        fprintf(stderr, "NVG_VKPRESENT_FAILED: libnvidia-present.so." NVG_DRIVER " not loaded: %s\n", e ? e : "no runtime support");
        return;
    }
    /* The layer runs its frame generation on CUDA (libcuda.so.1, cubins sm_89 and sm_120 inside it). When CUDA does not
     * come up on this card it is meant to fall back to a plain swapchain, but 620.85.02 then dereferences the CUDA object
     * it never made while tearing its own swapchain down (vkCreateSwapchainKHR, a NULL +0x48 in libnvidia-present's
     * swapchain: Minecraft on an RTX 4060, 2-ene). So the same question first, to NVIDIA's own libcuda: if cuInit or
     * a device count fails, the layer is not offered and the game runs without Smooth Motion, as the layer intends. */
    void *cu = open_("libcuda.so.1");
    int (*cu_init)(unsigned) = cu ? (int (*)(unsigned))sym(cu, "cuInit") : NULL;
    int (*cu_count)(int *) = cu ? (int (*)(int *))sym(cu, "cuDeviceGetCount") : NULL;
    int (*cu_get)(int *, int) = cu ? (int (*)(int *, int))sym(cu, "cuDeviceGet") : NULL;
    int (*cu_retain)(void **, int) = cu ? (int (*)(void **, int))sym(cu, "cuDevicePrimaryCtxRetain") : NULL;
    int (*cu_release)(int) = cu ? (int (*)(int))sym(cu, "cuDevicePrimaryCtxRelease_v2") : NULL;
    int cn = 0, dev = 0, cr = cu_init ? cu_init(0) : -1;
    void *ctx = NULL;
    if (!cr) cr = cu_count ? cu_count(&cn) : -1;
    if (!cr && cn > 0) cr = cu_get ? cu_get(&dev, 0) : -1;
    if (!cr && cn > 0) cr = cu_retain && cu_release ? cu_retain(&ctx, dev) : -1;   /* a context, as the layer makes one */
    if (!cr && cn > 0) cu_release(dev);
    if (cr || cn < 1) {
        fprintf(stderr, "NVG_VKPRESENT_SKIPPED: CUDA does not come up (error %d, %d devices): Smooth Motion off\n", cr, cn);
        return;
    }
    nv_gipa = (PFN_vkGetInstanceProcAddr)sym(m, "vk_nvpGetInstanceProcAddr");
    nv_gdpa = (PFN_vkGetDeviceProcAddr)sym(m, "vk_nvpGetDeviceProcAddr");
    if (!nv_gipa || !nv_gdpa) nv_gipa = NULL, nv_gdpa = NULL;
}

EXPORT VkResult vkNegotiateLoaderLayerInterfaceVersion(VkNegotiateLayerInterface *v)
{
    if (!v || v->sType != LAYER_NEGOTIATE_INTERFACE_STRUCT || v->loaderLayerInterfaceVersion < 2) return VK_ERROR_INITIALIZATION_FAILED;
    pthread_once(&once, load);
    if (!nv_gipa) return VK_ERROR_INITIALIZATION_FAILED;
    v->loaderLayerInterfaceVersion = 2;
    v->pfnGetInstanceProcAddr = nv_gipa;
    v->pfnGetDeviceProcAddr = nv_gdpa;
    v->pfnGetPhysicalDeviceProcAddr = NULL;
    return VK_SUCCESS;
}
