/* SPDX-License-Identifier: GPL-3.0-only */
/* Host tests of presentation, before the textures package is merged: the two texture functions nvg_present.c calls,
 * made with Vulkan directly behind the same signatures (nvg_texture.h, nvg_texture_ext.h). test_pkg_present.sh links
 * this file only when metal/core/nvg_texture.c is absent; once it exists, the real ones are tested instead. It keeps
 * the rules presentation relies on: a LINEAR image whose rows are exactly row_bytes apart (refused otherwise, never
 * guessed), external memory declared on the image, the memory not owned, every image declared to the queue's hazard
 * tracker and removed by a deferred release. */
#include "nvg_present.h"
#include "nvg_device_internal.h"
#include <stdlib.h>
#include <string.h>

int nvg_present_format(uint32_t mtl, uint32_t *vk, uint32_t *bytes, uint32_t *block_w, uint32_t *block_h, const char **name);

/* rid -> image for the queue's barriers (its own lock: the lookup runs under the hazard lock, which comes after d->mu) */
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static struct { nvg_rid rid; VkImage image; } live[64];
static int lookup(void *ctx, nvg_rid rid, VkImage *image, VkImageAspectFlags *aspect)
{
    (void)ctx;
    int rc = -1;
    pthread_mutex_lock(&mu);
    for (int i = 0; i < 64; i++) if (live[i].rid == rid) { *image = live[i].image; *aspect = VK_IMAGE_ASPECT_COLOR_BIT; rc = 0; break; }
    pthread_mutex_unlock(&mu);
    return rc;
}

int nvg_texture_create_on_memory_ex(struct nvg_device *d, const struct nvg_texture_desc *desc, VkDeviceMemory memory,
                                    uint64_t offset, uint64_t row_bytes, VkExternalMemoryHandleTypeFlags handle_types,
                                    struct nvg_texture **out, char *why, size_t why_len)
{
    uint32_t vk = 0, bytes = 0, bw = 0, bh = 0; const char *name = NULL;
    *out = NULL;
    if (nvg_present_format(desc->pixel_format, &vk, &bytes, &bw, &bh, &name) || !vk) { nvg_say(why, why_len, "format"); return -1; }
    VkExternalMemoryImageCreateInfo em = { VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO, NULL, handle_types };
    VkImageUsageFlags usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    if (desc->usage & NVG_TEX_USAGE_READ) usage |= VK_IMAGE_USAGE_SAMPLED_BIT;
    if (desc->usage & NVG_TEX_USAGE_WRITE) usage |= VK_IMAGE_USAGE_STORAGE_BIT;
    if (desc->usage & NVG_TEX_USAGE_RENDER_TARGET) usage |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    VkImageCreateInfo ci = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, handle_types ? &em : NULL, 0, VK_IMAGE_TYPE_2D, (VkFormat)vk,
                             { desc->width, desc->height, 1 }, 1, 1, VK_SAMPLE_COUNT_1_BIT,
                             row_bytes ? VK_IMAGE_TILING_LINEAR : VK_IMAGE_TILING_OPTIMAL, usage, VK_SHARING_MODE_EXCLUSIVE, 0,
                             NULL, VK_IMAGE_LAYOUT_UNDEFINED };
    PFN_vkCreateImage create = (PFN_vkCreateImage)nvg_dev_proc(d, "vkCreateImage");
    PFN_vkDestroyImage destroy = (PFN_vkDestroyImage)nvg_dev_proc(d, "vkDestroyImage");
    PFN_vkBindImageMemory bind = (PFN_vkBindImageMemory)nvg_dev_proc(d, "vkBindImageMemory");
    PFN_vkGetImageSubresourceLayout layout = (PFN_vkGetImageSubresourceLayout)nvg_dev_proc(d, "vkGetImageSubresourceLayout");
    VkImage image = VK_NULL_HANDLE;
    VkResult r = create(d->dev, &ci, NULL, &image);
    if (r) { nvg_say(why, why_len, "vkCreateImage %d", r); return r; }
    if (row_bytes) {
        VkImageSubresource sr = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0 };
        VkSubresourceLayout sl;
        layout(d->dev, image, &sr, &sl);
        if (sl.rowPitch != row_bytes) {
            destroy(d->dev, image, NULL);
            nvg_say(why, why_len, "the driver places LINEAR %s rows %llu bytes apart, not %llu", name,
                    (unsigned long long)sl.rowPitch, (unsigned long long)row_bytes);
            return -1;
        }
    }
    if ((r = bind(d->dev, image, memory, offset))) { destroy(d->dev, image, NULL); nvg_say(why, why_len, "bind %d", r); return r; }
    struct nvg_texture *t = calloc(1, sizeof *t);
    if (!t) { destroy(d->dev, image, NULL); return VK_ERROR_OUT_OF_HOST_MEMORY; }
    t->desc = *desc; t->image = image; t->format = (VkFormat)vk; t->aspect = VK_IMAGE_ASPECT_COLOR_BIT; t->mips = 1; t->layers = 1;
    pthread_mutex_lock(&d->mu);
    t->rid = nvg_rid_alloc(d->rids, t);
    pthread_mutex_unlock(&d->mu);
    pthread_mutex_lock(&mu);
    for (int i = 0; i < 64; i++) if (!live[i].rid) { live[i].rid = t->rid; live[i].image = image; break; }
    pthread_mutex_unlock(&mu);
    nvg_pq_set_image_lookup(nvg_device_queue(d), lookup, NULL);
    struct nvg_hz *h = nvg_pq_hazards_lock(nvg_device_queue(d));
    nvg_hz_add_image(h, t->rid, 1, 1, NVG_LAYOUT_UNDEFINED);
    nvg_pq_hazards_unlock(nvg_device_queue(d));
    *out = t;
    return 0;
}

static void release(struct nvg_device *d, void *arg)
{
    struct nvg_texture *t = arg;
    PFN_vkDestroyImage destroy = (PFN_vkDestroyImage)nvg_dev_proc(d, "vkDestroyImage");
    destroy(d->dev, t->image, NULL);
    struct nvg_hz *h = nvg_pq_hazards_lock(nvg_device_queue(d));
    nvg_hz_remove(h, t->rid);
    nvg_pq_hazards_unlock(nvg_device_queue(d));
    pthread_mutex_lock(&mu);
    for (int i = 0; i < 64; i++) if (live[i].rid == t->rid) live[i].rid = 0;
    pthread_mutex_unlock(&mu);
    free(t);
}

void nvg_texture_destroy(struct nvg_device *d, struct nvg_texture *t)
{
    if (!t) return;
    pthread_mutex_lock(&d->mu);
    nvg_rid_free(d->rids, t->rid, nvg_pq_submitted(nvg_device_queue(d)));
    pthread_mutex_unlock(&d->mu);
    if (nvg_dev_defer_fn(d, release, t)) { d->vk.DeviceWaitIdle(d->dev); release(d, t); }
}
