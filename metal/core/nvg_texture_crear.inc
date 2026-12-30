/* nvg_texture_crear.inc: trozo de nvg_texture.c, que lo incluye; no se compila solo. */
/* ---- device state ------------------------------------------------------------------------------------------------- */
static int lookup(void *ctx, nvg_rid rid, VkImage *image, VkImageAspectFlags *aspect);

static int tvk_load(struct nvg_device *d, struct tdev *td)
{
#define TP(n) (td->vk.n = (PFN_vk##n)d->gdpa(d->dev, "vk" #n))
    TP(CreateImage); TP(DestroyImage); TP(GetImageMemoryRequirements); TP(GetDeviceImageMemoryRequirements); TP(BindImageMemory);
    TP(GetImageSubresourceLayout); TP(CreateImageView); TP(DestroyImageView); TP(CreateSampler); TP(DestroySampler);
    TP(CmdCopyImage); TP(CmdCopyBufferToImage); TP(CmdCopyImageToBuffer); TP(CmdBlitImage);
    TP(CreateBufferView); TP(DestroyBufferView);
#undef TP
    for (void **p = (void **)&td->vk; p < (void **)(&td->vk + 1); p++)
        if (!*p) return -1;
    return 0;
}
static void *td_make(struct nvg_device *d)
{
    struct tdev *td = calloc(1, sizeof *td);
    if (!td) return NULL;
    if (tvk_load(d, td)) { free(td); return NULL; }
    td->drm_modifier = d->caps.drm_format_modifier && d->gdpa(d->dev, "vkGetImageDrmFormatModifierPropertiesEXT") != NULL;
    td->granularity = d->caps.props.limits.bufferImageGranularity ? d->caps.props.limits.bufferImageGranularity : 1;
    pthread_mutex_init(&td->mu, NULL);
    pthread_mutex_init(&td->xmu, NULL);

    nvg_pq_set_image_lookup(d->pq, lookup, td);

    return td;
}
static uint64_t rc_give_back(struct nvg_device *d, struct tdev *td);
static void td_destroy(struct nvg_device *d, void *p)
{
    struct tdev *td = p;
    rc_give_back(d, td);
    nvg_pq_set_image_lookup(d->pq, NULL, NULL);
    if (td->cq) nvg_cq_destroy(td->cq);

    if (td->stage) nvg_buffer_destroy(d, td->stage);   /* released after this, with the other deferred releases */
    for (unsigned k = 0; k < 4; k++) {   /* M28: the slots' last copies first, then the slots */
        if (td->aring_cb[k]) { nvg_cb_wait_completed(td->aring_cb[k]); nvg_cb_release(td->aring_cb[k]); }
        if (td->aring[k]) nvg_buffer_destroy(d, td->aring[k]);
    }
    pthread_mutex_destroy(&td->mu);
    pthread_mutex_destroy(&td->xmu);


    free(td->map); free(td->lin);
    free(td);
}
static int tex_can(struct nvg_device *d, void *p, char *why, size_t n);
static void tex_detach(struct nvg_device *d, void *p);
static int tex_attach(struct nvg_device *d, void *p);
static int tex_finish(struct nvg_device *d, void *p);
static void tex_idle(struct nvg_device *d, void *p);
struct tdev *nvg_tex_dev(struct nvg_device *d)
{
    struct tdev *td = nvg_dev_ext(d, NVG_EXT_TEXTURE, td_make, td_destroy);
    /* the argument hook, once (not in td_make: nvg_dev_ext holds d->mu, which nvg_dev_set_args_hook takes) */
    if (td && !atomic_load(&td->hooked) && !atomic_exchange(&td->hooked, 1)) {
        nvg_dev_set_args_hook(d, NVG_EXT_TEXTURE, &nvg_tex_args_hook);
        nvg_dev_ext_rebuild(d, NVG_EXT_TEXTURE, tex_can, tex_detach, tex_attach);
        nvg_dev_ext_rebuild_finish(d, NVG_EXT_TEXTURE, tex_finish);
        nvg_dev_ext_idle(d, NVG_EXT_TEXTURE, tex_idle);   /* parked images age out even when the app stops submitting */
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
static int map_put(struct tdev *td, nvg_rid rid, VkImage image, VkImageAspectFlags aspect, struct nvg_texture *tex)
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
    td->map[i] = (struct imap_e){ rid, image, aspect, tex };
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

/* the same texel in the other channel order (RGBA8 <-> BGRA8, their sRGB forms, RGB10A2 <-> BGR10A2), or 0: views
 * between them need no MTLTextureUsagePixelFormatView, as screen capture and sharing take a BGRA8 surface as RGBA8 (C-135) */
static uint32_t order_twin(uint32_t mtl)
{
    switch (mtl) {
    case 70: return 80; case 80: return 70;    /* RGBA8Unorm <-> BGRA8Unorm */
    case 71: return 81; case 81: return 71;    /* their sRGB forms */
    case 90: return 94; case 94: return 90;    /* RGB10A2Unorm <-> BGR10A2Unorm */
    default: return 0;
    }
}

/* ---- creation ------------------------------------------------------------------------------------------------------ */
struct image_ci {
    VkImageCreateInfo ci;
    VkImageFormatListCreateInfo list;
    VkFormat formats[4];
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
        nvg_say(why, n, "MTLTextureTypeTextureBuffer is a view of a buffer: newTextureWithDescriptor:offset:bytesPerRow: "
                "(a device with VK_EXT_mutable_descriptor_type and without NVG_TEXEL_BUFFER=0 takes the mutable layout)");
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
    /* framebuffer fetch without copies reads the colour attachment itself through a texture view (nvg_render.c fetch_prepare):
     * every colour target can be sampled then, which Metal does not ask of the app (a framebufferOnly drawable has fetch too) */
    if ((u & VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT) && (f->features & FEAT_SAMPLED) && nvg_device_caps(d)->fetch_local)
        u |= VK_IMAGE_USAGE_SAMPLED_BIT;
    uint32_t samples = desc->sample_count ? desc->sample_count : 1;
    if (samples > 1 && (u & VK_IMAGE_USAGE_STORAGE_BIT)) {
        if (!ft.storage_ms) { nvg_say(why, n, "multisample shader-write textures need shaderStorageImageMultisample, which the device was not created with"); return -1; }
    }
    VkImageCreateFlags flags = 0;
    if (is_cube(desc->type)) flags |= VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT;
    if (desc->type == NVG_TEX_2D_ARRAY && desc->width == desc->height && layers >= 6) flags |= VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT;
    if (desc->type == NVG_TEX_3D && (u & VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT)) flags |= VK_IMAGE_CREATE_2D_ARRAY_COMPATIBLE_BIT;
    /* a multisample depth/stencil attachment can be drawn with programmable sample positions (VK_EXT_sample_locations) */
    if (samples > 1 && (f->flags & (NVG_TEXFMT_DEPTH | NVG_TEXFMT_STENCIL)) && nvg_device_caps(d)->sample_locations)
        flags |= 0x00001000;   /* VK_IMAGE_CREATE_SAMPLE_LOCATIONS_COMPATIBLE_DEPTH_BIT_EXT */
    const void *next = NULL;
    if (mu & NVG_TEX_USAGE_PIXEL_FORMAT_VIEW) {
        flags |= VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT;   /* any format of the same size: Metal's rule for views */
    } else if (f->srgb_pair || order_twin(f->mtl)) {
        /* sRGB <-> linear and channel-order views need no usage flag in Metal: the formats they take, listed */
        uint32_t nf = 0, cand[3] = { f->srgb_pair, order_twin(f->mtl), 0 };
        struct nvg_texfmt pf;
        if (cand[1] && !nvg_texfmt_get(cand[1], &pf) && pf.srgb_pair) cand[2] = pf.srgb_pair;
        o->formats[nf++] = (VkFormat)f->vk;
        for (int k = 0; k < 3; k++)
            if (cand[k] && !nvg_texfmt_get(cand[k], &pf) && pf.vk && pf.bytes_per_block == f->bytes_per_block) o->formats[nf++] = (VkFormat)pf.vk;
        if (nf > 1) {
            flags |= VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT;
            o->list = (VkImageFormatListCreateInfo){ VK_STRUCTURE_TYPE_IMAGE_FORMAT_LIST_CREATE_INFO, next, nf, o->formats };
            next = &o->list;
        }
    }
    VkImageTiling tiling = VK_IMAGE_TILING_OPTIMAL;
    if (row_bytes && (f->flags & NVG_TEXFMT_STORED_AS)) {
        nvg_say(why, n, "%s is kept as another format of its size (Apple's XR bit layout has no Vulkan twin): a texture on a "
                "buffer or an IOSurface would show those bytes, so only GPU-only textures of it are made", f->name);
        return -1;
    }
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
    if (desc->sparse) {
        if (!nvg_device_caps(d)->sparse) { nvg_say(why, n, "the driver gives no sparse residency"); return -1; }
        if (it == VK_IMAGE_TYPE_1D || (it == VK_IMAGE_TYPE_3D && !nvg_device_caps(d)->sparse_3d) || desc->sample_count > 1 || row_bytes ||
            (f->flags & (NVG_TEXFMT_DEPTH | NVG_TEXFMT_STENCIL | NVG_TEXFMT_Y422))) {
            nvg_say(why, n, "%s: not offered as a placement sparse texture (2D, cube and 3D colour textures of one sample)", f->name);
            return -1;
        }
        flags |= NVG_SPARSE_IMAGE_FLAGS;
    }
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
        /* a storage descriptor is one level (Vulkan): level `mip` here, and one view per further level, which the heap puts
         * at the following indices (a Metal shader may pick the level by its lod) */
        if (identity && mips <= 1) p->storage = t->view;
        else {
            VkComponentMapping id = { 0, 0, 0, 0 };
            if ((r = mk_view(d, td, image, view_type(type), (VkFormat)p->fmt.vk, id, as, mip, 1, layer, layers,
                             VK_IMAGE_USAGE_STORAGE_BIT, &p->storage)))
                return r;
            p->storage_own = 1;
        }
        if (mips > 1) {
            if (!(p->slv = calloc(mips - 1, sizeof *p->slv))) return VK_ERROR_OUT_OF_HOST_MEMORY;
            p->nslv = mips - 1;
            VkComponentMapping id = { 0, 0, 0, 0 };
            for (uint32_t k = 1; k < mips; k++)
                if ((r = mk_view(d, td, image, view_type(type), (VkFormat)p->fmt.vk, id, as, mip + k, 1, layer, layers,
                                 VK_IMAGE_USAGE_STORAGE_BIT, &p->slv[k - 1])))
                    return r;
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
    int e = map_put(td, t->rid, t->image, nvg_tex_aspect(t), t);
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
static void tlist(struct tdev *td, struct nvg_texture *t, int add)
{
    struct tpkg *p = tpkg(t);
    pthread_mutex_lock(&td->mu);
    if (add) { p->tnext = td->all; p->tprev = NULL; if (td->all) tpkg(td->all)->tprev = t; td->all = t; }
    else if (p->rb_kind) {
        if (p->tprev) tpkg(p->tprev)->tnext = p->tnext; else if (td->all == t) td->all = p->tnext;
        if (p->tnext) tpkg(p->tnext)->tprev = p->tprev;
    }
    pthread_mutex_unlock(&td->mu);
}

static void heap_index(struct nvg_device *d, struct nvg_texture *t)
{
#ifdef NVG_TEX_HAVE_ARGS
    struct tpkg *p = tpkg(t);
    char w[160];
    VkImageView sv = (p->usage & VK_IMAGE_USAGE_SAMPLED_BIT) ? t->view : VK_NULL_HANDLE;
    if (sv || p->storage) p->heap_index = nvg_args_heap_texture_levels(d, sv, p->storage, p->slv, p->nslv, w, sizeof w);
#else
    (void)d; (void)t;
#endif
}

static void release_now(struct nvg_device *d, void *arg);

