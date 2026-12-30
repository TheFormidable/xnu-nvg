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

#include "nvg_args_heap.inc"
#include "nvg_args_comandos.inc"
#include "nvg_args_sincopia.inc"
