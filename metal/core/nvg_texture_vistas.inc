/* nvg_texture_vistas.inc: trozo de nvg_texture.c, que lo incluye; no se compila solo. */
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
    NVG_GATE(d);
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
    uint32_t tw = order_twin(rf->mtl);
    struct nvg_texfmt twf;
    int twin = tw && (f.mtl == tw || (!nvg_texfmt_get(tw, &twf) && twf.srgb_pair && f.mtl == twf.srgb_pair));
    if (f.vk != rf->vk && f.mtl != rf->srgb_pair) {
        if (!(root->desc.usage & NVG_TEX_USAGE_PIXEL_FORMAT_VIEW) && root->desc.usage && !twin) {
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
    p->rb_type = type; p->rb_mip = p->base_mip; p->rb_mips = mips; p->rb_layer = root->desc.type == NVG_TEX_3D ? 0 : p->base_layer;
    p->rb_layers = root->desc.type == NVG_TEX_3D ? 1 : layers; p->rb_swz = swizzle;
    p->rb_kind = 2;
    tlist(td, t, 1);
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
    tlist(td, t, 0);
    for (unsigned k = 0; k < 4; k++) {   /* M28: a slot's copy of it is done (the GPU is); never made again */
        struct nvg_texture *e = t;
        atomic_compare_exchange_strong(&td->ajob[k].t, &e, NULL);
    }
#ifdef NVG_TEX_HAVE_ARGS
    if (p->heap_index)
        for (uint32_t k = 0; k <= p->nslv; k++) nvg_args_heap_release(d, NVG_ARGS_HEAP_TEXTURE, p->heap_index + k);
#endif
    if (t->desc.type == NVG_TEX_BUFFER) {   /* a view of a buffer: nothing of an image, and its rid is the buffer's */
        if (p->bview) td->vk.DestroyBufferView(d->dev, p->bview, NULL);
        if (p->on_release) p->on_release(d, p->on_release_arg);
        free(t);
        return;
    }
    free(p->y422);
    nvg_psparse_free(p->sp);
    for (size_t i = 0; i < p->natt; i++) td->vk.DestroyImageView(d->dev, p->att[i].view, NULL);
    free(p->att);
    if (p->storage_own) td->vk.DestroyImageView(d->dev, p->storage, NULL);
    for (uint32_t k = 0; k < p->nslv; k++) if (p->slv[k]) td->vk.DestroyImageView(d->dev, p->slv[k], NULL);
    free(p->slv);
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
        if (!rc_park(d, td, t)) {
            if (t->image) td->vk.DestroyImage(d->dev, t->image, NULL);
            if (t->owns_memory && t->al.memory) nvg_dev_free_memory(d, &t->al);
        }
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
void nvg_tex_unref(struct nvg_device *d, struct nvg_texture *t) { unref(d, t); }
void nvg_texture_destroy(struct nvg_device *d, struct nvg_texture *t)
{
    NVG_GATE(d);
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
VkBufferView nvg_texture_texel_view(const struct nvg_texture *t) { return t->desc.type == NVG_TEX_BUFFER ? tpkg(t)->bview : VK_NULL_HANDLE; }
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

