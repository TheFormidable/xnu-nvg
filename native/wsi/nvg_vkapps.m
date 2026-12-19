/* SPDX-License-Identifier: Apache-2.0
 *
 * libnvg_vkapps.dylib: the proprietary NVIDIA Vulkan driver for third-party macOS applications that use the Khronos
 * Vulkan loader (auditoría G5). A loader ICD: tools/vulkan-apps.sh writes the manifest that names this library.
 *
 * Everything but presentation is NVIDIA's ICD as libnvg_vulkan.dylib (the in-process facade NVGMetal also uses) serves
 * it: this library only forwards. NVIDIA's ICD knows Linux window systems only, so their extensions are hidden here and
 * replaced by VK_KHR_surface + VK_EXT_metal_surface + VK_KHR_swapchain on a CAMetalLayer:
 *
 *   swapchain image   an ordinary device-local VkImage of NVIDIA's (usage of the app | TRANSFER_SRC)
 *   present           one submit per image (waits the app's semaphores): image → host-visible buffer; when it is done
 *                     the rows go into one of three IOSurfaces of the swapchain and a CALayer inside the app's
 *                     CAMetalLayer shows it (contents; the CAMetalLayer's own contents are undefined behaviour)
 *   acquire           the next image whose copy is done; an empty submit signals the app's semaphore and fence
 *
 * Correct but not the fastest path, as in the reference driver (a host-visible copy); compute and off-screen rendering
 * are unaffected. Present modes: FIFO (one frame per vblank, CVDisplayLink), MAILBOX and IMMEDIATE (no wait, newest frame); a
 * presenter thread per swapchain waits for the copy and fills the layer, so the app's thread never waits for it. The facade
 * is never changed by any of this: NVGMetal and WindowServer do not load this library. Built without ARC (the Vulkan
 * structs carry the layer as a plain pointer). */
#define VK_USE_PLATFORM_METAL_EXT 1
#include <vulkan/vulkan.h>
#include <vulkan/vk_icd.h>
#import <Foundation/Foundation.h>
#import <QuartzCore/QuartzCore.h>
#include <IOSurface/IOSurface.h>
#include <CoreVideo/CoreVideo.h>
#include <mach/mach_time.h>
#include <os/log.h>
#include <errno.h>
#include <time.h>
#include <dlfcn.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define EXPORT __attribute__((visibility("default")))
typedef PFN_vkVoidFunction (*PFN_icd_gipa)(VkInstance, const char *);

static PFN_icd_gipa real_gipa;
static VkResult (*real_negotiate)(uint32_t *);
static pthread_once_t load_once = PTHREAD_ONCE_INIT;
/* the facade's zero-copy entry points (nvg_icd.c, the same NVGGL uses): an IOSurface plane's own video memory as memory
 * of this driver (vram_fd), its name for the kernel (refresh) and "the GPU wrote it" (dirty). All four or none. */
static int (*sf_vram_fd)(uint32_t, uint32_t, uint64_t);
static int (*sf_vram_close)(int);
static int (*sf_refresh)(uint32_t, uint32_t, uint64_t, uint32_t *, uint32_t *);
static int (*sf_dirty)(uint32_t, uint32_t, uint32_t, uint32_t *);
static void load_facade(void)
{
    Dl_info di;
    char path[1024] = "";
    if (dladdr((void *)load_facade, &di) && di.dli_fname) {
        const char *s = strrchr(di.dli_fname, '/');
        if (s && (size_t)(s - di.dli_fname) + 32 < sizeof path)
            snprintf(path, sizeof path, "%.*s/libnvg_vulkan.dylib", (int)(s - di.dli_fname), di.dli_fname);
    }
    void *h = path[0] ? dlopen(path, RTLD_NOW | RTLD_LOCAL) : NULL;
    if (!h) h = dlopen("/Library/GPUBundles/NVGMetal.bundle/Contents/MacOS/libnvg_vulkan.dylib", RTLD_NOW | RTLD_LOCAL);
    if (!h) return;
    real_gipa = (PFN_icd_gipa)dlsym(h, "vk_icdGetInstanceProcAddr");
    real_negotiate = (VkResult (*)(uint32_t *))dlsym(h, "vk_icdNegotiateLoaderICDInterfaceVersion");
    if (!real_gipa || !real_negotiate) real_gipa = NULL, real_negotiate = NULL;
    sf_vram_fd = (int (*)(uint32_t, uint32_t, uint64_t))dlsym(h, "nvg_surface_vram_fd_v1");
    sf_vram_close = (int (*)(int))dlsym(h, "nvg_surface_vram_close_v1");
    sf_refresh = (int (*)(uint32_t, uint32_t, uint64_t, uint32_t *, uint32_t *))dlsym(h, "nvg_surface_refresh_v1");
    sf_dirty = (int (*)(uint32_t, uint32_t, uint32_t, uint32_t *))dlsym(h, "nvg_surface_dirty_v1");
    if (!sf_vram_fd || !sf_vram_close || !sf_refresh || !sf_dirty) sf_vram_fd = NULL;
}
static int loaded(void) { pthread_once(&load_once, load_facade); return real_gipa != NULL; }

/* ---- extension lists ------------------------------------------------------------------------------------------------ */
/* NVIDIA's window-system extensions (X11, Wayland, DRM, displays, swapchain and its additions) cannot work here */
static int hidden_ext(const char *n)
{
    static const char *const words[] = { "surface", "display", "swapchain", "xlib", "xcb", "wayland", "drm", "present_",
                                         "colorspace", "hdr_metadata", "full_screen" };
    for (size_t i = 0; i < sizeof words / sizeof *words; i++) if (strstr(n, words[i])) return 1;
    return 0;
}
static VkResult filter_ext(VkResult r, uint32_t real_n, VkExtensionProperties *all, const VkExtensionProperties *add,
                           uint32_t nadd, uint32_t *count, VkExtensionProperties *out)
{
    if (r != VK_SUCCESS) { free(all); return r; }
    uint32_t n = 0;
    for (uint32_t i = 0; i < real_n; i++) if (!hidden_ext(all[i].extensionName)) all[n++] = all[i];
    for (uint32_t i = 0; i < nadd; i++) all[n++] = add[i];
    if (!out) { *count = n; free(all); return VK_SUCCESS; }
    const uint32_t k = *count < n ? *count : n;
    memcpy(out, all, k * sizeof *out);
    *count = k;
    free(all);
    return k < n ? VK_INCOMPLETE : VK_SUCCESS;
}
static const VkExtensionProperties inst_add[] = {
    { VK_KHR_SURFACE_EXTENSION_NAME, VK_KHR_SURFACE_SPEC_VERSION },
    { VK_EXT_METAL_SURFACE_EXTENSION_NAME, VK_EXT_METAL_SURFACE_SPEC_VERSION },
};
static const VkExtensionProperties dev_add[] = { { VK_KHR_SWAPCHAIN_EXTENSION_NAME, VK_KHR_SWAPCHAIN_SPEC_VERSION } };

/* the names this library implements are taken out before NVIDIA's ICD sees the list */
static const char **strip(const char *const *names, uint32_t n, uint32_t *out_n)
{
    const char **v = calloc(n ? n : 1, sizeof *v);
    uint32_t k = 0;
    for (uint32_t i = 0; i < n; i++)
        if (strcmp(names[i], VK_KHR_SURFACE_EXTENSION_NAME) && strcmp(names[i], VK_EXT_METAL_SURFACE_EXTENSION_NAME)
            && strcmp(names[i], VK_KHR_SWAPCHAIN_EXTENSION_NAME)) v[k++] = names[i];
    *out_n = k;
    return v;
}

static VkInstance g_instance;   /* the newest instance: physical-device queries go through it */
#define IPROC(inst, name) ((PFN_##name)real_gipa((inst), #name))

static VkResult VKAPI_CALL w_EnumerateInstanceExtensionProperties(const char *layer, uint32_t *count, VkExtensionProperties *out)
{
    if (layer) return VK_ERROR_LAYER_NOT_PRESENT;
    PFN_vkEnumerateInstanceExtensionProperties f = IPROC(NULL, vkEnumerateInstanceExtensionProperties);
    uint32_t n = 0;
    VkResult r = f(NULL, &n, NULL);
    if (r != VK_SUCCESS) return r;
    VkExtensionProperties *all = calloc(n + 2, sizeof *all);
    r = f(NULL, &n, all);
    return filter_ext(r == VK_INCOMPLETE ? VK_SUCCESS : r, n, all, inst_add, 2, count, out);
}
static VkResult VKAPI_CALL w_CreateInstance(const VkInstanceCreateInfo *ci, const VkAllocationCallbacks *a, VkInstance *inst)
{
    VkInstanceCreateInfo c = *ci;
    const char **v = strip(ci->ppEnabledExtensionNames, ci->enabledExtensionCount, &c.enabledExtensionCount);
    c.ppEnabledExtensionNames = v;
    VkResult r = IPROC(NULL, vkCreateInstance)(&c, a, inst);
    free(v);
    if (r == VK_SUCCESS) g_instance = *inst;
    return r;
}
static VkResult VKAPI_CALL w_EnumerateDeviceExtensionProperties(VkPhysicalDevice pd, const char *layer, uint32_t *count,
                                                               VkExtensionProperties *out)
{
    PFN_vkEnumerateDeviceExtensionProperties f = IPROC(g_instance, vkEnumerateDeviceExtensionProperties);
    if (layer) return f(pd, layer, count, out);
    uint32_t n = 0;
    VkResult r = f(pd, NULL, &n, NULL);
    if (r != VK_SUCCESS) return r;
    VkExtensionProperties *all = calloc(n + 1, sizeof *all);
    r = f(pd, NULL, &n, all);
    return filter_ext(r == VK_INCOMPLETE ? VK_SUCCESS : r, n, all, dev_add, 1, count, out);
}

/* ---- devices -------------------------------------------------------------------------------------------------------- */
struct dev {
    VkDevice d; VkPhysicalDevice pd; PFN_vkGetDeviceProcAddr gdpa;
    uint32_t qfam; VkQueue q; pthread_mutex_t qlock;   /* the first queue the app asked for: acquire's empty submits */
    int zc;                                            /* VK_KHR_external_memory_fd is on: zero-copy swapchains */
    struct dev *next;
};
static struct dev *devs;
static pthread_mutex_t devs_lock = PTHREAD_MUTEX_INITIALIZER;
static struct dev *dev_of(VkDevice d)
{
    pthread_mutex_lock(&devs_lock);
    struct dev *e = devs;
    while (e && e->d != d) e = e->next;
    pthread_mutex_unlock(&devs_lock);
    return e;
}
#define DPROC(dv, name) ((PFN_##name)(dv)->gdpa((dv)->d, #name))

static PFN_vkVoidFunction VKAPI_CALL w_GetDeviceProcAddr(VkDevice d, const char *name);
static VkResult VKAPI_CALL w_CreateDevice(VkPhysicalDevice pd, const VkDeviceCreateInfo *ci, const VkAllocationCallbacks *a,
                                          VkDevice *out)
{
    VkDeviceCreateInfo c = *ci;
    const char **v = strip(ci->ppEnabledExtensionNames, ci->enabledExtensionCount, &c.enabledExtensionCount);
    c.ppEnabledExtensionNames = v;
    /* zero-copy presentation imports IOSurface video memory (OPAQUE_FD): the device needs external_memory_fd; asked only
     * when the facade has the surface entry points, and without it on a refusal (the CPU copy then) */
    int zc = 0;
    if (sf_vram_fd) {
        int have = 0;
        for (uint32_t i = 0; i < c.enabledExtensionCount; i++) have |= !strcmp(v[i], VK_KHR_EXTERNAL_MEMORY_FD_EXTENSION_NAME);
        const char **w = calloc(c.enabledExtensionCount + 1, sizeof *w);
        if (w) {
            memcpy(w, v, c.enabledExtensionCount * sizeof *w);
            uint32_t n = c.enabledExtensionCount;
            if (!have) w[n++] = VK_KHR_EXTERNAL_MEMORY_FD_EXTENSION_NAME;
            VkDeviceCreateInfo z = c; z.enabledExtensionCount = n; z.ppEnabledExtensionNames = w;
            zc = IPROC(g_instance, vkCreateDevice)(pd, &z, a, out) == VK_SUCCESS;
            free(w);
        }
    }
    VkResult r = zc ? VK_SUCCESS : IPROC(g_instance, vkCreateDevice)(pd, &c, a, out);
    free(v);
    if (r != VK_SUCCESS) return r;
    struct dev *e = calloc(1, sizeof *e);
    e->zc = zc;
    e->d = *out; e->pd = pd;
    e->gdpa = IPROC(g_instance, vkGetDeviceProcAddr);
    e->qfam = ci->queueCreateInfoCount ? ci->pQueueCreateInfos[0].queueFamilyIndex : 0;
    pthread_mutex_init(&e->qlock, NULL);
    DPROC(e, vkGetDeviceQueue)(e->d, e->qfam, 0, &e->q);
    pthread_mutex_lock(&devs_lock);
    e->next = devs; devs = e;
    pthread_mutex_unlock(&devs_lock);
    return VK_SUCCESS;
}
static void VKAPI_CALL w_DestroyDevice(VkDevice d, const VkAllocationCallbacks *a)
{
    struct dev *e = NULL;
    pthread_mutex_lock(&devs_lock);
    for (struct dev **p = &devs; *p; p = &(*p)->next) if ((*p)->d == d) { e = *p; *p = e->next; break; }
    pthread_mutex_unlock(&devs_lock);
    PFN_vkDestroyDevice f = e ? DPROC(e, vkDestroyDevice) : IPROC(g_instance, vkDestroyDevice);
    if (f) f(d, a);
    if (e) { pthread_mutex_destroy(&e->qlock); free(e); }
}

/* ---- surfaces ------------------------------------------------------------------------------------------------------- */
/* the loader's own VkIcdSurfaceMetal has the same layout, so a surface it made works here too */
static VkResult VKAPI_CALL w_CreateMetalSurfaceEXT(VkInstance i, const VkMetalSurfaceCreateInfoEXT *ci,
                                                  const VkAllocationCallbacks *a, VkSurfaceKHR *out)
{
    (void)i; (void)a;
    if (!ci->pLayer) return VK_ERROR_INITIALIZATION_FAILED;
    VkIcdSurfaceMetal *s = calloc(1, sizeof *s);
    if (!s) return VK_ERROR_OUT_OF_HOST_MEMORY;
    s->base.platform = VK_ICD_WSI_PLATFORM_METAL;
    s->pLayer = ci->pLayer;
    CFRetain((CFTypeRef)s->pLayer);
    *out = (VkSurfaceKHR)(uintptr_t)s;
    return VK_SUCCESS;
}
static void VKAPI_CALL w_DestroySurfaceKHR(VkInstance i, VkSurfaceKHR surface, const VkAllocationCallbacks *a)
{
    (void)i; (void)a;
    VkIcdSurfaceMetal *s = (VkIcdSurfaceMetal *)(uintptr_t)surface;
    if (!s) return;
    if (s->pLayer) CFRelease((CFTypeRef)s->pLayer);
    free(s);
}
static CAMetalLayer *layer_of(VkSurfaceKHR surface)
{
    VkIcdSurfaceMetal *s = (VkIcdSurfaceMetal *)(uintptr_t)surface;
    return s && s->base.platform == VK_ICD_WSI_PLATFORM_METAL ? (CAMetalLayer *)s->pLayer : nil;
}
static VkExtent2D layer_extent(CALayer *l)
{
    CGSize sz = { 0, 0 };
    if ([l respondsToSelector:@selector(drawableSize)]) sz = ((CAMetalLayer *)l).drawableSize;
    if (sz.width < 1 || sz.height < 1) {
        CGFloat k = l.contentsScale > 0 ? l.contentsScale : 1;
        sz = CGSizeMake(l.bounds.size.width * k, l.bounds.size.height * k);
    }
    VkExtent2D e = { (uint32_t)(sz.width + 0.5), (uint32_t)(sz.height + 0.5) };
    return e;
}
static VkResult VKAPI_CALL w_GetPhysicalDeviceSurfaceSupportKHR(VkPhysicalDevice pd, uint32_t fam, VkSurfaceKHR s, VkBool32 *ok)
{
    (void)pd; (void)fam;
    *ok = layer_of(s) != nil;   /* every family can copy */
    return VK_SUCCESS;
}
static VkResult VKAPI_CALL w_GetPhysicalDeviceSurfaceCapabilitiesKHR(VkPhysicalDevice pd, VkSurfaceKHR s, VkSurfaceCapabilitiesKHR *c)
{
    (void)pd;
    CAMetalLayer *l = layer_of(s);
    if (!l) return VK_ERROR_SURFACE_LOST_KHR;
    memset(c, 0, sizeof *c);
    c->minImageCount = 2; c->maxImageCount = 8;
    c->currentExtent = layer_extent(l);
    c->minImageExtent = (VkExtent2D){ 1, 1 };
    c->maxImageExtent = (VkExtent2D){ 16384, 16384 };
    c->maxImageArrayLayers = 1;
    c->supportedTransforms = c->currentTransform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
    c->supportedCompositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR | VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR;
    c->supportedUsageFlags = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT
                           | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT;
    return VK_SUCCESS;
}
static VkResult VKAPI_CALL w_GetPhysicalDeviceSurfaceFormatsKHR(VkPhysicalDevice pd, VkSurfaceKHR s, uint32_t *n, VkSurfaceFormatKHR *out)
{
    (void)pd; (void)s;
    static const VkSurfaceFormatKHR f[] = { { VK_FORMAT_B8G8R8A8_UNORM, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR },
                                            { VK_FORMAT_B8G8R8A8_SRGB, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR } };
    if (!out) { *n = 2; return VK_SUCCESS; }
    const uint32_t k = *n < 2 ? *n : 2;
    memcpy(out, f, k * sizeof *f);
    *n = k;
    return k < 2 ? VK_INCOMPLETE : VK_SUCCESS;
}
static VkResult VKAPI_CALL w_GetPhysicalDeviceSurfacePresentModesKHR(VkPhysicalDevice pd, VkSurfaceKHR s, uint32_t *n, VkPresentModeKHR *out)
{
    (void)pd; (void)s;
    /* FIFO paces to the display; MAILBOX and IMMEDIATE never wait and the newest frame is shown (a layer cannot tear) */
    static const VkPresentModeKHR modes[] = { VK_PRESENT_MODE_FIFO_KHR, VK_PRESENT_MODE_MAILBOX_KHR, VK_PRESENT_MODE_IMMEDIATE_KHR };
    const uint32_t all = sizeof modes / sizeof *modes;
    if (!out) { *n = all; return VK_SUCCESS; }
    const uint32_t k = *n < all ? *n : all;
    for (uint32_t i = 0; i < k; i++) out[i] = modes[i];
    *n = k;
    return k < all ? VK_INCOMPLETE : VK_SUCCESS;
}

/* ---- swapchains ----------------------------------------------------------------------------------------------------- */
#define NSURF 3
struct img { VkImage im; VkDeviceMemory mem; VkBuffer buf; VkDeviceMemory bmem; void *map; VkCommandBuffer cb; VkFence done;
             int acquired, copying; uint32_t z; };
struct sc {
    struct dev *dv; CAMetalLayer *layer; VkExtent2D ext; VkFormat fmt; int coherent; VkDeviceSize pitch, bytes;
    uint32_t n, next; struct img *im; VkCommandPool pool; uint32_t pool_fam;
    IOSurfaceRef surf[NSURF]; uint32_t cur, shown;
    /* FIFO: one frame per refresh of the display (vblank from a CVDisplayLink); the present waits for the next one */
    CVDisplayLinkRef link; pthread_mutex_t vlock; pthread_cond_t vcond; uint64_t vblank, shown_at; int vinit;
    /* the presenter thread: QueuePresent only submits the copy and queues the image; this thread waits for the copy,
     * paces FIFO and fills the layer, so the app's thread never waits for the GPU or copies 8 MB per frame */
    /* NVG_VKAPPS stats, every 2 s to the unified log: frames presented by the app, shown, dropped (MAILBOX), and the mean
     * time of each step of the presenter (fence wait, vblank wait, copy to the IOSurface, CoreAnimation commit) */
    uint64_t st_t0, st_pres, st_shown, st_drop, st_fence, st_vsync, st_copy, st_commit;
    /* zero-copy: the frame is copied by the GPU into the video memory of one of nz IOSurfaces (never the one the layer
     * shows, nor one still queued), the kernel is told the GPU wrote it, and the layer takes the IOSurface: no CPU copy
     * and WindowServer reads video memory. zc 0: the CPU copy (host buffer + memcpy) as before. */
    int zc; uint32_t nz, zshown;
    struct zsurf { IOSurfaceRef surf; uint32_t id, block, refs; VkBuffer buf; VkDeviceMemory mem; uint64_t row, bytes; } zs[10];
    VkPresentModeKHR mode; pthread_t th; pthread_mutex_t qlock; pthread_cond_t qcond; uint32_t *q; uint32_t qn; int qinit, th_on, stop;
};
static void *presenter(void *arg);
static uint64_t now_ns(void)
{
    static mach_timebase_info_data_t tb;
    if (!tb.denom) mach_timebase_info(&tb);
    return mach_absolute_time() * tb.numer / tb.denom;
}
static CVReturn vblank_cb(CVDisplayLinkRef l, const CVTimeStamp *now, const CVTimeStamp *out, CVOptionFlags fi, CVOptionFlags *fo, void *ctx)
{
    (void)l; (void)now; (void)out; (void)fi; (void)fo;
    struct sc *s = ctx;
    pthread_mutex_lock(&s->vlock);
    s->vblank++;
    pthread_cond_broadcast(&s->vcond);
    pthread_mutex_unlock(&s->vlock);
    return kCVReturnSuccess;
}
static void vsync_start(struct sc *s)
{
    pthread_mutex_init(&s->vlock, NULL);
    pthread_cond_init(&s->vcond, NULL);
    s->vinit = 1;
    if (CVDisplayLinkCreateWithActiveCGDisplays(&s->link) != kCVReturnSuccess) { s->link = NULL; return; }
    CVDisplayLinkSetOutputCallback(s->link, vblank_cb, s);
    if (CVDisplayLinkStart(s->link) != kCVReturnSuccess) { CVDisplayLinkRelease(s->link); s->link = NULL; }
}
/* FIFO (the only mode offered): at most one frame shown per vblank. Without it the app ran unthrottled (Minecraft
 * counted 145-200 fps on a 100 Hz display) and the layer showed whichever frame was newest at each refresh, so motion
 * stepped unevenly. Waits for the vblank after the last shown frame; 50 ms at most (display asleep, link stalled). */
static void vsync_wait(struct sc *s)
{
    if (!s->link) return;
    pthread_mutex_lock(&s->vlock);
    struct timespec t;
    clock_gettime(CLOCK_REALTIME, &t);
    t.tv_nsec += 50 * 1000000L;
    if (t.tv_nsec >= 1000000000L) { t.tv_sec++; t.tv_nsec -= 1000000000L; }
    while (s->vblank <= s->shown_at)
        if (pthread_cond_timedwait(&s->vcond, &s->vlock, &t) == ETIMEDOUT) break;
    s->shown_at = s->vblank;
    pthread_mutex_unlock(&s->vlock);
}
static uint32_t mem_type(struct dev *dv, uint32_t bits, VkMemoryPropertyFlags want)
{
    VkPhysicalDeviceMemoryProperties mp;
    IPROC(g_instance, vkGetPhysicalDeviceMemoryProperties)(dv->pd, &mp);
    for (uint32_t i = 0; i < mp.memoryTypeCount; i++)
        if ((bits & (1u << i)) && (mp.memoryTypes[i].propertyFlags & want) == want) return i;
    return UINT32_MAX;
}
static int mem_coherent(struct dev *dv, uint32_t t)
{
    VkPhysicalDeviceMemoryProperties mp;
    IPROC(g_instance, vkGetPhysicalDeviceMemoryProperties)(dv->pd, &mp);
    return (mp.memoryTypes[t].propertyFlags & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) != 0;
}
static void sc_free(struct sc *s, const VkAllocationCallbacks *a)
{
    struct dev *dv = s->dv;
    if (s->im) {
        for (uint32_t i = 0; i < s->n; i++) {
            struct img *m = &s->im[i];
            if (m->done) { DPROC(dv, vkWaitForFences)(dv->d, 1, &m->done, VK_TRUE, UINT64_MAX); DPROC(dv, vkDestroyFence)(dv->d, m->done, a); }
            if (m->buf) DPROC(dv, vkDestroyBuffer)(dv->d, m->buf, a);
            if (m->bmem) DPROC(dv, vkFreeMemory)(dv->d, m->bmem, a);
            if (m->im) DPROC(dv, vkDestroyImage)(dv->d, m->im, a);
            if (m->mem) DPROC(dv, vkFreeMemory)(dv->d, m->mem, a);
        }
        free(s->im);
    }
    if (s->th_on) {
        pthread_mutex_lock(&s->qlock); s->stop = 1; pthread_cond_broadcast(&s->qcond); pthread_mutex_unlock(&s->qlock);
        pthread_join(s->th, NULL);
    }
    if (s->qinit) { pthread_cond_destroy(&s->qcond); pthread_mutex_destroy(&s->qlock); }
    free(s->q);
    if (s->link) { CVDisplayLinkStop(s->link); CVDisplayLinkRelease(s->link); }   /* Stop returns after the callback */
    if (s->vinit) { pthread_cond_destroy(&s->vcond); pthread_mutex_destroy(&s->vlock); }
    for (uint32_t z = 0; z < s->nz; z++) {
        if (s->zs[z].buf) DPROC(dv, vkDestroyBuffer)(dv->d, s->zs[z].buf, a);
        if (s->zs[z].mem) DPROC(dv, vkFreeMemory)(dv->d, s->zs[z].mem, a);
        if (s->zs[z].surf) CFRelease(s->zs[z].surf);
    }
    if (s->pool) DPROC(dv, vkDestroyCommandPool)(dv->d, s->pool, a);
    for (int i = 0; i < NSURF; i++) if (s->surf[i]) CFRelease(s->surf[i]);
    if (s->layer) CFRelease((CFTypeRef)s->layer);
    free(s);
}
static IOSurfaceRef new_surface(VkExtent2D e)
{
    @autoreleasepool {
        NSDictionary *p = @{ (id)kIOSurfaceWidth: @(e.width), (id)kIOSurfaceHeight: @(e.height), (id)kIOSurfaceBytesPerElement: @4,
                             (id)kIOSurfacePixelFormat: @((uint32_t)'BGRA') };
        return IOSurfaceCreate((CFDictionaryRef)p);
    }
}
static IOSurfaceRef new_surface_row(VkExtent2D e, size_t row)
{
    @autoreleasepool {
        NSDictionary *p = @{ (id)kIOSurfaceWidth: @(e.width), (id)kIOSurfaceHeight: @(e.height), (id)kIOSurfaceBytesPerElement: @4,
                             (id)kIOSurfaceBytesPerRow: @(row), (id)kIOSurfacePixelFormat: @((uint32_t)'BGRA') };
        return IOSurfaceCreate((CFDictionaryRef)p);
    }
}
static void zc_log(const char *fmt, ...)
{
    static os_log_t h;
    if (!h) h = os_log_create("com.theformidable.xnu-nvg.metal", "vkapps");
    char t[512];
    va_list ap; va_start(ap, fmt); vsnprintf(t, sizeof t, fmt, ap); va_end(ap);
    os_log(h, "%{public}s", t);
}
/* Zero-copy surfaces, as NVGGL's present surface (rows of 256 bytes, whole pages; vram_fd, import, refresh for the
 * block). 1 when all nz are ready; 0 (nothing kept, the CPU copy) when any step is refused, with the step logged. */
static int zc_setup(struct sc *s, const VkAllocationCallbacks *a)
{
    struct dev *dv = s->dv;
    if (!dv->zc || !sf_vram_fd) return 0;
    const uint64_t row = ((uint64_t)s->ext.width * 4 + 255) & ~(uint64_t)255;
    const uint64_t bytes = (row * s->ext.height + 4095) & ~(uint64_t)4095;
    s->nz = s->n + 2 > 10 ? 10 : s->n + 2;   /* the shown one, every queued one, and one to write */
    const char *step = "surface";
    int err = 0;
    for (uint32_t z = 0; z < s->nz; z++) {
        struct zsurf *q = &s->zs[z];
        q->row = row; q->bytes = bytes;
        if (!(q->surf = new_surface_row(s->ext, (size_t)row))) goto fail;
        q->id = IOSurfaceGetID(q->surf);
        step = "buffer";
        VkExternalMemoryBufferCreateInfo eb = { VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_BUFFER_CREATE_INFO, NULL,
                                                VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT };
        VkBufferCreateInfo bc = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, &eb, 0, bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                                  VK_SHARING_MODE_EXCLUSIVE, 0, NULL };
        if ((err = DPROC(dv, vkCreateBuffer)(dv->d, &bc, a, &q->buf))) goto fail;
        VkMemoryRequirements mr;
        DPROC(dv, vkGetBufferMemoryRequirements)(dv->d, q->buf, &mr);
        uint32_t t = mem_type(dv, mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        step = "vram_fd";
        int fd = sf_vram_fd(q->id, 0, bytes);
        if (fd < 0 || t == UINT32_MAX) { if (fd >= 0) sf_vram_close(fd); err = fd; goto fail; }
        step = "import";
        VkImportMemoryFdInfoKHR im = { VK_STRUCTURE_TYPE_IMPORT_MEMORY_FD_INFO_KHR, NULL, VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT, fd };
        VkMemoryAllocateInfo ai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, &im, mr.size > bytes ? mr.size : bytes, t };
        if ((err = DPROC(dv, vkAllocateMemory)(dv->d, &ai, a, &q->mem))) { sf_vram_close(fd); goto fail; }   /* the import owns fd on success */
        step = "bind";
        if ((err = DPROC(dv, vkBindBufferMemory)(dv->d, q->buf, q->mem, 0))) goto fail;
        step = "refresh";
        uint32_t st = UINT32_MAX;
        if (sf_refresh(q->id, 0, bytes, &st, &q->block) || st || !q->block) { err = (int)st; goto fail; }
    }
    s->zc = 1; s->zshown = UINT32_MAX;
    zc_log("NVG_VKAPPS zero-copy %ux%u: %u surfaces, row %llu, %llu bytes", s->ext.width, s->ext.height, s->nz,
           (unsigned long long)row, (unsigned long long)bytes);
    return 1;
fail:
    zc_log("NVG_VKAPPS zero-copy %ux%u refused at %s (%d): CPU copy", s->ext.width, s->ext.height, step, err);
    for (uint32_t z = 0; z < s->nz; z++) {
        struct zsurf *q = &s->zs[z];
        if (q->buf) DPROC(dv, vkDestroyBuffer)(dv->d, q->buf, a);
        if (q->mem) DPROC(dv, vkFreeMemory)(dv->d, q->mem, a);
        if (q->surf) CFRelease(q->surf);
        memset(q, 0, sizeof *q);
    }
    s->nz = 0;
    return 0;
}
/* the copy of image m into zero-copy surface z, recorded at each present (the target changes) */
static VkResult zc_record(struct sc *s, struct img *m, uint32_t z)
{
    struct dev *dv = s->dv;
    /* a mailbox drop frees the image before its copy ends: the buffer is reset only once it has run */
    VkResult r = DPROC(dv, vkWaitForFences)(dv->d, 1, &m->done, VK_TRUE, UINT64_MAX);
    if (!r) r = DPROC(dv, vkResetCommandBuffer)(m->cb, 0);
    if (r) return r;
    VkCommandBufferBeginInfo bi = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, NULL, VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT };
    DPROC(dv, vkBeginCommandBuffer)(m->cb, &bi);
    VkImageMemoryBarrier b = { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, NULL, 0, VK_ACCESS_TRANSFER_READ_BIT,
                               VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                               VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, m->im, { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
    DPROC(dv, vkCmdPipelineBarrier)(m->cb, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &b);
    VkBufferImageCopy cp = { 0, (uint32_t)(s->zs[z].row / 4), 0, { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, { 0, 0, 0 },
                             { s->ext.width, s->ext.height, 1 } };
    DPROC(dv, vkCmdCopyImageToBuffer)(m->cb, m->im, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, s->zs[z].buf, 1, &cp);
    b.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT; b.dstAccessMask = 0;
    b.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL; b.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    DPROC(dv, vkCmdPipelineBarrier)(m->cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0, 0, NULL, 0, NULL, 1, &b);
    return DPROC(dv, vkEndCommandBuffer)(m->cb);
}
/* a surface to write: not the one the layer shows, not one queued (qlock held); with nz = n + 2 there is always one */
static uint32_t zc_pick(struct sc *s)
{
    for (uint32_t k = 1; k <= s->nz; k++) {
        uint32_t z = ((s->zshown == UINT32_MAX ? s->nz - 1 : s->zshown) + k) % s->nz;
        if (z != s->zshown && !s->zs[z].refs) return z;
    }
    return UINT32_MAX;
}
static VkResult VKAPI_CALL w_CreateSwapchainKHR(VkDevice d, const VkSwapchainCreateInfoKHR *ci, const VkAllocationCallbacks *a,
                                                VkSwapchainKHR *out)
{
    struct dev *dv = dev_of(d);
    CAMetalLayer *l = layer_of(ci->surface);
    if (!dv || !l) return VK_ERROR_SURFACE_LOST_KHR;
    if (ci->imageFormat != VK_FORMAT_B8G8R8A8_UNORM && ci->imageFormat != VK_FORMAT_B8G8R8A8_SRGB) return VK_ERROR_FORMAT_NOT_SUPPORTED;
    struct sc *s = calloc(1, sizeof *s);
    if (!s) return VK_ERROR_OUT_OF_HOST_MEMORY;
    s->dv = dv; s->layer = l;
    CFRetain((CFTypeRef)l);
    vsync_start(s);
    s->ext = ci->imageExtent; s->fmt = ci->imageFormat;
    s->n = ci->minImageCount < 2 ? 2 : ci->minImageCount > 8 ? 8 : ci->minImageCount;
    s->pitch = (VkDeviceSize)s->ext.width * 4; s->bytes = s->pitch * s->ext.height;
    s->im = calloc(s->n, sizeof *s->im);
    VkResult r = VK_ERROR_OUT_OF_HOST_MEMORY;
    if (!s->im) goto fail;
    s->pool_fam = dv->qfam;
    VkCommandPoolCreateInfo pci = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, NULL,
                                    VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, s->pool_fam };
    if ((r = DPROC(dv, vkCreateCommandPool)(d, &pci, a, &s->pool))) goto fail;
    zc_setup(s, a);
    for (uint32_t i = 0; i < s->n; i++) {
        struct img *m = &s->im[i];
        VkImageCreateInfo ic = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO };
        ic.flags = ci->flags & VK_SWAPCHAIN_CREATE_MUTABLE_FORMAT_BIT_KHR ? VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT : 0;
        ic.imageType = VK_IMAGE_TYPE_2D; ic.format = s->fmt;
        ic.extent = (VkExtent3D){ s->ext.width, s->ext.height, 1 };
        ic.mipLevels = 1; ic.arrayLayers = 1; ic.samples = VK_SAMPLE_COUNT_1_BIT; ic.tiling = VK_IMAGE_TILING_OPTIMAL;
        ic.usage = ci->imageUsage | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        ic.sharingMode = ci->imageSharingMode; ic.queueFamilyIndexCount = ci->queueFamilyIndexCount;
        ic.pQueueFamilyIndices = ci->pQueueFamilyIndices; ic.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        if ((r = DPROC(dv, vkCreateImage)(d, &ic, a, &m->im))) goto fail;
        VkMemoryRequirements mr;
        DPROC(dv, vkGetImageMemoryRequirements)(d, m->im, &mr);
        VkMemoryAllocateInfo ai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, NULL, mr.size,
                                    mem_type(dv, mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) };
        if (ai.memoryTypeIndex == UINT32_MAX) ai.memoryTypeIndex = mem_type(dv, mr.memoryTypeBits, 0);
        if ((r = DPROC(dv, vkAllocateMemory)(d, &ai, a, &m->mem)) || (r = DPROC(dv, vkBindImageMemory)(d, m->im, m->mem, 0))) goto fail;
        VkFenceCreateInfo fc0 = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO, NULL, VK_FENCE_CREATE_SIGNALED_BIT };
        VkCommandBufferAllocateInfo cai0 = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, NULL, s->pool, VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1 };
        if (s->zc) {   /* the copy is recorded at each present, to the surface picked then */
            if ((r = DPROC(dv, vkCreateFence)(d, &fc0, a, &m->done))) goto fail;
            if ((r = DPROC(dv, vkAllocateCommandBuffers)(d, &cai0, &m->cb))) goto fail;
            *(void **)m->cb = *(void **)d;
            m->z = UINT32_MAX;
            continue;
        }

        VkBufferCreateInfo bc = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, NULL, 0, s->bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                                  VK_SHARING_MODE_EXCLUSIVE, 0, NULL };
        if ((r = DPROC(dv, vkCreateBuffer)(d, &bc, a, &m->buf))) goto fail;
        DPROC(dv, vkGetBufferMemoryRequirements)(d, m->buf, &mr);
        /* the CPU reads it: cached system memory first, video memory (write-combined) only if nothing else */
        uint32_t t = mem_type(dv, mr.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_CACHED_BIT);
        if (t == UINT32_MAX) t = mem_type(dv, mr.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT);
        if (t == UINT32_MAX) { r = VK_ERROR_OUT_OF_DEVICE_MEMORY; goto fail; }
        s->coherent = mem_coherent(dv, t);
        ai.allocationSize = mr.size; ai.memoryTypeIndex = t;
        if ((r = DPROC(dv, vkAllocateMemory)(d, &ai, a, &m->bmem)) || (r = DPROC(dv, vkBindBufferMemory)(d, m->buf, m->bmem, 0))
            || (r = DPROC(dv, vkMapMemory)(d, m->bmem, 0, VK_WHOLE_SIZE, 0, &m->map))) goto fail;

        VkFenceCreateInfo fc = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO, NULL, VK_FENCE_CREATE_SIGNALED_BIT };
        if ((r = DPROC(dv, vkCreateFence)(d, &fc, a, &m->done))) goto fail;
        VkCommandBufferAllocateInfo cai = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, NULL, s->pool, VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1 };
        if ((r = DPROC(dv, vkAllocateCommandBuffers)(d, &cai, &m->cb))) goto fail;
        *(void **)m->cb = *(void **)d;   /* dispatchable: the loader's dispatch word, as on every object of this device */
        VkCommandBufferBeginInfo bi = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
        DPROC(dv, vkBeginCommandBuffer)(m->cb, &bi);
        VkImageMemoryBarrier b = { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, NULL, 0, VK_ACCESS_TRANSFER_READ_BIT,
                                   VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                                   VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, m->im,
                                   { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
        DPROC(dv, vkCmdPipelineBarrier)(m->cb, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL,
                                        0, NULL, 1, &b);
        VkBufferImageCopy cp = { 0, 0, 0, { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, { 0, 0, 0 }, { s->ext.width, s->ext.height, 1 } };
        DPROC(dv, vkCmdCopyImageToBuffer)(m->cb, m->im, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, m->buf, 1, &cp);
        b.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT; b.dstAccessMask = 0;
        b.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL; b.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
        VkBufferMemoryBarrier hb = { VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER, NULL, VK_ACCESS_TRANSFER_WRITE_BIT,
                                     VK_ACCESS_HOST_READ_BIT, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, m->buf, 0, VK_WHOLE_SIZE };
        DPROC(dv, vkCmdPipelineBarrier)(m->cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT | VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
                                        0, 0, NULL, 1, &hb, 1, &b);
        if ((r = DPROC(dv, vkEndCommandBuffer)(m->cb))) goto fail;
    }
    if (!s->zc) for (int i = 0; i < NSURF; i++) if (!(s->surf[i] = new_surface(s->ext))) { r = VK_ERROR_OUT_OF_HOST_MEMORY; goto fail; }
    s->mode = ci->presentMode == VK_PRESENT_MODE_MAILBOX_KHR || ci->presentMode == VK_PRESENT_MODE_IMMEDIATE_KHR
            ? ci->presentMode : VK_PRESENT_MODE_FIFO_KHR;
    r = VK_ERROR_OUT_OF_HOST_MEMORY;
    if (!(s->q = calloc(s->n, sizeof *s->q))) goto fail;
    pthread_mutex_init(&s->qlock, NULL); pthread_cond_init(&s->qcond, NULL); s->qinit = 1;
    if (pthread_create(&s->th, NULL, presenter, s)) goto fail;
    s->th_on = 1;
    *out = (VkSwapchainKHR)(uintptr_t)s;
    return VK_SUCCESS;
fail:
    sc_free(s, a);
    return r;
}
static void VKAPI_CALL w_DestroySwapchainKHR(VkDevice d, VkSwapchainKHR sw, const VkAllocationCallbacks *a)
{
    (void)d;
    if (sw) sc_free((struct sc *)(uintptr_t)sw, a);
}
static VkResult VKAPI_CALL w_GetSwapchainImagesKHR(VkDevice d, VkSwapchainKHR sw, uint32_t *n, VkImage *out)
{
    (void)d;
    struct sc *s = (struct sc *)(uintptr_t)sw;
    if (!out) { *n = s->n; return VK_SUCCESS; }
    const uint32_t k = *n < s->n ? *n : s->n;
    for (uint32_t i = 0; i < k; i++) out[i] = s->im[i].im;
    *n = k;
    return k < s->n ? VK_INCOMPLETE : VK_SUCCESS;
}
/* NVG_VKAPPS_DUMP=DIR (diagnosis, G5): the frame shown as number NVG_VKAPPS_DUMP_AT (120 by default) and the one 30
 * later go to DIR/vkapps-PID-N.ppm as the layer gets them, so a test sees what an app drew without screen recording. */
static void dump_frame(const struct sc *s, const uint8_t *src, size_t row)
{
    static long at = -1;
    static const char *dir;
    if (at < 0) {
        dir = getenv("NVG_VKAPPS_DUMP");
        const char *e = getenv("NVG_VKAPPS_DUMP_AT");
        at = e && atol(e) > 0 ? atol(e) : 120;
    }
    if (!dir || (s->shown != (uint32_t)at && s->shown != (uint32_t)at + 30)) return;
    char path[1024];
    snprintf(path, sizeof path, "%s/vkapps-%d-%u.ppm", dir, (int)getpid(), s->shown);
    FILE *f = fopen(path, "wb");
    if (!f) return;
    const int rgba = s->fmt == VK_FORMAT_R8G8B8A8_UNORM || s->fmt == VK_FORMAT_R8G8B8A8_SRGB;
    fprintf(f, "P6\n%u %u\n255\n", s->ext.width, s->ext.height);
    for (uint32_t y = 0; y < s->ext.height; y++)
        for (uint32_t x = 0; x < s->ext.width; x++) {
            const uint8_t *p = src + y * row + x * 4;
            const uint8_t rgb[3] = { p[rgba ? 0 : 2], p[1], p[rgba ? 2 : 0] };
            fwrite(rgb, 1, 3, f);
        }
    fclose(f);
}
/* The frames go to a plain CALayer inside the app's CAMetalLayer, never to the CAMetalLayer's own contents: CoreAnimation
 * logs "changing `contents' on CAMetalLayer may result in undefined behavior" for that, once per frame (Minecraft 26.4.1,
 * 18-dic, 4897 lines in 30 s). The child fills the layer's bounds and is found again by name when the app recreates
 * its swapchain on a resize. Called inside the present's CATransaction. */
static CALayer *content_layer(CAMetalLayer *l)
{
    static NSString *const name = @"xnu-nvg.vkapps";
    for (CALayer *c in l.sublayers) if ([c.name isEqualToString:name]) return c;
    CALayer *c = [CALayer layer];
    c.name = name;
    c.contentsGravity = kCAGravityResize;
    c.opaque = l.opaque;
    [l addSublayer:c];
    return c;
}
/* the image's copy is over: its rows go to the layer */
static void set_contents(struct sc *s, IOSurfaceRef surf)
{
    @autoreleasepool {
        [CATransaction begin];
        [CATransaction setDisableActions:YES];
        CALayer *c = content_layer(s->layer);
        c.frame = s->layer.bounds;
        c.contentsScale = s->layer.contentsScale;
        c.contents = (id)surf;
        [CATransaction commit];
        if (![NSThread isMainThread]) [CATransaction flush];
    }
}
/* zero-copy: the GPU already wrote the surface's VRAM; tell the surface so (as NVGGL after its blit) and show it */
static void show_zc(struct sc *s, struct img *m)
{
    struct zsurf *q = &s->zs[m->z];
    const uint64_t c0 = now_ns();
    uint32_t st = 0;
    sf_dirty(q->id, 0, q->block, &st);
    s->shown++;
    const uint64_t c1 = now_ns();
    set_contents(s, q->surf);
    s->st_copy += c1 - c0; s->st_commit += now_ns() - c1;
}
static void show(struct sc *s, struct img *m)
{
    struct dev *dv = s->dv;
    if (s->zc) { show_zc(s, m); return; }
    if (!s->coherent) {
        VkMappedMemoryRange mr = { VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE, NULL, m->bmem, 0, VK_WHOLE_SIZE };
        DPROC(dv, vkInvalidateMappedMemoryRanges)(dv->d, 1, &mr);
    }
    const uint64_t c0 = now_ns();
    IOSurfaceRef surf = s->surf[s->cur];
    s->cur = (s->cur + 1) % NSURF;
    IOSurfaceLock(surf, 0, NULL);
    uint8_t *dst = IOSurfaceGetBaseAddress(surf);
    const size_t row = IOSurfaceGetBytesPerRow(surf);
    for (uint32_t y = 0; y < s->ext.height; y++) memcpy(dst + y * row, (uint8_t *)m->map + y * s->pitch, (size_t)s->pitch);
    s->shown++;
    dump_frame(s, dst, row);
    IOSurfaceUnlock(surf, 0, NULL);
    const uint64_t c1 = now_ns();
    set_contents(s, surf);
    s->st_copy += c1 - c0; s->st_commit += now_ns() - c1;
}
/* The presenter thread. FIFO shows every queued image in order, one per vblank; MAILBOX/IMMEDIATE show only the newest
 * and drop the older ones (their copies still finish: acquire waits on their fences). An image is the app's again once
 * it leaves the queue (copying = 0, under qlock). */
static void stats_tick(struct sc *s)
{
    const uint64_t t = now_ns();
    if (!s->st_t0) { s->st_t0 = t; return; }
    if (t - s->st_t0 < 2000000000ull) return;
    static os_log_t h;
    if (!h) h = os_log_create("com.theformidable.xnu-nvg.metal", "vkapps");
    const double sec = (double)(t - s->st_t0) / 1e9, n = s->st_shown ? (double)s->st_shown : 1;
    os_log(h, "NVG_VKAPPS %{public}s %ux%u: presented %.1f/s shown %.1f/s dropped %.1f/s; ms per shown frame: fence %.2f vblank %.2f copy %.2f commit %.2f",
           s->mode == VK_PRESENT_MODE_FIFO_KHR ? "FIFO" : s->mode == VK_PRESENT_MODE_MAILBOX_KHR ? "MAILBOX" : "IMMEDIATE",
           s->ext.width, s->ext.height, s->st_pres / sec, s->st_shown / sec, s->st_drop / sec,
           s->st_fence / n / 1e6, s->st_vsync / n / 1e6, s->st_copy / n / 1e6, s->st_commit / n / 1e6);
    s->st_t0 = t; s->st_pres = s->st_shown = s->st_drop = s->st_fence = s->st_vsync = s->st_copy = s->st_commit = 0;
}
static void *presenter(void *arg)
{
    struct sc *s = arg;
    struct dev *dv = s->dv;
    pthread_mutex_lock(&s->qlock);
    for (;;) {
        while (!s->qn && !s->stop) pthread_cond_wait(&s->qcond, &s->qlock);
        if (!s->qn) break;                                   /* stop with nothing left to show */
        uint32_t i = s->q[0];
        if (s->mode != VK_PRESENT_MODE_FIFO_KHR) {
            i = s->q[s->qn - 1];
            for (uint32_t k = 0; k + 1 < s->qn; k++) {
                struct img *o = &s->im[s->q[k]];
                o->copying = 0;
                if (s->zc && o->z != UINT32_MAX) { s->zs[o->z].refs--; o->z = UINT32_MAX; }
            }
            s->st_drop += s->qn - 1;
            s->qn = 1; s->q[0] = i;
            pthread_cond_broadcast(&s->qcond);
        }
        pthread_mutex_unlock(&s->qlock);
        struct img *m = &s->im[i];
        uint64_t t0 = now_ns();
        int ok = 0;
        if (DPROC(dv, vkWaitForFences)(dv->d, 1, &m->done, VK_TRUE, UINT64_MAX) == VK_SUCCESS) {
            uint64_t t1 = now_ns();
            if (s->mode == VK_PRESENT_MODE_FIFO_KHR) vsync_wait(s);
            uint64_t t2 = now_ns();
            show(s, m);
            ok = 1;
            s->st_fence += t1 - t0; s->st_vsync += t2 - t1; s->st_shown++;
        }
        pthread_mutex_lock(&s->qlock);
        memmove(s->q, s->q + 1, (s->qn - 1) * sizeof *s->q);
        s->qn--;
        m->copying = 0;
        if (s->zc && m->z != UINT32_MAX) {   /* the shown surface stays held by zshown until the next one replaces it */
            s->zs[m->z].refs--;
            if (ok) s->zshown = m->z;
            m->z = UINT32_MAX;
        }
        stats_tick(s);
        pthread_cond_broadcast(&s->qcond);
    }
    pthread_mutex_unlock(&s->qlock);
    return NULL;
}
static VkResult VKAPI_CALL w_AcquireNextImageKHR(VkDevice d, VkSwapchainKHR sw, uint64_t timeout, VkSemaphore sem, VkFence fence,
                                                 uint32_t *index)
{
    (void)d;
    struct sc *s = (struct sc *)(uintptr_t)sw;
    struct dev *dv = s->dv;
    uint32_t pick = UINT32_MAX;
    for (uint32_t k = 0; k < s->n && pick == UINT32_MAX; k++) {
        const uint32_t i = (s->next + k) % s->n;
        if (!s->im[i].acquired) pick = i;
    }
    if (pick == UINT32_MAX) return timeout ? VK_TIMEOUT : VK_NOT_READY;   /* every image is the app's */
    struct img *m = &s->im[pick];
    /* FIFO's back-pressure: the image is free once the presenter has shown (or dropped) it */
    pthread_mutex_lock(&s->qlock);
    if (m->copying && !timeout) { pthread_mutex_unlock(&s->qlock); return VK_NOT_READY; }
    while (m->copying) pthread_cond_wait(&s->qcond, &s->qlock);
    pthread_mutex_unlock(&s->qlock);
    VkResult r = DPROC(dv, vkWaitForFences)(dv->d, 1, &m->done, VK_TRUE, timeout);
    if (r != VK_SUCCESS) return r;
    if (sem || fence) {
        VkSubmitInfo si = { VK_STRUCTURE_TYPE_SUBMIT_INFO };
        si.signalSemaphoreCount = sem ? 1 : 0; si.pSignalSemaphores = &sem;
        pthread_mutex_lock(&dv->qlock);
        r = DPROC(dv, vkQueueSubmit)(dv->q, 1, &si, fence);
        pthread_mutex_unlock(&dv->qlock);
        if (r != VK_SUCCESS) return r;
    }
    m->acquired = 1;
    s->next = (pick + 1) % s->n;
    *index = pick;
    VkExtent2D now;
    @autoreleasepool { now = layer_extent(s->layer); }
    return now.width == s->ext.width && now.height == s->ext.height ? VK_SUCCESS : VK_SUBOPTIMAL_KHR;
}
static VkResult VKAPI_CALL w_AcquireNextImage2KHR(VkDevice d, const VkAcquireNextImageInfoKHR *ai, uint32_t *index)
{
    return w_AcquireNextImageKHR(d, ai->swapchain, ai->timeout, ai->semaphore, ai->fence, index);
}
static VkResult VKAPI_CALL w_QueuePresentKHR(VkQueue q, const VkPresentInfoKHR *pi)
{
    VkResult all = VK_SUCCESS;
    for (uint32_t k = 0; k < pi->swapchainCount; k++) {
        struct sc *s = (struct sc *)(uintptr_t)pi->pSwapchains[k];
        struct dev *dv = s->dv;
        const uint32_t i = pi->pImageIndices[k];
        VkResult r = VK_ERROR_OUT_OF_DATE_KHR;
        if (i < s->n && s->im[i].acquired) {
            struct img *m = &s->im[i];
            VkPipelineStageFlags *st = calloc(pi->waitSemaphoreCount ? pi->waitSemaphoreCount : 1, sizeof *st);
            for (uint32_t w = 0; w < pi->waitSemaphoreCount; w++) st[w] = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
            VkSubmitInfo si = { VK_STRUCTURE_TYPE_SUBMIT_INFO };
            if (!k) { si.waitSemaphoreCount = pi->waitSemaphoreCount; si.pWaitSemaphores = pi->pWaitSemaphores; si.pWaitDstStageMask = st; }
            si.commandBufferCount = 1; si.pCommandBuffers = &m->cb;
            if (s->zc) {
                pthread_mutex_lock(&s->qlock);
                m->z = zc_pick(s);
                if (m->z != UINT32_MAX) s->zs[m->z].refs++;
                pthread_mutex_unlock(&s->qlock);
                if (m->z == UINT32_MAX || zc_record(s, m, m->z)) {   /* cannot happen with nz = n + 2; never a torn frame */
                    if (m->z != UINT32_MAX) { pthread_mutex_lock(&s->qlock); s->zs[m->z].refs--; pthread_mutex_unlock(&s->qlock); }
                    free(st); m->acquired = 0;
                    if (pi->pResults) pi->pResults[k] = VK_ERROR_OUT_OF_DATE_KHR;
                    all = VK_ERROR_OUT_OF_DATE_KHR;
                    continue;
                }
            }
            DPROC(dv, vkResetFences)(dv->d, 1, &m->done);
            pthread_mutex_lock(&dv->qlock);
            r = DPROC(dv, vkQueueSubmit)(q, 1, &si, m->done);
            pthread_mutex_unlock(&dv->qlock);
            free(st);
            m->acquired = 0;
            if (r != VK_SUCCESS && s->zc) { pthread_mutex_lock(&s->qlock); s->zs[m->z].refs--; m->z = UINT32_MAX; pthread_mutex_unlock(&s->qlock); }
            if (r == VK_SUCCESS) {
                pthread_mutex_lock(&s->qlock);
                m->copying = 1;
                s->st_pres++;
                s->q[s->qn++] = i;                           /* at most n: an image is queued once until it leaves */
                pthread_cond_broadcast(&s->qcond);
                pthread_mutex_unlock(&s->qlock);
                VkExtent2D now;
                @autoreleasepool { now = layer_extent(s->layer); }
                if (now.width != s->ext.width || now.height != s->ext.height) r = VK_SUBOPTIMAL_KHR;
            }
        }
        if (pi->pResults) pi->pResults[k] = r;
        if (r < 0 ? all >= 0 : all == VK_SUCCESS) all = r;
    }
    return all;
}
static VkResult VKAPI_CALL w_GetDeviceGroupPresentCapabilitiesKHR(VkDevice d, VkDeviceGroupPresentCapabilitiesKHR *c)
{
    (void)d;
    memset(c->presentMask, 0, sizeof c->presentMask);
    c->presentMask[0] = 1; c->modes = VK_DEVICE_GROUP_PRESENT_MODE_LOCAL_BIT_KHR;
    return VK_SUCCESS;
}
static VkResult VKAPI_CALL w_GetDeviceGroupSurfacePresentModesKHR(VkDevice d, VkSurfaceKHR s, VkDeviceGroupPresentModeFlagsKHR *m)
{
    (void)d; (void)s;
    *m = VK_DEVICE_GROUP_PRESENT_MODE_LOCAL_BIT_KHR;
    return VK_SUCCESS;
}
static VkResult VKAPI_CALL w_GetPhysicalDevicePresentRectanglesKHR(VkPhysicalDevice pd, VkSurfaceKHR s, uint32_t *n, VkRect2D *out)
{
    (void)pd;
    CAMetalLayer *l = layer_of(s);
    if (!l) return VK_ERROR_SURFACE_LOST_KHR;
    if (!out) { *n = 1; return VK_SUCCESS; }
    if (!*n) return VK_INCOMPLETE;
    out[0] = (VkRect2D){ { 0, 0 }, layer_extent(l) }; *n = 1;
    return VK_SUCCESS;
}

/* ---- dispatch ------------------------------------------------------------------------------------------------------- */
#define W(name) { "vk" #name, (PFN_vkVoidFunction)w_##name }
struct entry { const char *name; PFN_vkVoidFunction fn; };
static const struct entry dev_entries[] = {
    { "vkGetDeviceProcAddr", (PFN_vkVoidFunction)w_GetDeviceProcAddr }, { "vkDestroyDevice", (PFN_vkVoidFunction)w_DestroyDevice },
    { "vkCreateSwapchainKHR", (PFN_vkVoidFunction)w_CreateSwapchainKHR }, { "vkDestroySwapchainKHR", (PFN_vkVoidFunction)w_DestroySwapchainKHR },
    { "vkGetSwapchainImagesKHR", (PFN_vkVoidFunction)w_GetSwapchainImagesKHR },
    { "vkAcquireNextImageKHR", (PFN_vkVoidFunction)w_AcquireNextImageKHR }, { "vkAcquireNextImage2KHR", (PFN_vkVoidFunction)w_AcquireNextImage2KHR },
    { "vkQueuePresentKHR", (PFN_vkVoidFunction)w_QueuePresentKHR },
    { "vkGetDeviceGroupPresentCapabilitiesKHR", (PFN_vkVoidFunction)w_GetDeviceGroupPresentCapabilitiesKHR },
    { "vkGetDeviceGroupSurfacePresentModesKHR", (PFN_vkVoidFunction)w_GetDeviceGroupSurfacePresentModesKHR },
};
static const struct entry inst_entries[] = {
    W(EnumerateInstanceExtensionProperties), W(CreateInstance), W(EnumerateDeviceExtensionProperties), W(CreateDevice),
    W(CreateMetalSurfaceEXT), W(DestroySurfaceKHR), W(GetPhysicalDeviceSurfaceSupportKHR),
    W(GetPhysicalDeviceSurfaceCapabilitiesKHR), W(GetPhysicalDeviceSurfaceFormatsKHR), W(GetPhysicalDeviceSurfacePresentModesKHR),
    W(GetPhysicalDevicePresentRectanglesKHR),
};
static PFN_vkVoidFunction find(const struct entry *e, size_t n, const char *name)
{
    for (size_t i = 0; i < n; i++) if (!strcmp(e[i].name, name)) return e[i].fn;
    return NULL;
}
/* names of extensions this library hides must not resolve to NVIDIA's (they would take a Metal surface for an X11 one) */
static int hidden_entry(const char *name)
{
    return strstr(name, "Surface") || strstr(name, "Swapchain") || strstr(name, "Display") || strstr(name, "Xlib")
        || strstr(name, "Xcb") || strstr(name, "Wayland") || strstr(name, "Present") || strstr(name, "Drm");
}
static PFN_vkVoidFunction VKAPI_CALL w_GetDeviceProcAddr(VkDevice d, const char *name)
{
    PFN_vkVoidFunction f = find(dev_entries, sizeof dev_entries / sizeof *dev_entries, name);
    if (f) return f;
    if (hidden_entry(name)) return NULL;
    struct dev *e = dev_of(d);
    PFN_vkGetDeviceProcAddr g = e ? e->gdpa : IPROC(g_instance, vkGetDeviceProcAddr);
    return g ? g(d, name) : NULL;
}

EXPORT VkResult vk_icdNegotiateLoaderICDInterfaceVersion(uint32_t *version)
{
    if (!version) return VK_ERROR_INITIALIZATION_FAILED;
    if (!loaded()) return VK_ERROR_INCOMPATIBLE_DRIVER;
    return real_negotiate(version);
}
EXPORT PFN_vkVoidFunction vk_icdGetInstanceProcAddr(VkInstance instance, const char *name)
{
    if (!name || !loaded()) return NULL;
    PFN_vkVoidFunction f = find(inst_entries, sizeof inst_entries / sizeof *inst_entries, name);
    if (!f) f = find(dev_entries, sizeof dev_entries / sizeof *dev_entries, name);
    if (f) return f;
    if (hidden_entry(name)) return NULL;
    return real_gipa(instance, name);
}
