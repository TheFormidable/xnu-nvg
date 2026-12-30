/* nvg_texture_reciclado.inc: trozo de nvg_texture.c, que lo incluye; no se compila solo. */
/* ---- the recycle cache (reuse-own/nvmtl_texrc.h) ------------------------------------------------------------------
 * Apple's OpenGL renderer makes and drops a texture for every glBlitFramebuffer: four kernel round trips each (memory,
 * the image's virtual range, both frees). A dead image of its own dedicated VRAM, colour, optimal, one sample, nothing
 * chained to its create info, is parked once the deferred release says the GPU is done with it, and the next texture
 * with exactly that create info takes image and memory (Metal leaves a new texture's content undefined; the hazard
 * tracker starts the new resource id at UNDEFINED). NVG_TEX_RECYCLE=0 frees as before; WindowServer never parks. */
static uint64_t rc_now(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}
static void rc_free(struct nvg_device *d, struct tdev *td, nvmtl_texrc_entry *e, uint32_t k)
{
    for (uint32_t i = 0; i < k; i++) {
        td->vk.DestroyImage(d->dev, (VkImage)(uintptr_t)e[i].img, NULL);
        nvg_dev_free_memory(d, (struct nvg_allocation *)e[i].mem);
        free(e[i].mem);
    }
}
static int rc_enabled(struct tdev *td)
{
    if (!td->rc_on) {
#ifdef __APPLE__
        const char *me = getprogname();
#else
        const char *me = NULL;
#endif
        td->rc_on = nvmtl_texrc_enabled(getenv("NVG_TEX_RECYCLE"), me) ? 1 : -1;
    }
    return td->rc_on > 0;
}
/* everything parked goes back (VRAM is short); returns the bytes given */
static uint64_t rc_give_back(struct nvg_device *d, struct tdev *td)
{
    nvmtl_texrc_entry out[NVMTL_TEXRC_N];
    pthread_mutex_lock(&td->mu);
    const uint64_t bytes = td->rc.bytes;
    uint32_t k = nvmtl_texrc_give_back(&td->rc, out);
    pthread_mutex_unlock(&td->mu);
    rc_free(d, td, out, k);
    return k ? bytes : 0;
}
/* nvg_dev_place's callbacks for an image of its own: the bind, and what the cache keeps parked going back first */
struct tex_bind { struct tdev *td; struct nvg_device *d; VkImage image; };
static int tex_bind(void *x, VkDeviceMemory m, uint64_t off)
{
    struct tex_bind *c = x;
    return c->td->vk.BindImageMemory(c->d->dev, c->image, m, off);
}
static void tex_give_back(struct nvg_device *d, void *x) { rc_give_back(d, ((struct tex_bind *)x)->td); }
/* the device's idle thread, about once a second: what was parked more than NVMTL_TEXRC_AGE_NS ago goes back. Before
 * this, aging ran only at a submit or a park, so an app that stopped kept up to NVMTL_TEXRC_BYTES parked. */
static void tex_idle(struct nvg_device *d, void *p)
{
    struct tdev *td = p;
    nvmtl_texrc_entry out[NVMTL_TEXRC_N];
    pthread_mutex_lock(&td->mu);
    const uint32_t k = td->rc.n ? nvmtl_texrc_age(&td->rc, rc_now(), out) : 0;
    pthread_mutex_unlock(&td->mu);
    rc_free(d, td, out, k);
}
static int rc_take(struct nvg_device *d, struct tdev *td, const nvmtl_texrc_key *key, VkImage *img, struct nvg_allocation *al)
{
    nvmtl_texrc_entry e, out[NVMTL_TEXRC_N];
    pthread_mutex_lock(&td->mu);
    uint32_t k = nvmtl_texrc_age(&td->rc, rc_now(), out);
    int got = nvmtl_texrc_take(&td->rc, key, &e);
    pthread_mutex_unlock(&td->mu);
    rc_free(d, td, out, k);
    if (!got) return 0;
    *img = (VkImage)(uintptr_t)e.img;
    *al = *(struct nvg_allocation *)e.mem;
    free(e.mem);
    return 1;
}
/* release_now of a root: 1 when its image and memory were parked instead of freed */
static int rc_park(struct nvg_device *d, struct tdev *td, struct nvg_texture *t)
{
    struct tpkg *p = tpkg(t);
    if (!p->rc_ok || td->rc_on <= 0 || !t->owns_memory || !atomic_load(&p->vram) ||
        !nvmtl_texrc_eligible(1, 1, (void *)(uintptr_t)t->image, (void *)(uintptr_t)t->al.memory, (void *)(uintptr_t)p->rc_img,
                              (void *)(uintptr_t)p->rc_mem, 0, !t->al.dedicated, 0, 0, p->bytes))
        return 0;
    struct nvg_allocation *al = malloc(sizeof *al);
    if (!al) return 0;
    *al = t->al;
    nvmtl_texrc_entry e = { p->rc_key, (void *)(uintptr_t)t->image, al, p->bytes, 0 }, out[NVMTL_TEXRC_N];
    pthread_mutex_lock(&td->mu);
    uint32_t k = nvmtl_texrc_put(&td->rc, &e, rc_now(), out);
    pthread_mutex_unlock(&td->mu);
    rc_free(d, td, out, k);
    return 1;
}

/* the driver's layout of a sparse image (its one colour aspect) and an empty table of its tiles */
static struct nvg_psparse *sparse_layout(struct nvg_device *d, const struct nvg_texture *t)
{
    PFN_vkGetImageSparseMemoryRequirements req =
        (PFN_vkGetImageSparseMemoryRequirements)nvg_dev_iproc(d, "vkGetImageSparseMemoryRequirements");
    VkSparseImageMemoryRequirements r[4];
    uint32_t n = 4;
    if (!req) return NULL;
    req(d->dev, t->image, &n, r);
    if (!n || !r[0].formatProperties.imageGranularity.width || t->mips > 16) return NULL;
    const VkExtent3D g = r[0].formatProperties.imageGranularity;
    struct nvg_psparse s = { .gran_w = g.width, .gran_h = g.height, .gran_d = g.depth ? g.depth : 1, .mips = t->mips, .layers = t->layers };
    s.tail_lod = r[0].imageMipTailFirstLod < t->mips ? r[0].imageMipTailFirstLod : t->mips;
    s.tail_tiles = s.tail_lod < t->mips ? (r[0].imageMipTailSize + NVG_PSPARSE_TILE - 1) / NVG_PSPARSE_TILE : 0;
    s.tail_offset = r[0].imageMipTailOffset;
    s.tail_stride = r[0].formatProperties.flags & VK_SPARSE_IMAGE_FORMAT_SINGLE_MIPTAIL_BIT ? 0 : r[0].imageMipTailStride;
    for (uint32_t l = 0; l < s.tail_lod; l++) {
        const uint32_t w = t->desc.width >> l ? t->desc.width >> l : 1, h = t->desc.height >> l ? t->desc.height >> l : 1,
                       dp = t->desc.depth >> l ? t->desc.depth >> l : 1;
        s.level_base[l] = s.per_layer;
        s.per_layer += (uint64_t)((w + s.gran_w - 1) / s.gran_w) * ((h + s.gran_h - 1) / s.gran_h) * ((dp + s.gran_d - 1) / s.gran_d);
    }
    s.level_base[s.tail_lod] = s.per_layer;
    s.per_layer += s.tail_tiles;
    struct nvg_psparse *o = nvg_psparse_new(s.per_layer * s.layers);
    if (!o) return NULL;
    s.map = o->map; s.ntiles = o->ntiles;
    *o = s;
    return o;
}
int nvg_tex_new(struct nvg_device *d, const struct nvg_texture_desc *desc, int own, VkDeviceMemory memory, uint64_t offset,
                uint64_t limit, uint64_t row_bytes, VkExternalMemoryHandleTypeFlags ht, struct nvg_texture **out, char *why, size_t n)
{
    NVG_GATE(d);
    *out = NULL;
    nvg_say(why, n, "ok");
    struct tdev *td = nvg_tex_dev(d);
    if (!td) { nvg_say(why, n, "the driver lacks an image entry point, or no memory"); return VK_ERROR_INITIALIZATION_FAILED; }
    struct image_ci ic;
    const VkExternalMemoryHandleTypeFlags app_ht = ht;
    const int placed = own == NVG_TEX_MEM_DEVICE;   /* memory is a key of the device's, not a handle */
    const int sparse = own == NVG_TEX_MEM_SPARSE;
    if (sparse != !!desc->sparse) { nvg_say(why, n, "a placement sparse texture cannot be placed on memory"); return -1; }
    own = own == NVG_TEX_MEM_OWN;
    /* B5: an image on the device's exportable memory names the handle type (VUID-vkBindImageMemory-memory-02728) */
    if (d->recover && !atomic_load(&d->recover_off) && (own || (placed && nvg_dev_memory_rebuildable(d, (uint64_t)memory)))) ht |= VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT;
    if (build(d, td, desc, row_bytes, ht, &ic, why, n)) return -1;
    if ((ic.fmt.flags & NVG_TEXFMT_Y422) && (!own || row_bytes)) {
        nvg_say(why, n, "%s on memory it does not own (IOSurface, buffer, heap): its packed bytes would have to be turned into "
                "samples on every write, which nothing does", ic.fmt.name);
        return -1;
    }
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
    /* recyclable: its own memory, optimal, one sample, colour, nothing chained to the create info */
    /* nothing chained but the sRGB pair's format list, which goes into the key */
    const int only_list = !ic.ci.pNext || (ic.ci.pNext == (const void *)&ic.list && !ic.list.pNext && ic.list.viewFormatCount >= 2);
    p->rc_ok = own && !row_bytes && !app_ht && only_list && ic.ci.samples == VK_SAMPLE_COUNT_1_BIT &&
               ic.ci.tiling == VK_IMAGE_TILING_OPTIMAL && ic.ci.sharingMode == VK_SHARING_MODE_EXCLUSIVE &&
               !(ic.fmt.flags & (NVG_TEXFMT_DEPTH | NVG_TEXFMT_STENCIL)) && rc_enabled(td);
    if (p->rc_ok)
        p->rc_key = nvmtl_texrc_key_of(ic.ci.flags, (uint32_t)ic.ci.imageType | (ic.ci.pNext ? (uint32_t)ic.formats[1] << 8 : 0), ic.ci.format, ic.ci.extent.width, ic.ci.extent.height,
                                       ic.ci.extent.depth, ic.ci.mipLevels, ic.ci.arrayLayers, ic.ci.usage);
    VkResult r;
    if (p->rc_ok && rc_take(d, td, &p->rc_key, &t->image, &t->al)) {
        VkMemoryRequirements mr;
        td->vk.GetImageMemoryRequirements(d->dev, t->image, &mr);
        uint64_t g = td->granularity;
        p->bytes = (mr.size + g - 1) / g * g;
        atomic_store(&p->vram, 1);
        p->rc_img = t->image, p->rc_mem = t->al.memory;
        goto bound;   /* still bound to its memory */
    }
    r = td->vk.CreateImage(d->dev, &ic.ci, NULL, &t->image);
    if (r) { nvg_say(why, n, "vkCreateImage (%s %ux%ux%u): %d", ic.fmt.name, desc->width, desc->height, desc->depth, r); free(a); return r; }
    VkMemoryRequirements mr;
    td->vk.GetImageMemoryRequirements(d->dev, t->image, &mr);
    if (own) {
        int type = nvg_dev_pick_type(d, mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT);
        if (type < 0) type = nvg_dev_pick_type(d, mr.memoryTypeBits, 0, 0, 0);
        uint64_t g = td->granularity, align = mr.alignment > g ? mr.alignment : g;
        uint64_t size = (mr.size + g - 1) / g * g;
        /* one chain for every resource (nvg_place.h): the soft gate, video memory, what is parked and the pool's blocks
         * given back, system memory, the bind and its retry; with the card full the image is slower but there (No Man's
         * Sky reinicio12 and reinicio22: binds -2 even for 32x32, nil textures and a game waiting forever) */
        char what[96];
        snprintf(what, sizeof what, "image %ux%u %s", desc->width, desc->height, ic.fmt.name);
        struct tex_bind bc = { td, d, t->image };
        const struct nvg_dev_place_req q = { type < 0 ? 0 : (uint32_t)type, mr.memoryTypeBits, size, align, tex_bind, tex_give_back, &bc, what };
        int in_vram = 0;
        r = type < 0 ? VK_ERROR_OUT_OF_DEVICE_MEMORY : nvg_dev_place(d, &q, &t->al, NULL, &in_vram);
        if (r) {
            char held[256];
            nvg_dev_mem_note(d, held, sizeof held);
            /* K1 24H241 (16:03): a 66 MB texture refused with no refusal of the facade: its last calls go to the log */
            nvg_facade_flush("image memory refused");
            nvg_say(why, n, "image memory (%llu bytes, type %d): %d; device %s", (unsigned long long)size, type, type < 0 ? -1 : r, held);
            td->vk.DestroyImage(d->dev, t->image, NULL); free(a);
            return type < 0 || r > 0 ? VK_ERROR_OUT_OF_DEVICE_MEMORY : r;
        }
        p->bytes = size;
        /* what a frame draws into stays resident longest when the driver has to page something out */
        if (ic.ci.usage & (VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT))
            nvg_dev_memory_priority(d, &t->al, 0.8f);
        p->vram = in_vram;
    } else if (sparse) {
        p->bytes = 0;
        if (!(p->sp = sparse_layout(d, t))) { nvg_say(why, n, "no sparse layout for this image"); goto fail; }
    } else {
        if (!memory || (mr.alignment && offset % mr.alignment) || (limit && mr.size > limit)) {
            nvg_say(why, n, "the memory given does not fit the image (offset %llu, alignment %llu, %llu bytes needed, %llu there)",
                    (unsigned long long)offset, (unsigned long long)mr.alignment, (unsigned long long)mr.size, (unsigned long long)limit);
            td->vk.DestroyImage(d->dev, t->image, NULL); free(a);
            return -1;
        }
        p->bytes = mr.size;
        r = td->vk.BindImageMemory(d->dev, t->image, placed ? nvg_dev_memory(d, (uint64_t)memory) : memory, offset);
        if (r) { nvg_say(why, n, "vkBindImageMemory: %d", r); goto fail; }
    }
    if (p->rc_ok) p->rc_img = t->image, p->rc_mem = t->al.memory;
bound:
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
    p->rb_mem = own ? t->al.memory : (uint64_t)memory; p->rb_off = own ? t->al.offset : offset;
    p->rb_dev = own || placed;
    p->rb_row = row_bytes; p->rb_ht = (uint32_t)ht;
    p->rb_type = desc->type; p->rb_mip = 0; p->rb_mips = t->mips; p->rb_layer = 0; p->rb_layers = t->layers; p->rb_swz = desc->swizzle;
    p->rb_kind = 1;
    tlist(td, t, 1);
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
    return nvg_tex_new(d, desc, desc->sparse ? NVG_TEX_MEM_SPARSE : NVG_TEX_MEM_OWN, VK_NULL_HANDLE, 0, 0, 0, 0, out, why, why_len);
}
int nvg_texture_create_on_memory_ex(struct nvg_device *d, const struct nvg_texture_desc *desc, VkDeviceMemory memory,
                                    uint64_t offset, uint64_t row_bytes, VkExternalMemoryHandleTypeFlags handle_types,
                                    struct nvg_texture **out, char *why, size_t why_len)
{
    return nvg_tex_new(d, desc, NVG_TEX_MEM_IMPORT, memory, offset, 0, row_bytes, handle_types, out, why, why_len);
}
int nvg_texture_create_on_memory(struct nvg_device *d, const struct nvg_texture_desc *desc, VkDeviceMemory memory,
                                 uint64_t offset, uint64_t row_bytes, struct nvg_texture **out, char *why, size_t why_len)
{
    return nvg_tex_new(d, desc, NVG_TEX_MEM_IMPORT, memory, offset, 0, row_bytes, 0, out, why, why_len);
}
int nvg_texture_create_on_buffer(struct nvg_device *d, const struct nvg_texture_desc *desc, const struct nvg_buffer *b,
                                 uint64_t offset, uint64_t bytes_per_row, struct nvg_texture **out, char *why, size_t why_len)
{
    return nvg_texture_create_on_buffer_ex(d, desc, b, offset, bytes_per_row, 0, out, why, why_len);
}
/* MTLTextureTypeTextureBuffer: a VkBufferView of the buffer, bound to the same set 0 bands as image textures (they are
 * VK_EXT_mutable_descriptor_type bindings when NVG_TEXEL_BUFFER=1, nvg_device.c) and, for argument buffers, to heap bindings 3 and 4.
 * Hardware-dependent (no kernel has run on a mutable layout yet): refused unless the device took the layout, never approximated. */
static int texel_buffer_new(struct nvg_device *d, const struct nvg_texture_desc *desc, const struct nvg_buffer *b, uint64_t offset,
                            uint64_t bytes_per_row, struct nvg_texture **out, char *why, size_t n)
{
    struct tdev *td = nvg_tex_dev(d);
    if (!td) { nvg_say(why, n, "no memory"); return VK_ERROR_OUT_OF_HOST_MEMORY; }
    if (!d->caps.texel_buffers) {
        nvg_say(why, n, "MTLTextureTypeTextureBuffer: the device has no texel-buffer descriptors (VK_EXT_mutable_descriptor_type is missing, or NVG_TEXEL_BUFFER=0)");
        return -1;
    }
    if (!b || !b->buffer) { nvg_say(why, n, "a texture buffer needs a buffer"); return -1; }
    struct nvg_texfmt f;
    if (nvg_texfmt_get(desc->pixel_format, &f) || !f.vk) { nvg_say(why, n, "pixel format %u has no Vulkan format", desc->pixel_format); return -1; }
    if (f.flags & (NVG_TEXFMT_COMPRESSED | NVG_TEXFMT_DEPTH | NVG_TEXFMT_STENCIL)) {
        nvg_say(why, n, "a texture buffer takes a plain colour format, not %s", f.name); return -1;
    }
    if (!desc->width || (desc->height > 1) || (desc->depth > 1) || desc->array_length > 1 || desc->sample_count > 1 || desc->mip_levels > 1) {
        nvg_say(why, n, "a texture buffer is %u texels in one row, one level, one slice, one sample", desc->width); return -1;
    }
    if (desc->usage & ~(uint32_t)(NVG_TEX_USAGE_READ | NVG_TEX_USAGE_WRITE | NVG_TEX_USAGE_PIXEL_FORMAT_VIEW | NVG_TEX_USAGE_ATOMIC)) {
        nvg_say(why, n, "usage 0x%x on a texture buffer", desc->usage); return -1;
    }
    if (desc->usage & NVG_TEX_USAGE_ATOMIC) { nvg_say(why, n, "atomics on a texture buffer are not supported"); return -1; }
    const VkPhysicalDeviceLimits *lim = &d->caps.props.limits;
    const uint64_t range = (uint64_t)desc->width * f.bytes_per_block;
    if (offset > b->length || range > b->length - offset) {
        nvg_say(why, n, "%u texels of %u bytes from offset %llu run past the buffer (%llu bytes)", desc->width, f.bytes_per_block,
                (unsigned long long)offset, (unsigned long long)b->length);
        return -1;
    }
    if (bytes_per_row && bytes_per_row < range) { nvg_say(why, n, "bytesPerRow %llu for %llu bytes of texels", (unsigned long long)bytes_per_row, (unsigned long long)range); return -1; }
    if (lim->minTexelBufferOffsetAlignment && offset % lim->minTexelBufferOffsetAlignment) {
        nvg_say(why, n, "offset %llu is not a multiple of minTexelBufferOffsetAlignment (%llu)", (unsigned long long)offset,
                (unsigned long long)lim->minTexelBufferOffsetAlignment);
        return -1;
    }
    if (desc->width > lim->maxTexelBufferElements) { nvg_say(why, n, "%u texels, the device's maxTexelBufferElements is %u", desc->width, lim->maxTexelBufferElements); return -1; }
    VkFormatProperties fp;
    memset(&fp, 0, sizeof fp);
    PFN_vkGetPhysicalDeviceFormatProperties fpp = (PFN_vkGetPhysicalDeviceFormatProperties)nvg_dev_iproc(d, "vkGetPhysicalDeviceFormatProperties");
    if (fpp) fpp(nvg_device_physical(d), (VkFormat)f.vk, &fp);
    if ((desc->usage & NVG_TEX_USAGE_READ) && !(fp.bufferFeatures & VK_FORMAT_FEATURE_UNIFORM_TEXEL_BUFFER_BIT)) {
        nvg_say(why, n, "%s cannot be read as a texel buffer on this device", f.name); return -1;
    }
    if ((desc->usage & NVG_TEX_USAGE_WRITE) && !(fp.bufferFeatures & VK_FORMAT_FEATURE_STORAGE_TEXEL_BUFFER_BIT)) {
        nvg_say(why, n, "%s cannot be written as a texel buffer on this device", f.name); return -1;
    }
    struct tex_all *a = calloc(1, sizeof *a);
    if (!a) { nvg_say(why, n, "out of memory"); return VK_ERROR_OUT_OF_HOST_MEMORY; }
    struct nvg_texture *t = &a->t;
    struct tpkg *p = &a->p;
    t->package = p;
    t->desc = *desc;
    t->desc.height = t->desc.depth = t->desc.array_length = t->desc.mip_levels = 1;
    t->desc.sample_count = 1;
    t->rid = b->rid;              /* hazards: the buffer's */
    t->format = (VkFormat)f.vk;
    t->mips = t->layers = 1;
    t->owns_memory = 0;
    p->fmt = f;
    p->root = t;
    atomic_init(&p->refs, 1);
    VkBufferViewCreateInfo bi = { VK_STRUCTURE_TYPE_BUFFER_VIEW_CREATE_INFO, NULL, 0, b->buffer, (VkFormat)f.vk, offset, range };
    VkResult r = td->vk.CreateBufferView(d->dev, &bi, NULL, &p->bview);
    if (r) { nvg_say(why, n, "vkCreateBufferView: %d", r); free(a); return r; }
#ifdef NVG_TEX_HAVE_ARGS
    char w[160];
    p->heap_index = nvg_args_heap_texel_buffer(d, (desc->usage & NVG_TEX_USAGE_READ) ? p->bview : VK_NULL_HANDLE,
                                               (desc->usage & NVG_TEX_USAGE_WRITE) ? p->bview : VK_NULL_HANDLE, w, sizeof w);
#endif
    p->rb_buf = b; p->rb_boff = offset; p->rb_range = range; p->rb_kind = 3;
    tlist(td, t, 1);
    *out = t;
    return 0;
}

int nvg_texture_create_on_buffer_ex(struct nvg_device *d, const struct nvg_texture_desc *desc, const struct nvg_buffer *b,
                                    uint64_t offset, uint64_t bytes_per_row, VkExternalMemoryHandleTypeFlags handle_types,
                                    struct nvg_texture **out, char *why, size_t why_len)
{
    *out = NULL;
    if (desc->type == NVG_TEX_BUFFER) return texel_buffer_new(d, desc, b, offset, bytes_per_row, out, why, why_len);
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
    /* the buffer's memory as the buffer says it is: an import's handle, or the device's name of its own memory */
    int r = nvg_tex_new(d, desc, b->foreign == NVG_BUF_IMPORT ? NVG_TEX_MEM_IMPORT : NVG_TEX_MEM_DEVICE, (VkDeviceMemory)b->al.memory,
                        b->al.offset + offset, b->length - offset, bytes_per_row, handle_types, out, why, why_len);
    if (!r && b->contents) nvg_texture_set_cpu(*out, (uint8_t *)b->contents + offset);
    return r;
}
/* shaders can write it as it is (its usage gave it VK_IMAGE_USAGE_STORAGE_BIT) */
int nvg_texture_is_storage(const struct nvg_texture *t) { return t && (tpkg(t)->usage & VK_IMAGE_USAGE_STORAGE_BIT) != 0; }
int nvg_texture_is_linear(const struct nvg_texture *t) { return t && tpkg(t)->linear; }
void nvg_texture_set_cpu(struct nvg_texture *t, void *base) { if (t && tpkg(t)->linear) tpkg(t)->cpu = base; }
void nvg_tex_on_release(struct nvg_texture *t, void (*fn)(struct nvg_device *, void *), void *arg)
{
    tpkg(t)->on_release = fn; tpkg(t)->on_release_arg = arg;
}

