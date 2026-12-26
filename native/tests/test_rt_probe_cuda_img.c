/* SPDX-License-Identifier: GPL-3.0-only */
/* Host test of native/inproc/rt_probe_cuda_img.h (phase i of rt_probe: CUDA on images, textures, surfaces, recorded
 * graphs and a context of its own, on a Vulkan queue where the driver gives queues: what NVIDIA's Smooth Motion layer
 * uses). The phase itself is the
 * real file; Vulkan, libcuda and the resource marks are stand-ins that keep the state it needs: device memory, arrays,
 * an image that both sides read and write, a stream that records, a semaphore that one side signals and the other
 * waits on, and a count of RM connections that goes up and down with the device, the queue and the contexts. A stand-in refuses a descriptor that is not what cuda.h and
 * vulkan_core.h ask for, and says "STANDIN ..." when the phase uses or destroys things out of order. No GPU, no NVIDIA
 * code.
 *   test_rt_probe_cuda_img same       everything works, and the second time leaves the count where the first did
 *   test_rt_probe_cuda_img leak       every context made by cuCtxCreate_v4 leaves one connection more
 *   test_rt_probe_cuda_img nocig      the driver does not offer VK_NV_external_compute_queue: the context is made
 *                                     without a queue, and everything works on it
 *   test_rt_probe_cuda_img noqueue    the driver names the extension and gives no queue
 *   test_rt_probe_cuda_img refused    cuCtxCreate_v4 answers CUDA_ERROR_NOT_SUPPORTED to a queue's data
 *   test_rt_probe_cuda_img refused3   nocig, and cuCtxCreate_v4 answers CUDA_ERROR_NOT_SUPPORTED without a queue too
 *   test_rt_probe_cuda_img refused2   the second time on the primary context, the color target is not mapped
 *   test_rt_probe_cuda_img wrong      every call answers 0 and the data is wrong: each subtest has to notice
 *   test_rt_probe_cuda_img wrong2     CUDA's device has another UUID than Vulkan's, and pushing a context does nothing
 *   test_rt_probe_cuda_img wrong3     a popped context stays current
 *   test_rt_probe_cuda_img wrong4     popping the context hands back another one
 * The phase's result is this program's exit status; native/tests/test_rt_probe_cuda_img.sh checks the lines. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <vulkan/vulkan.h>

/* ---- what test_rt_probe.c gives the phase ---- */
typedef PFN_vkVoidFunction (*PFN_icd_gipa)(VkInstance, const char *);
static PFN_icd_gipa gipa;
static VkInstance inst;
static VkPhysicalDevice pd;
static PFN_vkGetDeviceProcAddr gdpa;
static uint32_t fam;
static void *(*g_dlopen)(const char *); static void *(*g_dlsym)(void *, const char *); static const char *(*g_dlerror)(void);
#define D(name) PFN_##name name = (PFN_##name)gdpa(dev, #name); if (!name) { printf("RT_PROBE FAIL missing %s\n", #name); return 2; }
static uint32_t mem_type(uint32_t bits, VkMemoryPropertyFlags want_f, VkMemoryPropertyFlags avoid) { (void)want_f; (void)avoid; return bits ? 0 : UINT32_MAX; }
struct buf { VkBuffer b; VkDeviceMemory m; void *map; VkDeviceAddress addr; VkDeviceSize size; };
static int make_buf(VkDevice dev, struct buf *o, VkDeviceSize size, VkBufferUsageFlags usage, int host);
static void free_buf(VkDevice dev, struct buf *o);
static void submit_wait(VkDevice dev, VkQueue q, VkCommandBuffer cmd, const char *what);
static int v_submit(VkDevice dev, VkQueue q, VkCommandBuffer cmd, VkSemaphore wait, VkSemaphore signal, const char *what);   /* rt_probe_cuda_vk.h's */
static int create_device(const char *const *exts, uint32_t n, const void *features, VkDevice *out, VkResult *res);
static const char k_ptx[] = "stand-in";
static const unsigned char k_sm120_cubin[8] = { 0 };
struct res { int fds, sockets, threads; long long rm_live; double rss_mb; };
static struct res res_mark(const char *label);
static void res_mark_fwd(const char *label) { (void)res_mark(label); }

#include "rt_probe_cuda_img.h"

/* ---- the stand-ins ---- */
#define H(type, id) ((type)(uintptr_t)(id))
enum { WORDS = 1024, F_W = 96, F_H = 40, F_PIXELS = F_W * F_H, QUEUE_DATA = 96, ALLOCATION = 16384, HOST_BUFFER = 0x10, FD0 = 60, FD_SEMAPHORE = 70, SEMAPHORE = 0x600 };
enum { S_SAME, S_LEAK, S_NOCIG, S_REFUSED, S_REFUSED2, S_WRONG, S_WRONG2, S_WRONG3, S_WRONG4, S_NOQUEUE, S_REFUSED3, SCENARIOS };
enum { K_STORE, K_TEX, K_SURF, K_LERP };
typedef unsigned long long dptr;
struct f_alloc { dptr ptr; size_t bytes; unsigned char *data; };
struct f_array { int used, w, h, imported; unsigned char *data; };          /* 4 bytes a texel: one float, or RGBA8 */
struct f_tex { int used, filter, flags; struct f_array *a; };
struct f_image { int used, layout, bound, dedicated, mapped; VkImageUsageFlags usage; uint32_t texels[F_PIXELS]; };
struct f_step { int kind; struct f_image *image; int from, to; };            /* 1 barrier, 2 buffer -> image, 3 image -> buffer, 4 half the buffer -> the other half */
struct f_launch { int kernel; unsigned grid[2], block[2]; dptr d; unsigned long long object; int w, h; uint32_t base; };
static struct {
    int scenario;
    int devices_made, devices, shared_device, plain_ctx, own_ctx, own_shared, current, queues, host_maps, once, cig_once, leaked;   /* current: 0 none, 1 primary, 2 its own */
    int modules, events, streams, capturing, graphs, execs, extmems, pools, memories, bad;
    int sems, extsems, sem_pending;    /* the Vulkan semaphore, CUDA's import of it, and a signal that nobody has waited on yet */
    double clock, event_time[4]; int event_used[4];
    struct f_alloc allocs[8]; struct f_array arrays[4]; struct f_tex texs[4]; struct f_array *surfs[4]; struct f_image images[2];
    struct f_step steps[4]; int nsteps; struct f_launch recorded[4]; int nrecorded;
    VkImage own_image;                 /* the image the last allocation was made for (VkMemoryDedicatedAllocateInfo) */
    uint32_t host[F_PIXELS]; unsigned char queue_blob[QUEUE_DATA];
} w;
static const int kernel_id[4] = { K_STORE, K_TEX, K_SURF, K_LERP };
static void bad(const char *what) { printf("STANDIN %s\n", what); w.bad++; }
/* the driver names VK_NV_external_compute_queue among its device extensions */
static int offered(void) { return w.scenario != S_NOCIG && w.scenario != S_REFUSED3; }
static int live_objects(void) {
    int n = w.devices + w.plain_ctx + w.own_ctx + w.queues + w.host_maps + w.modules + w.events + w.streams + w.graphs + w.execs + w.extmems + w.pools + w.memories + w.sems + w.extsems;
    for (int i = 0; i < 8; i++) n += w.allocs[i].data != NULL;
    for (int i = 0; i < 4; i++) n += w.arrays[i].used + w.texs[i].used + (w.surfs[i] != NULL);
    for (int i = 0; i < 2; i++) n += w.images[i].used;
    return n;
}
static struct res res_mark(const char *label) {
    const int ctx = w.plain_ctx + w.own_ctx;
    struct res r = { 29 + 3 * w.devices + 15 * ctx + w.queues, 5 + 9 * ctx, 3 + 5 * w.devices + 3 * ctx,
                     46 + 3 * w.once + 44 * w.devices + 30 * w.plain_ctx + 21 * w.own_ctx + 2 * w.cig_once + 2 * w.queues + w.host_maps + w.leaked, 480.0 };
    printf("RES %s fds=%d sockets=%d rm_live=%lld threads=%d rss_mb=%.1f\n", label, r.fds, r.sockets, r.rm_live, r.threads, r.rss_mb);
    return r;
}
static const VkBaseInStructure *chained(const void *first, VkStructureType t) {
    for (const VkBaseInStructure *s = first; s; s = s->pNext) if (s->sType == t) return s;
    return NULL;
}
static int create_device(const char *const *exts, uint32_t n, const void *features, VkDevice *out, VkResult *res) {
    const VkExternalComputeQueueDeviceCreateInfoNV *q = (const void *)chained(features, VK_STRUCTURE_TYPE_EXTERNAL_COMPUTE_QUEUE_DEVICE_CREATE_INFO_NV);
    const int shared = n == 3 && !strcmp(exts[2], "VK_NV_external_compute_queue");
    *out = VK_NULL_HANDLE; *res = VK_ERROR_EXTENSION_NOT_PRESENT;
    if (n < 2 || n > 3 || strcmp(exts[0], "VK_KHR_external_memory_fd") || strcmp(exts[1], "VK_KHR_external_semaphore_fd") || (n == 3 && !shared) ||
        (shared && !offered())) return 0;
    if (shared != (q && q->reservedExternalQueues >= 1)) { *res = VK_ERROR_INITIALIZATION_FAILED; return 0; }
    w.devices_made++; w.devices++; w.once = 1; w.shared_device = shared;
    *out = H(VkDevice, 0x1000 + w.devices_made); *res = VK_SUCCESS;
    printf("vkCreateDevice(%u extensions) -> 0 in 98.9 ms\n", n);
    return 1;
}
static int make_buf(VkDevice dev, struct buf *o, VkDeviceSize size, VkBufferUsageFlags usage, int host) {
    (void)dev; (void)usage;
    if (!host || size != sizeof w.host) return 2;
    memset(o, 0, sizeof *o); o->b = H(VkBuffer, HOST_BUFFER); o->m = H(VkDeviceMemory, HOST_BUFFER); o->map = w.host; o->size = size; w.host_maps++;
    return 0;
}
static void free_buf(VkDevice dev, struct buf *o) { (void)dev; if (o->map) w.host_maps--; memset(o, 0, sizeof *o); }
static struct f_image *image_of(VkImage i) { const uintptr_t n = (uintptr_t)i - 0x100; return n < 2 && w.images[n].used ? &w.images[n] : NULL; }
/* the command buffer's steps, in order: a copy moves texels only with the image in the layout it names */
static void execute(void) {
    for (int i = 0; i < w.nsteps; i++) {
        struct f_step *s = &w.steps[i];
        if (s->kind == 4) { if (w.scenario != S_WRONG) memcpy(w.host + F_PIXELS / 2, w.host, sizeof w.host / 2); continue; }
        if (!s->image || !s->image->used || !s->image->bound) { bad("a command on an image that is not there or has no memory"); continue; }
        if (s->kind == 1) { if (s->from != VK_IMAGE_LAYOUT_UNDEFINED && s->from != s->image->layout) bad("a barrier from a layout the image is not in"); s->image->layout = s->to; }
        else if (s->from != s->image->layout) bad("a copy with the image in another layout");
        else if (s->kind == 2) memcpy(s->image->texels, w.host, sizeof w.host);
        else memcpy(w.host, s->image->texels, sizeof w.host);
    }
    w.nsteps = 0;
}
static void submit_wait(VkDevice dev, VkQueue q, VkCommandBuffer cmd, const char *what) {
    (void)dev; (void)q; (void)cmd;
    execute();
    printf("%s: submit -> fence 0.12 ms\n", what);
}
/* a submit that waits on a semaphore runs only once somebody has signalled it, and its own signal is one more to wait on */
static int v_submit(VkDevice dev, VkQueue q, VkCommandBuffer cmd, VkSemaphore wait, VkSemaphore signal, const char *what) {
    (void)dev; (void)q; (void)cmd;
    if (wait) { if (wait != H(VkSemaphore, SEMAPHORE) || !w.sems || !w.sem_pending) bad("a submit that waits on a semaphore nobody signalled"); w.sem_pending = 0; }
    execute();
    if (signal) { if (signal != H(VkSemaphore, SEMAPHORE) || !w.sems || w.sem_pending) bad("a submit that signals a semaphore that is not there or is still signalled"); w.sem_pending = 1; }
    printf("%s: submit -> fence 0 in 0.12 ms\n", what);
    return 0;
}

static VKAPI_ATTR void VKAPI_CALL f_GetPhysicalDeviceProperties2(VkPhysicalDevice p, VkPhysicalDeviceProperties2 *o) {
    (void)p;
    VkPhysicalDeviceExternalComputeQueuePropertiesNV *q = (void *)(uintptr_t)chained(o->pNext, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_COMPUTE_QUEUE_PROPERTIES_NV);
    VkPhysicalDeviceIDProperties *id = (void *)(uintptr_t)chained(o->pNext, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES);
    if (q && offered() && w.scenario != S_NOQUEUE) { q->externalDataSize = QUEUE_DATA; q->maxExternalQueues = 4; }
    if (id) for (unsigned i = 0; i < VK_UUID_SIZE; i++) id->deviceUUID[i] = (uint8_t)(0x10 + i);
}
static VKAPI_ATTR VkResult VKAPI_CALL f_EnumerateDeviceExtensionProperties(VkPhysicalDevice p, const char *layer, uint32_t *n, VkExtensionProperties *o) {
    static const char *const names[] = { "VK_KHR_external_memory_fd", "VK_KHR_external_semaphore_fd", "VK_KHR_swapchain", "VK_NV_external_compute_queue" };
    const uint32_t have = offered() ? 4 : 3;
    (void)p;
    if (layer) return VK_ERROR_LAYER_NOT_PRESENT;
    if (!o) { *n = have; return VK_SUCCESS; }
    const uint32_t give = *n < have ? *n : have;
    for (uint32_t i = 0; i < give; i++) { memset(&o[i], 0, sizeof o[i]); strcpy(o[i].extensionName, names[i]); o[i].specVersion = 1; }
    *n = give;
    return give < have ? VK_INCOMPLETE : VK_SUCCESS;
}
static VKAPI_ATTR VkResult VKAPI_CALL f_GetPhysicalDeviceImageFormatProperties2(VkPhysicalDevice p, const VkPhysicalDeviceImageFormatInfo2 *i, VkImageFormatProperties2 *o) {
    (void)p;
    const VkPhysicalDeviceExternalImageFormatInfo *x = (const void *)chained(i->pNext, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_IMAGE_FORMAT_INFO);
    VkExternalImageFormatProperties *e = (void *)(uintptr_t)chained(o->pNext, VK_STRUCTURE_TYPE_EXTERNAL_IMAGE_FORMAT_PROPERTIES);
    if (i->sType != VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_IMAGE_FORMAT_INFO_2 || i->format != VK_FORMAT_R8G8B8A8_UNORM || i->type != VK_IMAGE_TYPE_2D || i->tiling != VK_IMAGE_TILING_OPTIMAL ||
        !x || x->handleType != VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT || !e) return VK_ERROR_FORMAT_NOT_SUPPORTED;
    /* as a driver may: an image that can be a color target is exported only with memory of its own */
    e->externalMemoryProperties.externalMemoryFeatures = VK_EXTERNAL_MEMORY_FEATURE_EXPORTABLE_BIT | VK_EXTERNAL_MEMORY_FEATURE_IMPORTABLE_BIT |
        ((i->usage & VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT) ? VK_EXTERNAL_MEMORY_FEATURE_DEDICATED_ONLY_BIT : 0);
    return VK_SUCCESS;
}
static VKAPI_ATTR void VKAPI_CALL f_GetDeviceQueue(VkDevice d, uint32_t f, uint32_t i, VkQueue *q) { (void)d; (void)f; (void)i; *q = H(VkQueue, 0x2000); }
static VKAPI_ATTR VkResult VKAPI_CALL f_CreateCommandPool(VkDevice d, const VkCommandPoolCreateInfo *c, const VkAllocationCallbacks *a, VkCommandPool *p) { (void)d; (void)c; (void)a; w.pools++; *p = H(VkCommandPool, 0x30); return VK_SUCCESS; }
static VKAPI_ATTR VkResult VKAPI_CALL f_AllocateCommandBuffers(VkDevice d, const VkCommandBufferAllocateInfo *c, VkCommandBuffer *b) { (void)d; (void)c; *b = H(VkCommandBuffer, 0x3000); return VK_SUCCESS; }
static VKAPI_ATTR VkResult VKAPI_CALL f_BeginCommandBuffer(VkCommandBuffer b, const VkCommandBufferBeginInfo *i) { (void)b; (void)i; w.nsteps = 0; return VK_SUCCESS; }
static VKAPI_ATTR VkResult VKAPI_CALL f_EndCommandBuffer(VkCommandBuffer b) { (void)b; return VK_SUCCESS; }
static VKAPI_ATTR VkResult VKAPI_CALL f_ResetCommandBuffer(VkCommandBuffer b, VkCommandBufferResetFlags f) { (void)b; (void)f; w.nsteps = 0; return VK_SUCCESS; }
static void step(int kind, VkImage image, int from, int to) {
    if (w.nsteps == 4) { bad("more than four commands"); return; }
    w.steps[w.nsteps++] = (struct f_step){ kind, image_of(image), from, to };
}
static VKAPI_ATTR void VKAPI_CALL f_CmdPipelineBarrier(VkCommandBuffer b, VkPipelineStageFlags s, VkPipelineStageFlags d, VkDependencyFlags f, uint32_t nm, const VkMemoryBarrier *m,
                                                       uint32_t nb, const VkBufferMemoryBarrier *bb, uint32_t ni, const VkImageMemoryBarrier *im) {
    (void)b; (void)s; (void)d; (void)f; (void)nm; (void)m; (void)nb; (void)bb;
    for (uint32_t i = 0; i < ni; i++) step(1, im[i].image, (int)im[i].oldLayout, (int)im[i].newLayout);
}
static int whole(uint32_t n, const VkBufferImageCopy *r) {
    return n == 1 && !r->bufferOffset && !r->imageOffset.x && !r->imageOffset.y && r->imageExtent.width == F_W && r->imageExtent.height == F_H && r->imageExtent.depth == 1 &&
           r->imageSubresource.aspectMask == VK_IMAGE_ASPECT_COLOR_BIT && r->imageSubresource.layerCount == 1;
}
static VKAPI_ATTR void VKAPI_CALL f_CmdCopyBufferToImage(VkCommandBuffer b, VkBuffer s, VkImage d, VkImageLayout l, uint32_t n, const VkBufferImageCopy *r) {
    (void)b;
    if (s != H(VkBuffer, HOST_BUFFER) || l != VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL || !whole(n, r)) { bad("a copy into the image that is not the whole host buffer"); return; }
    step(2, d, (int)l, (int)l);
}
static VKAPI_ATTR void VKAPI_CALL f_CmdCopyImageToBuffer(VkCommandBuffer b, VkImage s, VkImageLayout l, VkBuffer d, uint32_t n, const VkBufferImageCopy *r) {
    (void)b;
    if (d != H(VkBuffer, HOST_BUFFER) || l != VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL || !whole(n, r)) { bad("a copy out of the image that is not the whole image"); return; }
    step(3, s, (int)l, (int)l);
}
static VKAPI_ATTR void VKAPI_CALL f_CmdCopyBuffer(VkCommandBuffer b, VkBuffer s, VkBuffer d, uint32_t n, const VkBufferCopy *r) {
    (void)b;
    if (s != H(VkBuffer, HOST_BUFFER) || d != s || n != 1 || r->srcOffset || r->dstOffset != sizeof w.host / 2 || r->size != sizeof w.host / 2) { bad("a buffer copy that is not one half of the host buffer onto the other"); return; }
    step(4, VK_NULL_HANDLE, 0, 0);
}
static VKAPI_ATTR VkResult VKAPI_CALL f_CreateSemaphore(VkDevice d, const VkSemaphoreCreateInfo *c, const VkAllocationCallbacks *a, VkSemaphore *o) {
    (void)d; (void)a;
    const VkExportSemaphoreCreateInfo *x = (const void *)chained(c->pNext, VK_STRUCTURE_TYPE_EXPORT_SEMAPHORE_CREATE_INFO);
    if (c->sType != VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO || !x || x->handleTypes != VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_OPAQUE_FD_BIT || w.sems) return VK_ERROR_TOO_MANY_OBJECTS;
    w.sems++; w.sem_pending = 0; *o = H(VkSemaphore, SEMAPHORE); return VK_SUCCESS;
}
static VKAPI_ATTR VkResult VKAPI_CALL f_GetSemaphoreFdKHR(VkDevice d, const VkSemaphoreGetFdInfoKHR *i, int *fd) {
    (void)d;
    if (i->sType != VK_STRUCTURE_TYPE_SEMAPHORE_GET_FD_INFO_KHR || i->handleType != VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_OPAQUE_FD_BIT || i->semaphore != H(VkSemaphore, SEMAPHORE) || !w.sems) return VK_ERROR_UNKNOWN;
    *fd = FD_SEMAPHORE; return VK_SUCCESS;
}
static VKAPI_ATTR void VKAPI_CALL f_DestroySemaphore(VkDevice d, VkSemaphore s, const VkAllocationCallbacks *a) {
    (void)d; (void)a;
    if (s != H(VkSemaphore, SEMAPHORE) || !w.sems) { bad("vkDestroySemaphore of a semaphore that is not there"); return; }
    if (w.extsems) bad("vkDestroySemaphore with CUDA still holding the semaphore");
    if (w.sem_pending) bad("a semaphore destroyed with a signal that nobody waited on");
    w.sems--; w.sem_pending = 0;
}
static VKAPI_ATTR VkResult VKAPI_CALL f_CreateImage(VkDevice d, const VkImageCreateInfo *c, const VkAllocationCallbacks *a, VkImage *o) {
    (void)d; (void)a;
    const VkExternalMemoryImageCreateInfo *x = (const void *)chained(c->pNext, VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO);
    const VkImageUsageFlags plain = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    if (!x || x->handleTypes != VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT || c->imageType != VK_IMAGE_TYPE_2D || c->format != VK_FORMAT_R8G8B8A8_UNORM || c->extent.width != F_W ||
        c->extent.height != F_H || c->extent.depth != 1 || c->mipLevels != 1 || c->arrayLayers != 1 || c->samples != VK_SAMPLE_COUNT_1_BIT || c->tiling != VK_IMAGE_TILING_OPTIMAL ||
        (c->usage != plain && c->usage != (plain | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT)) || c->initialLayout != VK_IMAGE_LAYOUT_UNDEFINED) return VK_ERROR_FORMAT_NOT_SUPPORTED;
    const int n = w.images[0].used ? 1 : 0;
    if (w.images[n].used) return VK_ERROR_OUT_OF_DEVICE_MEMORY;
    memset(&w.images[n], 0, sizeof w.images[n]); w.images[n].used = 1; w.images[n].usage = c->usage; w.images[n].layout = VK_IMAGE_LAYOUT_UNDEFINED;
    *o = H(VkImage, 0x100 + n); return VK_SUCCESS;
}
static VKAPI_ATTR void VKAPI_CALL f_GetImageMemoryRequirements(VkDevice d, VkImage i, VkMemoryRequirements *r) { (void)d; (void)i; r->size = ALLOCATION; r->alignment = 4096; r->memoryTypeBits = 1; }
static VKAPI_ATTR VkResult VKAPI_CALL f_AllocateMemory(VkDevice d, const VkMemoryAllocateInfo *c, const VkAllocationCallbacks *a, VkDeviceMemory *m) {
    (void)d; (void)a;
    const VkExportMemoryAllocateInfo *e = (const void *)chained(c->pNext, VK_STRUCTURE_TYPE_EXPORT_MEMORY_ALLOCATE_INFO);
    const VkMemoryDedicatedAllocateInfo *own = (const void *)chained(c->pNext, VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO);
    if (!e || e->handleTypes != VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT || c->allocationSize != ALLOCATION || c->memoryTypeIndex) return VK_ERROR_OUT_OF_DEVICE_MEMORY;
    w.own_image = own ? own->image : VK_NULL_HANDLE; w.memories++;
    *m = H(VkDeviceMemory, 0x200); return VK_SUCCESS;
}
static VKAPI_ATTR VkResult VKAPI_CALL f_BindImageMemory(VkDevice d, VkImage i, VkDeviceMemory m, VkDeviceSize o) {
    (void)d; (void)m;
    struct f_image *im = image_of(i);
    if (!im || o) return VK_ERROR_UNKNOWN;
    im->dedicated = w.own_image == i;
    if ((im->usage & VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT) && !im->dedicated) return VK_ERROR_UNKNOWN;   /* the driver said DEDICATED_ONLY */
    im->bound = 1; return VK_SUCCESS;
}
static VKAPI_ATTR VkResult VKAPI_CALL f_GetMemoryFdKHR(VkDevice d, const VkMemoryGetFdInfoKHR *i, int *fd) {
    (void)d;
    if (i->handleType != VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT || i->memory != H(VkDeviceMemory, 0x200)) return VK_ERROR_UNKNOWN;
    for (int n = 0; n < 2; n++) if (w.images[n].used && w.images[n].bound) { *fd = FD0 + n; return VK_SUCCESS; }
    return VK_ERROR_UNKNOWN;
}
static VKAPI_ATTR void VKAPI_CALL f_DestroyImage(VkDevice d, VkImage i, const VkAllocationCallbacks *a) {
    (void)d; (void)a;
    struct f_image *im = image_of(i);
    if (!im) { bad("vkDestroyImage of an image that is not there"); return; }
    if (im->mapped) bad("vkDestroyImage with CUDA still holding its memory");
    im->used = 0;
}
static VKAPI_ATTR void VKAPI_CALL f_FreeMemory(VkDevice d, VkDeviceMemory m, const VkAllocationCallbacks *a) { (void)d; (void)m; (void)a; w.memories--; }
static VKAPI_ATTR void VKAPI_CALL f_DestroyCommandPool(VkDevice d, VkCommandPool p, const VkAllocationCallbacks *a) { (void)d; (void)p; (void)a; w.pools--; }
static VKAPI_ATTR void VKAPI_CALL f_DestroyDevice(VkDevice d, const VkAllocationCallbacks *a) {
    (void)d; (void)a;
    if (w.own_ctx || w.queues) bad("vkDestroyDevice with the shared queue or the CUDA context alive");
    w.devices--; w.shared_device = 0;
}
static VKAPI_ATTR VkResult VKAPI_CALL f_CreateExternalComputeQueueNV(VkDevice d, const VkExternalComputeQueueCreateInfoNV *c, const VkAllocationCallbacks *a, VkExternalComputeQueueNV *q) {
    (void)d; (void)a;
    if (c->sType != VK_STRUCTURE_TYPE_EXTERNAL_COMPUTE_QUEUE_CREATE_INFO_NV || c->preferredQueue != H(VkQueue, 0x2000) || w.queues) return VK_ERROR_TOO_MANY_OBJECTS;
    w.queues++; *q = H(VkExternalComputeQueueNV, 0x4000); return VK_SUCCESS;
}
static VKAPI_ATTR void VKAPI_CALL f_GetExternalComputeQueueDataNV(VkExternalComputeQueueNV q, VkExternalComputeQueueDataParamsNV *p, void *data) {
    if (q != H(VkExternalComputeQueueNV, 0x4000) || p->sType != VK_STRUCTURE_TYPE_EXTERNAL_COMPUTE_QUEUE_DATA_PARAMS_NV || p->deviceIndex) { bad("vkGetExternalComputeQueueDataNV with other parameters"); return; }
    for (int i = 0; i < QUEUE_DATA; i++) w.queue_blob[i] = (unsigned char)(0xc0 + w.devices_made + i);
    memcpy(data, w.queue_blob, QUEUE_DATA);
}
static VKAPI_ATTR void VKAPI_CALL f_DestroyExternalComputeQueueNV(VkDevice d, VkExternalComputeQueueNV q, const VkAllocationCallbacks *a) {
    (void)d; (void)q; (void)a;
    if (w.own_ctx) bad("vkDestroyExternalComputeQueueNV with its CUDA context alive");
    w.queues--;
}
static VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL f_gdpa(VkDevice d, const char *name) {
    (void)d;
#define V(n) if (!strcmp(name, "vk" #n)) return (PFN_vkVoidFunction)f_##n;
    V(GetDeviceQueue) V(CreateCommandPool) V(AllocateCommandBuffers) V(BeginCommandBuffer) V(EndCommandBuffer) V(ResetCommandBuffer) V(CmdPipelineBarrier)
    V(CmdCopyBufferToImage) V(CmdCopyImageToBuffer) V(CreateImage) V(GetImageMemoryRequirements) V(AllocateMemory) V(BindImageMemory) V(GetMemoryFdKHR)
    V(DestroyImage) V(FreeMemory) V(DestroyCommandPool) V(DestroyDevice) V(CmdCopyBuffer) V(CreateSemaphore) V(GetSemaphoreFdKHR) V(DestroySemaphore)
    if (w.shared_device) { V(CreateExternalComputeQueueNV) V(GetExternalComputeQueueDataNV) V(DestroyExternalComputeQueueNV) }
#undef V
    return NULL;
}
static PFN_vkVoidFunction f_gipa(VkInstance i, const char *name) {
    (void)i;
    if (!strcmp(name, "vkGetDeviceProcAddr")) return (PFN_vkVoidFunction)f_gdpa;
    if (!strcmp(name, "vkGetPhysicalDeviceProperties2")) return (PFN_vkVoidFunction)f_GetPhysicalDeviceProperties2;
    if (!strcmp(name, "vkGetPhysicalDeviceImageFormatProperties2")) return (PFN_vkVoidFunction)f_GetPhysicalDeviceImageFormatProperties2;
    if (!strcmp(name, "vkEnumerateDeviceExtensionProperties")) return (PFN_vkVoidFunction)f_EnumerateDeviceExtensionProperties;
    return NULL;
}

/* ---- libcuda ---- */
enum { E_VALUE = 1, E_CONTEXT = 201, E_HANDLE = 400, E_CAPTURE = 900, E_UNKNOWN = 999 };
#define NEED_CTX if (!w.current) return E_CONTEXT
#define NOT_RECORDING if (w.capturing) return E_CAPTURE      /* a capture in the global mode forbids these calls meanwhile */
static struct f_alloc *alloc_of(dptr p) { for (int i = 0; i < 8; i++) if (w.allocs[i].data && w.allocs[i].ptr == p) return &w.allocs[i]; return NULL; }
static struct f_array *array_of(void *p) { for (int i = 0; i < 4; i++) if (w.arrays[i].used && p == &w.arrays[i]) return &w.arrays[i]; return NULL; }
/* the "wrong" scenario spoils one thing at a time, so that each check of the image subtests is the only one that can
 * notice: the surface on the primary context's image, the copy out on its target, the texture on the shared queue's
 * image, and all three on its target */
static int is_target(const struct f_array *a) { return a->imported && a->data == (const unsigned char *)w.images[0].texels ? (w.images[0].usage & VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT) != 0 : 0; }
static int spoil_texture(const struct f_array *a) { return w.scenario == S_WRONG && a->imported && w.current == 2; }
static int spoil_copy(const struct f_array *a) { return w.scenario == S_WRONG && a->imported && is_target(a); }
static int spoil_surface(const struct f_array *a) { return w.scenario == S_WRONG && (w.current == 2) == is_target(a); }
static int c_Init(unsigned f) { return f ? E_VALUE : 0; }
static int c_DeviceGet(int *d, int n) { if (n) return E_VALUE; *d = 0; return 0; }
static int c_DeviceGetCount(int *n) { *n = 1; return 0; }
static int c_DeviceGetName(char *name, int len, int d) { if (d || len < 16) return E_VALUE; snprintf(name, (size_t)len, "Stand-in GPU"); return 0; }
static int c_DeviceGetUuid(unsigned char *id, int d) {   /* the card's UUID, as Vulkan gives it for its physical device */
    if (d) return E_VALUE;
    for (int i = 0; i < 16; i++) id[i] = (unsigned char)(0x10 + i);
    if (w.scenario == S_WRONG2) id[15] ^= 0xff;
    return 0;
}
static int c_DeviceGetAttribute(int *v, int attribute, int d) { if (attribute != 138 || d) return E_VALUE; *v = offered(); return 0; }
static int c_GetErrorName(int e, const char **n) { *n = e == E_UNKNOWN ? "CUDA_ERROR_UNKNOWN" : e == 801 ? "CUDA_ERROR_NOT_SUPPORTED" : e == E_VALUE ? "CUDA_ERROR_INVALID_VALUE" : "CUDA_ERROR_OTHER"; return 0; }
static int c_GetErrorString(int e, const char **s) { *s = e && w.scenario != S_WRONG ? "out of memory" : "no error"; return 0; }
static int c_PrimaryCtxRetain(void **c, int d) { if (d) return E_VALUE; w.plain_ctx++; *c = &w.plain_ctx; return 0; }
static int c_PrimaryCtxRelease(int d) { if (d || !w.plain_ctx) return E_VALUE; w.plain_ctx--; return 0; }
static void *current_ctx(void) { return w.current == 1 ? (void *)&w.plain_ctx : w.current == 2 ? (void *)&w.own_ctx : NULL; }
static int c_CtxSetCurrent(void *c) {
    if (c && !(c == &w.plain_ctx && w.plain_ctx) && !(c == &w.own_ctx && w.own_ctx)) return E_VALUE;
    w.current = !c ? 0 : c == &w.plain_ctx ? 1 : 2; return 0;
}
static int c_CtxGetCurrent(void **c) { *c = current_ctx(); return 0; }
static int c_CtxPopCurrent(void **c) {
    NEED_CTX;
    *c = w.scenario == S_WRONG4 ? (void *)&w.plain_ctx : current_ctx();
    if (w.scenario != S_WRONG3) w.current = 0;
    return 0;
}
static int c_CtxPushCurrent(void *c) { if (!c) return E_VALUE; return w.scenario == S_WRONG2 ? 0 : c_CtxSetCurrent(c); }
static int c_CtxCreate_v4(void **c, struct i_ctxparams *p, unsigned flags, int d) {
    if (!p || p->affinity || p->affinities || flags || d || w.own_ctx) return E_VALUE;
    if (p->cig) {   /* on a queue: the data of one that is alive, from a driver that gives queues */
        if (p->cig->type != 2 || !p->cig->data) return E_VALUE;
        if (!offered()) return 801;
        if (!w.queues || memcmp(p->cig->data, w.queue_blob, QUEUE_DATA)) return E_VALUE;
        if (w.scenario == S_REFUSED) return 801;
        w.cig_once = 1;
    } else {
        if (offered()) bad("cuCtxCreate_v4 without a queue's data on a driver that gives queues");
        if (w.scenario == S_REFUSED3) return 801;
    }
    w.own_ctx++; w.own_shared = p->cig != NULL; w.current = 2; *c = &w.own_ctx; return 0;
}
static int c_CtxDestroy(void *c) {
    if (c != &w.own_ctx || !w.own_ctx) return E_VALUE;
    if (w.modules) bad("cuCtxDestroy with modules loaded");
    w.own_ctx--; w.own_shared = 0; w.current = 0; if (w.scenario == S_LEAK) w.leaked++;
    return 0;
}
static int c_CtxGetLimit(size_t *v, int limit) { NEED_CTX; if (limit != 8) return E_VALUE; *v = w.current == 2 && w.own_shared && w.scenario != S_WRONG; return 0; }
static int c_CtxSynchronize(void) { NEED_CTX; return 0; }
/* a module is its image: the kernels of the image module are asked for by the names that the generated header has */
static int c_ModuleLoadData(void **m, const void *image) {
    NEED_CTX;
    if (image != k_ptx && image != k_sm120_cubin && image != k_img_ptx && image != k_img_sm120_cubin) return E_VALUE;
    w.modules++; *m = (void *)(uintptr_t)image; return 0;
}
static int has_name(const void *image, size_t size, const char *name) {
    const size_t n = strlen(name); const unsigned char *p = image;
    for (size_t i = 0; i + n < size; i++) {                     /* the whole name: nothing of a longer one after it */
        const unsigned char after = p[i + n];
        if (!memcmp(p + i, name, n) && after != '_' && !((after | 0x20) >= 'a' && (after | 0x20) <= 'z') && !(after >= '0' && after <= '9')) return 1;
    }
    return 0;
}
static int c_ModuleGetFunction(void **f, void *m, const char *name) {
    static const char *const names[4] = { "nvg_store", "nvg_tex_words", "nvg_surf_words", "nvg_tex_lerp" };
    const int images = m == (const void *)k_img_ptx || m == (const void *)k_img_sm120_cubin;
    for (int i = 0; i < 4; i++) {
        if (strcmp(name, names[i]) || (i == K_STORE) == images) continue;
        if (m == (const void *)k_img_ptx && !has_name(k_img_ptx, sizeof k_img_ptx, name)) return 500;
        if (m == (const void *)k_img_sm120_cubin && !has_name(k_img_sm120_cubin, sizeof k_img_sm120_cubin, name)) return 500;
        *f = (void *)(uintptr_t)&kernel_id[i]; return 0;
    }
    return 500;   /* CUDA_ERROR_NOT_FOUND */
}
static int c_ModuleUnload(void *m) { (void)m; if (!w.modules) return E_VALUE; w.modules--; return 0; }
static int c_MemAlloc(dptr *d, size_t bytes) {
    NEED_CTX; NOT_RECORDING;
    for (int i = 0; i < 8; i++) if (!w.allocs[i].data) {
        w.allocs[i] = (struct f_alloc){ 0x700000000ull + 0x1000000ull * (unsigned)i, bytes, calloc(1, bytes) };
        memset(w.allocs[i].data, 0xa5, bytes); *d = w.allocs[i].ptr; return 0;
    }
    return 2;
}
static int c_MemFree(dptr d) { struct f_alloc *a = alloc_of(d); if (!a) return E_VALUE; free(a->data); memset(a, 0, sizeof *a); return 0; }
static int c_MemsetD32(dptr d, unsigned v, size_t n) { NOT_RECORDING; struct f_alloc *a = alloc_of(d); if (!a || n * 4 > a->bytes) return E_VALUE; for (size_t i = 0; i < n; i++) memcpy(a->data + 4 * i, &v, 4); return 0; }
static int c_MemcpyDtoH(void *dst, dptr src, size_t n) { NOT_RECORDING; struct f_alloc *a = alloc_of(src); if (!a || n > a->bytes) return E_VALUE; memcpy(dst, a->data, n); return 0; }
static int c_MemcpyDtoHAsync(void *dst, dptr src, size_t n, void *st);
static int c_MemcpyHtoD(dptr dst, const void *src, size_t n) { NOT_RECORDING; struct f_alloc *a = alloc_of(dst); if (!a || n > a->bytes) return E_VALUE; memcpy(a->data, src, n); return 0; }
static int run(const struct f_launch *l) {
    struct f_alloc *out = alloc_of(l->d);
    if (l->kernel == K_STORE) {                                  /* out[i] = i ^ base, 4 blocks of 256 threads */
        if (!out || out->bytes < WORDS * 4 || l->grid[0] * l->block[0] != WORDS) return E_VALUE;
        for (uint32_t i = 0; i < WORDS; i++) { const uint32_t v = i ^ l->base; memcpy(out->data + 4 * i, &v, 4); }
        return 0;
    }
    if (l->kernel == K_SURF) {                                   /* texel (x, y) = (y * w + x) ^ base */
        const uintptr_t n = (uintptr_t)l->object - 0x5f0000;
        struct f_array *a = n < 4 ? w.surfs[n] : NULL;
        if (!a) return E_HANDLE;
        if (spoil_surface(a)) return 0;                          /* nothing reaches the image */
        for (int y = 0; y < l->h && y < a->h && y < (int)(l->grid[1] * l->block[1]); y++) for (int x = 0; x < l->w && x < a->w && x < (int)(l->grid[0] * l->block[0]); x++) {
            const uint32_t v = (uint32_t)(y * l->w + x) ^ l->base; memcpy(a->data + 4 * (y * a->w + x), &v, 4);
        }
        return 0;
    }
    const uintptr_t n = (uintptr_t)l->object - 0x7e0000;
    struct f_tex *t = n < 4 && w.texs[n].used ? &w.texs[n] : NULL;
    if (!t || !out) return E_HANDLE;
    for (int y = 0; y < l->h && y < (int)(l->grid[1] * l->block[1]); y++) for (int x = 0; x < l->w && x < (int)(l->grid[0] * l->block[0]); x++) {
        if (l->kernel == K_TEX) {                                /* the texel as an integer: only a texture that reads integers, unfiltered, gives it */
            uint32_t v = 0; if (t->flags == 1 && !t->filter && x < t->a->w && y < t->a->h) memcpy(&v, t->a->data + 4 * (y * t->a->w + x), 4);
            if (spoil_texture(t->a)) v ^= 1;
            if ((size_t)(y * l->w + x) * 4 + 4 <= out->bytes) memcpy(out->data + 4 * (y * l->w + x), &v, 4);
        } else if (x < l->w - 1) {                               /* half way between texels x and x + 1: their average with the linear filter, else the second */
            float a = 0, b = 0, v; if (x + 1 < t->a->w && y < t->a->h) { memcpy(&a, t->a->data + 4 * (y * t->a->w + x), 4); memcpy(&b, t->a->data + 4 * (y * t->a->w + x + 1), 4); }
            v = t->filter == 1 && !t->flags && w.scenario != S_WRONG ? (a + b) / 2 : b;
            if ((size_t)(y * (l->w - 1) + x) * 4 + 4 <= out->bytes) memcpy(out->data + 4 * (y * (l->w - 1) + x), &v, 4);
        }
    }
    return 0;
}
static int c_LaunchKernel(void *f, unsigned gx, unsigned gy, unsigned gz, unsigned bx, unsigned by, unsigned bz, unsigned sh, void *st, void **params, void **extra) {
    NEED_CTX;
    if (gz != 1 || bz != 1 || sh || extra || (const int *)f < kernel_id || (const int *)f > kernel_id + 3) return E_VALUE;
    struct f_launch l = { *(const int *)f, { gx, gy }, { bx, by }, 0, 0, 0, 0, 0 };
    if (l.kernel == K_STORE) { l.d = *(const dptr *)params[0]; l.base = *(const uint32_t *)params[1]; }
    else if (l.kernel == K_SURF) { l.object = *(const unsigned long long *)params[0]; l.w = *(const int *)params[1]; l.h = *(const int *)params[2]; l.base = *(const uint32_t *)params[3]; }
    else { l.d = *(const dptr *)params[0]; l.object = *(const unsigned long long *)params[1]; l.w = *(const int *)params[2]; l.h = *(const int *)params[3]; }
    if (st && w.capturing) {                                     /* recorded, with its arguments as they are now, and not run */
        if (w.nrecorded == 4) return E_VALUE;
        w.recorded[w.nrecorded++] = l;
        return w.scenario == S_WRONG ? run(&l) : 0;
    }
    return run(&l);
}
static int c_StreamCreate(void **s, unsigned flags) { NEED_CTX; NOT_RECORDING; if (flags) return E_VALUE; w.streams++; *s = &w.streams; return 0; }
static int c_StreamDestroy(void *s) { if (s != &w.streams || !w.streams) return E_HANDLE; if (w.capturing) bad("cuStreamDestroy of a stream that is recording"); w.streams--; return 0; }
static int c_StreamSynchronize(void *s) { NOT_RECORDING; return s == &w.streams && w.streams ? 0 : E_HANDLE; }
static int c_MemcpyDtoHAsync(void *dst, dptr src, size_t n, void *st) { if (st != &w.streams || !w.streams) return E_HANDLE; return c_MemcpyDtoH(dst, src, n); }
static int c_EventCreate(void **e, unsigned flags) {
    NEED_CTX; if (flags) return E_VALUE;
    for (int i = 0; i < 4; i++) if (!w.event_used[i]) { w.event_used[i] = 1; w.event_time[i] = -1; w.events++; *e = &w.event_time[i]; return 0; }
    return 2;
}
static int event_index(void *e) { const ptrdiff_t i = (double *)e - w.event_time; return i >= 0 && i < 4 && w.event_used[i] ? (int)i : -1; }
static int c_EventRecord(void *e, void *s) { const int i = event_index(e); if (i < 0 || s) return E_HANDLE; w.event_time[i] = w.clock += 0.25; return 0; }
static int c_EventSynchronize(void *e) { return event_index(e) < 0 ? E_HANDLE : 0; }
static int c_EventElapsedTime(float *ms, void *a, void *b) {
    const int i = event_index(a), k = event_index(b);
    if (i < 0 || k < 0 || w.event_time[i] < 0 || w.event_time[k] < 0) return E_HANDLE;
    *ms = (float)(w.scenario == S_WRONG ? w.event_time[i] - w.event_time[k] : w.event_time[k] - w.event_time[i]); return 0;
}
static int c_EventDestroy(void *e) { const int i = event_index(e); if (i < 0) return E_HANDLE; w.event_used[i] = 0; w.events--; return 0; }
static int c_StreamBeginCapture(void *s, int mode) { if (s != &w.streams || !w.streams || mode || w.capturing) return E_VALUE; w.capturing = 1; w.nrecorded = 0; return 0; }
static int c_StreamIsCapturing(void *s, int *status) { if (s != &w.streams || !w.streams) return E_HANDLE; *status = w.capturing; return 0; }
static int c_StreamEndCapture(void *s, void **g) { if (s != &w.streams || !w.capturing) return E_VALUE; w.capturing = 0; w.graphs++; *g = &w.graphs; return 0; }
static int c_GraphInstantiate(void **x, void *g, unsigned long long flags) { NOT_RECORDING; if (g != &w.graphs || !w.graphs || flags) return E_VALUE; w.execs++; *x = &w.execs; return 0; }
static int c_GraphLaunch(void *x, void *s) {
    if (x != &w.execs || !w.execs || s != &w.streams) return E_HANDLE;
    for (int i = 0; i < w.nrecorded; i++) { const int e = run(&w.recorded[i]); if (e) return e; }
    return 0;
}
static int c_GraphExecDestroy(void *x) { if (x != &w.execs || !w.execs) return E_HANDLE; w.execs--; return 0; }
static int c_GraphDestroy(void *g) { if (g != &w.graphs || !w.graphs) return E_HANDLE; w.graphs--; return 0; }
static struct f_array *new_array(int width, int height, unsigned char *data) {
    for (int i = 0; i < 4; i++) if (!w.arrays[i].used) {
        w.arrays[i] = (struct f_array){ 1, width, height, data != NULL, data ? data : calloc(4, (size_t)width * (size_t)height) };
        return &w.arrays[i];
    }
    return NULL;
}
static int c_ArrayCreate(void **a, const struct i_arraydesc *d) {
    NEED_CTX;
    if (d->format != 0x20 || d->channels != 1 || !d->width || !d->height) return E_VALUE;      /* this stand-in knows the one-float array */
    struct f_array *n = new_array((int)d->width, (int)d->height, NULL);
    if (!n) return 2;
    *a = n; return 0;
}
static int c_ArrayDestroy(void *p) { struct f_array *a = array_of(p); if (!a || a->imported) return E_HANDLE; free(a->data); a->used = 0; return 0; }
/* rows between linear device memory and an array, either way; the array side has no pitch */
static int c_Memcpy2DAsync(const struct i_copy2d *c, void *s) {
    NEED_CTX;
    if (s != &w.streams || !w.streams || c->src_x || c->src_y || c->dst_x || c->dst_y) return E_VALUE;
    const int in = c->src_type == 2 && c->dst_type == 3, out = c->src_type == 3 && c->dst_type == 2;
    struct f_array *a = array_of(in ? c->dst_array : c->src_array); struct f_alloc *m = alloc_of(in ? c->src_dev : c->dst_dev);
    const size_t pitch = in ? c->src_pitch : c->dst_pitch;
    if ((!in && !out) || !a || !m || c->width_bytes != (size_t)a->w * 4 || c->height != (size_t)a->h || pitch < c->width_bytes || pitch * (c->height - 1) + c->width_bytes > m->bytes) return E_VALUE;
    for (size_t y = 0; y < c->height; y++) {
        if (in) memcpy(a->data + y * (size_t)a->w * 4, m->data + y * pitch, c->width_bytes);
        else if (!spoil_copy(a)) memcpy(m->data + y * pitch, a->data + y * (size_t)a->w * 4, c->width_bytes);
    }
    return 0;
}
static int c_TexObjectCreate(unsigned long long *t, const struct i_resdesc *r, const struct i_texdesc *d, const void *view) {
    NEED_CTX;
    struct f_array *a = array_of(r->res.array.array);
    if (r->type || r->flags || !a || view || d->address[0] != 1 || d->address[1] != 1 || (d->filter != 0 && d->filter != 1) || (d->flags & ~1u)) return E_VALUE;
    for (int i = 0; i < 4; i++) if (!w.texs[i].used) { w.texs[i] = (struct f_tex){ 1, d->filter, (int)d->flags, a }; *t = 0x7e0000 + (unsigned)i; return 0; }
    return 2;
}
static int c_TexObjectDestroy(unsigned long long t) { const unsigned long long n = t - 0x7e0000; if (n >= 4 || !w.texs[n].used) return E_HANDLE; w.texs[n].used = 0; return 0; }
static int c_SurfObjectCreate(unsigned long long *s, const struct i_resdesc *r) {
    NEED_CTX;
    struct f_array *a = array_of(r->res.array.array);
    if (r->type || r->flags || !a) return E_VALUE;
    for (int i = 0; i < 4; i++) if (!w.surfs[i]) { w.surfs[i] = a; *s = 0x5f0000 + (unsigned)i; return 0; }
    return 2;
}
static int c_SurfObjectDestroy(unsigned long long s) { const unsigned long long n = s - 0x5f0000; if (n >= 4 || !w.surfs[n]) return E_HANDLE; w.surfs[n] = NULL; return 0; }
static int c_ImportExternalMemory(void **x, const struct i_memdesc *m) {
    NEED_CTX;
    const int n = m->handle.fd - FD0;
    if (m->type != 1 || n < 0 || n > 1 || !w.images[n].used || !w.images[n].bound || m->size != ALLOCATION || m->flags != (unsigned)w.images[n].dedicated) return E_VALUE;
    w.images[n].mapped = 1; w.extmems++; *x = &w.images[n]; return 0;
}
static int c_MappedMipmappedArray(void **mip, void *x, const struct i_mipdesc *m) {
    struct f_image *im = x == &w.images[0] || x == &w.images[1] ? x : NULL;
    if (!im || !im->mapped) return E_HANDLE;
    const int target = (im->usage & VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT) != 0;
    if (m->offset || m->array.width != F_W || m->array.height != F_H || m->array.depth || m->array.format != 0x01 || m->array.channels != 4 || m->levels != 1 ||
        m->array.flags != (target ? 0x20u : 0u)) return E_VALUE;
    if (w.scenario == S_REFUSED2 && w.devices_made == 2 && target) return E_UNKNOWN;
    struct f_array *a = new_array(F_W, F_H, (unsigned char *)im->texels);
    if (!a) return 2;
    *mip = a; return 0;
}
static int c_MipmappedArrayGetLevel(void **level, void *mip, unsigned n) { struct f_array *a = array_of(mip); if (!a || !a->imported || n) return E_VALUE; *level = a; return 0; }
static int c_MipmappedArrayDestroy(void *mip) {
    struct f_array *a = array_of(mip);
    if (!a || !a->imported) return E_HANDLE;
    for (int i = 0; i < 4; i++) if ((w.texs[i].used && w.texs[i].a == a) || w.surfs[i] == a) bad("cuMipmappedArrayDestroy with a texture or a surface still on it");
    a->used = 0; return 0;
}
static int c_DestroyExternalMemory(void *x) {
    struct f_image *im = x == &w.images[0] || x == &w.images[1] ? x : NULL;
    if (!im || !im->mapped) return E_HANDLE;
    for (int i = 0; i < 4; i++) if (w.arrays[i].used && w.arrays[i].data == (unsigned char *)im->texels) bad("cuDestroyExternalMemory with its array alive");
    im->mapped = 0; w.extmems--; return 0;
}
static int c_ImportExternalSemaphore(void **x, const struct i_semdesc *d) {
    NEED_CTX;
    if (d->type != 1 || d->handle.fd != FD_SEMAPHORE || d->flags || !w.sems || w.extsems) return E_VALUE;
    w.extsems++; *x = &w.extsems; return 0;
}
static int sem_call(void *const *array, const struct i_semparams *p, unsigned n, void *st) {
    if (n != 1 || array[0] != &w.extsems || !w.extsems || st || p->flags) return E_VALUE;
    for (int i = 0; i < 9; i++) if (p->params[i]) return E_VALUE;
    return 0;
}
static int c_SignalExternalSemaphores(void *const *array, const struct i_semparams *p, unsigned n, void *st) {
    NEED_CTX;
    const int e = sem_call(array, p, n, st); if (e) return e;
    if (w.sem_pending) bad("CUDA signals a semaphore that is still signalled");
    w.sem_pending = 1; return 0;
}
static int c_WaitExternalSemaphores(void *const *array, const struct i_semparams *p, unsigned n, void *st) {
    NEED_CTX;
    const int e = sem_call(array, p, n, st); if (e) return e;
    if (!w.sem_pending) bad("CUDA waits on a semaphore nobody signalled");
    w.sem_pending = 0; return 0;
}
static int c_DestroyExternalSemaphore(void *x) { if (x != &w.extsems || !w.extsems) return E_HANDLE; w.extsems--; return 0; }

static void *f_dlopen(const char *name) { return strcmp(name, "libcuda.so.1") ? NULL : (void *)&w; }
static const char *f_dlerror(void) { return "stand-in"; }
static void *f_dlsym(void *h, const char *name) {
    (void)h;
#define C(n, f) if (!strcmp(name, #n)) return (void *)(uintptr_t)f;
    C(cuInit, c_Init) C(cuDeviceGet, c_DeviceGet) C(cuDeviceGetCount, c_DeviceGetCount) C(cuDeviceGetAttribute, c_DeviceGetAttribute) C(cuGetErrorName, c_GetErrorName)
    C(cuGetErrorString, c_GetErrorString) C(cuDevicePrimaryCtxRetain, c_PrimaryCtxRetain) C(cuDevicePrimaryCtxRelease_v2, c_PrimaryCtxRelease) C(cuCtxSetCurrent, c_CtxSetCurrent)
    C(cuCtxCreate_v4, c_CtxCreate_v4) C(cuCtxDestroy_v2, c_CtxDestroy) C(cuCtxGetLimit, c_CtxGetLimit) C(cuCtxSynchronize, c_CtxSynchronize) C(cuModuleLoadData, c_ModuleLoadData)
    C(cuModuleGetFunction, c_ModuleGetFunction) C(cuModuleUnload, c_ModuleUnload) C(cuMemAlloc_v2, c_MemAlloc) C(cuMemFree_v2, c_MemFree) C(cuMemsetD32_v2, c_MemsetD32)
    C(cuMemcpyDtoH_v2, c_MemcpyDtoH) C(cuMemcpyHtoD_v2, c_MemcpyHtoD) C(cuLaunchKernel, c_LaunchKernel) C(cuStreamCreate, c_StreamCreate) C(cuStreamDestroy_v2, c_StreamDestroy)
    C(cuStreamSynchronize, c_StreamSynchronize) C(cuEventCreate, c_EventCreate) C(cuEventRecord, c_EventRecord) C(cuEventSynchronize, c_EventSynchronize)
    C(cuEventElapsedTime_v2, c_EventElapsedTime) C(cuEventDestroy_v2, c_EventDestroy) C(cuStreamBeginCapture_v2, c_StreamBeginCapture) C(cuStreamIsCapturing, c_StreamIsCapturing)
    C(cuStreamEndCapture, c_StreamEndCapture) C(cuGraphInstantiateWithFlags, c_GraphInstantiate) C(cuGraphLaunch, c_GraphLaunch) C(cuGraphExecDestroy, c_GraphExecDestroy)
    C(cuGraphDestroy, c_GraphDestroy) C(cuArrayCreate_v2, c_ArrayCreate) C(cuArrayDestroy, c_ArrayDestroy) C(cuMemcpy2DAsync_v2, c_Memcpy2DAsync) C(cuTexObjectCreate, c_TexObjectCreate)
    C(cuTexObjectDestroy, c_TexObjectDestroy) C(cuSurfObjectCreate, c_SurfObjectCreate) C(cuSurfObjectDestroy, c_SurfObjectDestroy) C(cuImportExternalMemory, c_ImportExternalMemory)
    C(cuExternalMemoryGetMappedMipmappedArray, c_MappedMipmappedArray) C(cuMipmappedArrayGetLevel, c_MipmappedArrayGetLevel) C(cuMipmappedArrayDestroy, c_MipmappedArrayDestroy)
    C(cuDestroyExternalMemory, c_DestroyExternalMemory) C(cuDeviceGetName, c_DeviceGetName) C(cuDeviceGetUuid_v2, c_DeviceGetUuid) C(cuCtxGetCurrent, c_CtxGetCurrent)
    C(cuCtxPopCurrent_v2, c_CtxPopCurrent) C(cuCtxPushCurrent_v2, c_CtxPushCurrent) C(cuMemcpyDtoHAsync_v2, c_MemcpyDtoHAsync) C(cuImportExternalSemaphore, c_ImportExternalSemaphore)
    C(cuSignalExternalSemaphoresAsync, c_SignalExternalSemaphores) C(cuWaitExternalSemaphoresAsync, c_WaitExternalSemaphores) C(cuDestroyExternalSemaphore, c_DestroyExternalSemaphore)
#undef C
    return NULL;
}

int main(int argc, char **argv) {
    static const char *const names[SCENARIOS] = { "same", "leak", "nocig", "refused", "refused2", "wrong", "wrong2", "wrong3", "wrong4", "noqueue", "refused3" };
    w.scenario = -1;
    for (int i = 0; i < SCENARIOS; i++) if (argc == 2 && !strcmp(argv[1], names[i])) w.scenario = i;
    if (w.scenario < 0) { fprintf(stderr, "usage: %s same|leak|nocig|noqueue|refused|refused2|refused3|wrong|wrong2|wrong3|wrong4\n", argv[0]); return 64; }
    gipa = f_gipa; g_dlopen = f_dlopen; g_dlsym = f_dlsym; g_dlerror = f_dlerror; inst = H(VkInstance, 0x1); pd = H(VkPhysicalDevice, 0x2); fam = 0;
    res_mark_fwd("start");
    int rc = cuda_img_phase();
    res_mark_fwd("done");
    printf("STANDIN_LIVE objects=%d out of order=%d\n", live_objects(), w.bad);
    printf("RT_PROBE DONE rc=%d\n", rc);
    return rc;
}
