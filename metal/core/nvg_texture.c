/* SPDX-License-Identifier: Apache-2.0 */
/* nvg-core textures (nvg_texture.h, nvg_texture_ext.h): MTLTexture over the driver's VkImage.
 *
 *  - Formats and refusals come from nvg_texture_fmt (the generated table measured on the RTX 5050 and the F0 rules):
 *    a format or use the driver does not offer is refused with its reason, never emulated. A8Unorm is R8_UNORM read
 *    through a (0, 0, 0, R) swizzle.
 *  - Optimal tiling in device-local memory from the device allocator, for every storage mode: Metal gives a Shared or
 *    Managed texture no CPU address, so replace / read go through a copy on the package's own queue that completes
 *    before they return. Linear textures (over a buffer, over an IOSurface plane) are copied directly when the caller
 *    gave their CPU address.
 *  - Every image is declared to the physical queue's hazard tracker (UNDEFINED at first) and taken out in its deferred
 *    release; the queue finds an image by its rid through this package's map (its own leaf lock: the queue calls it
 *    without d->mu and sometimes with its hazard lock held).
 *  - Views (newTextureViewWithPixelFormat:...) share their root's image, rid and hazard state; the root lives until its
 *    last view is gone. */
#include "nvg_texture_pkg.h"
#include <stdio.h>
#include "../../native/nvg_note.h"   /* SPILLED reaches the unified log too */
#include "nvg_facade_flush.h"
#include <stdlib.h>
#include <string.h>

/* package "argumentos" (nvg_args.h), weak: this package is also built without it */
void nvg_args_attach(struct nvg_device *d) __attribute__((weak));

/* ---- device state ------------------------------------------------------------------------------------------------- */
static int lookup(void *ctx, nvg_rid rid, VkImage *image, VkImageAspectFlags *aspect);

static void *td_make(struct nvg_device *d)
{
    struct tdev *td = calloc(1, sizeof *td);
    if (!td) return NULL;
#define TP(n) (td->vk.n = (PFN_vk##n)d->gdpa(d->dev, "vk" #n))
    TP(CreateImage); TP(DestroyImage); TP(GetImageMemoryRequirements); TP(GetDeviceImageMemoryRequirements); TP(BindImageMemory);
    TP(GetImageSubresourceLayout); TP(CreateImageView); TP(DestroyImageView); TP(CreateSampler); TP(DestroySampler);
    TP(CmdCopyImage); TP(CmdCopyBufferToImage); TP(CmdCopyImageToBuffer); TP(CmdBlitImage);
#undef TP
    for (void **p = (void **)&td->vk; p < (void **)(&td->vk + 1); p++)
        if (!*p) { free(td); return NULL; }
    td->drm_modifier = d->caps.drm_format_modifier && d->gdpa(d->dev, "vkGetImageDrmFormatModifierPropertiesEXT") != NULL;
    td->granularity = d->caps.props.limits.bufferImageGranularity ? d->caps.props.limits.bufferImageGranularity : 1;
    pthread_mutex_init(&td->mu, NULL);
    pthread_mutex_init(&td->xmu, NULL);
    nvg_pq_set_image_lookup(d->pq, lookup, td);
    return td;
}
static void td_destroy(struct nvg_device *d, void *p)
{
    struct tdev *td = p;
    nvg_pq_set_image_lookup(d->pq, NULL, NULL);
    if (td->cq) nvg_cq_destroy(td->cq);
    if (td->stage) nvg_buffer_destroy(d, td->stage);   /* released after this, with the other deferred releases */
    pthread_mutex_destroy(&td->mu);
    pthread_mutex_destroy(&td->xmu);
    free(td->map); free(td->lin);
    free(td);
}
struct tdev *nvg_tex_dev(struct nvg_device *d)
{
    struct tdev *td = nvg_dev_ext(d, NVG_EXT_TEXTURE, td_make, td_destroy);
    /* the argument hook, once (not in td_make: nvg_dev_ext holds d->mu, which nvg_dev_set_args_hook takes) */
    if (td && !atomic_load(&td->hooked) && !atomic_exchange(&td->hooked, 1)) {
        nvg_dev_set_args_hook(d, NVG_EXT_TEXTURE, &nvg_tex_args_hook);
        /* the heap's null descriptors for the bindings nothing is bound to (nvg_device.c args_fill_nulls), when package
         * "argumentos" is linked in */
        if (nvg_args_attach) nvg_args_attach(d);
    }
    return td;
}
int nvg_texture_package_init(struct nvg_device *d) { return nvg_tex_dev(d) ? 0 : -1; }

struct tfeat nvg_tex_features(struct nvg_device *d)
{
    /* nvg_device_create enables each optional feature the driver has and says so in its caps: only those count */
    const struct nvg_device_caps *k = &d->caps;
    struct tfeat f = { k->sampler_anisotropy != 0, k->image_cube_array != 0, k->mirror_clamp_to_edge != 0, k->filter_minmax != 0,
                       k->storage_multisample != 0, k->texture_bc != 0 };
    return f;
}

/* ---- the queue's image map (rid -> VkImage, aspect) ---------------------------------------------------------------- */
#define MAP_TOMB 1ull
static size_t mhash(nvg_rid rid, size_t cap) { return (size_t)((rid * 0x9e3779b97f4a7c15ull) >> 17) & (cap - 1); }
static int map_put(struct tdev *td, nvg_rid rid, VkImage image, VkImageAspectFlags aspect)
{
    if ((td->mused + 1) * 4 > td->mcap * 3) {
        size_t nc = td->mcap ? td->mcap * 2 : 64;
        struct imap_e *n = calloc(nc, sizeof *n);
        if (!n) return -1;
        for (size_t i = 0; i < td->mcap; i++) {
            if (td->map[i].rid <= MAP_TOMB) continue;
            size_t j = mhash(td->map[i].rid, nc);
            while (n[j].rid) j = (j + 1) & (nc - 1);
            n[j] = td->map[i];
        }
        size_t used = 0;
        for (size_t i = 0; i < nc; i++) used += n[i].rid != 0;
        free(td->map); td->map = n; td->mcap = nc; td->mused = used;
    }
    size_t i = mhash(rid, td->mcap);
    while (td->map[i].rid > MAP_TOMB) i = (i + 1) & (td->mcap - 1);
    if (!td->map[i].rid) td->mused++;
    td->map[i] = (struct imap_e){ rid, image, aspect };
    return 0;
}
static struct imap_e *map_find(struct tdev *td, nvg_rid rid)
{
    if (!td->mcap || rid <= MAP_TOMB) return NULL;
    for (size_t i = mhash(rid, td->mcap), k = 0; k < td->mcap; i = (i + 1) & (td->mcap - 1), k++) {
        if (td->map[i].rid == rid) return &td->map[i];
        if (!td->map[i].rid) return NULL;
    }
    return NULL;
}
static int lookup(void *ctx, nvg_rid rid, VkImage *image, VkImageAspectFlags *aspect)
{
    struct tdev *td = ctx;
    pthread_mutex_lock(&td->mu);
    struct imap_e *e = map_find(td, rid);
    if (e) { *image = e->image; *aspect = e->aspect; }
    pthread_mutex_unlock(&td->mu);
    return e ? 0 : -1;
}

/* ---- translation ------------------------------------------------------------------------------------------------- */
enum { FEAT_SAMPLED = 0x1, FEAT_STORAGE = 0x2, FEAT_COLOR = 0x80, FEAT_DS = 0x200 };

static VkImageViewType view_type(uint32_t type)
{
    switch (type) {
    case NVG_TEX_1D: return VK_IMAGE_VIEW_TYPE_1D;
    case NVG_TEX_1D_ARRAY: return VK_IMAGE_VIEW_TYPE_1D_ARRAY;
    case NVG_TEX_2D_ARRAY: case NVG_TEX_2D_MS_ARRAY: return VK_IMAGE_VIEW_TYPE_2D_ARRAY;
    case NVG_TEX_CUBE: return VK_IMAGE_VIEW_TYPE_CUBE;
    case NVG_TEX_CUBE_ARRAY: return VK_IMAGE_VIEW_TYPE_CUBE_ARRAY;
    case NVG_TEX_3D: return VK_IMAGE_VIEW_TYPE_3D;
    default: return VK_IMAGE_VIEW_TYPE_2D;
    }
}
static int is_cube(uint32_t type) { return type == NVG_TEX_CUBE || type == NVG_TEX_CUBE_ARRAY; }
static uint32_t layers_of(const struct nvg_texture_desc *d)
{
    if (d->type == NVG_TEX_3D) return 1;
    return (d->array_length ? d->array_length : 1) * (is_cube(d->type) ? 6u : 1u);
}

/* MTLTextureSwizzle (0 zero, 1 one, 2 red, 3 green, 4 blue, 5 alpha) of the logical texel, over the image's own
 * components: identity, or A8's (0, 0, 0, R) */
static VkComponentSwizzle comp(uint32_t mtl_channel, int a8)
{
    switch (mtl_channel) {
    case 0: return VK_COMPONENT_SWIZZLE_ZERO;
    case 1: return VK_COMPONENT_SWIZZLE_ONE;
    case 2: return a8 ? VK_COMPONENT_SWIZZLE_ZERO : VK_COMPONENT_SWIZZLE_R;
    case 3: return a8 ? VK_COMPONENT_SWIZZLE_ZERO : VK_COMPONENT_SWIZZLE_G;
    case 4: return a8 ? VK_COMPONENT_SWIZZLE_ZERO : VK_COMPONENT_SWIZZLE_B;
    default: return a8 ? VK_COMPONENT_SWIZZLE_R : VK_COMPONENT_SWIZZLE_A;
    }
}
#define SWZ_IDENTITY (2u | 3u << 8 | 4u << 16 | 5u << 24)
static int swizzle_ok(uint32_t s)
{
    if (!s) return 1;
    for (int i = 0; i < 4; i++) if ((s >> (8 * i) & 0xff) > 5) return 0;
    return 1;
}
static VkComponentMapping mapping(uint32_t swizzle, int a8, int *identity)
{
    uint32_t s = swizzle ? swizzle : SWZ_IDENTITY;
    VkComponentMapping m = { comp(s & 0xff, a8), comp(s >> 8 & 0xff, a8), comp(s >> 16 & 0xff, a8), comp(s >> 24 & 0xff, a8) };
    *identity = m.r == VK_COMPONENT_SWIZZLE_R && m.g == VK_COMPONENT_SWIZZLE_G && m.b == VK_COMPONENT_SWIZZLE_B &&
                m.a == VK_COMPONENT_SWIZZLE_A;
    return m;
}
/* the usages a view of this format can have (optimal-tiling features of the table) */
static VkImageUsageFlags fmt_view_usage(const struct nvg_texfmt *f)
{
    VkImageUsageFlags u = 0;
    if (f->features & FEAT_SAMPLED) u |= VK_IMAGE_USAGE_SAMPLED_BIT;
    if (f->features & FEAT_STORAGE) u |= VK_IMAGE_USAGE_STORAGE_BIT;
    if (f->features & FEAT_COLOR) u |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    if (f->features & FEAT_DS) u |= VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
    return u;
}
VkImageAspectFlags nvg_tex_aspect(const struct nvg_texture *t)
{
    const struct nvg_texfmt *f = &tpkg(t)->fmt;
    VkImageAspectFlags a = 0;
    if (f->flags & NVG_TEXFMT_DEPTH) a |= VK_IMAGE_ASPECT_DEPTH_BIT;
    if (f->flags & (NVG_TEXFMT_STENCIL | NVG_TEXFMT_STENCIL_VIEW)) a |= VK_IMAGE_ASPECT_STENCIL_BIT;
    if (f->flags & NVG_TEXFMT_STENCIL_VIEW) a |= VK_IMAGE_ASPECT_DEPTH_BIT;   /* X32_Stencil8 is a view of a D32S8 image */
    return a ? a : VK_IMAGE_ASPECT_COLOR_BIT;
}
/* what a shader samples: depth from a depth format, stencil from Stencil8 and the X*_Stencil8 views */
static VkImageAspectFlags shader_aspect(const struct nvg_texfmt *f)
{
    if (f->flags & NVG_TEXFMT_STENCIL_VIEW) return VK_IMAGE_ASPECT_STENCIL_BIT;
    if (f->flags & NVG_TEXFMT_DEPTH) return VK_IMAGE_ASPECT_DEPTH_BIT;
    if (f->flags & NVG_TEXFMT_STENCIL) return VK_IMAGE_ASPECT_STENCIL_BIT;
    return VK_IMAGE_ASPECT_COLOR_BIT;
}

static VkResult mk_view(struct nvg_device *d, struct tdev *td, VkImage image, VkImageViewType vt, VkFormat format,
                        VkComponentMapping cm, VkImageAspectFlags aspect, uint32_t mip, uint32_t mips, uint32_t layer,
                        uint32_t layers, VkImageUsageFlags usage, VkImageView *out)
{
    VkImageViewUsageCreateInfo uci = { VK_STRUCTURE_TYPE_IMAGE_VIEW_USAGE_CREATE_INFO, NULL, usage };
    VkImageViewCreateInfo vi = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, &uci, 0, image, vt, format, cm,
                                 { aspect, mip, mips, layer, layers } };
    return td->vk.CreateImageView(d->dev, &vi, NULL, out);
}

/* ---- creation ------------------------------------------------------------------------------------------------------ */
struct image_ci {
    VkImageCreateInfo ci;
    VkImageFormatListCreateInfo list;
    VkFormat formats[2];
    VkExternalMemoryImageCreateInfo ext;
    VkImageDrmFormatModifierExplicitCreateInfoEXT drm;
    VkSubresourceLayout plane;
    struct nvg_texfmt fmt;
};

/* Metal's verdict and the VkImageCreateInfo of a descriptor. 0, or -1 with the reason. */
static int build(struct nvg_device *d, struct tdev *td, const struct nvg_texture_desc *desc, uint64_t row_bytes,
                 VkExternalMemoryHandleTypeFlags ht, struct image_ci *o, char *why, size_t n)
{
    memset(o, 0, sizeof *o);
    if (desc->type > NVG_TEX_BUFFER) { nvg_say(why, n, "unknown MTLTextureType %u", desc->type); return -1; }
    if (desc->type == NVG_TEX_BUFFER) {
        nvg_say(why, n, "MTLTextureTypeTextureBuffer: needs texel-buffer usage on buffers and a binding type for texel "
                "buffers in the layout (asked of the integrator); not implemented yet");
        return -1;
    }
    if (nvg_texfmt_get(desc->pixel_format, &o->fmt)) { nvg_say(why, n, "unknown MTLPixelFormat %u", desc->pixel_format); return -1; }
    const struct nvg_texfmt *f = &o->fmt;
    if (desc->storage > 3) { nvg_say(why, n, "unknown MTLStorageMode %u", desc->storage); return -1; }
    const uint32_t app_usage = desc->usage & ~(uint32_t)NVG_TEX_USAGE_LINEAR_BLOCKS;   /* Metal's bits only */
    struct nvg_texfmt_query q = { desc->type, desc->pixel_format, desc->storage, app_usage, desc->width, desc->height,
                                  desc->depth, desc->mip_levels, desc->array_length, desc->sample_count };
    const char *rw = NULL;
    int v = nvg_texfmt_check(&q, &rw);
    if (v != NVG_TEXFMT_OK) {
        nvg_say(why, n, "%s %s: %s", v == NVG_TEXFMT_INVALID ? "invalid" : v == NVG_TEXFMT_PENDING ? "not implemented yet" : "unsupported",
                f->name, rw);
        return -1;
    }
    if (!swizzle_ok(desc->swizzle)) { nvg_say(why, n, "bad swizzle 0x%08x", desc->swizzle); return -1; }
    struct tfeat ft = nvg_tex_features(d);
    if (desc->type == NVG_TEX_CUBE_ARRAY && !ft.cube_array) {
        nvg_say(why, n, "cube array textures need the imageCubeArray feature, which the device was not created with");
        return -1;
    }
    if ((f->flags & NVG_TEXFMT_COMPRESSED) && !ft.bc) {
        nvg_say(why, n, "%s: BC textures need textureCompressionBC, which the device was not created with", f->name);
        return -1;
    }
    const VkPhysicalDeviceLimits *lim = &d->caps.props.limits;
    if (is_cube(desc->type) && desc->array_length > UINT32_MAX / 6u) {
        nvg_say(why, n, "cube face count overflows Vulkan array layers"); return -1;
    }
    uint32_t layers = layers_of(desc);
    uint32_t maxdim = desc->type == NVG_TEX_3D ? lim->maxImageDimension3D
                    : (desc->type == NVG_TEX_1D || desc->type == NVG_TEX_1D_ARRAY) ? lim->maxImageDimension1D
                    : is_cube(desc->type) ? lim->maxImageDimensionCube : lim->maxImageDimension2D;
    if (desc->width > maxdim || desc->height > maxdim || (desc->type == NVG_TEX_3D && desc->depth > maxdim) ||
        layers > lim->maxImageArrayLayers) {
        nvg_say(why, n, "%ux%ux%u x %u layers is past the device's limits (%u, %u layers)", desc->width, desc->height,
                desc->depth, layers, maxdim, lim->maxImageArrayLayers);
        return -1;
    }
    uint32_t mu = app_usage ? app_usage : (NVG_TEX_USAGE_READ | NVG_TEX_USAGE_WRITE | NVG_TEX_USAGE_RENDER_TARGET);
    VkImageUsageFlags u = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    if ((mu & NVG_TEX_USAGE_READ) && (f->features & FEAT_SAMPLED)) u |= VK_IMAGE_USAGE_SAMPLED_BIT;
    if ((mu & (NVG_TEX_USAGE_WRITE | NVG_TEX_USAGE_ATOMIC)) && (f->features & FEAT_STORAGE)) u |= VK_IMAGE_USAGE_STORAGE_BIT;
    if (mu & NVG_TEX_USAGE_RENDER_TARGET) {
        if ((f->flags & (NVG_TEXFMT_DEPTH | NVG_TEXFMT_STENCIL)) && (f->features & FEAT_DS)) u |= VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
        else if (f->features & FEAT_COLOR) u |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    }
    uint32_t samples = desc->sample_count ? desc->sample_count : 1;
    if (samples > 1 && (u & VK_IMAGE_USAGE_STORAGE_BIT)) {
        if (!ft.storage_ms) { nvg_say(why, n, "multisample shader-write textures need shaderStorageImageMultisample, which the device was not created with"); return -1; }
    }
    VkImageCreateFlags flags = 0;
    if (is_cube(desc->type)) flags |= VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT;
    if (desc->type == NVG_TEX_2D_ARRAY && desc->width == desc->height && layers >= 6) flags |= VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT;
    if (desc->type == NVG_TEX_3D && (u & VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT)) flags |= VK_IMAGE_CREATE_2D_ARRAY_COMPATIBLE_BIT;
    const void *next = NULL;
    if (mu & NVG_TEX_USAGE_PIXEL_FORMAT_VIEW) {
        flags |= VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT;   /* any format of the same size: Metal's rule for views */
    } else if (f->srgb_pair) {
        struct nvg_texfmt pf;
        if (!nvg_texfmt_get(f->srgb_pair, &pf) && pf.vk) {   /* sRGB <-> linear views need no usage flag in Metal */
            flags |= VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT;
            o->formats[0] = (VkFormat)f->vk; o->formats[1] = (VkFormat)pf.vk;
            o->list = (VkImageFormatListCreateInfo){ VK_STRUCTURE_TYPE_IMAGE_FORMAT_LIST_CREATE_INFO, next, 2, o->formats };
            next = &o->list;
        }
    }
    VkImageTiling tiling = VK_IMAGE_TILING_OPTIMAL;
    if (row_bytes) {
        int blocks = (f->flags & NVG_TEXFMT_COMPRESSED) && (desc->usage & (uint32_t)NVG_TEX_USAGE_LINEAR_BLOCKS);
        if (desc->type != NVG_TEX_2D || desc->mip_levels > 1 || samples > 1 || (f->flags & (NVG_TEXFMT_DEPTH | NVG_TEXFMT_STENCIL)) ||
            ((f->flags & NVG_TEXFMT_COMPRESSED) && !blocks)) {
            nvg_say(why, n, "a linear texture is 2D, one mip level, one sample and an uncompressed color format");
            return -1;
        }
        uint64_t row = (uint64_t)((desc->width + f->block_w - 1) / f->block_w) * f->bytes_per_block;
        if (row_bytes % f->bytes_per_block || row_bytes < row) {
            nvg_say(why, n, "bytesPerRow %llu for a row of %llu bytes (%u texels, %ux%u blocks of %u bytes)", (unsigned long long)row_bytes,
                    (unsigned long long)row, desc->width, f->block_w, f->block_h, f->bytes_per_block);
            return -1;
        }
        if (blocks) {   /* what the driver does with a LINEAR image of a compressed format (the table has optimal only) */
            PFN_vkGetPhysicalDeviceFormatProperties fpp =
                (PFN_vkGetPhysicalDeviceFormatProperties)nvg_dev_iproc(d, "vkGetPhysicalDeviceFormatProperties");
            VkFormatProperties fp = { 0, 0, 0 };
            if (fpp) fpp(nvg_device_physical(d), (VkFormat)f->vk, &fp);
            if (!(fp.linearTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT) ||
                !(fp.linearTilingFeatures & VK_FORMAT_FEATURE_TRANSFER_SRC_BIT)) {
                nvg_say(why, n, "the driver cannot sample a linear %s image (linearTilingFeatures 0x%x)", f->name, fp.linearTilingFeatures);
                return -1;
            }
            if (u & ~(VkImageUsageFlags)(VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT)) {
                nvg_say(why, n, "a linear %s texture is only read (no render target or shader write)", f->name);
                return -1;
            }
            if (!(fp.linearTilingFeatures & VK_FORMAT_FEATURE_TRANSFER_DST_BIT)) u &= ~(VkImageUsageFlags)VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        }
        tiling = VK_IMAGE_TILING_LINEAR;
        if (td->drm_modifier) {
            o->plane = (VkSubresourceLayout){ 0, 0, row_bytes, 0, 0 };
            o->drm = (VkImageDrmFormatModifierExplicitCreateInfoEXT){
                VK_STRUCTURE_TYPE_IMAGE_DRM_FORMAT_MODIFIER_EXPLICIT_CREATE_INFO_EXT, next, 0 /* DRM_FORMAT_MOD_LINEAR */, 1, &o->plane };
            next = &o->drm;
            tiling = VK_IMAGE_TILING_DRM_FORMAT_MODIFIER_EXT;
        }
    }
    if (ht) {
        o->ext = (VkExternalMemoryImageCreateInfo){ VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO, next, ht };
        next = &o->ext;
    }
    VkImageType it = desc->type == NVG_TEX_3D ? VK_IMAGE_TYPE_3D
                   : (desc->type == NVG_TEX_1D || desc->type == NVG_TEX_1D_ARRAY) ? VK_IMAGE_TYPE_1D : VK_IMAGE_TYPE_2D;
    o->ci = (VkImageCreateInfo){ VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, next, flags, it, (VkFormat)f->vk,
                                 { desc->width, it == VK_IMAGE_TYPE_1D ? 1 : desc->height, it == VK_IMAGE_TYPE_3D ? desc->depth : 1 },
                                 desc->mip_levels ? desc->mip_levels : 1, layers, (VkSampleCountFlagBits)samples, tiling, u,
                                 VK_SHARING_MODE_EXCLUSIVE, 0, NULL, VK_IMAGE_LAYOUT_UNDEFINED };
    return 0;
}

/* the texture's shader views (main with the swizzle, storage without) */
static VkResult make_views(struct nvg_device *d, struct tdev *td, struct nvg_texture *t, VkImage image, uint32_t type,
                           uint32_t mip, uint32_t mips, uint32_t layer, uint32_t layers, uint32_t swizzle)
{
    struct tpkg *p = tpkg(t);
    int a8 = (p->fmt.flags & NVG_TEXFMT_A8) != 0, identity = 1;
    VkComponentMapping cm = mapping(swizzle, a8, &identity);
    VkImageUsageFlags allowed = p->usage & fmt_view_usage(&p->fmt) & (VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT);
    VkImageUsageFlags main_usage = identity ? allowed : (allowed & ~(VkImageUsageFlags)VK_IMAGE_USAGE_STORAGE_BIT);
    VkImageAspectFlags as = shader_aspect(&p->fmt);
    VkResult r;
    if (main_usage && (r = mk_view(d, td, image, view_type(type), (VkFormat)p->fmt.vk, cm, as, mip, mips, layer, layers,
                                   main_usage, &t->view)))
        return r;
    if (allowed & VK_IMAGE_USAGE_STORAGE_BIT) {
        if (identity) p->storage = t->view;
        else {
            VkComponentMapping id = { 0, 0, 0, 0 };
            if ((r = mk_view(d, td, image, view_type(type), (VkFormat)p->fmt.vk, id, as, mip, mips, layer, layers,
                             VK_IMAGE_USAGE_STORAGE_BIT, &p->storage)))
                return r;
            p->storage_own = 1;
        }
    }
    return VK_SUCCESS;
}

/* registers the image: rid, the queue's map, the hazard tracker (UNDEFINED) */
static int register_image(struct nvg_device *d, struct tdev *td, struct nvg_texture *t)
{
    pthread_mutex_lock(&d->mu);
    t->rid = nvg_rid_alloc(d->rids, t);
    pthread_mutex_unlock(&d->mu);
    if (!t->rid) return -1;
    pthread_mutex_lock(&td->mu);
    int e = map_put(td, t->rid, t->image, nvg_tex_aspect(t));
    pthread_mutex_unlock(&td->mu);
    if (!e) {
        struct nvg_hz *h = nvg_pq_hazards_lock(d->pq);
        e = nvg_hz_add_image(h, t->rid, t->mips, t->layers, NVG_LAYOUT_UNDEFINED);
        nvg_pq_hazards_unlock(d->pq);
        if (e) {
            pthread_mutex_lock(&td->mu);
            struct imap_e *m = map_find(td, t->rid);
            if (m) m->rid = MAP_TOMB;
            pthread_mutex_unlock(&td->mu);
        }
    }
    if (e) {
        pthread_mutex_lock(&d->mu); nvg_rid_free(d->rids, t->rid, 0); pthread_mutex_unlock(&d->mu);
        t->rid = 0;
        return -1;
    }
    return 0;
}

struct tex_all { struct nvg_texture t; struct tpkg p; };

static void heap_index(struct nvg_device *d, struct nvg_texture *t)
{
#ifdef NVG_TEX_HAVE_ARGS
    struct tpkg *p = tpkg(t);
    char w[160];
    VkImageView sv = (p->usage & VK_IMAGE_USAGE_SAMPLED_BIT) ? t->view : VK_NULL_HANDLE;
    if (sv || p->storage) p->heap_index = nvg_args_heap_texture(d, sv, p->storage, w, sizeof w);
#else
    (void)d; (void)t;
#endif
}

static void release_now(struct nvg_device *d, void *arg);

int nvg_tex_new(struct nvg_device *d, const struct nvg_texture_desc *desc, int own, VkDeviceMemory memory, uint64_t offset,
                uint64_t limit, uint64_t row_bytes, VkExternalMemoryHandleTypeFlags ht, struct nvg_texture **out, char *why, size_t n)
{
    *out = NULL;
    nvg_say(why, n, "ok");
    struct tdev *td = nvg_tex_dev(d);
    if (!td) { nvg_say(why, n, "the driver lacks an image entry point, or no memory"); return VK_ERROR_INITIALIZATION_FAILED; }
    struct image_ci ic;
    if (build(d, td, desc, row_bytes, ht, &ic, why, n)) return -1;
    struct tex_all *a = calloc(1, sizeof *a);
    if (!a) { nvg_say(why, n, "out of memory"); return VK_ERROR_OUT_OF_HOST_MEMORY; }
    struct nvg_texture *t = &a->t;
    struct tpkg *p = &a->p;
    t->package = p;
    t->desc = *desc;
    if (!t->desc.mip_levels) t->desc.mip_levels = 1;
    if (!t->desc.array_length) t->desc.array_length = 1;
    if (!t->desc.sample_count) t->desc.sample_count = 1;
    if (!t->desc.depth) t->desc.depth = 1;
    t->format = ic.ci.format;
    t->mips = ic.ci.mipLevels;
    t->layers = ic.ci.arrayLayers;
    t->owns_memory = own;
    p->fmt = ic.fmt;
    p->usage = ic.ci.usage;
    p->root = t;
    p->linear = row_bytes != 0;
    atomic_init(&p->refs, 1);
    t->aspect = nvg_tex_aspect(t);
    VkResult r = td->vk.CreateImage(d->dev, &ic.ci, NULL, &t->image);
    if (r) { nvg_say(why, n, "vkCreateImage (%s %ux%ux%u): %d", ic.fmt.name, desc->width, desc->height, desc->depth, r); free(a); return r; }
    VkMemoryRequirements mr;
    td->vk.GetImageMemoryRequirements(d->dev, t->image, &mr);
    if (own) {
        int type = nvg_dev_pick_type(d, mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT);
        if (type < 0) type = nvg_dev_pick_type(d, mr.memoryTypeBits, 0, 0, 0);
        uint64_t g = td->granularity, align = mr.alignment > g ? mr.alignment : g;
        uint64_t size = (mr.size + g - 1) / g * g;
        /* the soft VRAM gate: the card is near full, so the image goes to system memory now, before the driver refuses
         * it and the frame that wanted it fails */
        const int gated = type >= 0 && nvg_dev_vram_gate(d, (uint32_t)type, size);
        r = type < 0 ? VK_ERROR_OUT_OF_DEVICE_MEMORY : gated ? VK_ERROR_OUT_OF_DEVICE_MEMORY : nvg_dev_alloc_memory(d, (uint32_t)type, size, align, &t->al, NULL);
        if (r && type >= 0 && nvg_dev_type_device_local(d, (uint32_t)type)) {
            /* as the fork does when VRAM is full: the image goes to system memory (slower, still correct) and the
             * window keeps compositing instead of the texture failing. Collect+retry already ran in the allocator. */
            int sys = nvg_dev_pick_type(d, mr.memoryTypeBits, 0, 0, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
            if (sys >= 0 && !nvg_dev_type_device_local(d, (uint32_t)sys) &&
                !(r = nvg_dev_alloc_memory(d, (uint32_t)sys, size, align, &t->al, NULL))) {
                fprintf(stderr, "nvg: image %ux%u %s SPILLED to system memory (%llu bytes): %s\n",
                        desc->width, desc->height, ic.fmt.name, (unsigned long long)size,
                        gated ? "soft VRAM gate" : "VRAM refused it");
                type = sys;
            }
            /* the gate is a guess, not a refusal: system memory failing too, the card is asked after all */
            if (r && gated) r = nvg_dev_alloc_memory(d, (uint32_t)type, size, align, &t->al, NULL);
        }
        if (r) {
            char held[256];
            nvg_dev_mem_note(d, held, sizeof held);
            /* K1 24H241 (16:03): a 66 MB texture refused with no refusal of the facade: its last calls go to the log */
            nvg_facade_flush("image memory refused");
            nvg_say(why, n, "image memory (%llu bytes, type %d): %d; device %s", (unsigned long long)size, type, type < 0 ? -1 : r, held);
            td->vk.DestroyImage(d->dev, t->image, NULL); free(a);
            return type < 0 ? VK_ERROR_OUT_OF_DEVICE_MEMORY : r;
        }
        memory = (VkDeviceMemory)t->al.memory; offset = t->al.offset;
        p->bytes = size;
    } else {
        if (!memory || (mr.alignment && offset % mr.alignment) || (limit && mr.size > limit)) {
            nvg_say(why, n, "the memory given does not fit the image (offset %llu, alignment %llu, %llu bytes needed, %llu there)",
                    (unsigned long long)offset, (unsigned long long)mr.alignment, (unsigned long long)mr.size, (unsigned long long)limit);
            td->vk.DestroyImage(d->dev, t->image, NULL); free(a);
            return -1;
        }
        p->bytes = mr.size;
    }
    if ((r = td->vk.BindImageMemory(d->dev, t->image, memory, offset))) {
        nvg_say(why, n, "vkBindImageMemory: %d", r);
        goto fail;
    }
    if (p->linear) {
        VkImageSubresource sr = { td->drm_modifier ? VK_IMAGE_ASPECT_MEMORY_PLANE_0_BIT_EXT : VK_IMAGE_ASPECT_COLOR_BIT, 0, 0 };
        VkSubresourceLayout lay;
        td->vk.GetImageSubresourceLayout(d->dev, t->image, &sr, &lay);
        if (lay.rowPitch != row_bytes || lay.offset) {
            nvg_say(why, n, "the driver lays this linear image out with rows of %llu bytes at offset %llu, not %llu at 0 "
                    "(VK_EXT_image_drm_format_modifier would let the pitch be given)", (unsigned long long)lay.rowPitch,
                    (unsigned long long)lay.offset, (unsigned long long)row_bytes);
            r = -1;
            goto fail;
        }
        p->row_pitch = lay.rowPitch; p->array_pitch = lay.arrayPitch; p->depth_pitch = lay.depthPitch;
    }
    if ((r = make_views(d, td, t, t->image, desc->type, 0, t->mips, 0, t->layers, desc->swizzle))) {
        nvg_say(why, n, "vkCreateImageView: %d", r);
        goto fail;
    }
    if (register_image(d, td, t)) { nvg_say(why, n, "no resource id or hazard slot left"); r = VK_ERROR_OUT_OF_HOST_MEMORY; goto fail; }
    heap_index(d, t);
    *out = t;
    return 0;
fail:
    release_now(d, t);
    return r ? r : -1;
}

int nvg_texture_create(struct nvg_device *d, const struct nvg_texture_desc *desc, struct nvg_texture **out, char *why, size_t why_len)
{
    if (desc->storage == NVG_STORAGE_PRIVATE + 1) {   /* MTLStorageModeMemoryless */
        nvg_say(why, why_len, "MTLStorageModeMemoryless: needs tile memory, which this GPU does not have");
        *out = NULL;
        return -1;
    }
    return nvg_tex_new(d, desc, 1, VK_NULL_HANDLE, 0, 0, 0, 0, out, why, why_len);
}
int nvg_texture_create_on_memory_ex(struct nvg_device *d, const struct nvg_texture_desc *desc, VkDeviceMemory memory,
                                    uint64_t offset, uint64_t row_bytes, VkExternalMemoryHandleTypeFlags handle_types,
                                    struct nvg_texture **out, char *why, size_t why_len)
{
    return nvg_tex_new(d, desc, 0, memory, offset, 0, row_bytes, handle_types, out, why, why_len);
}
int nvg_texture_create_on_memory(struct nvg_device *d, const struct nvg_texture_desc *desc, VkDeviceMemory memory,
                                 uint64_t offset, uint64_t row_bytes, struct nvg_texture **out, char *why, size_t why_len)
{
    return nvg_tex_new(d, desc, 0, memory, offset, 0, row_bytes, 0, out, why, why_len);
}
int nvg_texture_create_on_buffer(struct nvg_device *d, const struct nvg_texture_desc *desc, const struct nvg_buffer *b,
                                 uint64_t offset, uint64_t bytes_per_row, struct nvg_texture **out, char *why, size_t why_len)
{
    return nvg_texture_create_on_buffer_ex(d, desc, b, offset, bytes_per_row, 0, out, why, why_len);
}
int nvg_texture_create_on_buffer_ex(struct nvg_device *d, const struct nvg_texture_desc *desc, const struct nvg_buffer *b,
                                    uint64_t offset, uint64_t bytes_per_row, VkExternalMemoryHandleTypeFlags handle_types,
                                    struct nvg_texture **out, char *why, size_t why_len)
{
    *out = NULL;
    if (!b || offset > b->length) { nvg_say(why, why_len, "offset %llu past the buffer", (unsigned long long)offset); return -1; }
    if (!bytes_per_row) { nvg_say(why, why_len, "bytesPerRow 0"); return -1; }
    struct nvg_texfmt f;
    if (nvg_texfmt_get(desc->pixel_format, &f) || !f.block_w || !f.block_h) {
        nvg_say(why, why_len, "unknown MTLPixelFormat %u", desc->pixel_format); return -1;
    }
    uint64_t rows = (desc->height + f.block_h - 1) / f.block_h, row = (uint64_t)((desc->width + f.block_w - 1) / f.block_w) * f.bytes_per_block;
    uint64_t need = bytes_per_row * (rows ? rows - 1 : 0) + row;
    if (need > b->length - offset) {
        nvg_say(why, why_len, "the texture's rows run past the buffer (%llu bytes needed from offset %llu, %llu there)",
                (unsigned long long)need, (unsigned long long)offset, (unsigned long long)(b->length - offset));
        return -1;
    }
    int r = nvg_tex_new(d, desc, 0, (VkDeviceMemory)b->al.memory, b->al.offset + offset, b->length - offset, bytes_per_row,
                        handle_types, out, why, why_len);
    if (!r && b->contents) nvg_texture_set_cpu(*out, (uint8_t *)b->contents + offset);
    return r;
}
void nvg_texture_set_cpu(struct nvg_texture *t, void *base) { if (t && tpkg(t)->linear) tpkg(t)->cpu = base; }
void nvg_tex_on_release(struct nvg_texture *t, void (*fn)(struct nvg_device *, void *), void *arg)
{
    tpkg(t)->on_release = fn; tpkg(t)->on_release_arg = arg;
}

/* ---- views -------------------------------------------------------------------------------------------------------- */
static int view_type_ok(uint32_t parent, uint32_t view)
{
    switch (parent) {
    case NVG_TEX_1D: case NVG_TEX_1D_ARRAY: return view == NVG_TEX_1D || view == NVG_TEX_1D_ARRAY;
    case NVG_TEX_2D: return view == NVG_TEX_2D || view == NVG_TEX_2D_ARRAY;
    case NVG_TEX_2D_ARRAY: case NVG_TEX_CUBE: case NVG_TEX_CUBE_ARRAY:
        return view == NVG_TEX_2D || view == NVG_TEX_2D_ARRAY || view == NVG_TEX_CUBE || view == NVG_TEX_CUBE_ARRAY;
    case NVG_TEX_2D_MS: case NVG_TEX_2D_MS_ARRAY: return view == NVG_TEX_2D_MS || view == NVG_TEX_2D_MS_ARRAY;
    case NVG_TEX_3D: return view == NVG_TEX_3D;
    default: return 0;
    }
}

int nvg_texture_create_view(struct nvg_device *d, struct nvg_texture *parent, uint32_t pixel_format, uint32_t type,
                            uint32_t base_mip, uint32_t mips, uint32_t base_layer, uint32_t layers, uint32_t swizzle,
                            struct nvg_texture **out, char *why, size_t n)
{
    *out = NULL;
    struct tdev *td = nvg_tex_dev(d);
    if (!td) { nvg_say(why, n, "no memory"); return VK_ERROR_OUT_OF_HOST_MEMORY; }
    struct tpkg *pp = tpkg(parent);
    struct nvg_texture *root = pp->root;
    struct nvg_texfmt f;
    if (nvg_texfmt_get(pixel_format, &f) || !f.vk) { nvg_say(why, n, "pixel format %u has no image on this device", pixel_format); return -1; }
    if (!view_type_ok(parent->desc.type, type)) { nvg_say(why, n, "a view of type %u from a texture of type %u", type, parent->desc.type); return -1; }
    if (!mips || !layers || base_mip >= parent->mips || mips > parent->mips - base_mip || base_layer >= parent->layers ||
        layers > parent->layers - base_layer) {
        nvg_say(why, n, "levels %u+%u, slices %u+%u outside the texture (%u, %u)", base_mip, mips, base_layer, layers, parent->mips, parent->layers);
        return -1;
    }
    if ((type == NVG_TEX_2D || type == NVG_TEX_1D || type == NVG_TEX_2D_MS) && layers != 1) { nvg_say(why, n, "a non-array view has one slice"); return -1; }
    if (is_cube(type) && (layers % 6 || (type == NVG_TEX_CUBE && layers != 6))) { nvg_say(why, n, "a cube view takes 6 slices per cube"); return -1; }
    if (is_cube(type) && !is_cube(parent->desc.type) && !(root->desc.type == NVG_TEX_2D_ARRAY && root->desc.width == root->desc.height && root->layers >= 6)) {
        nvg_say(why, n, "a cube view needs a square array texture of 6 or more slices"); return -1;
    }
    if (type == NVG_TEX_CUBE_ARRAY && !nvg_tex_features(d).cube_array) { nvg_say(why, n, "cube array views need imageCubeArray, which the device was not created with"); return -1; }
    if (!swizzle_ok(swizzle)) { nvg_say(why, n, "bad swizzle 0x%08x", swizzle); return -1; }
    const struct nvg_texfmt *rf = &tpkg(root)->fmt;
    if (f.vk != rf->vk && f.mtl != rf->srgb_pair) {
        if (!(root->desc.usage & NVG_TEX_USAGE_PIXEL_FORMAT_VIEW) && root->desc.usage) {
            nvg_say(why, n, "a view in %s of a %s texture needs MTLTextureUsagePixelFormatView", f.name, rf->name); return -1;
        }
        if (f.bytes_per_block != rf->bytes_per_block || f.block_w != rf->block_w || f.block_h != rf->block_h ||
            (f.flags & (NVG_TEXFMT_DEPTH | NVG_TEXFMT_STENCIL)) != (rf->flags & (NVG_TEXFMT_DEPTH | NVG_TEXFMT_STENCIL))) {
            nvg_say(why, n, "%s and %s are not the same size of texel", f.name, rf->name); return -1;
        }
    }
    if ((f.flags & NVG_TEXFMT_STENCIL_VIEW) && !(rf->flags & NVG_TEXFMT_STENCIL)) { nvg_say(why, n, "a stencil view of a texture without stencil"); return -1; }
    struct tex_all *a = calloc(1, sizeof *a);
    if (!a) { nvg_say(why, n, "out of memory"); return VK_ERROR_OUT_OF_HOST_MEMORY; }
    struct nvg_texture *t = &a->t;
    struct tpkg *p = &a->p;
    t->package = p;
    t->desc = parent->desc;
    t->desc.pixel_format = pixel_format; t->desc.type = type; t->desc.swizzle = swizzle;
    t->desc.mip_levels = mips;
    t->desc.width = nvg_tex_dim(parent->desc.width, base_mip);
    t->desc.height = nvg_tex_dim(parent->desc.height, base_mip);
    t->desc.depth = type == NVG_TEX_3D ? nvg_tex_dim(parent->desc.depth, base_mip) : 1;
    t->desc.array_length = is_cube(type) ? layers / 6 : layers;
    t->rid = root->rid;
    t->image = root->image;
    t->format = (VkFormat)f.vk;
    t->mips = mips; t->layers = layers;
    t->owns_memory = 0;
    t->parent = root;
    p->fmt = f;
    if (f.flags & NVG_TEXFMT_STENCIL_VIEW) p->fmt.flags |= NVG_TEXFMT_STENCIL;
    p->usage = tpkg(root)->usage;
    p->root = root;
    p->base_mip = pp->base_mip + base_mip;
    p->base_layer = pp->base_layer + base_layer;
    p->linear = tpkg(root)->linear;
    p->cpu = NULL;
    atomic_init(&p->refs, 1);
    t->aspect = nvg_tex_aspect(t);
    atomic_fetch_add(&tpkg(root)->refs, 1);
    VkResult r = make_views(d, td, t, root->image, type, p->base_mip, mips, root->desc.type == NVG_TEX_3D ? 0 : p->base_layer,
                            root->desc.type == NVG_TEX_3D ? 1 : layers, swizzle);
    if (r) { nvg_say(why, n, "vkCreateImageView: %d", r); release_now(d, t); return r; }
    heap_index(d, t);
    *out = t;
    return 0;
}

VkImageView nvg_texture_attachment_view(struct nvg_device *d, struct nvg_texture *t, uint32_t mip, uint32_t base_layer, uint32_t layers)
{
    struct tdev *td = nvg_tex_dev(d);
    struct tpkg *p = tpkg(t);
    struct nvg_texture *root = p->root;
    if (!td || !layers || mip >= t->mips) return VK_NULL_HANDLE;
    int is3d = root->desc.type == NVG_TEX_3D;
    uint32_t ll = is3d ? nvg_tex_dim(root->desc.depth, p->base_mip + mip) : t->layers;
    if (base_layer >= ll || layers > ll - base_layer) return VK_NULL_HANDLE;
    VkImageUsageFlags u = p->usage & fmt_view_usage(&p->fmt) &
                          (VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT);
    if (!u) return VK_NULL_HANDLE;
    pthread_mutex_lock(&td->mu);
    for (size_t i = 0; i < p->natt; i++)
        if (p->att[i].mip == mip && p->att[i].layer == base_layer && p->att[i].layers == layers) {
            VkImageView v = p->att[i].view;
            pthread_mutex_unlock(&td->mu);
            return v;
        }
    pthread_mutex_unlock(&td->mu);
    VkComponentMapping id = { 0, 0, 0, 0 };
    VkImageAspectFlags as = nvg_tex_aspect(t);
    if (p->fmt.flags & NVG_TEXFMT_STENCIL_VIEW) as = VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT;
    VkImageView v;
    if (mk_view(d, td, root->image, layers == 1 ? VK_IMAGE_VIEW_TYPE_2D : VK_IMAGE_VIEW_TYPE_2D_ARRAY, t->format, id, as,
                p->base_mip + mip, 1, is3d ? base_layer : p->base_layer + base_layer, layers, u, &v))
        return VK_NULL_HANDLE;
    pthread_mutex_lock(&td->mu);
    for (size_t i = 0; i < p->natt; i++)   /* another thread made the same one meanwhile */
        if (p->att[i].mip == mip && p->att[i].layer == base_layer && p->att[i].layers == layers) {
            VkImageView w = p->att[i].view;
            pthread_mutex_unlock(&td->mu);
            td->vk.DestroyImageView(d->dev, v, NULL);
            return w;
        }
    if (nvg_grow((void **)&p->att, &p->capatt, p->natt + 1, sizeof *p->att)) {
        pthread_mutex_unlock(&td->mu);
        td->vk.DestroyImageView(d->dev, v, NULL);
        return VK_NULL_HANDLE;
    }
    p->att[p->natt++] = (struct att){ mip, base_layer, layers, v };
    pthread_mutex_unlock(&td->mu);
    return v;
}

/* ---- release ------------------------------------------------------------------------------------------------------ */
static void unref(struct nvg_device *d, struct nvg_texture *t);

/* everything the texture holds, now (the GPU is done with it, or it never reached the GPU) */
static void release_now(struct nvg_device *d, void *arg)
{
    struct nvg_texture *t = arg;
    struct tpkg *p = tpkg(t);
    struct tdev *td = nvg_tex_dev(d);
#ifdef NVG_TEX_HAVE_ARGS
    if (p->heap_index) nvg_args_heap_release(d, NVG_ARGS_HEAP_TEXTURE, p->heap_index);
#endif
    for (size_t i = 0; i < p->natt; i++) td->vk.DestroyImageView(d->dev, p->att[i].view, NULL);
    free(p->att);
    if (p->storage_own) td->vk.DestroyImageView(d->dev, p->storage, NULL);
    if (t->view) td->vk.DestroyImageView(d->dev, t->view, NULL);
    if (p->root == t) {
        if (t->rid) {
            struct nvg_hz *h = nvg_pq_hazards_lock(d->pq);
            nvg_hz_remove(h, t->rid);
            nvg_pq_hazards_unlock(d->pq);
            pthread_mutex_lock(&td->mu);
            struct imap_e *m = map_find(td, t->rid);
            if (m) m->rid = MAP_TOMB;
            pthread_mutex_unlock(&td->mu);
            pthread_mutex_lock(&d->mu); nvg_rid_free(d->rids, t->rid, 0); pthread_mutex_unlock(&d->mu);
        }
        if (t->image) td->vk.DestroyImage(d->dev, t->image, NULL);
        if (t->owns_memory && t->al.memory) nvg_dev_free_memory(d, &t->al);
        if (p->on_release) p->on_release(d, p->on_release_arg);
        free(t);   /* struct tex_all starts with the texture */
    } else {
        struct nvg_texture *root = p->root;
        free(t);
        unref(d, root);
    }
}
static void unref(struct nvg_device *d, struct nvg_texture *t)
{
    if (atomic_fetch_sub(&tpkg(t)->refs, 1) != 1) return;
    if (nvg_dev_defer_fn(d, release_now, t)) {   /* no memory to wait: wait for the GPU instead */
        d->vk.DeviceWaitIdle(d->dev);
        release_now(d, t);
    }
}
void nvg_texture_destroy(struct nvg_device *d, struct nvg_texture *t)
{
    if (t) unref(d, t);
}

/* ---- queries ------------------------------------------------------------------------------------------------------ */
struct nvg_hz_use nvg_texture_use(const struct nvg_texture *t, uint32_t base_mip, uint32_t mips, uint32_t base_layer,
                                  uint32_t layers, uint64_t stages, uint64_t access, uint32_t layout)
{
    const struct tpkg *p = tpkg(t);
    int is3d = p->root->desc.type == NVG_TEX_3D;
    struct nvg_hz_use u = { t->rid, p->base_mip + base_mip, mips, is3d ? 0 : p->base_layer + base_layer, is3d ? 1 : layers,
                            stages, access, layout };
    return u;
}
VkImageView nvg_texture_sampled_view(const struct nvg_texture *t)
{
    return (tpkg(t)->usage & VK_IMAGE_USAGE_SAMPLED_BIT) ? t->view : VK_NULL_HANDLE;
}
VkImageView nvg_texture_storage_view(const struct nvg_texture *t) { return tpkg(t)->storage; }
uint32_t nvg_texture_heap_index(const struct nvg_texture *t) { return tpkg(t)->heap_index; }
void nvg_texture_base(const struct nvg_texture *t, uint32_t *base_mip, uint32_t *base_layer)
{
    *base_mip = tpkg(t)->base_mip; *base_layer = tpkg(t)->base_layer;
}
uint64_t nvg_texture_allocated_size(const struct nvg_texture *t) { return tpkg(tpkg(t)->root)->bytes; }

int nvg_texture_requirements(struct nvg_device *d, const struct nvg_texture_desc *desc, uint64_t *size, uint64_t *align,
                             char *why, size_t n)
{
    struct tdev *td = nvg_tex_dev(d);
    if (!td) { nvg_say(why, n, "no memory"); return -1; }
    struct image_ci ic;
    if (build(d, td, desc, 0, 0, &ic, why, n)) return -1;
    VkDeviceImageMemoryRequirements q = { VK_STRUCTURE_TYPE_DEVICE_IMAGE_MEMORY_REQUIREMENTS, NULL, &ic.ci, 0 };
    VkMemoryRequirements2 r = { VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2, NULL, { 0, 0, 0 } };
    td->vk.GetDeviceImageMemoryRequirements(d->dev, &q, &r);
    uint64_t g = td->granularity;
    *align = r.memoryRequirements.alignment > g ? r.memoryRequirements.alignment : g;
    *size = (r.memoryRequirements.size + g - 1) / g * g;
    return 0;
}

uint64_t nvg_texture_linear_alignment(struct nvg_device *d, uint32_t pixel_format)
{
    struct tdev *td = nvg_tex_dev(d);
    struct nvg_texfmt f;
    if (!td || nvg_texfmt_get(pixel_format, &f) || !f.vk || (f.flags & (NVG_TEXFMT_DEPTH | NVG_TEXFMT_STENCIL | NVG_TEXFMT_COMPRESSED)))
        return 0;
    pthread_mutex_lock(&td->mu);
    for (size_t i = 0; i < td->nlin; i++)
        if (td->lin[i].mtl == pixel_format) { uint64_t a = td->lin[i].align; pthread_mutex_unlock(&td->mu); return a; }
    pthread_mutex_unlock(&td->mu);
    /* measured: a linear image one texel wide; its row pitch is the driver's pitch alignment for the format */
    VkImageCreateInfo ci = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, NULL, 0, VK_IMAGE_TYPE_2D, (VkFormat)f.vk, { 1, 2, 1 }, 1, 1,
                             VK_SAMPLE_COUNT_1_BIT, VK_IMAGE_TILING_LINEAR,
                             VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                             VK_SHARING_MODE_EXCLUSIVE, 0, NULL, VK_IMAGE_LAYOUT_UNDEFINED };
    VkImage img;
    if (td->vk.CreateImage(d->dev, &ci, NULL, &img)) return 0;
    VkImageSubresource sr = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0 };
    VkSubresourceLayout lay;
    td->vk.GetImageSubresourceLayout(d->dev, img, &sr, &lay);
    td->vk.DestroyImage(d->dev, img, NULL);
    uint64_t a = lay.rowPitch ? lay.rowPitch : f.bytes_per_block;
    pthread_mutex_lock(&td->mu);
    if (!nvg_grow((void **)&td->lin, &td->caplin, td->nlin + 1, sizeof *td->lin)) td->lin[td->nlin++] = (struct linal){ pixel_format, a };
    pthread_mutex_unlock(&td->mu);
    return a;
}

/* What an import of external memory needs for this linear texture, measured on the very image nvg_tex_new would create
 * (same flags, usage, format list, tiling and external handle types): the driver's verdict on importing it, the
 * allocation size, the memory types and the row pitch. A pitch other than row_bytes is refused here, before any memory
 * is imported (presentation: an import larger than what NVGA granted would map past the plane). 0, or -1 (why). */
int nvg_texture_import_requirements(struct nvg_device *d, const struct nvg_texture_desc *desc, uint64_t row_bytes,
                                    VkExternalMemoryHandleTypeFlags ht, uint64_t *size, uint32_t *type_bits,
                                    uint64_t *row_pitch, char *why, size_t n)
{
    struct tdev *td = nvg_tex_dev(d);
    if (!td) { nvg_say(why, n, "the driver lacks an image entry point, or no memory"); return -1; }
    if (!row_bytes) { nvg_say(why, n, "an imported texture is linear: bytesPerRow 0"); return -1; }
    struct image_ci ic;
    if (build(d, td, desc, row_bytes, ht, &ic, why, n)) return -1;
    PFN_vkGetPhysicalDeviceImageFormatProperties2 ifp =
        (PFN_vkGetPhysicalDeviceImageFormatProperties2)nvg_dev_iproc(d, "vkGetPhysicalDeviceImageFormatProperties2");
    if (ifp && ht) {
        VkPhysicalDeviceImageDrmFormatModifierInfoEXT mi = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_IMAGE_DRM_FORMAT_MODIFIER_INFO_EXT,
                                                             NULL, 0 /* DRM_FORMAT_MOD_LINEAR */, VK_SHARING_MODE_EXCLUSIVE, 0, NULL };
        VkPhysicalDeviceExternalImageFormatInfo ei = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_IMAGE_FORMAT_INFO, NULL,
                                                       (VkExternalMemoryHandleTypeFlagBits)ht };
        VkImageFormatListCreateInfo list = ic.list;
        const void *next = &ei;
        if (ic.ci.flags & VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT && list.viewFormatCount) { list.pNext = next; next = &list; }
        if (ic.ci.tiling == VK_IMAGE_TILING_DRM_FORMAT_MODIFIER_EXT) { mi.pNext = next; next = &mi; }
        VkPhysicalDeviceImageFormatInfo2 fi = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_IMAGE_FORMAT_INFO_2, next, ic.ci.format,
                                                ic.ci.imageType, ic.ci.tiling, ic.ci.usage, ic.ci.flags };
        VkExternalImageFormatProperties ep;
        VkImageFormatProperties2 fp;
        memset(&ep, 0, sizeof ep); memset(&fp, 0, sizeof fp);
        ep.sType = VK_STRUCTURE_TYPE_EXTERNAL_IMAGE_FORMAT_PROPERTIES;
        fp.sType = VK_STRUCTURE_TYPE_IMAGE_FORMAT_PROPERTIES_2; fp.pNext = &ep;
        VkResult r = ifp(nvg_device_physical(d), &fi, &fp);
        if (r) { nvg_say(why, n, "the driver has no linear %s image with this use for imported memory (%d)", ic.fmt.name, r); return -1; }
        if (!(ep.externalMemoryProperties.externalMemoryFeatures & VK_EXTERNAL_MEMORY_FEATURE_IMPORTABLE_BIT)) {
            nvg_say(why, n, "the driver cannot import a linear %s image", ic.fmt.name); return -1;
        }
        if (desc->width > fp.imageFormatProperties.maxExtent.width || desc->height > fp.imageFormatProperties.maxExtent.height) {
            nvg_say(why, n, "linear %s images go up to %ux%u", ic.fmt.name, fp.imageFormatProperties.maxExtent.width,
                    fp.imageFormatProperties.maxExtent.height);
            return -1;
        }
    }
    VkImage img;
    VkResult r = td->vk.CreateImage(d->dev, &ic.ci, NULL, &img);
    if (r) { nvg_say(why, n, "vkCreateImage (linear %s %ux%u): %d", ic.fmt.name, desc->width, desc->height, r); return -1; }
    VkMemoryRequirements mr;
    td->vk.GetImageMemoryRequirements(d->dev, img, &mr);
    VkImageSubresource sr = { td->drm_modifier ? VK_IMAGE_ASPECT_MEMORY_PLANE_0_BIT_EXT : VK_IMAGE_ASPECT_COLOR_BIT, 0, 0 };
    VkSubresourceLayout lay;
    td->vk.GetImageSubresourceLayout(d->dev, img, &sr, &lay);
    td->vk.DestroyImage(d->dev, img, NULL);
    *size = mr.size; *type_bits = mr.memoryTypeBits; *row_pitch = lay.rowPitch;
    if (lay.rowPitch != row_bytes || lay.offset) {
        nvg_say(why, n, "the driver lays a linear %s %ux%u out with rows of %llu bytes at offset %llu, not the %llu bytes a row "
                "the memory has (alloc %llu)", ic.fmt.name, desc->width, desc->height, (unsigned long long)lay.rowPitch,
                (unsigned long long)lay.offset, (unsigned long long)row_bytes, (unsigned long long)mr.size);
        return -1;
    }
    if (!mr.size || !mr.memoryTypeBits) { nvg_say(why, n, "the driver gave no memory requirements for a linear %s", ic.fmt.name); return -1; }
    return 0;
}

int nvg_texture_drm_modifier(struct nvg_device *d)
{
    struct tdev *td = nvg_tex_dev(d);
    return td ? td->drm_modifier : -1;
}

/* ---- CPU access ---------------------------------------------------------------------------------------------------- */
/* the bytes of a region in the texture's format: rows of blocks, block rows, depth */
static int region_ok(const struct nvg_texture *t, uint32_t mip, uint32_t slice, const uint32_t o[3], const uint32_t s[3],
                     char *why, size_t n)
{
    const struct nvg_texfmt *f = &tpkg(t)->fmt;
    if (mip >= t->mips) { nvg_say(why, n, "mipmap level %u of %u", mip, t->mips); return -1; }
    uint32_t sl = t->desc.type == NVG_TEX_3D ? 1 : t->layers;
    if (slice >= sl) { nvg_say(why, n, "slice %u of %u", slice, sl); return -1; }
    uint32_t w = nvg_tex_dim(t->desc.width, mip), h = nvg_tex_dim(t->desc.height, mip);
    uint32_t dd = t->desc.type == NVG_TEX_3D ? nvg_tex_dim(t->desc.depth, mip) : 1;
    if (!s[0] || !s[1] || !s[2] || o[0] > w || s[0] > w - o[0] || o[1] > h || s[1] > h - o[1] || o[2] > dd || s[2] > dd - o[2]) {
        nvg_say(why, n, "region (%u,%u,%u)+(%u,%u,%u) outside level %u (%ux%ux%u)", o[0], o[1], o[2], s[0], s[1], s[2], mip, w, h, dd);
        return -1;
    }
    if (f->block_w > 1 && (o[0] % f->block_w || o[1] % f->block_h || ((o[0] + s[0]) % f->block_w && o[0] + s[0] != w) ||
                           ((o[1] + s[1]) % f->block_h && o[1] + s[1] != h))) {
        nvg_say(why, n, "a region of a block-compressed texture must be whole blocks (or reach the level's edge)");
        return -1;
    }
    return 0;
}

/* the GPU copy between a tightly packed staging buffer and the texture, on the package's own queue; waits */
static int via_gpu(struct nvg_device *d, struct nvg_texture *t, uint32_t mip, uint32_t slice, const uint32_t o[3],
                   const uint32_t s[3], int upload, struct nvg_buffer *st, uint64_t bpr, uint64_t bpi, char *why, size_t n)
{
    struct tdev *td = nvg_tex_dev(d);   /* the caller holds td->xmu */
    VkResult vr = VK_SUCCESS;
    if (!td->cq) td->cq = nvg_cq_create(d->pq, 4, &vr);
    struct nvg_cq *cq = td->cq;
    if (!cq) { nvg_say(why, n, "queue for the copy: %d", vr); return vr ? vr : -1; }
    struct nvg_cmd *c = nvg_cmd_create(d, cq);
    if (!c) { nvg_say(why, n, "command buffer for the copy"); return VK_ERROR_OUT_OF_HOST_MEMORY; }
    if (upload) nvg_blit_buffer_to_texture(c, st, 0, bpr, bpi, s, t, slice, mip, o);
    else nvg_blit_texture_to_buffer(c, t, slice, mip, o, s, st, 0, bpr, bpi);
    if (nvg_cmd_error(c)) {
        nvg_say(why, n, "%s", nvg_cmd_error_text(c));
        int e = nvg_cmd_error(c);
        nvg_cmd_release(c);
        return e;
    }
    struct nvg_cb *cb = nvg_cmd_cb(c);
    nvg_cb_retain(cb);
    /* Private texture-transfer submissions still need IOSurface grant/hold/dirty hooks. */
    int r = nvg_cmd_commit_hooks(c);
    if (!r) r = nvg_cb_commit(cb);
    nvg_cmd_release(c);
    if (!r) nvg_cb_wait_completed(cb);
    enum nvg_cb_status stt = nvg_cb_status(cb);
    VkResult e = nvg_cb_error(cb);
    nvg_cb_release(cb);
    if (r || stt != NVG_CB_COMPLETED) { nvg_say(why, n, "the copy did not complete (%d)", e); return e ? e : -1; }
    return 0;
}

static int cpu_access(struct nvg_device *d, struct nvg_texture *t, uint32_t mip, uint32_t slice, const uint32_t o[3],
                      const uint32_t s[3], void *bytes, uint64_t bpr, uint64_t bpi, int upload, char *why, size_t n)
{
    nvg_say(why, n, "ok");
    struct tpkg *p = tpkg(t);
    const struct nvg_texfmt *f = &p->fmt;
    if (t->desc.storage == NVG_STORAGE_PRIVATE) {
        nvg_say(why, n, "%s on a Private texture: Metal allows it only on Shared and Managed ones", upload ? "replaceRegion" : "getBytes");
        return -1;
    }
    if (t->desc.sample_count > 1) { nvg_say(why, n, "a multisample texture has no CPU access"); return -1; }
    if ((f->flags & NVG_TEXFMT_DEPTH) && (f->flags & NVG_TEXFMT_STENCIL)) {
        nvg_say(why, n, "a combined depth-stencil texture has no CPU access (copy each aspect with a blit)"); return -1;
    }
    if (region_ok(t, mip, slice, o, s, why, n)) return -1;
    uint64_t row = (uint64_t)((s[0] + f->block_w - 1) / f->block_w) * f->bytes_per_block;
    uint64_t rows = (s[1] + f->block_h - 1) / f->block_h;
    if (bpr < row) { nvg_say(why, n, "bytesPerRow %llu is less than a row (%llu)", (unsigned long long)bpr, (unsigned long long)row); return -1; }
    if (!bytes || !row || !rows || bpr > UINT64_MAX / rows ||
        bpr * rows > SIZE_MAX ||
        (s[2] > 1 && (bpi < bpr * rows || bpi > (SIZE_MAX - bpr * rows) / (s[2] - 1u)))) {
        nvg_say(why, n, "CPU texture copy layout is invalid or exceeds addressable memory"); return -1;
    }
    uint8_t *app = bytes;
    if (p->linear && p->cpu && mip == 0 && slice == 0) {   /* direct: the texture's own memory */
        uint8_t *base = (uint8_t *)p->cpu + (uint64_t)(o[1] / f->block_h) * p->row_pitch + (uint64_t)(o[0] / f->block_w) * f->bytes_per_block;
        for (uint64_t y = 0; y < rows; y++) {
            if (upload) memcpy(base + y * p->row_pitch, app + y * bpr, row);
            else memcpy(app + y * bpr, base + y * p->row_pitch, row);
        }
        return 0;
    }
    /* through the package's staging buffer (one resource id, so the queue's hazards order the copies that reuse it) */
    if (row * rows > SIZE_MAX / s[2]) {
        nvg_say(why, n, "staging size overflow"); return -1;
    }
    uint64_t total = row * rows * s[2];
    struct tdev *td = nvg_tex_dev(d);
    if (!td) { nvg_say(why, n, "texture device unavailable"); return -1; }
    pthread_mutex_lock(&td->xmu);
    if (!td->stage || td->stage->length < total) {
        uint64_t want = 1u << 20;
        while (want < total && want <= UINT64_MAX / 2) want <<= 1;
        if (want < total) want = total;
        if (td->stage) nvg_buffer_destroy(d, td->stage);
        td->stage = NULL;
        int r = nvg_buffer_create(d, want, NVG_STORAGE_SHARED, &td->stage);
        if (r) {
            pthread_mutex_unlock(&td->xmu);
            nvg_say(why, n, "staging buffer of %llu bytes: %d", (unsigned long long)want, r);
            return r;
        }
    }
    struct nvg_buffer *st = td->stage;
    uint8_t *sp = st->contents;
    int packed = bpr == row && (s[2] == 1 || bpi == row * rows);   /* the app's rows are the staging layout: one copy */
    if (upload) {
        if (packed) memcpy(sp, app, total);
        else
            for (uint32_t z = 0; z < s[2]; z++)
                for (uint64_t y = 0; y < rows; y++) memcpy(sp + (z * rows + y) * row, app + z * bpi + y * bpr, row);
    }
    int r = via_gpu(d, t, mip, slice, o, s, upload, st, row, row * rows, why, n);
    if (!r && !upload) {
        if (packed) memcpy(app, sp, total);
        else
            for (uint32_t z = 0; z < s[2]; z++)
                for (uint64_t y = 0; y < rows; y++) memcpy(app + z * bpi + y * bpr, sp + (z * rows + y) * row, row);
    }
    pthread_mutex_unlock(&td->xmu);
    return r;
}

int nvg_texture_replace(struct nvg_device *d, struct nvg_texture *t, uint32_t mip, uint32_t slice, const uint32_t origin[3],
                        const uint32_t size[3], const void *bytes, uint64_t bytes_per_row, uint64_t bytes_per_image,
                        char *why, size_t why_len)
{
    return cpu_access(d, t, mip, slice, origin, size, (void *)(uintptr_t)bytes, bytes_per_row, bytes_per_image, 1, why, why_len);
}
int nvg_texture_read(struct nvg_device *d, struct nvg_texture *t, uint32_t mip, uint32_t slice, const uint32_t origin[3],
                     const uint32_t size[3], void *bytes, uint64_t bytes_per_row, uint64_t bytes_per_image, char *why, size_t why_len)
{
    return cpu_access(d, t, mip, slice, origin, size, bytes, bytes_per_row, bytes_per_image, 0, why, why_len);
}
