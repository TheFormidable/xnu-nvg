/* SPDX-License-Identifier: Apache-2.0 */
/* nvg-core device layer (nvg_device.h). */
#include "nvg_device.h"
#include "../../include/nvg_binding_abi.h"
#include <pthread.h>
#include <stdatomic.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHUNK_BYTES   (256u << 10)
#define TABLE_BYTES   256u           /* 31 x u64, rounded to the descriptor's range */
#define MAX_BYTES_ARG 4096u
#define MAX_VARIANTS  16u
#define SETS_PER_POOL 64u

struct vkd {
    PFN_vkDestroyInstance DestroyInstance;
    PFN_vkEnumeratePhysicalDevices EnumeratePhysicalDevices;
    PFN_vkGetPhysicalDeviceProperties GetPhysicalDeviceProperties;
    PFN_vkGetPhysicalDeviceFeatures2 GetPhysicalDeviceFeatures2;
    PFN_vkGetPhysicalDeviceMemoryProperties GetPhysicalDeviceMemoryProperties;
    PFN_vkGetPhysicalDeviceQueueFamilyProperties GetPhysicalDeviceQueueFamilyProperties;
    PFN_vkEnumerateDeviceExtensionProperties EnumerateDeviceExtensionProperties;
    PFN_vkCreateDevice CreateDevice;
    PFN_vkGetDeviceProcAddr GetDeviceProcAddr;
    PFN_vkDestroyDevice DestroyDevice;
    PFN_vkDeviceWaitIdle DeviceWaitIdle;
    PFN_vkGetDeviceQueue GetDeviceQueue;
    PFN_vkAllocateMemory AllocateMemory;
    PFN_vkFreeMemory FreeMemory;
    PFN_vkMapMemory MapMemory;
    PFN_vkCreateBuffer CreateBuffer;
    PFN_vkDestroyBuffer DestroyBuffer;
    PFN_vkGetBufferMemoryRequirements GetBufferMemoryRequirements;
    PFN_vkGetDeviceBufferMemoryRequirements GetDeviceBufferMemoryRequirements;
    PFN_vkBindBufferMemory BindBufferMemory;
    PFN_vkGetBufferDeviceAddress GetBufferDeviceAddress;
    PFN_vkCreateDescriptorSetLayout CreateDescriptorSetLayout;
    PFN_vkDestroyDescriptorSetLayout DestroyDescriptorSetLayout;
    PFN_vkCreatePipelineLayout CreatePipelineLayout;
    PFN_vkDestroyPipelineLayout DestroyPipelineLayout;
    PFN_vkCreateDescriptorPool CreateDescriptorPool;
    PFN_vkDestroyDescriptorPool DestroyDescriptorPool;
    PFN_vkAllocateDescriptorSets AllocateDescriptorSets;
    PFN_vkUpdateDescriptorSets UpdateDescriptorSets;
    PFN_vkDestroyPipeline DestroyPipeline;
    PFN_vkCmdBindPipeline CmdBindPipeline;
    PFN_vkCmdBindDescriptorSets CmdBindDescriptorSets;
    PFN_vkCmdPushConstants CmdPushConstants;
    PFN_vkCmdDispatch CmdDispatch;
    PFN_vkCmdCopyBuffer CmdCopyBuffer;
    PFN_vkCmdFillBuffer CmdFillBuffer;
};

struct mapping { uint64_t memory; void *ptr; };

struct chunk {
    VkBuffer buffer;
    struct nvg_allocation al;
    uint8_t *map;
    VkDeviceAddress address;
    VkDescriptorSet set;
    uint32_t used;
    struct chunk *next;
};

enum { DEFER_BUFFER = 1, DEFER_PIPELINE = 2 };
struct deferred {
    int kind;
    uint64_t until;
    struct nvg_buffer *buffer;
    VkPipeline pipeline;
};

struct nvg_device {
    VkInstance instance;
    VkPhysicalDevice phys;
    VkDevice dev;
    PFN_vkGetDeviceProcAddr gdpa;
    struct vkd vk;
    struct nvg_vk_fns qf;
    struct nvg_pq *pq;
    struct nvg_device_caps caps;
    VkPhysicalDeviceMemoryProperties mem;
    uint32_t type_private, type_shared, type_upload;
    uint64_t ubo_align;
    pthread_mutex_t mu;               /* allocator, rid table, mappings, deferred list, chunk pool, descriptor pools */
    struct nvg_allocator *alloc;
    struct nvg_rid_table *rids;
    struct mapping *maps; size_t nmaps, capmaps;
    struct deferred *def; size_t ndef, capdef;
    uint64_t live_buffers, live_bytes;
    struct chunk *free_chunks;
    VkDescriptorPool *pools; size_t npools, cappools; uint32_t pool_left;
    VkDescriptorSetLayout set0;
    VkPipelineLayout layout;
    VkDescriptorSetLayoutBinding set0_binding;
    VkDescriptorSetLayoutCreateInfo set0_info;
    VkPushConstantRange push;
};

struct variant { uint32_t local[3], tg[NVG_TG_SLOTS]; VkPipeline pipe; };
struct nvg_kernel {
    struct nvg_device *d;
    nvg_kernel_build_fn build;
    void *ctx;
    uint32_t static_tg;
    pthread_mutex_t mu;
    struct variant v[MAX_VARIANTS];
    unsigned n;
};

struct nvg_cmd {
    struct nvg_device *d;
    struct nvg_cb *cb;
    struct chunk *chunks;             /* chunks[0] is the one being filled */
    atomic_int refs;                  /* the caller and, once committed, the completion handler */
    int error;
    char text[160];
    /* compute state */
    int in_compute;
    struct nvg_kernel *kernel;
    VkPipeline bound;
    uint64_t addr[NVG_ADDRESS_TABLE_ENTRIES];
    const struct nvg_buffer *buf[NVG_ADDRESS_TABLE_ENTRIES];
    uint64_t off[NVG_ADDRESS_TABLE_ENTRIES];
    uint32_t tg_len[NVG_TG_SLOTS];
};

/* ---- small helpers ------------------------------------------------------------------------------------------------ */
static void say(char *why, size_t n, const char *fmt, ...)
{
    if (!why || !n) return;
    va_list a; va_start(a, fmt); vsnprintf(why, n, fmt, a); va_end(a);
}
static void cmd_fail(struct nvg_cmd *c, int err, const char *fmt, ...)
{
    if (c->error) return;
    c->error = err ? err : -1;
    va_list a; va_start(a, fmt); vsnprintf(c->text, sizeof c->text, fmt, a); va_end(a);
}
static int grow(void **p, size_t *cap, size_t need, size_t elem)
{
    if (need <= *cap) return 0;
    size_t n = *cap ? *cap * 2 : 16;
    while (n < need) n *= 2;
    void *q = realloc(*p, n * elem);
    if (!q) return -1;
    *p = q; *cap = n;
    return 0;
}

/* ---- memory -------------------------------------------------------------------------------------------------------- */
static int map_put(struct nvg_device *d, uint64_t memory, void *ptr)
{
    if (grow((void **)&d->maps, &d->capmaps, d->nmaps + 1, sizeof *d->maps)) return -1;
    d->maps[d->nmaps++] = (struct mapping){ memory, ptr };
    return 0;
}
static void *map_get(struct nvg_device *d, uint64_t memory)
{
    for (size_t i = d->nmaps; i-- > 0;) if (d->maps[i].memory == memory) return d->maps[i].ptr;
    return NULL;
}
static void map_drop(struct nvg_device *d, uint64_t memory)
{
    for (size_t i = 0; i < d->nmaps; i++)
        if (d->maps[i].memory == memory) { d->maps[i] = d->maps[--d->nmaps]; return; }
}
static int host_visible(const struct nvg_device *d, uint32_t type)
{
    return (d->mem.memoryTypes[type].propertyFlags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT) != 0;
}
static int block_alloc(void *ctx, uint32_t type, uint64_t size, uint64_t *out)
{
    struct nvg_device *d = ctx;
    VkMemoryAllocateFlagsInfo fl = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO, NULL, VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT, 0 };
    VkMemoryAllocateInfo ai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, &fl, size, type };
    VkDeviceMemory m;
    VkResult r = d->vk.AllocateMemory(d->dev, &ai, NULL, &m);
    if (r) return r;
    if (host_visible(d, type)) {
        void *p = NULL;
        if ((r = d->vk.MapMemory(d->dev, m, 0, VK_WHOLE_SIZE, 0, &p)) || map_put(d, (uint64_t)m, p)) {
            d->vk.FreeMemory(d->dev, m, NULL);
            return r ? r : VK_ERROR_OUT_OF_HOST_MEMORY;
        }
    }
    *out = (uint64_t)m;
    return 0;
}
static void block_free(void *ctx, uint32_t type, uint64_t h)
{
    struct nvg_device *d = ctx;
    (void)type;
    map_drop(d, h);
    d->vk.FreeMemory(d->dev, (VkDeviceMemory)h, NULL);   /* unmaps */
}
/* the lowest-numbered type in bits with all of want; prefer one that also has pref */
static int pick_type(const struct nvg_device *d, uint32_t bits, VkMemoryPropertyFlags want, VkMemoryPropertyFlags pref,
                     VkMemoryPropertyFlags avoid)
{
    int best = -1, score = -1;
    for (uint32_t i = 0; i < d->mem.memoryTypeCount; i++) {
        VkMemoryPropertyFlags f = d->mem.memoryTypes[i].propertyFlags;
        if (!(bits >> i & 1) || (f & want) != want) continue;
        int s = ((f & pref) == pref ? 2 : 0) + (!(f & avoid) ? 1 : 0);
        if (s > score) { best = (int)i; score = s; }
    }
    return best;
}

/* ---- device -------------------------------------------------------------------------------------------------------- */
static int has_ext(const VkExtensionProperties *e, uint32_t n, const char *name)
{
    for (uint32_t i = 0; i < n; i++) if (!strcmp(e[i].extensionName, name)) return 1;
    return 0;
}

#define IPA(name) (d->vk.name = (PFN_vk##name)info->gipa(d->instance, "vk" #name))
#define DPA(name) (d->vk.name = (PFN_vk##name)d->gdpa(d->dev, "vk" #name))
#define QPA(name) (d->qf.name = (PFN_vk##name)d->gdpa(d->dev, "vk" #name))

struct nvg_device *nvg_device_create(const struct nvg_device_info *info, char *why, size_t why_len)
{
    say(why, why_len, "ok");
    if (!info || !info->gipa) { say(why, why_len, "no vkGetInstanceProcAddr"); return NULL; }
    struct nvg_device *d = calloc(1, sizeof *d);
    if (!d) { say(why, why_len, "out of memory"); return NULL; }
    pthread_mutex_init(&d->mu, NULL);
    PFN_vkCreateInstance CreateInstance = (PFN_vkCreateInstance)info->gipa(NULL, "vkCreateInstance");
    PFN_vkEnumerateInstanceVersion EnumerateInstanceVersion =
        (PFN_vkEnumerateInstanceVersion)info->gipa(NULL, "vkEnumerateInstanceVersion");
    /* an ICD reached without a loader may not answer vkEnumerateInstanceVersion; the device's apiVersion decides */
    uint32_t iv = VK_API_VERSION_1_3;
    if (!CreateInstance || (EnumerateInstanceVersion && (EnumerateInstanceVersion(&iv) || iv < VK_API_VERSION_1_3))) {
        say(why, why_len, "the driver offers no Vulkan 1.3 instance (version 0x%x)", iv);
        goto fail;
    }
    VkApplicationInfo app = { VK_STRUCTURE_TYPE_APPLICATION_INFO, NULL, info->app ? info->app : "nvgmetal", 1, "nvgmetal", 1,
                              VK_API_VERSION_1_3 };
    VkInstanceCreateInfo ici = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, NULL, 0, &app, 0, NULL, 0, NULL };
    VkResult r = CreateInstance(&ici, NULL, &d->instance);
    if (r) { say(why, why_len, "vkCreateInstance: %d", r); d->instance = VK_NULL_HANDLE; goto fail; }
    IPA(DestroyInstance); IPA(EnumeratePhysicalDevices); IPA(GetPhysicalDeviceProperties); IPA(GetPhysicalDeviceFeatures2);
    IPA(GetPhysicalDeviceMemoryProperties); IPA(GetPhysicalDeviceQueueFamilyProperties); IPA(EnumerateDeviceExtensionProperties);
    IPA(CreateDevice); IPA(GetDeviceProcAddr);
    if (!d->vk.DestroyInstance || !d->vk.EnumeratePhysicalDevices || !d->vk.CreateDevice || !d->vk.GetDeviceProcAddr ||
        !d->vk.GetPhysicalDeviceFeatures2) {
        say(why, why_len, "the driver's instance lacks a core entry point"); goto fail;
    }
    uint32_t np = 0;
    d->vk.EnumeratePhysicalDevices(d->instance, &np, NULL);
    VkPhysicalDevice pds[16];
    if (np > 16) np = 16;
    if (!np || d->vk.EnumeratePhysicalDevices(d->instance, &np, pds) < 0) { say(why, why_len, "no physical device"); goto fail; }
    for (uint32_t i = 0; i < np && !d->phys; i++) {
        VkPhysicalDeviceProperties p;
        d->vk.GetPhysicalDeviceProperties(pds[i], &p);
        if ((!info->require_vendor || p.vendorID == info->require_vendor) && p.apiVersion >= VK_API_VERSION_1_3) {
            d->phys = pds[i]; d->caps.props = p;
        }
    }
    if (!d->phys) { say(why, why_len, "no Vulkan 1.3 device of vendor 0x%04x", info->require_vendor); goto fail; }

    /* required features, as the driver reports them */
    VkPhysicalDeviceVulkan13Features f13 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES };
    VkPhysicalDeviceVulkan12Features f12 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, .pNext = &f13 };
    VkPhysicalDeviceFeatures2 f2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext = &f12 };
    d->vk.GetPhysicalDeviceFeatures2(d->phys, &f2);
    const char *missing = !f12.timelineSemaphore ? "timelineSemaphore" : !f13.synchronization2 ? "synchronization2"
                        : !f12.bufferDeviceAddress ? "bufferDeviceAddress" : !f2.features.shaderInt64 ? "shaderInt64" : NULL;
    if (missing) { say(why, why_len, "the device lacks %s", missing); goto fail; }
    uint32_t ne = 0;
    d->vk.EnumerateDeviceExtensionProperties(d->phys, NULL, &ne, NULL);
    VkExtensionProperties *ext = calloc(ne ? ne : 1, sizeof *ext);
    if (!ext || d->vk.EnumerateDeviceExtensionProperties(d->phys, NULL, &ne, ext) < 0) { free(ext); say(why, why_len, "extensions"); goto fail; }
    const char *want[4]; uint32_t nw = 0;
    if ((d->caps.pipeline_binary = has_ext(ext, ne, "VK_KHR_pipeline_binary"))) want[nw++] = "VK_KHR_pipeline_binary";
    if ((d->caps.external_memory_fd = has_ext(ext, ne, "VK_KHR_external_memory_fd"))) want[nw++] = "VK_KHR_external_memory_fd";
    if ((d->caps.external_semaphore_fd = has_ext(ext, ne, "VK_KHR_external_semaphore_fd"))) want[nw++] = "VK_KHR_external_semaphore_fd";
    free(ext);
    if ((info->flags & NVG_DEV_EXPORTABLE_TIMELINE) && !d->caps.external_semaphore_fd) {
        say(why, why_len, "an exportable timeline was asked for and the device lacks VK_KHR_external_semaphore_fd"); goto fail;
    }

    /* one queue that does graphics and compute (Metal's queues are logical: nvg_cq) */
    uint32_t nq = 0, family = UINT32_MAX;
    d->vk.GetPhysicalDeviceQueueFamilyProperties(d->phys, &nq, NULL);
    VkQueueFamilyProperties qp[16];
    if (nq > 16) nq = 16;
    d->vk.GetPhysicalDeviceQueueFamilyProperties(d->phys, &nq, qp);
    for (uint32_t i = 0; i < nq && family == UINT32_MAX; i++)
        if ((qp[i].queueFlags & (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT)) == (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT))
            family = i;
    if (family == UINT32_MAX) { say(why, why_len, "no graphics and compute queue family"); goto fail; }
    float prio = 1.0f;
    VkDeviceQueueCreateInfo qci = { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, NULL, 0, family, 1, &prio };
    VkPhysicalDeviceVulkan13Features e13 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES,
                                             .synchronization2 = VK_TRUE };
    VkPhysicalDeviceVulkan12Features e12 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, .pNext = &e13,
                                             .timelineSemaphore = VK_TRUE, .bufferDeviceAddress = VK_TRUE };
    /* VkPhysicalDevicePipelineBinaryFeaturesKHR, spelled out so older headers build it too */
    struct { VkStructureType sType; void *pNext; VkBool32 pipelineBinaries; } epb = {
        (VkStructureType)1000483000 /* VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PIPELINE_BINARY_FEATURES_KHR */, &e12, VK_TRUE };
    VkPhysicalDeviceFeatures2 e2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2,
                                     .pNext = d->caps.pipeline_binary ? (void *)&epb : (void *)&e12 };
    e2.features.shaderInt64 = VK_TRUE;
    VkDeviceCreateInfo dci = { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, &e2, 0, 1, &qci, 0, NULL, nw, want, NULL };
    if ((r = d->vk.CreateDevice(d->phys, &dci, NULL, &d->dev))) { say(why, why_len, "vkCreateDevice: %d", r); d->dev = VK_NULL_HANDLE; goto fail; }
    d->gdpa = d->vk.GetDeviceProcAddr;
    DPA(DestroyDevice); DPA(DeviceWaitIdle); DPA(GetDeviceQueue); DPA(AllocateMemory); DPA(FreeMemory); DPA(MapMemory);
    DPA(CreateBuffer); DPA(DestroyBuffer); DPA(GetBufferMemoryRequirements); DPA(GetDeviceBufferMemoryRequirements); DPA(BindBufferMemory); DPA(GetBufferDeviceAddress);
    DPA(CreateDescriptorSetLayout); DPA(DestroyDescriptorSetLayout); DPA(CreatePipelineLayout); DPA(DestroyPipelineLayout);
    DPA(CreateDescriptorPool); DPA(DestroyDescriptorPool); DPA(AllocateDescriptorSets); DPA(UpdateDescriptorSets);
    DPA(DestroyPipeline); DPA(CmdBindPipeline); DPA(CmdBindDescriptorSets); DPA(CmdPushConstants); DPA(CmdDispatch);
    DPA(CmdCopyBuffer); DPA(CmdFillBuffer);
    QPA(CreateSemaphore); QPA(DestroySemaphore); QPA(GetSemaphoreCounterValue); QPA(WaitSemaphores); QPA(QueueSubmit2);
    QPA(CreateCommandPool); QPA(DestroyCommandPool); QPA(AllocateCommandBuffers); QPA(ResetCommandBuffer);
    QPA(BeginCommandBuffer); QPA(EndCommandBuffer); QPA(CmdPipelineBarrier2);
    for (void **p = (void **)&d->vk; p < (void **)(&d->vk + 1); p++)
        if (!*p) { say(why, why_len, "the device lacks a core entry point"); goto fail; }
    for (void **p = (void **)&d->qf; p < (void **)(&d->qf + 1); p++)
        if (!*p) { say(why, why_len, "the device lacks a core entry point"); goto fail; }

    VkQueue q;
    d->vk.GetDeviceQueue(d->dev, family, 0, &q);
    d->pq = nvg_pq_create(d->dev, &d->qf, q, family, (info->flags & NVG_DEV_EXPORTABLE_TIMELINE) ? NVG_PQ_EXPORTABLE : 0, &r);
    if (!d->pq) { say(why, why_len, "physical queue: %d", r); goto fail; }

    /* memory: limits and the three kinds of buffer memory */
    d->vk.GetPhysicalDeviceMemoryProperties(d->phys, &d->mem);
    for (uint32_t i = 0; i < d->mem.memoryHeapCount; i++) {
        if (d->mem.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) d->caps.device_local_bytes += d->mem.memoryHeaps[i].size;
    }
    for (uint32_t i = 0; i < d->mem.memoryTypeCount; i++)
        if ((d->mem.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT) &&
            !(d->mem.memoryHeaps[d->mem.memoryTypes[i].heapIndex].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT)) {
            d->caps.host_visible_bytes = d->mem.memoryHeaps[d->mem.memoryTypes[i].heapIndex].size;
            break;
        }
    const VkPhysicalDeviceLimits *lim = &d->caps.props.limits;
    d->caps.max_threads_per_group = lim->maxComputeWorkGroupInvocations;
    memcpy(d->caps.max_group_size, lim->maxComputeWorkGroupSize, sizeof d->caps.max_group_size);
    d->caps.max_threadgroup_memory = lim->maxComputeSharedMemorySize;
    d->ubo_align = lim->minUniformBufferOffsetAlignment > TABLE_BYTES ? lim->minUniformBufferOffsetAlignment : TABLE_BYTES;
    {   /* the types every buffer of each kind can use: ask the driver with a probe buffer */
        VkBufferCreateInfo bi = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, NULL, 0, 4096,
                                  VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
                                  VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT |
                                  VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT,
                                  VK_SHARING_MODE_EXCLUSIVE, 0, NULL };
        VkBuffer b; VkMemoryRequirements mr;
        if ((r = d->vk.CreateBuffer(d->dev, &bi, NULL, &b))) { say(why, why_len, "probe buffer: %d", r); goto fail; }
        d->vk.GetBufferMemoryRequirements(d->dev, b, &mr);
        d->vk.DestroyBuffer(d->dev, b, NULL);
        const VkMemoryPropertyFlags HV = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
        int tp = pick_type(d, mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT);
        int ts = pick_type(d, mr.memoryTypeBits, HV, VK_MEMORY_PROPERTY_HOST_CACHED_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        int tu = pick_type(d, mr.memoryTypeBits, HV, 0, VK_MEMORY_PROPERTY_HOST_CACHED_BIT);   /* write-combined upload */
        if (tp < 0 || ts < 0 || tu < 0) { say(why, why_len, "no memory type for %s buffers", tp < 0 ? "Private" : "Shared"); goto fail; }
        d->type_private = (uint32_t)tp; d->type_shared = (uint32_t)ts; d->type_upload = (uint32_t)tu;
    }
    if (!(d->alloc = nvg_allocator_create(block_alloc, block_free, d)) || !(d->rids = nvg_rid_table_create(1u << 20))) {
        say(why, why_len, "out of memory"); goto fail;
    }

    /* the compute layout of Binding ABI v2 (buffers through the address table) */
    d->set0_binding = (VkDescriptorSetLayoutBinding){ NVG_BIND_ADDRESS_TABLE, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1,
                                                      VK_SHADER_STAGE_COMPUTE_BIT, NULL };
    d->set0_info = (VkDescriptorSetLayoutCreateInfo){ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, NULL, 0, 1, &d->set0_binding };
    d->push = (VkPushConstantRange){ VK_SHADER_STAGE_COMPUTE_BIT, 0, NVG_PUSH_CONSTANT_BYTES };
    if ((r = d->vk.CreateDescriptorSetLayout(d->dev, &d->set0_info, NULL, &d->set0))) { say(why, why_len, "set layout: %d", r); goto fail; }
    VkPipelineLayoutCreateInfo pli = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, NULL, 0, 1, &d->set0, 1, &d->push };
    if ((r = d->vk.CreatePipelineLayout(d->dev, &pli, NULL, &d->layout))) { say(why, why_len, "pipeline layout: %d", r); goto fail; }
    return d;
fail:
    nvg_device_destroy(d);
    return NULL;
}

static void chunk_destroy(struct nvg_device *d, struct chunk *k)
{
    d->vk.DestroyBuffer(d->dev, k->buffer, NULL);
    nvg_free(d->alloc, &k->al);
    free(k);
}
static void buffer_release(struct nvg_device *d, struct nvg_buffer *b)
{
    struct nvg_hz *h = nvg_pq_hazards_lock(d->pq);
    nvg_hz_remove(h, b->rid);
    nvg_pq_hazards_unlock(d->pq);
    nvg_rid_free(d->rids, b->rid, 0);
    d->vk.DestroyBuffer(d->dev, b->buffer, NULL);
    nvg_free(d->alloc, &b->al);
    d->live_buffers--; d->live_bytes -= b->length;
    free(b);
}
static void collect_locked(struct nvg_device *d, uint64_t done)
{
    size_t w = 0;
    for (size_t i = 0; i < d->ndef; i++) {
        struct deferred *x = &d->def[i];
        if (x->until > done) { d->def[w++] = *x; continue; }
        if (x->kind == DEFER_BUFFER) buffer_release(d, x->buffer);
        else d->vk.DestroyPipeline(d->dev, x->pipeline, NULL);
    }
    d->ndef = w;
    nvg_rid_retire(d->rids, done);
}
void nvg_device_collect(struct nvg_device *d)
{
    uint64_t done = nvg_pq_completed(d->pq);
    pthread_mutex_lock(&d->mu);
    collect_locked(d, done);
    pthread_mutex_unlock(&d->mu);
}
static int defer(struct nvg_device *d, struct deferred x)
{
    x.until = nvg_pq_submitted(d->pq);
    pthread_mutex_lock(&d->mu);
    int r = grow((void **)&d->def, &d->capdef, d->ndef + 1, sizeof *d->def);
    if (!r) d->def[d->ndef++] = x;
    collect_locked(d, nvg_pq_completed(d->pq));
    pthread_mutex_unlock(&d->mu);
    return r;
}

void nvg_device_destroy(struct nvg_device *d)
{
    if (!d) return;
    if (d->dev) d->vk.DeviceWaitIdle(d->dev);
    if (d->pq) {
        pthread_mutex_lock(&d->mu);
        collect_locked(d, UINT64_MAX);
        while (d->free_chunks) { struct chunk *k = d->free_chunks; d->free_chunks = k->next; chunk_destroy(d, k); }
        pthread_mutex_unlock(&d->mu);
        nvg_pq_destroy(d->pq);
    }
    if (d->dev) {
        for (size_t i = 0; i < d->npools; i++) d->vk.DestroyDescriptorPool(d->dev, d->pools[i], NULL);
        if (d->layout) d->vk.DestroyPipelineLayout(d->dev, d->layout, NULL);
        if (d->set0) d->vk.DestroyDescriptorSetLayout(d->dev, d->set0, NULL);
    }
    if (d->alloc) nvg_allocator_destroy(d->alloc);
    if (d->rids) nvg_rid_table_destroy(d->rids);
    if (d->dev) d->vk.DestroyDevice(d->dev, NULL);
    if (d->instance) d->vk.DestroyInstance(d->instance, NULL);
    free(d->pools); free(d->maps); free(d->def);
    pthread_mutex_destroy(&d->mu);
    free(d);
}

const struct nvg_device_caps *nvg_device_caps(const struct nvg_device *d) { return &d->caps; }
VkInstance nvg_device_instance(const struct nvg_device *d) { return d->instance; }
VkPhysicalDevice nvg_device_physical(const struct nvg_device *d) { return d->phys; }
VkDevice nvg_device_vk(const struct nvg_device *d) { return d->dev; }
PFN_vkGetDeviceProcAddr nvg_device_gdpa(const struct nvg_device *d) { return d->gdpa; }
struct nvg_pq *nvg_device_queue(struct nvg_device *d) { return d->pq; }
VkPipelineLayout nvg_device_compute_layout(const struct nvg_device *d, const VkDescriptorSetLayoutCreateInfo **set0,
                                           const VkPushConstantRange **push)
{
    if (set0) *set0 = &d->set0_info;
    if (push) *push = &d->push;
    return d->layout;
}

/* ---- buffers ------------------------------------------------------------------------------------------------------- */
static VkResult make_buffer(struct nvg_device *d, uint64_t length, uint32_t type, VkBufferUsageFlags usage, VkBuffer *buf,
                            struct nvg_allocation *al, void **map, VkDeviceAddress *addr)
{
    VkBufferCreateInfo bi = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, NULL, 0, length, usage, VK_SHARING_MODE_EXCLUSIVE, 0, NULL };
    VkResult r = d->vk.CreateBuffer(d->dev, &bi, NULL, buf);
    if (r) return r;
    VkMemoryRequirements mr;
    d->vk.GetBufferMemoryRequirements(d->dev, *buf, &mr);
    if (!(mr.memoryTypeBits >> type & 1)) { d->vk.DestroyBuffer(d->dev, *buf, NULL); return VK_ERROR_FEATURE_NOT_PRESENT; }
    pthread_mutex_lock(&d->mu);
    int e = nvg_alloc(d->alloc, type, mr.size, mr.alignment, al);
    uint8_t *base = e ? NULL : map_get(d, al->memory);
    pthread_mutex_unlock(&d->mu);
    if (e) { d->vk.DestroyBuffer(d->dev, *buf, NULL); return e < 0 ? (VkResult)e : VK_ERROR_OUT_OF_DEVICE_MEMORY; }
    if ((r = d->vk.BindBufferMemory(d->dev, *buf, (VkDeviceMemory)al->memory, al->offset))) {
        d->vk.DestroyBuffer(d->dev, *buf, NULL);
        pthread_mutex_lock(&d->mu); nvg_free(d->alloc, al); pthread_mutex_unlock(&d->mu);
        return r;
    }
    *map = base ? base + al->offset : NULL;
    VkBufferDeviceAddressInfo ai = { VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO, NULL, *buf };
    *addr = d->vk.GetBufferDeviceAddress(d->dev, &ai);
    return VK_SUCCESS;
}

#define BUFFER_USAGE (VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | \
                      VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT | \
                      VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT)

int nvg_buffer_create(struct nvg_device *d, uint64_t length, uint32_t storage, struct nvg_buffer **out)
{
    *out = NULL;
    if (!length || storage > NVG_STORAGE_PRIVATE) return -1;
    struct nvg_buffer *b = calloc(1, sizeof *b);
    if (!b) return VK_ERROR_OUT_OF_HOST_MEMORY;
    b->length = length; b->storage = storage;
    uint32_t type = storage == NVG_STORAGE_PRIVATE ? d->type_private : d->type_shared;
    VkResult r = make_buffer(d, length, type, BUFFER_USAGE, &b->buffer, &b->al, &b->contents, &b->address);
    if (r) { free(b); return r; }
    if (storage == NVG_STORAGE_PRIVATE) b->contents = NULL;   /* mapped on a unified-memory device; Metal gives none */
    if (b->contents) memset(b->contents, 0, length);   /* suballocated: an earlier buffer's bytes may be there */
    pthread_mutex_lock(&d->mu);
    b->rid = nvg_rid_alloc(d->rids, b);
    if (b->rid) { d->live_buffers++; d->live_bytes += length; }
    pthread_mutex_unlock(&d->mu);
    int hz = -1;
    if (b->rid) {
        struct nvg_hz *h = nvg_pq_hazards_lock(d->pq);
        hz = nvg_hz_add_buffer(h, b->rid);
        nvg_pq_hazards_unlock(d->pq);
    }
    if (hz) {
        pthread_mutex_lock(&d->mu);
        if (b->rid) { nvg_rid_free(d->rids, b->rid, 0); d->live_buffers--; d->live_bytes -= length; }
        nvg_free(d->alloc, &b->al);
        pthread_mutex_unlock(&d->mu);
        d->vk.DestroyBuffer(d->dev, b->buffer, NULL);
        free(b);
        return VK_ERROR_OUT_OF_HOST_MEMORY;
    }
    /* Private memory is not mapped: a range reused from an earlier buffer of this process keeps its bytes. Metal does
     * not promise zeroed Private buffers, and nothing of another process can be there (new driver memory is zero). */
    *out = b;
    return 0;
}

void nvg_buffer_destroy(struct nvg_device *d, struct nvg_buffer *b)
{
    if (!b) return;
    if (defer(d, (struct deferred){ DEFER_BUFFER, 0, b, VK_NULL_HANDLE })) {
        d->vk.DeviceWaitIdle(d->dev);   /* no memory to park it: release it once the GPU is idle */
        pthread_mutex_lock(&d->mu); buffer_release(d, b); pthread_mutex_unlock(&d->mu);
    }
}

int nvg_buffer_requirements(struct nvg_device *d, uint64_t length, uint64_t *size, uint64_t *align)
{
    if (!length) return -1;
    VkBufferCreateInfo bi = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, NULL, 0, length, BUFFER_USAGE, VK_SHARING_MODE_EXCLUSIVE, 0, NULL };
    VkDeviceBufferMemoryRequirements q = { VK_STRUCTURE_TYPE_DEVICE_BUFFER_MEMORY_REQUIREMENTS, NULL, &bi };
    VkMemoryRequirements2 r = { VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2, NULL, { 0, 0, 0 } };
    d->vk.GetDeviceBufferMemoryRequirements(d->dev, &q, &r);
    *size = r.memoryRequirements.size; *align = r.memoryRequirements.alignment;
    return 0;
}

struct nvg_buffer_stats nvg_buffer_stats(struct nvg_device *d)
{
    pthread_mutex_lock(&d->mu);
    struct nvg_buffer_stats s = { d->live_buffers, 0, d->live_bytes };
    for (size_t i = 0; i < d->ndef; i++) s.parked += d->def[i].kind == DEFER_BUFFER;
    pthread_mutex_unlock(&d->mu);
    return s;
}

/* ---- kernels ------------------------------------------------------------------------------------------------------- */
struct nvg_kernel *nvg_kernel_create(struct nvg_device *d, nvg_kernel_build_fn build, void *ctx, uint32_t static_tg_bytes)
{
    struct nvg_kernel *k = calloc(1, sizeof *k);
    if (!k) return NULL;
    k->d = d; k->build = build; k->ctx = ctx; k->static_tg = static_tg_bytes;
    pthread_mutex_init(&k->mu, NULL);
    return k;
}
void nvg_kernel_destroy(struct nvg_device *d, struct nvg_kernel *k)
{
    if (!k) return;
    for (unsigned i = 0; i < k->n; i++)
        if (defer(d, (struct deferred){ DEFER_PIPELINE, 0, NULL, k->v[i].pipe })) {
            d->vk.DeviceWaitIdle(d->dev);
            d->vk.DestroyPipeline(d->dev, k->v[i].pipe, NULL);
        }
    pthread_mutex_destroy(&k->mu);
    free(k);
}
VkResult nvg_kernel_variant(struct nvg_kernel *k, const uint32_t local[3], const uint32_t *tg_len, VkPipeline *out)
{
    const struct nvg_device_caps *c = &k->d->caps;
    uint32_t tg[NVG_TG_SLOTS] = { 0 };
    uint64_t tgb = k->static_tg;
    if (tg_len) memcpy(tg, tg_len, sizeof tg);
    for (unsigned i = 0; i < NVG_TG_SLOTS; i++) tgb += tg[i];
    if (!local[0] || !local[1] || !local[2] || local[0] > c->max_group_size[0] || local[1] > c->max_group_size[1] ||
        local[2] > c->max_group_size[2] || (uint64_t)local[0] * local[1] * local[2] > c->max_threads_per_group ||
        tgb > c->max_threadgroup_memory)
        return VK_ERROR_FEATURE_NOT_PRESENT;
    pthread_mutex_lock(&k->mu);
    for (unsigned i = 0; i < k->n; i++)
        if (!memcmp(k->v[i].local, local, sizeof k->v[i].local) && !memcmp(k->v[i].tg, tg, sizeof tg)) {
            *out = k->v[i].pipe;
            pthread_mutex_unlock(&k->mu);
            return VK_SUCCESS;
        }
    VkResult r = VK_ERROR_TOO_MANY_OBJECTS;
    if (k->n < MAX_VARIANTS && !(r = k->build(k->ctx, k->d->layout, local, tg, out))) {
        struct variant *v = &k->v[k->n++];
        memcpy(v->local, local, sizeof v->local); memcpy(v->tg, tg, sizeof tg); v->pipe = *out;
    }
    pthread_mutex_unlock(&k->mu);
    return r;
}
unsigned nvg_kernel_variant_count(const struct nvg_kernel *k) { return k->n; }

/* ---- regions ------------------------------------------------------------------------------------------------------- */
unsigned nvg_dispatch_regions(const uint32_t threads[3], const uint32_t tg[3], struct nvg_region out[8])
{
    uint32_t full[3], rem[3];
    for (int i = 0; i < 3; i++) {
        if (!threads[i] || !tg[i]) return 0;
        full[i] = threads[i] / tg[i]; rem[i] = threads[i] % tg[i];
    }
    unsigned n = 0;
    for (unsigned m = 0; m < 8; m++) {   /* bit i: the edge part of dimension i */
        struct nvg_region r;
        int empty = 0;
        for (int i = 0; i < 3; i++) {
            int edge = m >> i & 1;
            if (edge ? !rem[i] : !full[i]) { empty = 1; break; }
            r.local[i] = edge ? rem[i] : tg[i];
            r.groups[i] = edge ? 1 : full[i];
            r.group_base[i] = edge ? full[i] : 0;
            r.thread_base[i] = edge ? full[i] * tg[i] : 0;
        }
        if (!empty) out[n++] = r;
    }
    return n;
}
void nvg_dispatch_push(const struct nvg_region *r, const uint32_t threads[3], const uint32_t groups_total[3], uint32_t w[12])
{
    for (int i = 0; i < 3; i++) {
        w[i] = threads[i];               /* bit 31 clear: the value itself, not "groups x n" */
        w[3 + i] = r->thread_base[i];
        w[6 + i] = r->group_base[i];
        w[9 + i] = groups_total[i];
    }
}

/* ---- command buffers ----------------------------------------------------------------------------------------------- */
static void cmd_free(struct nvg_cmd *c)
{
    struct nvg_device *d = c->d;
    pthread_mutex_lock(&d->mu);
    while (c->chunks) { struct chunk *k = c->chunks; c->chunks = k->next; k->used = 0; k->next = d->free_chunks; d->free_chunks = k; }
    pthread_mutex_unlock(&d->mu);
    free(c);
}
static void cmd_unref(struct nvg_cmd *c)
{
    if (atomic_fetch_sub(&c->refs, 1) == 1) cmd_free(c);
}
static void on_done(void *ctx, struct nvg_cb *cb)
{
    (void)cb;
    cmd_unref(ctx);
}
struct nvg_cmd *nvg_cmd_create(struct nvg_device *d, struct nvg_cq *cq)
{
    struct nvg_cmd *c = calloc(1, sizeof *c);
    if (!c) return NULL;
    c->d = d;
    atomic_init(&c->refs, 2);
    if (!(c->cb = nvg_cb_create(cq)) || nvg_cb_on_completed(c->cb, on_done, c)) {
        if (c->cb) nvg_cb_release(c->cb);
        free(c);
        return NULL;
    }
    nvg_device_collect(d);
    return c;
}
struct nvg_cb *nvg_cmd_cb(struct nvg_cmd *c) { return c->cb; }
int nvg_cmd_error(const struct nvg_cmd *c) { return c->error; }
const char *nvg_cmd_error_text(const struct nvg_cmd *c) { return c->error ? c->text : NULL; }
void nvg_cmd_release(struct nvg_cmd *c)
{
    enum nvg_cb_status s = nvg_cb_status(c->cb);
    nvg_cb_release(c->cb);
    if (s == NVG_CB_NOT_ENQUEUED) cmd_unref(c);   /* never committed: the completion handler will not run */
    cmd_unref(c);
}

/* size bytes of upload memory aligned to align, from the command buffer's chunks */
static int upload(struct nvg_cmd *c, uint32_t size, uint32_t align, struct chunk **ko, uint32_t *off)
{
    struct nvg_device *d = c->d;
    struct chunk *k = c->chunks;
    uint32_t o = k ? (k->used + align - 1) & ~(align - 1) : 0;
    if (!k || o + size > CHUNK_BYTES) {
        pthread_mutex_lock(&d->mu);
        if ((k = d->free_chunks)) d->free_chunks = k->next;
        pthread_mutex_unlock(&d->mu);
        if (!k) {
            if (!(k = calloc(1, sizeof *k))) return VK_ERROR_OUT_OF_HOST_MEMORY;
            void *map = NULL;
            VkResult r = make_buffer(d, CHUNK_BYTES, d->type_upload, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
                                     VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT, &k->buffer, &k->al, &map, &k->address);
            if (r) { free(k); return r; }
            k->map = map;
            pthread_mutex_lock(&d->mu);
            if (!d->pool_left) {
                VkDescriptorPoolSize ps = { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, SETS_PER_POOL };
                VkDescriptorPoolCreateInfo pi = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, NULL, 0, SETS_PER_POOL, 1, &ps };
                VkDescriptorPool p;
                if ((r = d->vk.CreateDescriptorPool(d->dev, &pi, NULL, &p)) == VK_SUCCESS) {
                    if (!grow((void **)&d->pools, &d->cappools, d->npools + 1, sizeof *d->pools)) {
                        d->pools[d->npools++] = p; d->pool_left = SETS_PER_POOL;
                    } else { d->vk.DestroyDescriptorPool(d->dev, p, NULL); r = VK_ERROR_OUT_OF_HOST_MEMORY; }
                }
            }
            if (!r) {
                VkDescriptorSetAllocateInfo ai = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, NULL, d->pools[d->npools - 1], 1, &d->set0 };
                if (!(r = d->vk.AllocateDescriptorSets(d->dev, &ai, &k->set))) d->pool_left--;
            }
            pthread_mutex_unlock(&d->mu);
            if (r) { k->next = NULL; pthread_mutex_lock(&d->mu); chunk_destroy(d, k); pthread_mutex_unlock(&d->mu); return r; }
            VkDescriptorBufferInfo bi = { k->buffer, 0, TABLE_BYTES };
            VkWriteDescriptorSet w = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, k->set, NVG_BIND_ADDRESS_TABLE, 0, 1,
                                       VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, NULL, &bi, NULL };
            d->vk.UpdateDescriptorSets(d->dev, 1, &w, 0, NULL);
        }
        k->used = 0;
        k->next = c->chunks;
        c->chunks = k;
        o = 0;
    }
    k->used = o + size;
    *ko = k; *off = o;
    return 0;
}

/* ---- compute encoder ----------------------------------------------------------------------------------------------- */
int nvg_compute_begin(struct nvg_cmd *c)
{
    if (c->in_compute) return -1;
    c->in_compute = 1;
    c->kernel = NULL; c->bound = VK_NULL_HANDLE;
    memset(c->addr, 0, sizeof c->addr); memset(c->buf, 0, sizeof c->buf); memset(c->off, 0, sizeof c->off);
    memset(c->tg_len, 0, sizeof c->tg_len);
    return 0;
}
void nvg_compute_end(struct nvg_cmd *c) { c->in_compute = 0; c->kernel = NULL; }
void nvg_compute_set_kernel(struct nvg_cmd *c, struct nvg_kernel *k) { c->kernel = k; }
void nvg_compute_set_buffer(struct nvg_cmd *c, uint32_t i, const struct nvg_buffer *b, uint64_t offset)
{
    if (i >= NVG_ADDRESS_TABLE_ENTRIES) { cmd_fail(c, -1, "buffer index %u is past the table (%u entries)", i, NVG_ADDRESS_TABLE_ENTRIES); return; }
    c->buf[i] = b; c->off[i] = offset;
    c->addr[i] = b ? b->address + offset : 0;
}
void nvg_compute_set_offset(struct nvg_cmd *c, uint32_t i, uint64_t offset)
{
    if (i >= NVG_ADDRESS_TABLE_ENTRIES || !c->buf[i]) { cmd_fail(c, -1, "setBufferOffset on index %u with no buffer", i); return; }
    c->off[i] = offset; c->addr[i] = c->buf[i]->address + offset;
}
int nvg_compute_set_bytes(struct nvg_cmd *c, uint32_t i, const void *data, size_t len)
{
    if (i >= NVG_ADDRESS_TABLE_ENTRIES || len > MAX_BYTES_ARG || !len) { cmd_fail(c, -1, "setBytes of %zu bytes at index %u", len, i); return -1; }
    struct chunk *k; uint32_t off;
    int r = upload(c, (uint32_t)len, 16, &k, &off);
    if (r) { cmd_fail(c, r, "upload memory for setBytes: %d", r); return -1; }
    memcpy(k->map + off, data, len);
    c->buf[i] = NULL; c->off[i] = 0;
    c->addr[i] = k->address + off;
    return 0;
}
void nvg_compute_set_threadgroup_bytes(struct nvg_cmd *c, uint32_t i, uint32_t len)
{
    if (i >= NVG_TG_SLOTS) { cmd_fail(c, -1, "threadgroup memory index %u", i); return; }
    c->tg_len[i] = (len + 15) & ~15u;   /* Metal: a multiple of 16 */
}

static int point(struct nvg_cmd *c, const struct nvg_hz_use *u, size_t n)
{
    struct nvg_hz *h = nvg_cb_hazards(c->cb);
    if (!h) { cmd_fail(c, VK_ERROR_OUT_OF_HOST_MEMORY, "hazard tracker"); return -1; }
    struct nvg_hz_barriers b = { 0 };
    int r = nvg_hz_point(h, u, n, &b);
    if (r) { cmd_fail(c, -1, "hazards: a resource the device does not know (%d)", r); return -1; }
    if (nvg_cb_barrier(c->cb, &b)) { cmd_fail(c, -1, "barrier"); return -1; }
    return 0;
}

static int dispatch(struct nvg_cmd *c, const uint32_t threads[3], const uint32_t tg[3], const uint32_t groups_total[3])
{
    struct nvg_device *d = c->d;
    if (!c->in_compute || !c->kernel) { cmd_fail(c, -1, "dispatch with no compute pipeline"); return -1; }
    if (c->error) return -1;
    struct nvg_region reg[8];
    unsigned nr = nvg_dispatch_regions(threads, tg, reg);
    if (!nr) return 0;                         /* an empty grid runs nothing */
    VkPipeline pipe[8];
    for (unsigned i = 0; i < nr; i++) {
        VkResult r = nvg_kernel_variant(c->kernel, reg[i].local, c->tg_len, &pipe[i]);
        if (r) {
            cmd_fail(c, r, "kernel for threadgroup %ux%ux%u: %d", reg[i].local[0], reg[i].local[1], reg[i].local[2], r);
            return -1;
        }
    }
    /* hazards: every bound buffer is read and written by this dispatch */
    struct nvg_hz_use u[NVG_ADDRESS_TABLE_ENTRIES];
    size_t nu = 0;
    for (unsigned i = 0; i < NVG_ADDRESS_TABLE_ENTRIES; i++)
        if (c->buf[i]) {
            u[nu++] = (struct nvg_hz_use){ c->buf[i]->rid, 0, 0, 0, 0, NVG_STAGE_COMPUTE_SHADER,
                                           NVG_ACCESS_SHADER_READ | NVG_ACCESS_SHADER_WRITE, 0 };
        }
    if (point(c, u, nu)) return -1;
    struct chunk *k; uint32_t off;
    int r = upload(c, TABLE_BYTES, (uint32_t)d->ubo_align, &k, &off);
    if (r) { cmd_fail(c, r, "upload memory for the address table: %d", r); return -1; }
    memcpy(k->map + off, c->addr, sizeof c->addr);
    VkCommandBuffer cb = nvg_cb_vk(c->cb);
    d->vk.CmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_COMPUTE, d->layout, NVG_SET_ARGS, 1, &k->set, 1, &off);
    for (unsigned i = 0; i < nr; i++) {
        if (pipe[i] != c->bound) { d->vk.CmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_COMPUTE, pipe[i]); c->bound = pipe[i]; }
        uint32_t w[12];
        nvg_dispatch_push(&reg[i], threads, groups_total, w);
        d->vk.CmdPushConstants(cb, d->layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof w, w);
        d->vk.CmdDispatch(cb, reg[i].groups[0], reg[i].groups[1], reg[i].groups[2]);
    }
    return 0;
}
int nvg_compute_dispatch_groups(struct nvg_cmd *c, const uint32_t groups[3], const uint32_t tg[3])
{
    uint32_t threads[3];
    for (int i = 0; i < 3; i++) {
        if ((uint64_t)groups[i] * tg[i] > UINT32_MAX) { cmd_fail(c, -1, "grid larger than 2^32 threads"); return -1; }
        threads[i] = groups[i] * tg[i];
    }
    return dispatch(c, threads, tg, groups);
}
int nvg_compute_dispatch_threads(struct nvg_cmd *c, const uint32_t threads[3], const uint32_t tg[3])
{
    uint32_t groups[3];
    for (int i = 0; i < 3; i++) groups[i] = tg[i] ? (uint32_t)(((uint64_t)threads[i] + tg[i] - 1) / tg[i]) : 0;
    return dispatch(c, threads, tg, groups);
}

/* ---- blit encoder -------------------------------------------------------------------------------------------------- */
int nvg_blit_copy_buffer(struct nvg_cmd *c, const struct nvg_buffer *src, uint64_t so, const struct nvg_buffer *dst,
                         uint64_t dof, uint64_t size)
{
    if (c->error) return -1;
    if (!src || !dst || so > src->length || size > src->length - so || dof > dst->length || size > dst->length - dof) {
        cmd_fail(c, -1, "copy of %llu bytes outside a buffer", (unsigned long long)size); return -1;
    }
    if (!size) return 0;
    struct nvg_hz_use u[2] = { { src->rid, 0, 0, 0, 0, NVG_STAGE_TRANSFER, NVG_ACCESS_TRANSFER_READ, 0 },
                               { dst->rid, 0, 0, 0, 0, NVG_STAGE_TRANSFER, NVG_ACCESS_TRANSFER_WRITE, 0 } };
    if (point(c, u, 2)) return -1;
    VkBufferCopy r = { so, dof, size };
    c->d->vk.CmdCopyBuffer(nvg_cb_vk(c->cb), src->buffer, dst->buffer, 1, &r);
    return 0;
}
int nvg_blit_fill_buffer(struct nvg_cmd *c, const struct nvg_buffer *dst, uint64_t off, uint64_t size, uint8_t value)
{
    if (c->error) return -1;
    if (!dst || (off & 3) || (size & 3) || off > dst->length || size > dst->length - off) {
        cmd_fail(c, -1, "fill of %llu bytes at %llu: outside the buffer or not a multiple of 4", (unsigned long long)size,
                 (unsigned long long)off);
        return -1;
    }
    if (!size) return 0;
    struct nvg_hz_use u = { dst->rid, 0, 0, 0, 0, NVG_STAGE_TRANSFER, NVG_ACCESS_TRANSFER_WRITE, 0 };
    if (point(c, &u, 1)) return -1;
    c->d->vk.CmdFillBuffer(nvg_cb_vk(c->cb), dst->buffer, off, size, value * 0x01010101u);
    return 0;
}
