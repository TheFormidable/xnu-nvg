/* SPDX-License-Identifier: GPL-3.0-only */
#define _POSIX_C_SOURCE 200809L   /* clock_gettime (nvg_queue.h) */
#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1        /* mach_vm_remap (nocopy_keep) */
#else
#define _GNU_SOURCE 1             /* mremap (nocopy_keep) */
#endif
/* nvg-core, package "argumentos" (nvg_args.h). */
#include "nvg_args.h"
#include "nvg_device_internal.h"
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef __APPLE__
#include <mach/mach.h>
#include <mach/mach_vm.h>
#else
#include <sys/mman.h>
#endif


/* ==== per-device state (slot NVG_EXT_ARGS) ========================================================================== */
struct space {                     /* one index space of the heap: 1..limit, freed indices reused after the GPU */
    uint32_t next, limit, live;
    uint32_t *free; size_t nfree, cap;
};
/* a no-copy buffer's import (nvg_args_buffer_nocopy) */
struct nvg_nocopy {
    VkDeviceMemory memory; void (*done)(void *); void *ctx; int internal;
    /* B5: what makes it again on a rebuilt device (only the import went with the lost one) */
    struct nvg_nocopy *next, **link;   /* args_dev.nocopies, under nmu; link NULL: not listed (a package's own, or going) */
    struct nvg_buffer *b;
    void *p; uint64_t length;
    void *keep;                    /* the core's own second mapping of those pages (nocopy_keep), NULL without one */
    uint64_t mem_capture;          /* the import's opaque capture address. A driver answers it for the memory, for the
                                    * buffer (nvg_buffer.capture) or for both: both 0 is an import without capture replay */
    uint64_t old;                  /* its handle on the lost device: what the textures over it were bound to */
};
struct args_dev {
    pthread_mutex_t mu;            /* the heap's descriptor set (vkUpdateDescriptorSets is externally synchronized) */
    pthread_mutex_t init_mu;       /* the placeholders' first contents (a submission: never under mu) */
    int tried, initialized;
    atomic_int hooked, rb_hooked;
    atomic_uint nocopy_live;       /* no-copy buffers the app holds */
    pthread_mutex_t nmu;           /* B5: the app's no-copy buffers, made again on a rebuilt device (nocopies, rb_*) */
    struct nvg_nocopy *nocopies;
    int nocopy_replay;             /* imports are asked with capture replay (their GPU address survives a rebuild) */
    VkDescriptorPool pool;
    VkDescriptorSet set;
    struct nvg_args_heap_info info;
    struct space tex, smp;
    /* index 0 of every binding: valid placeholder descriptors, never given to a resource */
    VkImage ph_image; VkDeviceMemory ph_image_mem; VkImageView ph_view;
    VkBuffer ph_buffer; VkDeviceMemory ph_buffer_mem; VkBufferView ph_texels;
    VkSampler ph_sampler;
    PFN_vkCmdDispatchIndirect CmdDispatchIndirect;
    PFN_vkCmdDrawIndirect CmdDrawIndirect;
    PFN_vkCmdDrawIndexedIndirect CmdDrawIndexedIndirect;
    PFN_vkGetMemoryHostPointerPropertiesEXT GetMemoryHostPointerProperties;
};

static void dev_fns(struct nvg_device *d, struct args_dev *a)
{
    a->CmdDispatchIndirect = (PFN_vkCmdDispatchIndirect)d->gdpa(d->dev, "vkCmdDispatchIndirect");
    a->CmdDrawIndirect = (PFN_vkCmdDrawIndirect)d->gdpa(d->dev, "vkCmdDrawIndirect");
    a->CmdDrawIndexedIndirect = (PFN_vkCmdDrawIndexedIndirect)d->gdpa(d->dev, "vkCmdDrawIndexedIndirect");
    if (d->caps.external_memory_host)
        a->GetMemoryHostPointerProperties = (PFN_vkGetMemoryHostPointerPropertiesEXT)d->gdpa(d->dev, "vkGetMemoryHostPointerPropertiesEXT");
}
static void *dev_make(struct nvg_device *d)
{
    struct args_dev *a = calloc(1, sizeof *a);
    if (!a) return NULL;
    pthread_mutex_init(&a->mu, NULL);
    pthread_mutex_init(&a->init_mu, NULL);
    atomic_init(&a->hooked, 0);
    atomic_init(&a->rb_hooked, 0);
    atomic_init(&a->nocopy_live, 0);
    pthread_mutex_init(&a->nmu, NULL);
    const char *nr = getenv("NVG_NOCOPY_REPLAY");
    a->nocopy_replay = !(nr && nr[0] == '0');
    dev_fns(d, a);
    return a;
}
#define DEVFN(d, name) ((PFN_vk##name)(d)->gdpa((d)->dev, "vk" #name))
static void placeholders_destroy(struct nvg_device *d, struct args_dev *a)
{
    if (a->ph_texels) DEVFN(d, DestroyBufferView)(d->dev, a->ph_texels, NULL);
    if (a->ph_buffer) d->vk.DestroyBuffer(d->dev, a->ph_buffer, NULL);
    if (a->ph_buffer_mem) d->vk.FreeMemory(d->dev, a->ph_buffer_mem, NULL);
    if (a->ph_view) DEVFN(d, DestroyImageView)(d->dev, a->ph_view, NULL);
    if (a->ph_image) DEVFN(d, DestroyImage)(d->dev, a->ph_image, NULL);
    if (a->ph_image_mem) d->vk.FreeMemory(d->dev, a->ph_image_mem, NULL);
    if (a->ph_sampler) DEVFN(d, DestroySampler)(d->dev, a->ph_sampler, NULL);
    a->ph_texels = VK_NULL_HANDLE; a->ph_buffer = VK_NULL_HANDLE; a->ph_buffer_mem = VK_NULL_HANDLE;
    a->ph_view = VK_NULL_HANDLE; a->ph_image = VK_NULL_HANDLE; a->ph_image_mem = VK_NULL_HANDLE; a->ph_sampler = VK_NULL_HANDLE;
}
static void dev_destroy(struct nvg_device *d, void *p)
{
    struct args_dev *a = p;
    nvg_dev_set_args_hook(d, NVG_EXT_ARGS, NULL);
    if (a->pool) d->vk.DestroyDescriptorPool(d->dev, a->pool, NULL);
    placeholders_destroy(d, a);
    free(a->tex.free); free(a->smp.free);
    pthread_mutex_destroy(&a->nmu);
    pthread_mutex_destroy(&a->mu);
    pthread_mutex_destroy(&a->init_mu);
    free(a);
}
static void hook_register(struct nvg_device *d, struct args_dev *a);
static int rb_can(struct nvg_device *d, void *p, char *why, size_t n);
static void rb_detach(struct nvg_device *d, void *p);
static int rb_attach(struct nvg_device *d, void *p);
static int rb_finish(struct nvg_device *d, void *p);
static struct args_dev *dev_state(struct nvg_device *d)
{
    struct args_dev *a = nvg_dev_ext(d, NVG_EXT_ARGS, dev_make, dev_destroy);
    /* B5 hooks once (not in dev_make: nvg_dev_ext holds d->mu, which nvg_dev_ext_rebuild takes) */
    if (a && !atomic_load(&a->rb_hooked) && !atomic_exchange(&a->rb_hooked, 1)) {
        nvg_dev_ext_rebuild(d, NVG_EXT_ARGS, rb_can, rb_detach, rb_attach);
        nvg_dev_ext_rebuild_finish(d, NVG_EXT_ARGS, rb_finish);
    }
    return a;
}

/* ==== set 2: the bindless heap ====================================================================================== */
static const VkDescriptorType heap_type[NVG_HEAP_BINDINGS] = {
    VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_DESCRIPTOR_TYPE_SAMPLER, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,
    VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER, VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER
};
static const uint32_t heap_abi[NVG_HEAP_BINDINGS] = {
    NVG_HEAP_SAMPLED_IMAGES, NVG_HEAP_SAMPLERS, NVG_HEAP_STORAGE_IMAGES, NVG_HEAP_UNIFORM_TEXELS, NVG_HEAP_STORAGE_TEXELS
};
static uint32_t min32(uint32_t a, uint32_t b) { return a < b ? a : b; }

/* the placeholders of index 0: a 1x1 RGBA8 image (sampled and storage), a 64-byte R32_UINT texel buffer, a sampler */
static int placeholders_make(struct nvg_device *d, struct args_dev *a, char *why, size_t n)
{
    VkResult r;
    VkImageCreateInfo ii = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, NULL, 0, VK_IMAGE_TYPE_2D, VK_FORMAT_R8G8B8A8_UNORM, { 1, 1, 1 }, 1, 1,
                             VK_SAMPLE_COUNT_1_BIT, VK_IMAGE_TILING_OPTIMAL,
                             VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                             VK_SHARING_MODE_EXCLUSIVE, 0, NULL, VK_IMAGE_LAYOUT_UNDEFINED };
    if ((r = DEVFN(d, CreateImage)(d->dev, &ii, NULL, &a->ph_image))) { a->ph_image = VK_NULL_HANDLE; snprintf(why, n, "placeholder image: %d", r); return -1; }
    VkMemoryRequirements mr;
    DEVFN(d, GetImageMemoryRequirements)(d->dev, a->ph_image, &mr);
    int t = nvg_dev_pick_type(d, mr.memoryTypeBits, 0, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0);
    VkMemoryAllocateInfo ai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, NULL, mr.size, (uint32_t)(t < 0 ? 0 : t) };
    if (t < 0 || (r = d->vk.AllocateMemory(d->dev, &ai, NULL, &a->ph_image_mem)) ||
        (r = DEVFN(d, BindImageMemory)(d->dev, a->ph_image, a->ph_image_mem, 0))) {
        snprintf(why, n, "placeholder image memory: %d", r); return -1;
    }
    VkImageViewCreateInfo vi = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, NULL, 0, a->ph_image, VK_IMAGE_VIEW_TYPE_2D,
                                 VK_FORMAT_R8G8B8A8_UNORM, { 0, 0, 0, 0 }, { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
    if ((r = DEVFN(d, CreateImageView)(d->dev, &vi, NULL, &a->ph_view))) { a->ph_view = VK_NULL_HANDLE; snprintf(why, n, "placeholder view: %d", r); return -1; }
    VkBufferCreateInfo bi = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, NULL, 0, 64,
                              VK_BUFFER_USAGE_UNIFORM_TEXEL_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_TEXEL_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                              VK_SHARING_MODE_EXCLUSIVE, 0, NULL };
    if ((r = d->vk.CreateBuffer(d->dev, &bi, NULL, &a->ph_buffer))) { a->ph_buffer = VK_NULL_HANDLE; snprintf(why, n, "placeholder buffer: %d", r); return -1; }
    d->vk.GetBufferMemoryRequirements(d->dev, a->ph_buffer, &mr);
    t = nvg_dev_pick_type(d, mr.memoryTypeBits, 0, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0);
    ai.allocationSize = mr.size; ai.memoryTypeIndex = (uint32_t)(t < 0 ? 0 : t);
    if (t < 0 || (r = d->vk.AllocateMemory(d->dev, &ai, NULL, &a->ph_buffer_mem)) ||
        (r = d->vk.BindBufferMemory(d->dev, a->ph_buffer, a->ph_buffer_mem, 0))) {
        snprintf(why, n, "placeholder buffer memory: %d", r); return -1;
    }
    VkBufferViewCreateInfo bv = { VK_STRUCTURE_TYPE_BUFFER_VIEW_CREATE_INFO, NULL, 0, a->ph_buffer, VK_FORMAT_R32_UINT, 0, 64 };
    if ((r = DEVFN(d, CreateBufferView)(d->dev, &bv, NULL, &a->ph_texels))) { a->ph_texels = VK_NULL_HANDLE; snprintf(why, n, "placeholder texels: %d", r); return -1; }
    VkSamplerCreateInfo si = { .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO, .magFilter = VK_FILTER_NEAREST, .minFilter = VK_FILTER_NEAREST,
                               .addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, .addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
                               .addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE };
    if ((r = DEVFN(d, CreateSampler)(d->dev, &si, NULL, &a->ph_sampler))) { a->ph_sampler = VK_NULL_HANDLE; snprintf(why, n, "placeholder sampler: %d", r); return -1; }
    return 0;
}

/* under a->mu: makes the heap once; its absence is remembered with the reason */
/* the heap's pool, set and placeholders, index 0 written (first use, and again on a rebuilt device: B5) */
static int heap_make(struct nvg_device *d, struct args_dev *a)
{
    struct nvg_args_heap_info *in = &a->info;
    VkDescriptorSetLayout layout = nvg_device_heap_layout(d);
    if (!layout) { snprintf(in->why, sizeof in->why, "the device has no heap layout (set 2)"); return -1; }
    VkDescriptorPoolSize ps[NVG_HEAP_BINDINGS];
    for (uint32_t i = 0; i < NVG_HEAP_BINDINGS; i++) { ps[i] = (VkDescriptorPoolSize){ heap_type[i], heap_abi[i] }; in->count[i] = heap_abi[i]; }
    VkDescriptorPoolCreateInfo pi = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, NULL,
                                      VK_DESCRIPTOR_POOL_CREATE_UPDATE_AFTER_BIND_BIT, 1, NVG_HEAP_BINDINGS, ps };
    VkResult r;
    if ((r = d->vk.CreateDescriptorPool(d->dev, &pi, NULL, &a->pool))) {
        a->pool = VK_NULL_HANDLE; snprintf(in->why, sizeof in->why, "heap descriptor pool: %d", r); return -1;
    }
    VkDescriptorSetAllocateInfo ai = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, NULL, a->pool, 1, &layout };
    if ((r = d->vk.AllocateDescriptorSets(d->dev, &ai, &a->set))) { a->set = VK_NULL_HANDLE; snprintf(in->why, sizeof in->why, "heap descriptor set: %d", r); return -1; }
    if (placeholders_make(d, a, in->why, sizeof in->why)) { placeholders_destroy(d, a); return -1; }
    VkDescriptorImageInfo ii = { VK_NULL_HANDLE, a->ph_view, VK_IMAGE_LAYOUT_GENERAL };
    VkDescriptorImageInfo si = { a->ph_sampler, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED };
    VkWriteDescriptorSet w[NVG_HEAP_BINDINGS] = {
        { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_SAMPLED, 0, 1, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &ii, NULL, NULL },
        { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_SAMPLERS, 0, 1, VK_DESCRIPTOR_TYPE_SAMPLER, &si, NULL, NULL },
        { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_STORAGE, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &ii, NULL, NULL },
        { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_UNIFORM_TEXELS, 0, 1, VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER, NULL, NULL, &a->ph_texels },
        { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_STORAGE_TEXELS, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER, NULL, NULL, &a->ph_texels } };
    d->vk.UpdateDescriptorSets(d->dev, NVG_HEAP_BINDINGS, w, 0, NULL);
    return 0;
}

static int heap_ensure(struct nvg_device *d, struct args_dev *a)
{
    if (a->tried) return a->info.ok ? 0 : -1;
    a->tried = 1;
    struct nvg_args_heap_info *in = &a->info;
    if (heap_make(d, a)) return -1;
    /* a texture's one index is valid in bindings 0, 2, 3 and 4; the mask is what the shader reads of a handle */
    uint32_t t = min32(min32(heap_abi[0], heap_abi[2]), min32(heap_abi[3], heap_abi[4]));
    a->tex.limit = min32(t - 1, NVG_ARGS_TEXTURE_INDEX_MASK);
    a->smp.limit = min32(heap_abi[1] - 1, NVG_ARGS_SAMPLER_INDEX_MASK);
    a->tex.next = a->smp.next = 1;   /* index 0 is "no resource" (NVG_HEAP_NULL_INDEX) */
    in->textures = a->tex.limit; in->samplers = a->smp.limit;
    in->ok = 1;
    snprintf(in->why, sizeof in->why, "ok");
    return 0;
}

/* the placeholders' contents (zero) and layout (GENERAL), once, before the heap is handed out: a submission of its
 * own on the device's queue, followed by a barrier to everything after it */
static int placeholders_init(struct nvg_device *d, struct args_dev *a)
{
    pthread_mutex_lock(&a->init_mu);
    if (a->initialized) { pthread_mutex_unlock(&a->init_mu); return a->initialized > 0 ? 0 : -1; }
    a->initialized = -1;
    VkResult vr;
    struct nvg_cq *q = nvg_cq_create(nvg_device_queue(d), 0, &vr);
    struct nvg_cmd *c = q ? nvg_cmd_create(d, q) : NULL;
    if (c) {
        VkCommandBuffer cb = nvg_cb_vk(c->cb);
        VkImageMemoryBarrier2 ib = { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2, NULL, VK_PIPELINE_STAGE_2_NONE, 0,
                                     VK_PIPELINE_STAGE_2_CLEAR_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
                                     VK_IMAGE_LAYOUT_GENERAL, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, a->ph_image,
                                     { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
        VkDependencyInfo di = { VK_STRUCTURE_TYPE_DEPENDENCY_INFO, NULL, 0, 0, NULL, 0, NULL, 1, &ib };
        d->qf.CmdPipelineBarrier2(cb, &di);
        VkClearColorValue zero = { .uint32 = { 0, 0, 0, 0 } };
        VkImageSubresourceRange rr = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
        DEVFN(d, CmdClearColorImage)(cb, a->ph_image, VK_IMAGE_LAYOUT_GENERAL, &zero, 1, &rr);
        d->vk.CmdFillBuffer(cb, a->ph_buffer, 0, VK_WHOLE_SIZE, 0);
        VkMemoryBarrier2 mb = { VK_STRUCTURE_TYPE_MEMORY_BARRIER_2, NULL, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                                VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
                                VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT };
        VkDependencyInfo d2 = { VK_STRUCTURE_TYPE_DEPENDENCY_INFO, NULL, 0, 1, &mb, 0, NULL, 0, NULL };
        d->qf.CmdPipelineBarrier2(cb, &d2);
        struct nvg_cb *qcb = nvg_cmd_cb(c);
        nvg_cb_retain(qcb);
        int e = nvg_cmd_commit_hooks(c) || nvg_cb_commit(qcb);
        nvg_cmd_release(c);
        if (!e) nvg_cb_wait_completed(qcb);
        if (!e && nvg_cb_status(qcb) == NVG_CB_COMPLETED) a->initialized = 1;
        nvg_cb_release(qcb);
    }
    if (q) nvg_cq_destroy(q);
    pthread_mutex_unlock(&a->init_mu);
    return a->initialized > 0 ? 0 : -1;
}

/* the heap, made and initialized; NULL (reason in a->info.why) when it cannot be */
static struct args_dev *heap(struct nvg_device *d)
{
    struct args_dev *a = dev_state(d);
    if (!a) return NULL;
    pthread_mutex_lock(&a->mu);
    int e = heap_ensure(d, a);
    pthread_mutex_unlock(&a->mu);
    if (e) return NULL;
    if (placeholders_init(d, a)) {
        pthread_mutex_lock(&a->mu);
        if (a->info.ok) { a->info.ok = 0; snprintf(a->info.why, sizeof a->info.why, "the placeholders of index 0 could not be written"); }
        pthread_mutex_unlock(&a->mu);
        return NULL;
    }
    hook_register(d, a);
    pthread_mutex_lock(&d->mu);
    d->null_view = a->ph_view; d->null_sampler = a->ph_sampler;
    pthread_mutex_unlock(&d->mu);
    return a;
}

/* ---- B5: the heap on a rebuilt device ----
 * The indices handed out stay what they were (an argument buffer of the app holds them): the new set gets index 0's
 * placeholders, the placeholders again at every free index, and the packages that own an index (textures, samplers)
 * write theirs in their own attach, which runs after this one. */
static int rb_can(struct nvg_device *d, void *p, char *why, size_t n)
{
    struct args_dev *a = p;
    unsigned k = 0;
    pthread_mutex_lock(&a->nmu);
    /* the app's pages are imported again whatever happens; only an address somebody keeps (the app's gpuAddress, an
     * argument buffer, an indirect command buffer) holds the rebuild back, and only when the import cannot be replayed */
    for (struct nvg_nocopy *x = a->nocopies; d->recover == 1 && x; x = x->next) k += x->b->address_named && !(x->mem_capture || x->b->capture);
    pthread_mutex_unlock(&a->nmu);
    if (k) { nvg_say(why, n, "%u no-copy buffers whose GPU address the app holds (their import of host pages cannot keep it)", k); return 0; }
    return 1;
}
static void nocopy_detach(struct nvg_device *d, struct args_dev *a);
static int nocopy_attach(struct nvg_device *d, struct args_dev *a);
static void rb_detach(struct nvg_device *d, void *p)
{
    struct args_dev *a = p;
    nocopy_detach(d, a);
    pthread_mutex_lock(&a->mu);
    if (a->pool) d->vk.DestroyDescriptorPool(d->dev, a->pool, NULL);
    a->pool = VK_NULL_HANDLE; a->set = VK_NULL_HANDLE;
    placeholders_destroy(d, a);
    pthread_mutex_unlock(&a->mu);
    pthread_mutex_lock(&d->mu);
    d->null_view = VK_NULL_HANDLE; d->null_sampler = VK_NULL_HANDLE;
    pthread_mutex_unlock(&d->mu);
}
static void rb_fill_free(struct nvg_device *d, struct args_dev *a)
{
    VkDescriptorImageInfo ii = { VK_NULL_HANDLE, a->ph_view, VK_IMAGE_LAYOUT_GENERAL };
    VkDescriptorImageInfo si = { a->ph_sampler, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED };
    for (size_t k = 0; k < a->tex.nfree; k++) {
        uint32_t i = a->tex.free[k];
        VkWriteDescriptorSet w[4] = {
            { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_SAMPLED, i, 1, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &ii, NULL, NULL },
            { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_STORAGE, i, 1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &ii, NULL, NULL },
            { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_UNIFORM_TEXELS, i, 1, VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER, NULL, NULL, &a->ph_texels },
            { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_STORAGE_TEXELS, i, 1, VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER, NULL, NULL, &a->ph_texels } };
        d->vk.UpdateDescriptorSets(d->dev, 4, w, 0, NULL);
    }
    for (size_t k = 0; k < a->smp.nfree; k++) {
        VkWriteDescriptorSet w = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_SAMPLERS, a->smp.free[k], 1,
                                   VK_DESCRIPTOR_TYPE_SAMPLER, &si, NULL, NULL };
        d->vk.UpdateDescriptorSets(d->dev, 1, &w, 0, NULL);
    }
}
static int rb_attach(struct nvg_device *d, void *p)
{
    struct args_dev *a = p;
    dev_fns(d, a);
    if (nocopy_attach(d, a)) return -1;   /* before the textures package's attach: its texel views name these buffers */
    pthread_mutex_lock(&a->mu);
    if (!a->info.ok) { a->tried = 0; pthread_mutex_unlock(&a->mu); return 0; }   /* never made: made at its first use */
    int e = heap_make(d, a);
    if (!e) rb_fill_free(d, a);
    else a->info.ok = 0;
    pthread_mutex_unlock(&a->mu);
    if (e) return -1;
    pthread_mutex_lock(&a->init_mu); a->initialized = 0; pthread_mutex_unlock(&a->init_mu);
    if (placeholders_init(d, a)) return -1;
    pthread_mutex_lock(&d->mu);
    d->null_view = a->ph_view; d->null_sampler = a->ph_sampler;
    pthread_mutex_unlock(&d->mu);
    return 0;
}

VkDescriptorSet nvg_args_heap_set(struct nvg_device *d)
{
    struct args_dev *a = heap(d);
    return a ? a->set : VK_NULL_HANDLE;
}
void nvg_args_attach(struct nvg_device *d) { (void)heap(d); }
struct nvg_args_heap_info nvg_args_heap_info(struct nvg_device *d)
{
    struct nvg_args_heap_info in = { 0 };
    struct args_dev *a = dev_state(d);
    if (!a) { snprintf(in.why, sizeof in.why, "out of memory"); return in; }
    (void)heap(d);
    pthread_mutex_lock(&a->mu);
    in = a->info;
    in.live_textures = a->tex.live; in.live_samplers = a->smp.live;
    pthread_mutex_unlock(&a->mu);
    return in;
}

static uint32_t space_take(struct space *s)
{
    uint32_t i = 0;
    if (s->nfree) i = s->free[--s->nfree];
    else if (s->next <= s->limit) i = s->next++;
    if (i) s->live++;
    return i;
}
/* n consecutive indices (a texture's storage views of its levels): from the never-used end only, so freed single
 * indices are not searched for a run; 0 when the space has no such run */
static uint32_t space_take_run(struct space *s, uint32_t n)
{
    if (n <= 1) return space_take(s);
    if (s->next + (n - 1) > s->limit || s->next + (n - 1) < s->next) return 0;
    uint32_t i = s->next;
    s->next += n; s->live += n;
    return i;
}
static int space_give(struct space *s, uint32_t i)
{
    if (nvg_grow((void **)&s->free, &s->cap, s->nfree + 1, sizeof *s->free)) return -1;
    s->free[s->nfree++] = i;
    return 0;
}

/* writes the views of one index; kind 0 images, 1 texel buffers, 2 sampler */
static uint32_t heap_put(struct nvg_device *d, int kind, VkImageView v0, VkImageView v1, VkBufferView t0, VkBufferView t1,
                         VkSampler smp, char *why, size_t why_len)
{
    struct args_dev *a = heap(d);
    if (!a) {
        struct args_dev *x = dev_state(d);
        nvg_say(why, why_len, "no bindless heap: %s", x ? x->info.why : "out of memory");
        return 0;
    }
    if (kind == 0 ? !v0 && !v1 : kind == 1 ? !t0 && !t1 : !smp) { nvg_say(why, why_len, "no view to put in the heap"); return 0; }
    pthread_mutex_lock(&a->mu);
    struct space *s = kind == 2 ? &a->smp : &a->tex;
    uint32_t i = space_take(s);
    if (!i) {
        nvg_say(why, why_len, "the bindless heap has no free %s index (%u in use)", kind == 2 ? "sampler" : "texture", s->live);
        pthread_mutex_unlock(&a->mu);
        return 0;
    }
    VkDescriptorImageInfo ii[2] = { { VK_NULL_HANDLE, v0, VK_IMAGE_LAYOUT_GENERAL }, { VK_NULL_HANDLE, v1, VK_IMAGE_LAYOUT_GENERAL } };
    VkDescriptorImageInfo si = { smp, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED };
    VkBufferView tv[2] = { t0, t1 };
    uint32_t nw = 0;
    /* audit 14-dic: a texture index is one index in bindings 0, 2, 3 and 4. What this resource does not fill gets the
     * placeholders of index 0, never what the index's last owner left there (a view since destroyed): a shader that
     * reads a handle through another binding than its kind's reads a valid empty descriptor. */
    VkWriteDescriptorSet w[4];
    if (kind == 0) { if (!v0) v0 = a->ph_view; if (!v1) v1 = a->ph_view; t0 = t1 = a->ph_texels; }
    else if (kind == 1) { if (!t0) t0 = a->ph_texels; if (!t1) t1 = a->ph_texels; v0 = v1 = a->ph_view; }
    ii[0].imageView = v0; ii[1].imageView = v1; tv[0] = t0; tv[1] = t1;
    if (kind != 2) {
        if (v0) w[nw++] = (VkWriteDescriptorSet){ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_SAMPLED, i, 1,
                                                  VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &ii[0], NULL, NULL };
        if (v1) w[nw++] = (VkWriteDescriptorSet){ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_STORAGE, i, 1,
                                                  VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &ii[1], NULL, NULL };
        if (t0) w[nw++] = (VkWriteDescriptorSet){ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_UNIFORM_TEXELS, i, 1,
                                                  VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER, NULL, NULL, &tv[0] };
        if (t1) w[nw++] = (VkWriteDescriptorSet){ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_STORAGE_TEXELS, i, 1,
                                                  VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER, NULL, NULL, &tv[1] };
    } else {
        w[nw++] = (VkWriteDescriptorSet){ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_SAMPLERS, i, 1,
                                          VK_DESCRIPTOR_TYPE_SAMPLER, &si, NULL, NULL };
    }
    d->vk.UpdateDescriptorSets(d->dev, nw, w, 0, NULL);
    pthread_mutex_unlock(&a->mu);
    return i;
}
uint32_t nvg_args_heap_texture(struct nvg_device *d, VkImageView sampled, VkImageView storage, char *why, size_t why_len)
{
    return heap_put(d, 0, sampled, storage, VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE, why, why_len);
}
/* the storage views of levels 1..n at index + 1..n of binding 2 (the placeholders in the other bindings) */
static void put_levels(struct args_dev *a, struct nvg_device *d, uint32_t index, const VkImageView *lv, uint32_t n)
{
    for (uint32_t k = 0; k < n; k++) {
        VkDescriptorImageInfo ph = { VK_NULL_HANDLE, a->ph_view, VK_IMAGE_LAYOUT_GENERAL };
        VkDescriptorImageInfo st = { VK_NULL_HANDLE, lv[k] ? lv[k] : a->ph_view, VK_IMAGE_LAYOUT_GENERAL };
        VkWriteDescriptorSet w[4] = {
            { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_SAMPLED, index + 1 + k, 1, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &ph, NULL, NULL },
            { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_STORAGE, index + 1 + k, 1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &st, NULL, NULL },
            { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_UNIFORM_TEXELS, index + 1 + k, 1, VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER, NULL, NULL, &a->ph_texels },
            { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_STORAGE_TEXELS, index + 1 + k, 1, VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER, NULL, NULL, &a->ph_texels } };
        d->vk.UpdateDescriptorSets(d->dev, 4, w, 0, NULL);
    }
}
uint32_t nvg_args_heap_texture_levels(struct nvg_device *d, VkImageView sampled, VkImageView storage, const VkImageView *lv,
                                      uint32_t nlv, char *why, size_t why_len)
{
    if (!nlv) return nvg_args_heap_texture(d, sampled, storage, why, why_len);
    struct args_dev *a = heap(d);
    if (!a) {
        struct args_dev *x = dev_state(d);
        nvg_say(why, why_len, "no bindless heap: %s", x ? x->info.why : "out of memory");
        return 0;
    }
    pthread_mutex_lock(&a->mu);
    uint32_t i = space_take_run(&a->tex, 1 + nlv);
    if (!i) {
        nvg_say(why, why_len, "the bindless heap has no run of %u free texture indices (%u in use)", 1 + nlv, a->tex.live);
        pthread_mutex_unlock(&a->mu);
        return 0;
    }
    VkDescriptorImageInfo ii[2] = { { VK_NULL_HANDLE, sampled ? sampled : a->ph_view, VK_IMAGE_LAYOUT_GENERAL },
                                    { VK_NULL_HANDLE, storage ? storage : a->ph_view, VK_IMAGE_LAYOUT_GENERAL } };
    VkWriteDescriptorSet w[4] = {
        { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_SAMPLED, i, 1, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &ii[0], NULL, NULL },
        { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_STORAGE, i, 1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &ii[1], NULL, NULL },
        { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_UNIFORM_TEXELS, i, 1, VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER, NULL, NULL, &a->ph_texels },
        { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_STORAGE_TEXELS, i, 1, VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER, NULL, NULL, &a->ph_texels } };
    d->vk.UpdateDescriptorSets(d->dev, 4, w, 0, NULL);
    put_levels(a, d, i, lv, nlv);
    pthread_mutex_unlock(&a->mu);
    return i;
}
void nvg_args_heap_update_levels(struct nvg_device *d, uint32_t index, const VkImageView *lv, uint32_t nlv)
{
    struct args_dev *a = dev_state(d);
    if (!a || !a->set || !index || !nlv) return;
    pthread_mutex_lock(&a->mu);
    put_levels(a, d, index, lv, nlv);
    pthread_mutex_unlock(&a->mu);
}
/* The views of an index that exists (the pager moved the image): no command buffer holds the index. */
void nvg_args_heap_update_texture(struct nvg_device *d, uint32_t index, VkImageView sampled, VkImageView storage)
{
    struct args_dev *a = dev_state(d);
    if (!a || !a->set || !index) return;
    VkDescriptorImageInfo ii[2] = { { VK_NULL_HANDLE, sampled, VK_IMAGE_LAYOUT_GENERAL }, { VK_NULL_HANDLE, storage, VK_IMAGE_LAYOUT_GENERAL } };
    VkWriteDescriptorSet w[2];
    uint32_t nw = 0;
    if (sampled) w[nw++] = (VkWriteDescriptorSet){ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_SAMPLED, index, 1,
                                                   VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &ii[0], NULL, NULL };
    if (storage) w[nw++] = (VkWriteDescriptorSet){ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_STORAGE, index, 1,
                                                   VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &ii[1], NULL, NULL };
    if (!nw) return;
    pthread_mutex_lock(&a->mu);
    d->vk.UpdateDescriptorSets(d->dev, nw, w, 0, NULL);
    pthread_mutex_unlock(&a->mu);
}
/* B5: an index that exists written again after a device rebuild (texel buffer views, or a sampler) */
void nvg_args_heap_update_texel(struct nvg_device *d, uint32_t index, VkBufferView uniform, VkBufferView storage)
{
    struct args_dev *a = dev_state(d);
    if (!a || !a->set || !index) return;
    VkBufferView tv[2] = { uniform ? uniform : a->ph_texels, storage ? storage : a->ph_texels };
    VkWriteDescriptorSet w[2] = {
        { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_UNIFORM_TEXELS, index, 1, VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER, NULL, NULL, &tv[0] },
        { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_STORAGE_TEXELS, index, 1, VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER, NULL, NULL, &tv[1] } };
    pthread_mutex_lock(&a->mu);
    d->vk.UpdateDescriptorSets(d->dev, 2, w, 0, NULL);
    pthread_mutex_unlock(&a->mu);
}
void nvg_args_heap_update_sampler(struct nvg_device *d, uint32_t index, VkSampler smp)
{
    struct args_dev *a = dev_state(d);
    if (!a || !a->set || !index || !smp) return;
    VkDescriptorImageInfo si = { smp, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED };
    VkWriteDescriptorSet w = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_SAMPLERS, index, 1, VK_DESCRIPTOR_TYPE_SAMPLER, &si, NULL, NULL };
    pthread_mutex_lock(&a->mu);
    d->vk.UpdateDescriptorSets(d->dev, 1, &w, 0, NULL);
    pthread_mutex_unlock(&a->mu);
}
uint32_t nvg_args_heap_texel_buffer(struct nvg_device *d, VkBufferView uniform, VkBufferView storage, char *why, size_t why_len)
{
    return heap_put(d, 1, VK_NULL_HANDLE, VK_NULL_HANDLE, uniform, storage, VK_NULL_HANDLE, why, why_len);
}
uint32_t nvg_args_heap_sampler(struct nvg_device *d, VkSampler s, char *why, size_t why_len)
{
    return heap_put(d, 2, VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE, s, why, why_len);
}

#define REL_SAMPLER 0x80000000u
static void heap_reuse(struct nvg_device *d, void *arg)
{
    uint32_t v = (uint32_t)(uintptr_t)arg;
    /* look up, never make: an index can only come from a heap this state made. When the device is being destroyed
     * the slots go from the last one down, so a texture another package still held (NVG_EXT_PRESENT keeps the
     * IOSurface textures the frontal never destroyed) is released after this state is gone; making it again here
     * leaked it (ASan in test_pkg_present). With the heap gone the index means nothing. */
    struct args_dev *a = nvg_dev_ext(d, NVG_EXT_ARGS, NULL, NULL);
    if (!a) return;
    pthread_mutex_lock(&a->mu);
    struct space *s = (v & REL_SAMPLER) ? &a->smp : &a->tex;
    /* audit 14-dic: the freed index points at the placeholders again (its views are destroyed after this): a stale
     * handle an argument buffer still holds reads an empty descriptor, not a destroyed view */
    const uint32_t idx = v & ~REL_SAMPLER;
    if (a->set && idx) {
        VkDescriptorImageInfo ii = { VK_NULL_HANDLE, a->ph_view, VK_IMAGE_LAYOUT_GENERAL };
        VkDescriptorImageInfo si = { a->ph_sampler, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED };
        VkWriteDescriptorSet w[4];
        uint32_t nw = 0;
        if (v & REL_SAMPLER) {
            if (a->ph_sampler) w[nw++] = (VkWriteDescriptorSet){ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_SAMPLERS, idx, 1,
                                                                 VK_DESCRIPTOR_TYPE_SAMPLER, &si, NULL, NULL };
        } else if (a->ph_view && a->ph_texels) {
            w[nw++] = (VkWriteDescriptorSet){ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_SAMPLED, idx, 1,
                                              VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &ii, NULL, NULL };
            w[nw++] = (VkWriteDescriptorSet){ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_STORAGE, idx, 1,
                                              VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &ii, NULL, NULL };
            w[nw++] = (VkWriteDescriptorSet){ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_UNIFORM_TEXELS, idx, 1,
                                              VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER, NULL, NULL, &a->ph_texels };
            w[nw++] = (VkWriteDescriptorSet){ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_STORAGE_TEXELS, idx, 1,
                                              VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER, NULL, NULL, &a->ph_texels };
        }
        if (nw) d->vk.UpdateDescriptorSets(d->dev, nw, w, 0, NULL);
    }
    if (!space_give(s, idx)) s->live--;   /* no memory: the index is lost, never handed out twice */
    pthread_mutex_unlock(&a->mu);
}
void nvg_args_heap_release(struct nvg_device *d, int kind, uint32_t index)
{
    if (!index || (kind != NVG_ARGS_HEAP_TEXTURE && kind != NVG_ARGS_HEAP_SAMPLER)) return;
    uint32_t v = index | (kind == NVG_ARGS_HEAP_SAMPLER ? REL_SAMPLER : 0);
    /* no memory to park it: the index stays taken (a leak of one slot, never a reuse while the GPU reads it) */
    (void)nvg_dev_defer_fn(d, heap_reuse, (void *)(uintptr_t)v);
}

/* ==== per-command-buffer state ======================================================================================= */
struct args_cmd {
    struct nvg_hz_use *u; size_t n, cap;
    /* where the heap was last bound, per bind point (graphics, compute): every NVGMetal layout is the device's fixed
     * one for its bind point, so sets 0 and 1 bound since then with that layout left set 2 as it was */
    struct { VkCommandBuffer cb; VkPipelineLayout layout; VkDescriptorSet set; } heap_at[2];
};
static void *cmd_make(struct nvg_cmd *c) { (void)c; return calloc(1, sizeof(struct args_cmd)); }
static void cmd_release(struct nvg_cmd *c, void *p)
{
    (void)c;
    struct args_cmd *x = p;
    free(x->u);
    free(x);
}
static struct args_cmd *cmd_state(struct nvg_cmd *c) { return nvg_cmd_ext(c, NVG_EXT_ARGS, cmd_make, cmd_release); }

int nvg_args_bind_heap(struct nvg_cmd *c, VkCommandBuffer cb, VkPipelineBindPoint bp, VkPipelineLayout layout)
{
    struct nvg_device *d = c->d;
    VkDescriptorSet s = nvg_args_heap_set(d);
    if (!s) {
        nvg_cmd_fail(c, -1, "a pipeline needs the bindless heap and the device has none: %s", nvg_args_heap_info(d).why);
        return -1;
    }
    struct args_cmd *x = cmd_state(c);
    int k = bp == VK_PIPELINE_BIND_POINT_COMPUTE;
    /* bound already in this command buffer with this layout: binding it again at every draw would only add calls
     * (a layout switch, or another VkCommandBuffer: a new segment, a new part, binds it again) */
    if (x && x->heap_at[k].cb == cb && x->heap_at[k].layout == layout && x->heap_at[k].set == s) return 0;
    d->vk.CmdBindDescriptorSets(cb, bp, layout, NVG_SET_HEAP, 1, &s, 0, NULL);
    if (x) { x->heap_at[k].cb = cb; x->heap_at[k].layout = layout; x->heap_at[k].set = s; }
    return 0;
}

/* ---- the package's hook in every dispatch and draw (nvg_device_internal.h nvg_args_hook) ---- */
static uint64_t stage_bits(int stage)
{
    return stage == NVG_LAYOUT_COMPUTE ? NVG_STAGE_COMPUTE_SHADER : stage == NVG_LAYOUT_VERTEX
         ? NVG_STAGE_VERTEX_SHADER | NVG_STAGE_MESH_SHADER : stage == NVG_LAYOUT_OBJECT ? NVG_STAGE_TASK_SHADER : NVG_STAGE_FRAGMENT_SHADER;
}
static int hk_bound(struct nvg_cmd *c, int stage)
{
    struct args_cmd *x = c->ext[NVG_EXT_ARGS];
    if (!x) return 0;
    uint64_t m = stage_bits(stage);
    for (size_t i = 0; i < x->n; i++) if (x->u[i].stages & m) return 1;
    return 0;
}
static int hk_uses(struct nvg_cmd *c, int stage, struct nvg_hz_use *u, size_t cap)
{
    struct args_cmd *x = c->ext[NVG_EXT_ARGS];
    uint64_t m = stage_bits(stage);
    size_t n = 0;
    for (size_t i = 0; x && i < x->n; i++) {
        if (!(x->u[i].stages & m)) continue;
        if (n == cap) { nvg_cmd_fail(c, -1, "more resources in use (useResource/useHeap) than a barrier point holds (%zu)", cap); return -1; }
        u[n] = x->u[i];
        u[n++].stages &= m;
    }
    return (int)n;
}
static int hk_writes(struct nvg_cmd *c, int stage, VkDescriptorSet set, VkWriteDescriptorSet *w, size_t cap)
{
    (void)c; (void)stage; (void)set; (void)w; (void)cap;
    return 0;   /* nothing of this package lives in sets 0 and 1 */
}
static int hk_prepare(struct nvg_cmd *c, int stage, VkCommandBuffer cb, VkPipelineLayout layout, VkPipelineBindPoint bp)
{
    (void)stage;
    return nvg_args_bind_heap(c, cb, bp, layout);
}
static void hk_encoder_end(struct nvg_cmd *c) { nvg_args_encoder_end(c); }
static void hook_register(struct nvg_device *d, struct args_dev *a)
{
    if (atomic_exchange(&a->hooked, 1)) return;
    const struct nvg_args_hook h = { hk_bound, hk_uses, hk_writes, hk_prepare, hk_encoder_end };
    nvg_dev_set_args_hook(d, NVG_EXT_ARGS, &h);
}

/* ==== useResource / useHeap ========================================================================================= */
int nvg_args_use(struct nvg_cmd *c, nvg_rid rid, uint32_t usage, uint64_t stages)
{
    if (!rid) return 0;   /* untracked: the app orders it with fences and events */
    struct args_cmd *x = cmd_state(c);
    if (!x) { nvg_cmd_fail(c, VK_ERROR_OUT_OF_HOST_MEMORY, "argument state"); return -1; }
    uint32_t mips = 0, layers = 0;
    struct nvg_hz *h = nvg_pq_hazards_lock(c->d->pq);
    int known = nvg_hz_shape(h, rid, &mips, &layers);
    nvg_pq_hazards_unlock(c->d->pq);
    if (known) { nvg_cmd_fail(c, -1, "useResource of a resource the device does not track (0x%llx)", (unsigned long long)rid); return -1; }
    uint64_t access = 0;
    if (usage & (NVG_USAGE_READ | NVG_USAGE_SAMPLE) || !usage) access |= NVG_ACCESS_SHADER_READ;
    if (usage & NVG_USAGE_WRITE) access |= NVG_ACCESS_SHADER_WRITE;
    for (size_t i = 0; i < x->n; i++)
        if (x->u[i].rid == rid) { x->u[i].stages |= stages; x->u[i].access |= access; return 0; }
    if (nvg_grow((void **)&x->u, &x->cap, x->n + 1, sizeof *x->u)) { nvg_cmd_fail(c, VK_ERROR_OUT_OF_HOST_MEMORY, "useResource"); return -1; }
    x->u[x->n++] = (struct nvg_hz_use){ rid, 0, mips, 0, layers, stages, access, mips ? NVG_LAYOUT_GENERAL : 0 };
    return 0;
}
size_t nvg_args_encoder_uses(struct nvg_cmd *c, const struct nvg_hz_use **u)
{
    struct args_cmd *x = c->ext[NVG_EXT_ARGS];
    *u = x ? x->u : NULL;
    return x ? x->n : 0;
}
void nvg_args_encoder_end(struct nvg_cmd *c)
{
    struct args_cmd *x = c->ext[NVG_EXT_ARGS];
    /* after a render encoder's secondary command buffers run (vkCmdExecuteCommands), the primary's bindings are
     * undefined: the next encoder binds the heap again */
    if (x) { x->n = 0; memset(x->heap_at, 0, sizeof x->heap_at); }
}

/* ==== argument encoders ============================================================================================= */
static uint32_t vec_size(uint32_t scalar, uint32_t n) { return scalar * (n == 3 ? 4 : n); }
uint32_t nvg_args_type_size(uint32_t t, uint32_t *align)
{
    uint32_t s = 0, a = 0;
    /* scalar and vector families: base type, scalar size */
    static const struct { uint32_t base, size; } fam[] = {
        { 3, 4 }, { 16, 2 }, { 29, 4 }, { 33, 4 }, { 37, 2 }, { 41, 2 }, { 45, 1 }, { 49, 1 }, { 53, 1 }, { 81, 8 }, { 85, 8 }, { 121, 2 }
    };
    for (unsigned i = 0; i < sizeof fam / sizeof fam[0] && !s; i++)
        if (t >= fam[i].base && t < fam[i].base + 4) { s = a = vec_size(fam[i].size, t - fam[i].base + 1); }
    /* matrices: floatCxR 7..15 and halfCxR 20..28, C columns of R-vectors */
    if (!s && ((t >= 7 && t <= 15) || (t >= 20 && t <= 28))) {
        uint32_t k = t >= 20 ? t - 20 : t - 7, cols = 2 + k / 3, rows = 2 + k % 3, sc = t >= 20 ? 2 : 4;
        a = vec_size(sc, rows); s = cols * a;
    }
    /* packed pixel types (r8unorm<T> ... rgb9e5<T>) */
    static const uint8_t px[] = { 1, 1, 2, 2, 2, 2, 4, 4, 4, 4, 4, 8, 8, 4, 4, 4 };
    if (!s && t >= NVG_DT_R8UNORM && t <= NVG_DT_RGB9E5FLOAT) s = a = px[t - NVG_DT_R8UNORM];
    if (align) *align = a;
    return s;
}

static int cmp_desc(const void *x, const void *y)
{
    const struct nvg_arg_desc *a = x, *b = y;
    return a->index < b->index ? -1 : a->index > b->index;
}
struct nvg_arg_layout *nvg_args_layout(const struct nvg_arg_desc *in, uint32_t n, char *why, size_t why_len)
{
    if (!n) { nvg_say(why, why_len, "an argument encoder with no arguments"); return NULL; }
    struct nvg_arg_desc *a = malloc(n * sizeof *a);
    struct nvg_arg_layout *l = calloc(1, sizeof *l + n * sizeof l->m[0]);
    if (!a || !l) { free(a); free(l); nvg_say(why, why_len, "out of memory"); return NULL; }
    memcpy(a, in, n * sizeof *a);
    qsort(a, n, sizeof *a, cmp_desc);
    uint64_t off = 0;
    uint32_t maxa = 1;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t count = a[i].array_length ? a[i].array_length : 1, size, al;
        switch (a[i].data_type) {
        case NVG_DT_POINTER: case NVG_DT_TEXTURE: case NVG_DT_SAMPLER: size = al = 8; break;
        /* M12 phase 2: an indirect command buffer is the address of its records (nvg_icb_gpu.h), a pipeline state its
         * gpuResourceID: 64 bits each, what kernels that encode commands read */
        case NVG_DT_INDIRECT_COMMAND_BUFFER: case NVG_DT_RENDER_PIPELINE: case NVG_DT_COMPUTE_PIPELINE:
            a[i].data_type = NVG_DT_POINTER; size = al = 8; break;
        /* M5: a visible function table is its buffer's address (64-bit ids: the translator's switch, air2nvvm) */
        case NVG_DT_VISIBLE_FUNCTION_TABLE: a[i].data_type = NVG_DT_POINTER; size = al = 8; break;
        case NVG_DT_INTERSECTION_FUNCTION_TABLE: a[i].data_type = NVG_DT_POINTER; size = al = 8; break;
        /* M36: an acceleration structure is the address a ray query takes (nvg_as_query_address) */
        case NVG_DT_PRIMITIVE_ACCELERATION_STRUCTURE: case NVG_DT_INSTANCE_ACCELERATION_STRUCTURE:
            a[i].data_type = NVG_DT_POINTER; size = al = 8; break;
        case NVG_DT_STRUCT: case NVG_DT_ARRAY:
            nvg_say(why, why_len, "argument %u: an inline %s has no size in an MTLArgumentDescriptor (encode it from the "
                    "function's reflection)", a[i].index, a[i].data_type == NVG_DT_STRUCT ? "struct" : "array");
            goto fail;
        default:
            if (!(size = nvg_args_type_size(a[i].data_type, &al))) {
                nvg_say(why, why_len, "argument %u: MTLDataType %u is not a type an argument buffer holds", a[i].index, a[i].data_type);
                goto fail;
            }
            if (a[i].constant_block_alignment > al) {
                uint32_t cb = a[i].constant_block_alignment;
                if (cb & (cb - 1)) { nvg_say(why, why_len, "argument %u: constantBlockAlignment %u is not a power of two", a[i].index, cb); goto fail; }
                al = cb;
            }
        }
        if (i && (uint64_t)a[i - 1].index + (a[i - 1].array_length ? a[i - 1].array_length : 1) > a[i].index) {
            nvg_say(why, why_len, "arguments %u and %u overlap", a[i - 1].index, a[i].index); goto fail;
        }
        off = (off + al - 1) & ~(uint64_t)(al - 1);
        uint32_t stride = (size + al - 1) & ~(al - 1);
        l->m[i] = (struct nvg_arg_member){ a[i].index, count, a[i].data_type, (uint32_t)off, stride, size };
        off += (uint64_t)stride * count;
        if (off > UINT32_MAX / 2) { nvg_say(why, why_len, "argument buffer larger than 2 GiB"); goto fail; }
        if (al > maxa) maxa = al;
    }
    l->count = n;
    l->alignment = maxa;
    l->length = (uint32_t)((off + maxa - 1) & ~(uint64_t)(maxa - 1));
    free(a);
    nvg_say(why, why_len, "ok");
    return l;
fail:
    free(a); free(l);
    return NULL;
}
const struct nvg_arg_member *nvg_args_find(const struct nvg_arg_layout *l, uint32_t index, uint32_t *offset)
{
    for (uint32_t i = 0; i < l->count; i++) {
        const struct nvg_arg_member *m = &l->m[i];
        if (index >= m->index && index - m->index < m->count) {
            if (offset) *offset = m->offset + (index - m->index) * m->stride;
            return m;
        }
    }
    return NULL;
}

/* ==== indirect work ================================================================================================= */
void nvg_args_indirect_push(const uint32_t tg[3], uint32_t w[12])
{
    for (int i = 0; i < 3; i++) {
        w[i] = 0x80000000u | tg[i];   /* threads_per_grid = nctaid x tg (air2nvvm) */
        w[3 + i] = 0;                 /* thread_base */
        w[6 + i] = 0;                 /* threadgroup_base */
        w[9 + i] = 0x80000000u;       /* threadgroups_per_grid = nctaid */
    }
}
struct nvg_hz_use nvg_args_indirect_use(const struct nvg_buffer *b)
{
    return (struct nvg_hz_use){ b ? b->rid : 0, 0, 0, 0, 0, NVG_STAGE_DRAW_INDIRECT, NVG_ACCESS_INDIRECT_COMMAND_READ, 0 };
}
static int indirect_ok(struct nvg_cmd *c, const struct nvg_buffer *b, uint64_t off, uint64_t bytes, const char *what)
{
    if (c->error) return 0;
    if (!b || (off & 3) || off > b->length || bytes > b->length - off) {
        nvg_cmd_fail(c, -1, "%s: %llu bytes at offset %llu are not inside the indirect buffer, or the offset is not a "
                     "multiple of 4", what, (unsigned long long)bytes, (unsigned long long)off);
        return 0;
    }
    return 1;
}

int nvg_args_dispatch_indirect(struct nvg_cmd *c, const struct nvg_buffer *b, uint64_t off, const uint32_t tg[3])
{
    return nvg_args_dispatch_indirect_table(c, b, off, tg, NULL, 0);
}
/* table: the address table the dispatch reads (TABLE_BYTES at toff, ubo-aligned), in place of the encoder's (an
 * execution of an ICB whose commands set their own buffers, M12 phase 2); NULL: the encoder's */
int nvg_args_dispatch_indirect_table(struct nvg_cmd *c, const struct nvg_buffer *b, uint64_t off, const uint32_t tg[3],
                                     const struct nvg_buffer *table, uint64_t toff)
{
    struct nvg_device *d = c->d;
    if (!c->in_compute || !c->kernel) { nvg_cmd_fail(c, -1, "indirect dispatch with no compute pipeline"); return -1; }
    if (!indirect_ok(c, b, off, 12, "dispatchThreadgroupsWithIndirectBuffer")) return -1;
    struct args_dev *a = dev_state(d);
    if (!a || !a->CmdDispatchIndirect) { nvg_cmd_fail(c, -1, "the device has no vkCmdDispatchIndirect"); return -1; }
    VkPipeline pipe;
    VkResult r = nvg_kernel_variant(c->kernel, tg, c->tg_len, &pipe);
    if (r) { nvg_cmd_fail(c, r, "kernel for threadgroup %ux%ux%u: %d", tg[0], tg[1], tg[2], r); return -1; }
    /* hazards: the bound buffers (read and written, as nvg_compute_dispatch_*), what the packages bound (with this
     * package's useResource/useHeap set) and the indirect arguments, read by the dispatch itself */
    struct nvg_hz_use *u = nvg_cmd_uses(c);
    if (!u) return -1;
    size_t nu = 0;
    int extra = nvg_cmd_args_bound(c, NVG_LAYOUT_COMPUTE);
    for (unsigned i = 0; i < NVG_ADDRESS_TABLE_ENTRIES; i++)
        if (c->buf[i])
            u[nu++] = (struct nvg_hz_use){ c->buf[i]->rid, 0, 0, 0, 0, NVG_STAGE_COMPUTE_SHADER,
                                           NVG_ACCESS_SHADER_READ | NVG_ACCESS_SHADER_WRITE, 0 };
    {
        int n2 = nvg_cmd_args_uses(c, NVG_LAYOUT_COMPUTE, u, nu, NVG_CMD_USES - 2);   /* left: the arguments and a table */
        if (n2 < 0) return -1;
        nu = (size_t)n2;
    }
    u[nu++] = nvg_args_indirect_use(b);
    if (table) u[nu++] = (struct nvg_hz_use){ table->rid, 0, 0, 0, 0, NVG_STAGE_COMPUTE_SHADER, NVG_ACCESS_UNIFORM_READ, 0 };
    if (nvg_cmd_point(c, u, nu)) return -1;
    if (d->ubo_align > 256) { nvg_cmd_fail(c, -1, "uniform offset alignment %llu above 256", (unsigned long long)d->ubo_align); return -1; }
    VkBuffer tb; uint64_t to;
    VkCommandBuffer cb = nvg_cb_vk(c->cb);
    VkDescriptorSet set;
    if (table) {
        if (toff % d->ubo_align || toff > table->length || TABLE_BYTES > table->length - toff) {
            nvg_cmd_fail(c, -1, "indirect dispatch: address table at %llu outside its buffer", (unsigned long long)toff); return -1;
        }
        tb = table->buffer; to = toff;
        if (!(set = nvg_cmd_args_set(c, NVG_LAYOUT_COMPUTE, tb))) return -1;
    } else {
        void *cpu; VkDeviceAddress ta;
        int e;
        if ((e = nvg_cmd_upload(c, TABLE_BYTES, (uint32_t)d->ubo_align, &cpu, &tb, &to, &ta))) {
            nvg_cmd_fail(c, e, "upload memory for the address table: %d", e); return -1;
        }
        memcpy(cpu, c->addr, sizeof c->addr);
        nvg_table_fill_unbound(c, (uint64_t *)cpu, NULL);
        set = c->chunks->set;   /* the chunk nvg_cmd_upload just used: its set's binding 640 is that buffer */
        if (extra && !(set = nvg_cmd_args_set(c, NVG_LAYOUT_COMPUTE, tb))) return -1;
    }
    uint32_t dyn = (uint32_t)to;
    d->vk.CmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_COMPUTE, d->layout, NVG_SET_ARGS, 1, &set, 1, &dyn);
    if (nvg_cmd_args_prepare(c, NVG_LAYOUT_COMPUTE, cb, d->layout, VK_PIPELINE_BIND_POINT_COMPUTE)) return -1;
    if (pipe != c->bound) { d->vk.CmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_COMPUTE, pipe); c->bound = pipe; }
    uint32_t w[12];
    nvg_args_indirect_push(tg, w);
    d->vk.CmdPushConstants(cb, d->layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof w, w);
    a->CmdDispatchIndirect(cb, b->buffer, off);
    return 0;
}

static int draw_indirect(struct nvg_cmd *c, VkCommandBuffer cb, const struct nvg_buffer *b, uint64_t off, int indexed)
{
    const char *what = indexed ? "drawIndexedPrimitives:indirectBuffer:" : "drawPrimitives:indirectBuffer:";
    if (!indirect_ok(c, b, off, indexed ? 20 : 16, what)) return -1;
    if (!c->d->caps.draw_indirect_first_instance) {
        nvg_cmd_fail(c, -1, "%s: the device lacks drawIndirectFirstInstance (baseInstance of the arguments)", what);
        return -1;
    }
    struct args_dev *a = dev_state(c->d);
    if (!a || !a->CmdDrawIndirect || !a->CmdDrawIndexedIndirect) { nvg_cmd_fail(c, -1, "%s: no entry point", what); return -1; }
    if (indexed) a->CmdDrawIndexedIndirect(cb, b->buffer, off, 1, 20);
    else a->CmdDrawIndirect(cb, b->buffer, off, 1, 16);
    return 0;
}
/* count records of stride bytes (M12 phase 2: an ICB candidate's arguments); one draw at a time without multiDrawIndirect */
int nvg_args_draw_indirect_n(struct nvg_cmd *c, VkCommandBuffer cb, const struct nvg_buffer *b, uint64_t off, uint32_t count,
                             uint32_t stride, int indexed)
{
    const char *what = "executeCommandsInBuffer (GPU-encoded)";
    if (!count) return 0;
    if (stride < 20 || (stride & 3) || !indirect_ok(c, b, off, (uint64_t)(count - 1) * stride + 20, what)) {
        if (!c->error) nvg_cmd_fail(c, -1, "%s: stride %u", what, stride);
        return -1;
    }
    if (!c->d->caps.draw_indirect_first_instance) { nvg_cmd_fail(c, -1, "%s: the device lacks drawIndirectFirstInstance", what); return -1; }
    struct args_dev *a = dev_state(c->d);
    if (!a || !a->CmdDrawIndirect || !a->CmdDrawIndexedIndirect) { nvg_cmd_fail(c, -1, "%s: no entry point", what); return -1; }
    if (c->d->caps.multi_draw_indirect) {
        if (indexed) a->CmdDrawIndexedIndirect(cb, b->buffer, off, count, stride);
        else a->CmdDrawIndirect(cb, b->buffer, off, count, stride);
        return 0;
    }
    for (uint32_t i = 0; i < count; i++) {
        if (indexed) a->CmdDrawIndexedIndirect(cb, b->buffer, off + (uint64_t)i * stride, 1, 20);
        else a->CmdDrawIndirect(cb, b->buffer, off + (uint64_t)i * stride, 1, 16);
    }
    return 0;
}
int nvg_args_draw_indirect(struct nvg_cmd *c, VkCommandBuffer cb, const struct nvg_buffer *b, uint64_t off)
{
    return draw_indirect(c, cb, b, off, 0);
}
int nvg_args_draw_indexed_indirect(struct nvg_cmd *c, VkCommandBuffer cb, const struct nvg_buffer *b, uint64_t off)
{
    return draw_indirect(c, cb, b, off, 1);
}

/* ==== no-copy buffers ================================================================================================ */
/* B5: the core's own second mapping of a no-copy buffer's pages, kept from the day the buffer is made. An import names
 * its pages by their address, and that address is the app's to give away: SkyLight lets go of the memory of its stand-in
 * buffers while the buffer object still lives. The lost device's import held the pages themselves; a rebuilt device
 * asked for the same address finds whatever is there now (reinicio30, 25-dic: a mapping of the facade, so the import was
 * refused and the whole rebuild with it). The second mapping shares the same pages, never a copy, and is this core's
 * until the buffer goes: a rebuilt device imports from it exactly what the lost one had. NULL where the host cannot
 * share the range or places it off the import's alignment: the rebuild then imports from the app's address. */
#ifdef __APPLE__
static void *nocopy_keep(void *p, uint64_t length, uint64_t al)
{
    mach_vm_address_t at = 0;
    vm_prot_t cur = 0, max = 0;
    if (mach_vm_remap(mach_task_self(), &at, length, al - 1, VM_FLAGS_ANYWHERE, mach_task_self(), (mach_vm_address_t)(uintptr_t)p,
                      FALSE, &cur, &max, VM_INHERIT_NONE) != KERN_SUCCESS) return NULL;
    if (!(cur & VM_PROT_READ) || !(cur & VM_PROT_WRITE) || (at % al)) { (void)mach_vm_deallocate(mach_task_self(), at, length); return NULL; }
    return (void *)(uintptr_t)at;
}
static void nocopy_unkeep(void *k, uint64_t length)
{
    if (k) (void)mach_vm_deallocate(mach_task_self(), (mach_vm_address_t)(uintptr_t)k, length);
}
#else
static void *nocopy_keep(void *p, uint64_t length, uint64_t al)
{
    void *k = mremap(p, 0, (size_t)length, MREMAP_MAYMOVE);   /* a second mapping: of shared pages only (private ones: EINVAL) */
    if (k == MAP_FAILED) return NULL;
    if ((uintptr_t)k % al) { (void)munmap(k, (size_t)length); return NULL; }
    return k;
}
static void nocopy_unkeep(void *k, uint64_t length) { if (k) (void)munmap(k, (size_t)length); }
#endif
static void nocopy_unlist(struct args_dev *a, struct nvg_nocopy *n)
{
    pthread_mutex_lock(&a->nmu);
    if (n->link) { *n->link = n->next; if (n->next) n->next->link = n->link; n->link = NULL; n->next = NULL; }
    pthread_mutex_unlock(&a->nmu);
}

static void nocopy_free(struct nvg_device *d, void *arg)
{
    struct nvg_nocopy *n = arg;
    d->vk.FreeMemory(d->dev, n->memory, NULL);
    nocopy_unkeep(n->keep, n->length);
    if (n->done) n->done(n->ctx);   /* the app's deallocator: its pages are no longer the GPU's */
    free(n);
}
void nvg_args_nocopy_destroy(struct nvg_device *d, struct nvg_buffer *b, struct nvg_nocopy *nc, void (*done)(void *), void *ctx)
{
    NVG_GATE(d);   /* B5: not while a rebuild is making the imports again */
    if (b) nvg_buffer_destroy(d, b);   /* foreign: its release leaves the imported memory alone */
    if (!nc) { if (done) done(ctx); return; }
    struct args_dev *a = nvg_dev_ext(d, NVG_EXT_ARGS, NULL, NULL);
    if (a && !nc->internal) atomic_fetch_sub(&a->nocopy_live, 1);
    if (a) nocopy_unlist(a, nc);
    nc->done = done; nc->ctx = ctx;
    /* after the buffer's own release (queued first, same completion), once the GPU is done with the pages */
    if (nvg_dev_defer_fn(d, nocopy_free, nc)) {
        d->vk.DeviceWaitIdle(d->dev);   /* no memory to park it: release it once the GPU is idle */
        nvg_device_collect(d);
        nocopy_free(d, nc);
    }
}

uint64_t nvg_args_nocopy_capture(const struct nvg_nocopy *nc) { return nc ? nc->mem_capture : 0; }
/* B5: a no-copy buffer the core's packages own and drop on a rebuild (present's CPU route): it does not hold it back */
void nvg_args_nocopy_internal(struct nvg_device *d, struct nvg_nocopy *nc)
{
    NVG_GATE(d);
    struct args_dev *a = nvg_dev_ext(d, NVG_EXT_ARGS, NULL, NULL);
    if (!nc || nc->internal) return;
    nc->internal = 1;
    if (a) { atomic_fetch_sub(&a->nocopy_live, 1); nocopy_unlist(a, nc); }
    nocopy_unkeep(nc->keep, nc->length); nc->keep = NULL;   /* its owner imports the pages again from where they are then */
}
/* The import of the pages at p and a buffer bound to it. replay: with capture replay (B5), so that a rebuilt device can
 * make both again at the same GPU address: there m_capture and b_capture are the addresses the first ones answered, 0 for
 * the first ones. On failure nothing is left and why says where. */
static VkResult nocopy_make(struct nvg_device *d, struct args_dev *a, void *p, uint64_t length, int replay, uint64_t m_capture,
                            uint64_t b_capture, VkBuffer *buffer, VkDeviceMemory *memory, uint32_t *type_out, char *why, size_t why_len)
{
    *buffer = VK_NULL_HANDLE; *memory = VK_NULL_HANDLE;
    VkMemoryHostPointerPropertiesEXT hp = { VK_STRUCTURE_TYPE_MEMORY_HOST_POINTER_PROPERTIES_EXT, NULL, 0 };
    VkResult r = a->GetMemoryHostPointerProperties(d->dev, VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT, p, &hp);
    if (r || !hp.memoryTypeBits) { nvg_say(why, why_len, "the driver cannot import this pointer (%d)", r); return r ? r : -1; }
    /* the buffer must name the handle type it will be bound to (VUID-vkBindBufferMemory-memory-02985): that is why
     * this is not nvg_buffer_create_on_memory */
    VkBufferOpaqueCaptureAddressCreateInfo bc = { VK_STRUCTURE_TYPE_BUFFER_OPAQUE_CAPTURE_ADDRESS_CREATE_INFO, NULL, b_capture };
    VkExternalMemoryBufferCreateInfo eb = { VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_BUFFER_CREATE_INFO, replay && b_capture ? &bc : NULL,
                                            VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT };
    VkBufferCreateInfo bi = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, &eb, replay ? VK_BUFFER_CREATE_DEVICE_ADDRESS_CAPTURE_REPLAY_BIT : 0, length,
                              VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
                              VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT |
                              VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT,
                              VK_SHARING_MODE_EXCLUSIVE, 0, NULL };
    if ((r = d->vk.CreateBuffer(d->dev, &bi, NULL, buffer))) { *buffer = VK_NULL_HANDLE; nvg_say(why, why_len, "vkCreateBuffer: %d", r); return r; }
    VkMemoryRequirements mr;
    d->vk.GetBufferMemoryRequirements(d->dev, *buffer, &mr);
    uint32_t candidates = mr.memoryTypeBits & hp.memoryTypeBits;
    const VkMemoryPropertyFlags required = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    int type = nvg_dev_pick_type(d, candidates, required, VK_MEMORY_PROPERTY_HOST_CACHED_BIT, 0);
    if (type < 0 || mr.size > length || (mr.alignment && (uintptr_t)p % mr.alignment)) {
        d->vk.DestroyBuffer(d->dev, *buffer, NULL); *buffer = VK_NULL_HANDLE;
        nvg_say(why, why_len, "no coherent memory type can hold this buffer over the imported pages");
        return -1;
    }
    VkImportMemoryHostPointerInfoEXT im = { VK_STRUCTURE_TYPE_IMPORT_MEMORY_HOST_POINTER_INFO_EXT, NULL,
                                           VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT, p };
    VkMemoryOpaqueCaptureAddressAllocateInfo mc = { VK_STRUCTURE_TYPE_MEMORY_OPAQUE_CAPTURE_ADDRESS_ALLOCATE_INFO, &im, m_capture };
    VkMemoryAllocateFlagsInfo fl = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO, replay && m_capture ? (void *)&mc : (void *)&im,
                                     VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT | (replay ? VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_CAPTURE_REPLAY_BIT : 0), 0 };
    VkMemoryAllocateInfo ai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, &fl, length, (uint32_t)type };
    /* A compatible memory type can reject an import with OUT_OF_DEVICE_MEMORY
     * even when another compatible coherent type can import the same pages.
     * Retry only that error, never broaden the memory type or pointer contract. */
    uint32_t tried = 0;
    for (;;) {
        ai.memoryTypeIndex = (uint32_t)type;
        tried |= UINT32_C(1) << (unsigned)type;
        r = d->vk.AllocateMemory(d->dev, &ai, NULL, memory);
        if (r != VK_ERROR_OUT_OF_DEVICE_MEMORY) break;
        int next = nvg_dev_pick_type(d, candidates & ~tried, required, VK_MEMORY_PROPERTY_HOST_CACHED_BIT, 0);
        if (next < 0) break;
        type = next;
    }
    if (r) {
        d->vk.DestroyBuffer(d->dev, *buffer, NULL); *buffer = VK_NULL_HANDLE; *memory = VK_NULL_HANDLE;
        nvg_say(why, why_len, "importing the pages: %d (host mask 0x%x, buffer mask 0x%x, tried 0x%x, bytes %llu)",
                r, hp.memoryTypeBits, mr.memoryTypeBits, tried, (unsigned long long)length);
        return r;
    }
    if ((r = d->vk.BindBufferMemory(d->dev, *buffer, *memory, 0))) {
        d->vk.DestroyBuffer(d->dev, *buffer, NULL); d->vk.FreeMemory(d->dev, *memory, NULL);
        *buffer = VK_NULL_HANDLE; *memory = VK_NULL_HANDLE;
        nvg_say(why, why_len, "vkBindBufferMemory: %d", r); return r;
    }
    *type_out = (uint32_t)type;
    return 0;
}
/* with capture replay when the device rebuilds at the same addresses and the driver takes it for an import of host
 * pages; else plain as before (*replayed 0). m_capture and b_capture: see nocopy_make. */
static VkResult nocopy_make_any(struct nvg_device *d, struct args_dev *a, void *p, uint64_t length, uint64_t m_capture, uint64_t b_capture,
                                int want_replay, VkBuffer *buffer, VkDeviceMemory *memory, uint32_t *type, int *replayed, char *why, size_t why_len)
{
    VkResult r = -1;
    *replayed = 0;
    if (want_replay && !(r = nocopy_make(d, a, p, length, 1, m_capture, b_capture, buffer, memory, type, why, why_len))) { *replayed = 1; return 0; }
    r = nocopy_make(d, a, p, length, 0, 0, 0, buffer, memory, type, why, why_len);
    if (r == VK_ERROR_OUT_OF_DEVICE_MEMORY && want_replay) {
        /* right after an import the driver refused, an allocation can be answered -2 with memory to spare (block_alloc,
         * nvg_device_mem.inc): one round trip of plain memory, then once more */
        VkMemoryAllocateInfo prime = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, NULL, 8ull << 20, d->type_shared };
        VkDeviceMemory pm = VK_NULL_HANDLE;
        if (!d->vk.AllocateMemory(d->dev, &prime, NULL, &pm)) d->vk.FreeMemory(d->dev, pm, NULL);
        r = nocopy_make(d, a, p, length, 0, 0, 0, buffer, memory, type, why, why_len);
    }
    return r;
}
static uint64_t nocopy_mem_capture(struct nvg_device *d, VkDeviceMemory m)
{
    VkDeviceMemoryOpaqueCaptureAddressInfo ci = { VK_STRUCTURE_TYPE_DEVICE_MEMORY_OPAQUE_CAPTURE_ADDRESS_INFO, NULL, m };
    return d->mem_capture ? d->mem_capture(d->dev, &ci) : 0;
}
static uint64_t nocopy_buf_capture(struct nvg_device *d, VkBuffer b)
{
    VkBufferDeviceAddressInfo bi = { VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO, NULL, b };
    return d->buf_capture ? d->buf_capture(d->dev, &bi) : 0;
}
int nvg_args_buffer_nocopy(struct nvg_device *d, void *p, uint64_t length, struct nvg_buffer **out, struct nvg_nocopy **nc,
                           char *why, size_t why_len)
{
    NVG_GATE(d);   /* B5: not while a rebuild is making the imports again */
    *out = NULL; *nc = NULL;
    const struct nvg_device_caps *c = &d->caps;
    struct args_dev *a = dev_state(d);
    if (!a) { nvg_say(why, why_len, "out of memory"); return VK_ERROR_OUT_OF_HOST_MEMORY; }
    if (!c->external_memory_host || !a->GetMemoryHostPointerProperties || !c->host_pointer_alignment) {
        nvg_say(why, why_len, "the device cannot import host memory (VK_EXT_external_memory_host)"); return -1;
    }
    uint64_t al = c->host_pointer_alignment;
    if (!p || !length || length - 1 > UINTPTR_MAX - (uintptr_t)p || ((uintptr_t)p % al) || (length % al)) {
        /* C-006: where the pointer falls in its page and what the length leaves over, so the log says which is off */
        nvg_say(why, why_len, "pointer %p and length %llu must be multiples of %llu bytes (a page): the pointer is %llu byte(s) "
                "into its page, the length %llu byte(s) past a page", p, (unsigned long long)length, (unsigned long long)al,
                (unsigned long long)((uintptr_t)p % al), (unsigned long long)(length % al));
        return -1;
    }
    struct nvg_nocopy *n = calloc(1, sizeof *n);
    struct nvg_buffer *b = calloc(1, sizeof *b);   /* freed by the device's buffer release (foreign) */
    if (!n || !b) { free(n); free(b); nvg_say(why, why_len, "out of memory"); return VK_ERROR_OUT_OF_HOST_MEMORY; }
    /* B5: with capture replay where a rebuilt device keeps its GPU addresses. A driver that refuses it for host pages
     * is asked once: every import after that one is plain, as all of them were before. */
    pthread_mutex_lock(&a->nmu);
    const int want = d->recover == 1 && d->mem_capture && d->buf_capture && a->nocopy_replay;
    pthread_mutex_unlock(&a->nmu);
    uint32_t type = 0;
    int replayed = 0;
    VkResult r = nocopy_make_any(d, a, p, length, 0, 0, want, &b->buffer, &n->memory, &type, &replayed, why, why_len);
    if (r) { free(n); free(b); return r; }
    if (replayed) {
        n->mem_capture = nocopy_mem_capture(d, n->memory);
        b->capture = nocopy_buf_capture(d, b->buffer);
    }
    if (want && !n->mem_capture && !b->capture) {
        pthread_mutex_lock(&a->nmu);
        if (a->nocopy_replay) {
            a->nocopy_replay = 0;
            fprintf(stderr, "nvg: the driver %s capture replay for an import of host pages: no-copy buffers are imported plain\n",
                    replayed ? "answers no capture address with" : "refused");
        }
        pthread_mutex_unlock(&a->nmu);
    }
    VkBufferDeviceAddressInfo bai = { VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO, NULL, b->buffer };
    b->address = d->vk.GetBufferDeviceAddress(d->dev, &bai);
    b->contents = p;
    b->length = length;
    b->storage = NVG_STORAGE_SHARED;
    b->foreign = NVG_BUF_IMPORT;
    b->al.memory = (uint64_t)n->memory; b->al.offset = 0; b->al.size = length; b->al.memory_type = type;
    if ((r = nvg_dev_buffer_register(d, b))) {   /* on failure it destroyed the VkBuffer and freed b */
        d->vk.FreeMemory(d->dev, n->memory, NULL); free(n);
        nvg_say(why, why_len, "out of resource ids");
        return r;
    }
    n->b = b; n->p = p; n->length = length;
    if (d->recover) n->keep = nocopy_keep(p, length, al);   /* only a device that rebuilds imports twice */
    pthread_mutex_lock(&a->nmu);
    n->next = a->nocopies; n->link = &a->nocopies;
    if (n->next) n->next->link = &n->next;
    a->nocopies = n;
    pthread_mutex_unlock(&a->nmu);
    *out = b; *nc = n;
    atomic_fetch_add(&a->nocopy_live, 1);
    nvg_say(why, why_len, "ok");
    return 0;
}
/* ---- B5: the app's no-copy buffers on a rebuilt device ---------------------------------------------------------------- *
 * The pages are the app's: only their import and the buffer over it belonged to the lost device.
 * detach frees each import (the core destroys the buffers with its own); attach imports the same pages (through the
 * core's own mapping of them, nocopy_keep: the app's address is only where they were) and makes the
 * buffer again, at the same GPU address when both were made with capture replay; finish has the textures package make
 * again the images that were bound to an import (newTextureWithBytesNoCopy, a texture over a no-copy buffer).
 * Without capture replay the buffer answers a new address: nothing the device keeps names the old one (bindings are
 * written per command buffer), so that is only wrong for an address somebody else kept (address_named), which rb_can
 * refuses beforehand. */
static void nocopy_detach(struct nvg_device *d, struct args_dev *a)
{
    pthread_mutex_lock(&a->nmu);
    for (struct nvg_nocopy *n = a->nocopies; n; n = n->next) {
        d->vk.FreeMemory(d->dev, n->memory, NULL);
        n->old = (uint64_t)n->memory; n->memory = VK_NULL_HANDLE;
    }
    pthread_mutex_unlock(&a->nmu);
}
static int nocopy_attach(struct nvg_device *d, struct args_dev *a)
{
    unsigned made = 0, moved = 0, kept = 0;
    int bad = 0;
    char why[200];
    pthread_mutex_lock(&a->nmu);
    for (struct nvg_nocopy *n = a->nocopies; n && !bad; n = n->next) {
        struct nvg_buffer *b = n->b;
        const int want = d->recover == 1 && (n->mem_capture || b->capture);
        uint32_t type = 0;
        int replayed = 0;
        VkBuffer nb; VkDeviceMemory nm;
        /* from the core's own mapping of the pages (nocopy_keep): the app's address may hold something else by now */
        void *from = n->keep ? n->keep : n->p;
        VkResult r = nocopy_make_any(d, a, from, n->length, n->mem_capture, b->capture, want, &nb, &nm, &type, &replayed, why, sizeof why);
        if (r && from != n->p)
            r = nocopy_make_any(d, a, from = n->p, n->length, n->mem_capture, b->capture, want, &nb, &nm, &type, &replayed, why, sizeof why);
        if (r) {
            fprintf(stderr, "nvg: rebuild: a no-copy buffer of %llu bytes was not imported again: %s\n", (unsigned long long)n->length, why);
            bad = 1; break;
        }
        if (from != n->p) kept++;
        VkBufferDeviceAddressInfo bai = { VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO, NULL, nb };
        const VkDeviceAddress at = d->vk.GetBufferDeviceAddress(d->dev, &bai);
        if (at != b->address) {
            moved++;
            if (d->recover == 1 && b->address_named) {
                fprintf(stderr, "nvg: rebuild: a no-copy buffer whose GPU address the app holds moved (0x%llx, was 0x%llx)\n",
                        (unsigned long long)at, (unsigned long long)b->address);
                bad = 1;
            }
        }
        /* what the next rebuild replays: this import's own answers (the same ones when the address was kept) */
        n->mem_capture = replayed ? nocopy_mem_capture(d, nm) : 0;
        b->capture = replayed ? nocopy_buf_capture(d, nb) : 0;
        n->memory = nm;
        b->buffer = nb; b->address = at;
        b->al.memory = (uint64_t)nm; b->al.memory_type = type;
        made++;
    }
    pthread_mutex_unlock(&a->nmu);
    if (made || bad)
        fprintf(stderr, "nvg: rebuild: %u no-copy buffers imported again (%u from the core's own mapping of their pages), %u at a new "
                "GPU address%s\n", made, kept, moved, bad ? " (failed)" : "");
    return bad ? -1 : 0;
}
int nvg_tex_rebind_memory(struct nvg_device *d, uint64_t was, VkDeviceMemory memory) __attribute__((weak));
static int rb_finish(struct nvg_device *d, void *p)
{
    struct args_dev *a = p;
    int bad = 0;
    pthread_mutex_lock(&a->nmu);
    for (struct nvg_nocopy *n = a->nocopies; n && !bad; n = n->next)
        if (n->old && nvg_tex_rebind_memory) { bad = nvg_tex_rebind_memory(d, n->old, n->memory) != 0; n->old = 0; }
    pthread_mutex_unlock(&a->nmu);
    return bad ? -1 : 0;
}

/* ==== reflection ======================================================================================================= */
/* a small JSON reader: objects, arrays, strings, numbers, true/false/null; enough for air2nvvm's reflection */
enum { J_NULL, J_BOOL, J_NUM, J_STR, J_ARR, J_OBJ };
struct jv { int t; double num; char *str; struct jv *kid; char **key; size_t n; };
struct jp { const char *s, *e; int depth; const char *err; };
static void jv_free(struct jv *v)
{
    if (!v) return;
    free(v->str);
    for (size_t i = 0; i < v->n; i++) { jv_free(&v->kid[i]); if (v->key) free(v->key[i]); }
    free(v->kid); free(v->key);
}
static void ws(struct jp *p) { while (p->s < p->e && (*p->s == ' ' || *p->s == '\n' || *p->s == '\r' || *p->s == '\t')) p->s++; }
static int jparse(struct jp *p, struct jv *v);
static char *jstr(struct jp *p)
{
    if (p->s >= p->e || *p->s != '"') { p->err = "expected a string"; return NULL; }
    p->s++;
    size_t cap = 16, n = 0;
    char *o = malloc(cap);
    while (o && p->s < p->e && *p->s != '"') {
        char ch = *p->s++;
        if (ch == '\\') {
            if (p->s >= p->e) break;
            ch = *p->s++;
            if (ch == 'n') ch = '\n'; else if (ch == 't') ch = '\t'; else if (ch == 'r') ch = '\r';
            else if (ch == 'b') ch = '\b'; else if (ch == 'f') ch = '\f';
            else if (ch == 'u') {   /* \uXXXX: kept as '?' (names are ASCII) */
                if (p->e - p->s < 4) break;
                p->s += 4; ch = '?';
            }
        }
        if (n + 2 > cap) { char *q = realloc(o, cap *= 2); if (!q) { free(o); o = NULL; break; } o = q; }
        o[n++] = ch;
    }
    if (!o || p->s >= p->e) { free(o); p->err = o ? "unterminated string" : "out of memory"; return NULL; }
    p->s++;
    o[n] = 0;
    return o;
}
static int jlist(struct jp *p, struct jv *v, int obj)
{
    char close = obj ? '}' : ']';
    p->s++;
    v->t = obj ? J_OBJ : J_ARR;
    size_t cap = 0;
    ws(p);
    if (p->s < p->e && *p->s == close) { p->s++; return 0; }
    for (;;) {
        if (nvg_grow((void **)&v->kid, &cap, v->n + 1, sizeof *v->kid)) { p->err = "out of memory"; return -1; }
        if (obj) {
            size_t kc = cap;   /* keys grow with the kids */
            char **k = realloc(v->key, kc * sizeof *k);
            if (!k) { p->err = "out of memory"; return -1; }
            v->key = k;
            ws(p);
            if (!(v->key[v->n] = jstr(p))) return -1;
            ws(p);
            if (p->s >= p->e || *p->s != ':') { free(v->key[v->n]); p->err = "expected ':'"; return -1; }
            p->s++;
        }
        memset(&v->kid[v->n], 0, sizeof v->kid[0]);
        if (jparse(p, &v->kid[v->n])) { if (obj) free(v->key[v->n]); jv_free(&v->kid[v->n]); return -1; }
        v->n++;
        ws(p);
        if (p->s < p->e && *p->s == ',') { p->s++; continue; }
        if (p->s < p->e && *p->s == close) { p->s++; return 0; }
        p->err = obj ? "expected ',' or '}'" : "expected ',' or ']'";
        return -1;
    }
}
static int jparse(struct jp *p, struct jv *v)
{
    ws(p);
    if (p->s >= p->e) { p->err = "unexpected end"; return -1; }
    if (++p->depth > 32) { p->err = "nested too deep"; return -1; }
    int r = 0;
    char ch = *p->s;
    if (ch == '{' || ch == '[') r = jlist(p, v, ch == '{');
    else if (ch == '"') { v->t = J_STR; r = (v->str = jstr(p)) ? 0 : -1; }
    else if (p->e - p->s >= 4 && !strncmp(p->s, "true", 4)) { v->t = J_BOOL; v->num = 1; p->s += 4; }
    else if (p->e - p->s >= 5 && !strncmp(p->s, "false", 5)) { v->t = J_BOOL; p->s += 5; }
    else if (p->e - p->s >= 4 && !strncmp(p->s, "null", 4)) { v->t = J_NULL; p->s += 4; }
    else if (ch == '-' || (ch >= '0' && ch <= '9')) {
        char buf[48]; size_t n = 0;
        while (p->s < p->e && n < sizeof buf - 1 && strchr("+-0123456789.eE", *p->s)) buf[n++] = *p->s++;
        buf[n] = 0;
        char *end;
        v->t = J_NUM; v->num = strtod(buf, &end);
        if (*end) { p->err = "bad number"; r = -1; }
    } else { p->err = "unexpected character"; r = -1; }
    p->depth--;
    return r;
}
static const struct jv *jget(const struct jv *o, const char *k)
{
    if (!o || o->t != J_OBJ) return NULL;
    for (size_t i = 0; i < o->n; i++) if (!strcmp(o->key[i], k)) return &o->kid[i];
    return NULL;
}
static uint32_t jnum(const struct jv *o, const char *k, uint32_t dflt)
{
    const struct jv *v = jget(o, k);
    if (!v || (v->t != J_NUM && v->t != J_BOOL) || v->num < 0 || v->num > UINT32_MAX) return dflt;
    return (uint32_t)v->num;
}
static int32_t jint(const struct jv *o, const char *k, int32_t dflt)
{
    const struct jv *v = jget(o, k);
    if (!v || v->t != J_NUM || v->num < INT32_MIN || v->num > INT32_MAX) return dflt;
    return (int32_t)v->num;
}
static void jcpy(const struct jv *o, const char *k, char *dst, size_t n)
{
    const struct jv *v = jget(o, k);
    snprintf(dst, n, "%s", v && v->t == J_STR ? v->str : "");
}

int nvg_reflect_arg_pointer(const struct nvg_reflect_arg *a, struct nvg_reflect_pointer *out)
{
    if (!a || !out || a->kind != NVG_ARG_BUFFER) return -1;
    out->element_type = a->data_type ? a->data_type : (a->indirect || a->nmembers) ? (uint32_t)NVG_DT_STRUCT : 0;
    out->data_size = a->data_size; out->alignment = a->alignment; out->access = a->access;
    out->is_argument_buffer = a->indirect != 0;
    return 0;
}
int nvg_reflect_member_pointer(const struct nvg_reflect_member *m, struct nvg_reflect_pointer *out)
{
    if (!m || !out || m->kind != NVG_ARG_BUFFER) return -1;
    /* air.struct_type_info gives the pointee's spelling only: its size and alignment are those of that type, none when
     * it is a struct (reflection does not say whether a pointed struct is itself an argument buffer) */
    uint32_t al = 0;
    out->element_type = m->data_type ? m->data_type : m->nmembers ? (uint32_t)NVG_DT_STRUCT : 0;
    out->data_size = m->data_type ? nvg_args_type_size(m->data_type, &al) : 0;
    out->alignment = al; out->access = m->access; out->is_argument_buffer = 0;
    return 0;
}

uint32_t nvg_reflect_data_type(const char *t)
{
    static const struct { const char *name; uint32_t base; } fam[] = {
        { "float", 3 }, { "half", 16 }, { "int", 29 }, { "uint", 33 }, { "short", 37 }, { "ushort", 41 }, { "char", 45 },
        { "uchar", 49 }, { "bool", 53 }, { "long", 81 }, { "ulong", 85 }, { "bfloat", 121 }
    };
    if (!t) return 0;
    for (unsigned i = 0; i < sizeof fam / sizeof fam[0]; i++) {
        size_t n = strlen(fam[i].name);
        if (strncmp(t, fam[i].name, n)) continue;
        const char *s = t + n;
        if (!*s) return fam[i].base;
        if (s[0] >= '2' && s[0] <= '4' && !s[1]) return fam[i].base + (uint32_t)(s[0] - '1');
        if ((fam[i].base == 3 || fam[i].base == 16) && s[0] >= '2' && s[0] <= '4' && s[1] == 'x' && s[2] >= '2' && s[2] <= '4' && !s[3])
            return (fam[i].base == 3 ? 7 : 20) + (uint32_t)(s[0] - '2') * 3 + (uint32_t)(s[2] - '2');
    }
    return 0;
}
/* C-119: the element of a metal::array of textures ("array<texture2d<half, sample>, 3>" -> "texture2d<half, sample>, 3>") */
static const char *texture_element(const char *t)
{
    if (!t) return t;
    if (!strncmp(t, "metal::", 7)) t += 7;
    if (!strncmp(t, "array<", 6)) { t += 6; while (*t == ' ') t++; if (!strncmp(t, "metal::", 7)) t += 7; }
    return t;
}
uint32_t nvg_reflect_texture_type(const char *t)
{
    t = texture_element(t);
    static const struct { const char *name; uint32_t type; } tt[] = {   /* longest spelling first */
        { "texture2d_ms_array", 8 }, { "texturecube_array", 6 }, { "texture1d_array", 1 }, { "texture2d_array", 3 },
        { "texture2d_ms", 4 }, { "texture_buffer", 9 }, { "texturecube", 5 }, { "texture1d", 0 }, { "texture2d", 2 },
        { "texture3d", 7 }, { "depth2d_ms_array", 8 }, { "depthcube_array", 6 }, { "depth2d_array", 3 }, { "depth2d_ms", 4 },
        { "depthcube", 5 }, { "depth2d", 2 }
    };
    if (!t) return UINT32_MAX;
    for (unsigned i = 0; i < sizeof tt / sizeof tt[0]; i++) {
        size_t n = strlen(tt[i].name);
        if (!strncmp(t, tt[i].name, n) && (t[n] == '<' || !t[n])) return tt[i].type;
    }
    return UINT32_MAX;
}
uint32_t nvg_reflect_texture_data_type(const char *t)
{
    static const struct { const char *name; uint32_t type; } ct[] = {   /* MTLDataType */
        { "float", 3 }, { "half", 16 }, { "uint", 33 }, { "int", 29 }, { "ushort", 41 }, { "short", 37 } };
    t = texture_element(t);
    if (nvg_reflect_texture_type(t) == UINT32_MAX) return 0;
    const char *a = strchr(t, '<');
    if (!a) return 0;
    a++;
    while (*a == ' ') a++;
    for (unsigned i = 0; i < sizeof ct / sizeof ct[0]; i++) {
        size_t n = strlen(ct[i].name);
        if (!strncmp(a, ct[i].name, n) && (a[n] == ',' || a[n] == '>' || a[n] == ' ')) return ct[i].type;
    }
    return 0;
}
uint32_t nvg_reflect_member_array_length(const struct nvg_reflect_member *m, uint32_t *stride)
{   /* C-119: the same reading as the argument encoder's layout (a metal::array of handles: count 1, whole size) */
    if (!m) return 0;
    if (m->array) { if (stride) *stride = m->size; return m->count; }
    int handle = m->kind == NVG_ARG_BUFFER || m->kind == NVG_ARG_TEXTURE || m->kind == NVG_ARG_SAMPLER;
    if (handle && m->size > 8 && m->size % 8 == 0) { if (stride) *stride = 8; return m->size / 8; }
    return 0;
}
int nvg_reflect_texture_is_depth(const char *t) { t = texture_element(t); return t && !strncmp(t, "depth", 5) && nvg_reflect_texture_type(t) != UINT32_MAX; }
static uint32_t kind_of(const char *k)
{
    return !strcmp(k, "buffer") ? NVG_ARG_BUFFER : !strcmp(k, "threadgroup") ? NVG_ARG_THREADGROUP : !strcmp(k, "texture") ? NVG_ARG_TEXTURE
         : !strcmp(k, "sampler") ? NVG_ARG_SAMPLER : NVG_ARG_DATA;
}
static uint32_t access_of(const char *a) { return !strcmp(a, "read_write") ? NVG_BIND_READ_WRITE : !strcmp(a, "write") ? NVG_BIND_WRITE : NVG_BIND_READ; }

static void members_free(struct nvg_reflect_member *m, uint32_t n)
{
    for (uint32_t i = 0; m && i < n; i++) members_free(m[i].members, m[i].nmembers);
    free(m);
}
/* the members of a struct ("argbuf" or "members"), nested structs' too (depth bounded by the JSON parser's) */
static int members_parse(const struct jv *m, struct nvg_reflect_member **out, uint32_t *n)
{
    *out = NULL; *n = 0;
    if (!m || m->t != J_ARR || !m->n) return 0;
    if (!(*out = calloc(m->n, sizeof **out))) return -1;
    for (size_t j = 0; j < m->n; j++) {
        const struct jv *e = &m->kid[j];
        struct nvg_reflect_member *y = &(*out)[(*n)++];
        char k[24], acc[24];
        jcpy(e, "name", y->name, sizeof y->name);
        jcpy(e, "type_name", y->type_name, sizeof y->type_name);
        jcpy(e, "kind", k, sizeof k); jcpy(e, "access", acc, sizeof acc);
        y->kind = k[0] ? kind_of(k) : NVG_ARG_DATA; y->access = access_of(acc);
        y->id = jint(e, "id", -1);
        y->offset = jnum(e, "offset", 0); y->count = jnum(e, "count", 1); y->size = jnum(e, "size", 0);
        y->array = jnum(e, "array", 0);
        y->data_type = nvg_reflect_data_type(y->type_name);
        y->texture_type = nvg_reflect_texture_type(y->type_name);
        if (members_parse(jget(e, "members"), &y->members, &y->nmembers)) return -1;
    }
    return 0;
}

void nvg_reflect_free(struct nvg_reflect *r)
{
    if (!r) return;
    for (uint32_t i = 0; i < r->nargs; i++) members_free(r->args[i].members, r->args[i].nmembers);
    free(r->args);
    memset(r, 0, sizeof *r);
}
int nvg_reflect_parse(const char *json, size_t len, struct nvg_reflect *out, char *why, size_t why_len)
{
    memset(out, 0, sizeof *out);
    struct jp p = { json, json + len, 0, NULL };
    struct jv root = { 0 };
    if (!json || jparse(&p, &root)) { nvg_say(why, why_len, "reflection: %s", p.err ? p.err : "no input"); jv_free(&root); return -1; }
    const struct jv *st = jget(&root, "status");
    if (root.t != J_OBJ || !st || st->t != J_STR || strcmp(st->str, "ok")) {
        nvg_say(why, why_len, "reflection: not an ok reflection object"); jv_free(&root); return -1;
    }
    jcpy(&root, "stage", out->stage, sizeof out->stage);
    const struct jv *ls = jget(&root, "local_size");
    for (unsigned i = 0; ls && ls->t == J_ARR && i < 3 && i < ls->n; i++) out->local[i] = (uint32_t)ls->kid[i].num;
    out->buffer_mask = jnum(&root, "buffer_mask", 0);
    out->shared_bytes = jnum(&root, "shared_bytes", 0);
    out->own_shared_bytes = jnum(&root, "own_shared_bytes", 0);
    out->max_total_threads = jnum(&root, "max_total_threads_per_threadgroup", 0);
    const struct jv *args = jget(&root, "arguments");
    if (args && args->t == J_ARR) {
        out->has_arguments = 1;
        out->args = calloc(args->n ? args->n : 1, sizeof *out->args);
        if (!out->args) { nvg_say(why, why_len, "out of memory"); jv_free(&root); return -1; }
        for (size_t i = 0; i < args->n; i++) {
            const struct jv *a = &args->kid[i];
            struct nvg_reflect_arg *x = &out->args[out->nargs++];
            char k[24], acc[24];
            jcpy(a, "name", x->name, sizeof x->name);
            jcpy(a, "type_name", x->type_name, sizeof x->type_name);
            jcpy(a, "kind", k, sizeof k); jcpy(a, "access", acc, sizeof acc);
            x->kind = kind_of(k); x->access = access_of(acc);
            int32_t idx = jint(a, "index", -1);
            x->index = idx < 0 ? UINT32_MAX : (uint32_t)idx;
            x->count = jnum(a, "count", 1);
            x->address_space = jnum(a, "address_space", 0);
            x->data_size = jnum(a, "data_size", 0); x->alignment = jnum(a, "alignment", 0);
            x->buffer_size = jnum(a, "buffer_size", 0); x->indirect = jnum(a, "indirect", 0);
            x->data_type = nvg_reflect_data_type(x->type_name);
            x->texture_type = nvg_reflect_texture_type(x->type_name);
            const struct jv *m = jget(a, "argbuf");   /* an argument buffer's; a plain buffer's struct is "members" */
            if (members_parse(m && m->t == J_ARR && m->n ? m : jget(a, "members"), &x->members, &x->nmembers)) {
                nvg_say(why, why_len, "out of memory"); jv_free(&root); nvg_reflect_free(out); return -1;
            }
        }
    }
    jv_free(&root);
    nvg_say(why, why_len, "ok");
    return 0;
}

struct nvg_arg_layout *nvg_reflect_arg_layout(const struct nvg_reflect *r, uint32_t buffer_index, char *why, size_t why_len)
{
    if (!r->has_arguments) { nvg_say(why, why_len, "the reflection has no named arguments (air2nvvm before 8677801)"); return NULL; }
    const struct nvg_reflect_arg *x = NULL;
    for (uint32_t i = 0; i < r->nargs && !x; i++)
        if (r->args[i].kind == NVG_ARG_BUFFER && r->args[i].index == buffer_index) x = &r->args[i];
    if (!x) { nvg_say(why, why_len, "the function has no [[buffer(%u)]]", buffer_index); return NULL; }
    if (!x->indirect || !x->nmembers) { nvg_say(why, why_len, "[[buffer(%u)]] (%s) is not an argument buffer", buffer_index, x->name); return NULL; }
    struct nvg_arg_layout *l = calloc(1, sizeof *l + x->nmembers * sizeof l->m[0]);
    if (!l) { nvg_say(why, why_len, "out of memory"); return NULL; }
    uint32_t end = 0, maxa = 1;
    for (uint32_t i = 0; i < x->nmembers; i++) {
        const struct nvg_reflect_member *y = &x->members[i];
        struct nvg_arg_member *m = &l->m[l->count];
        if (y->id < 0) {   /* plain data: written with constantDataAtIndex only when it has an id; it keeps its place */
            uint32_t e = y->offset + y->size * (y->count ? y->count : 1);
            if (e > end) end = e;
            continue;
        }
        uint32_t count = y->count ? y->count : 1, size = y->size;
        if (y->kind == NVG_ARG_BUFFER || y->kind == NVG_ARG_TEXTURE || y->kind == NVG_ARG_SAMPLER) {
            /* handles are 8 bytes; a metal::array of handles has count 1 and the whole array's size */
            if (!y->array && size > 8 && size % 8 == 0) { count = size / 8; size = 8; }
            if (size != 8) {
                free(l); nvg_say(why, why_len, "member %s of [[buffer(%u)]]: a handle of %u bytes", y->name, buffer_index, size); return NULL;
            }
            m->data_type = y->kind == NVG_ARG_BUFFER ? NVG_DT_POINTER : y->kind == NVG_ARG_TEXTURE ? NVG_DT_TEXTURE : NVG_DT_SAMPLER;
            if (maxa < 8) maxa = 8;
        } else m->data_type = y->data_type;
        m->index = (uint32_t)y->id; m->count = count; m->offset = y->offset; m->size = size; m->stride = size;
        uint32_t e = y->offset + size * count;
        if (e > end) end = e;
        l->count++;
    }
    if (x->alignment > maxa) maxa = x->alignment;
    l->alignment = maxa;
    l->length = x->data_size >= end ? x->data_size : (end + maxa - 1) & ~(maxa - 1);   /* sizeof the struct */
    nvg_say(why, why_len, "ok");
    return l;
}
