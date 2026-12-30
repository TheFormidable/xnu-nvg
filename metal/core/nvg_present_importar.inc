/* nvg_present_importar.inc: trozo de nvg_present.c, que lo incluye; no se compila solo. */
/* ---- the rules ------------------------------------------------------------------------------------------------------ */
int nvg_present_check(const struct nvg_texture_desc *desc, const struct nvg_surface_plane *p, char *why, size_t why_len)
{
    uint32_t vk = 0, bytes = 0, bw = 0, bh = 0;
    const char *name = NULL;
    if (!desc || !p) { nvg_say(why, why_len, "no descriptor or no plane"); return -1; }
    if (!p->surface) { nvg_say(why, why_len, "IOSurface without an ID"); return -1; }
    const uint32_t planes = p->planes ? p->planes : 1;
    if (planes > 2) { nvg_say(why, why_len, "IOSurface with %u planes: only one or two planes are placed in video memory", planes); return -1; }
    if (p->plane >= planes) { nvg_say(why, why_len, "plane %u of an IOSurface with %u plane(s)", p->plane, planes); return -1; }
    if (desc->type != NVG_TEX_2D) { nvg_say(why, why_len, "an IOSurface texture must be MTLTextureType2D (got %u)", desc->type); return -1; }
    if (desc->mip_levels > 1 || desc->array_length > 1 || desc->sample_count > 1 || desc->depth > 1) {
        nvg_say(why, why_len, "an IOSurface texture has one mip level, one slice, one sample and depth 1"); return -1;
    }
    if (desc->storage > NVG_STORAGE_PRIVATE) { nvg_say(why, why_len, "an IOSurface texture cannot be memoryless"); return -1; }
    if (nvg_present_format(desc->pixel_format, &vk, &bytes, &bw, &bh, &name)) {
        nvg_say(why, why_len, "unknown pixel format %u", desc->pixel_format); return -1;
    }
    if (!vk || bw != 1 || bh != 1) { nvg_say(why, why_len, "pixel format %s cannot be placed on an IOSurface plane", name); return -1; }
    if (!desc->width || !desc->height) { nvg_say(why, why_len, "a texture of size %ux%u", desc->width, desc->height); return -1; }
    struct nvg_surface_geometry g = { .allocation_size = p->alloc, .plane_count = planes, .offsets_unknown = p->no_cpu };
    g.offset[0] = p->offset; g.row_bytes[0] = p->bytes_per_row; g.width[0] = p->width; g.height[0] = p->height;
    g.bytes_per_element[0] = p->bytes_per_element;
    g.element_width[0] = p->element_w ? p->element_w : 1; g.element_height[0] = p->element_h ? p->element_h : 1;
    int r;
    if (planes == 2) {
        g.offset[1] = p->other_offset; g.row_bytes[1] = p->other_bytes_per_row; g.width[1] = p->other_width;
        g.height[1] = p->other_height; g.bytes_per_element[1] = p->other_bytes_per_element;
        g.element_width[1] = 1; g.element_height[1] = 1;
        /* g[0] is the plane being checked and g[1] the other one (the layout above puts them that way whichever plane it
         * is): the rule's plane index is 0. Passing p->plane made plane 1 compare against the luma plane's pixel size
         * (a 420v chroma texture was refused as "pixel size differs"). */
        r = p->plane >= 2 ? NVG_SURFACE_RULE_INDEX : nvg_surface_texture_rule(&g, 0, desc->width, desc->height, bytes);
    } else {
        r = nvg_surface_plane_valid(&g, 0);
        /* another format of the plane's bytes (see nvg_surface_texture_rule): exactly the plane's row, a whole number of
         * texels in its pitch; the plane's own format may also be narrower */
        if (!r && bytes != g.bytes_per_element[0] &&
            ((uint64_t)desc->width * bytes != (uint64_t)g.width[0] * g.bytes_per_element[0] || g.row_bytes[0] % bytes))
            r = NVG_SURFACE_RULE_FORMAT;
        if (!r && bytes == g.bytes_per_element[0] && desc->width > g.width[0]) r = NVG_SURFACE_RULE_SIZE;
        if (!r && desc->height > g.height[0]) r = NVG_SURFACE_RULE_SIZE;
    }
    if (r) {
        nvg_say(why, why_len, "IOSurface %u plane %u (%ux%u, %u bytes a row, %u per element) for %s %ux%u: %s", p->surface,
                p->plane, p->width, p->height, p->bytes_per_row, p->bytes_per_element, name, desc->width, desc->height,
                nvg_surface_rule_name(r));
        return -1;
    }
    return 0;
}

/* ---- import --------------------------------------------------------------------------------------------------------- */
int nvg_present_import_fd(struct nvg_device *d, int fd, uint64_t size, uint32_t memory_type, VkDeviceMemory *out)
{
    if (fd < 0 || !size || !out) return VK_ERROR_INVALID_EXTERNAL_HANDLE;
    if (!d->caps.external_memory_fd) return VK_ERROR_EXTENSION_NOT_PRESENT;
    VkImportMemoryFdInfoKHR imp = { VK_STRUCTURE_TYPE_IMPORT_MEMORY_FD_INFO_KHR, NULL, VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT, fd };
    VkMemoryAllocateInfo ai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, &imp, size, memory_type };
    *out = VK_NULL_HANDLE;
    return d->vk.AllocateMemory(d->dev, &ai, NULL, out);
}

static VkImageUsageFlags usage_of(uint32_t u)
{
    VkImageUsageFlags v = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    if (u & NVG_TEX_USAGE_READ) v |= VK_IMAGE_USAGE_SAMPLED_BIT;
    if (u & NVG_TEX_USAGE_WRITE) v |= VK_IMAGE_USAGE_STORAGE_BIT;
    if (u & NVG_TEX_USAGE_RENDER_TARGET) v |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    return v;
}

/* without the textures package: the requirements of a plain LINEAR image of the format */
static int legacy_shape(struct nvg_device *d, const struct nvg_texture_desc *desc, uint32_t vk, const char *name,
                        uint64_t *alloc_size, uint32_t *bits, char *why, size_t why_len)
{
    /* an instance-level command: through the instance (vkGetDeviceProcAddr with a null device dereferences it in
     * NVIDIA's ICD: SIGSEGV at [0x108] in the 13th K1's nvgmetal_present; the loader on lavapipe returned NULL) */
    PFN_vkGetPhysicalDeviceImageFormatProperties2 ifp =
        (PFN_vkGetPhysicalDeviceImageFormatProperties2)nvg_dev_iproc(d, "vkGetPhysicalDeviceImageFormatProperties2");
    PFN_vkGetDeviceImageMemoryRequirements dir = (PFN_vkGetDeviceImageMemoryRequirements)nvg_dev_proc(d, "vkGetDeviceImageMemoryRequirements");
    if (!dir) { nvg_say(why, why_len, "the driver has no vkGetDeviceImageMemoryRequirements"); return -1; }
    const VkImageUsageFlags usage = usage_of(desc->usage);
    /* the driver says whether a LINEAR image of this format and use can be imported from an opaque fd */
    if (ifp) {
        VkPhysicalDeviceExternalImageFormatInfo ei = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_IMAGE_FORMAT_INFO, NULL,
                                                       VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT };
        VkPhysicalDeviceImageFormatInfo2 fi = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_IMAGE_FORMAT_INFO_2, &ei, (VkFormat)vk,
                                                VK_IMAGE_TYPE_2D, VK_IMAGE_TILING_LINEAR, usage, 0 };
        VkExternalImageFormatProperties ep;
        VkImageFormatProperties2 fp;
        memset(&ep, 0, sizeof ep); memset(&fp, 0, sizeof fp);
        ep.sType = VK_STRUCTURE_TYPE_EXTERNAL_IMAGE_FORMAT_PROPERTIES;
        fp.sType = VK_STRUCTURE_TYPE_IMAGE_FORMAT_PROPERTIES_2; fp.pNext = &ep;
        VkResult r = ifp(nvg_device_physical(d), &fi, &fp);
        if (r) { nvg_say(why, why_len, "the driver has no LINEAR %s image with this use for an opaque fd (%d)", name, r); return -1; }
        if (!(ep.externalMemoryProperties.externalMemoryFeatures & VK_EXTERNAL_MEMORY_FEATURE_IMPORTABLE_BIT)) {
            nvg_say(why, why_len, "the driver cannot import a LINEAR %s image from an opaque fd", name); return -1;
        }
        if (desc->width > fp.imageFormatProperties.maxExtent.width || desc->height > fp.imageFormatProperties.maxExtent.height) {
            nvg_say(why, why_len, "LINEAR %s images go up to %ux%u", name, fp.imageFormatProperties.maxExtent.width,
                    fp.imageFormatProperties.maxExtent.height);
            return -1;
        }
    }
    VkExternalMemoryImageCreateInfo em = { VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO, NULL, VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT };
    VkImageCreateInfo ci = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, &em, 0, VK_IMAGE_TYPE_2D, (VkFormat)vk,
                             { desc->width, desc->height, 1 }, 1, 1, VK_SAMPLE_COUNT_1_BIT, VK_IMAGE_TILING_LINEAR, usage,
                             VK_SHARING_MODE_EXCLUSIVE, 0, NULL, VK_IMAGE_LAYOUT_UNDEFINED };
    VkDeviceImageMemoryRequirements q = { VK_STRUCTURE_TYPE_DEVICE_IMAGE_MEMORY_REQUIREMENTS, NULL, &ci, 0 };
    VkMemoryRequirements2 mr = { VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2, NULL, { 0, 0, 0 } };
    dir(d->dev, &q, &mr);
    if (!mr.memoryRequirements.size || !mr.memoryRequirements.memoryTypeBits) {
        nvg_say(why, why_len, "the driver gave no memory requirements for a LINEAR %s %ux%u", name, desc->width, desc->height);
        return -1;
    }
    *alloc_size = mr.memoryRequirements.size;
    *bits = mr.memoryRequirements.memoryTypeBits;
    return 0;
}

/* The textures package measures the import on the very image it will create (nvg_texture.c). Until it is merged this
 * weak definition answers -2 and the query below stands in for it. */
__attribute__((weak)) int nvg_texture_import_requirements(struct nvg_device *d, const struct nvg_texture_desc *desc,
                                                          uint64_t row_bytes, VkExternalMemoryHandleTypeFlags ht,
                                                          uint64_t *size, uint32_t *type_bits, uint64_t *row_pitch,
                                                          char *why, size_t n)
{
    (void)d; (void)desc; (void)row_bytes; (void)ht; (void)size; (void)type_bits; (void)row_pitch; (void)why; (void)n;
    return -2;
}

int nvg_present_import_shape(struct nvg_device *d, const struct nvg_texture_desc *desc, uint32_t row_bytes,
                             uint64_t *alloc_size, uint32_t *memory_type, char *why, size_t why_len)
{
    uint32_t vk = 0, bytes = 0, bw = 0, bh = 0;
    const char *name = NULL;
    if (nvg_present_format(desc->pixel_format, &vk, &bytes, &bw, &bh, &name) || !vk) {
        nvg_say(why, why_len, "pixel format %u cannot be placed on an IOSurface plane", desc->pixel_format); return -1;
    }
    uint64_t size = 0, pitch = 0; uint32_t bits = 0;
    /* the exact image the texture will be (flags, usage, sRGB format list, tiling): its pitch must be the surface's */
    const int tr = nvg_texture_import_requirements(d, desc, row_bytes, VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT, &size,
                                                   &bits, &pitch, why, why_len);
    if (tr == -1) return -1;
    if (tr == -2 && legacy_shape(d, desc, vk, name, &size, &bits, why, why_len)) return -1;
    int t = nvg_dev_pick_type(d, bits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0, 0);
    if (t < 0) { nvg_say(why, why_len, "no device-local memory type for a LINEAR %s image", name); return -1; }
    *alloc_size = size;
    *memory_type = (uint32_t)t;
    return 0;
}

/* Until the textures package is merged, this weak definition refuses (it is replaced by nvg_texture.c's). */
__attribute__((weak)) int nvg_texture_create_on_memory_ex(struct nvg_device *d, const struct nvg_texture_desc *desc,
                                                          VkDeviceMemory memory, uint64_t offset, uint64_t row_bytes,
                                                          VkExternalMemoryHandleTypeFlags handle_types, struct nvg_texture **out,
                                                          char *why, size_t why_len)
{
    (void)d; (void)desc; (void)memory; (void)offset; (void)row_bytes; (void)handle_types; (void)out;
    nvg_say(why, why_len, "textures are not in this build (the textures package is not merged)");
    return -1;
}

/* Its pair: reached only for a texture the call above made, so never while the weak definition refuses; with the
 * textures package, nvg_texture.c's replaces it. */
__attribute__((weak)) void nvg_texture_destroy(struct nvg_device *d, struct nvg_texture *t)
{
    (void)d; (void)t;
}

/* ---- IOSurface textures --------------------------------------------------------------------------------------------- */
/* NVGA 0.6.43 (ABI 1.6): the row pitch of the plane's video memory. The IOSurface's own rows, or, for a plane whose
 * rows are not a multiple of 128 bytes, those rows rounded up to 128 (the driver's linear layout: NVGA converts the
 * rows at each page-on and page-off), so the exact import (P1) has the image the driver lays out. A kext before 1.6
 * keeps the IOSurface's rows in video memory. */
static uint32_t vram_row(const struct nvg_present_kernel *k, const struct nvg_surface_plane *p)
{
    struct nvga_surf_state s = { .surface = p->surface, .plane = p->plane, .status = UINT32_MAX };
    if (k->surf_state && !k->surf_state(k->ctx, &s) && (s.status == NVGA_ST_OK || s.status == NVGA_ST_NO_SURFACE) &&
        s.pitch_valid && s.pitch >= p->bytes_per_row && s.pitch - p->bytes_per_row < 128u)
        return s.pitch;
    return p->bytes_per_row;
}

/* route P1: the texture is the plane's video memory. *tried: 0 when the refusal came before the route was possible at
 * all (no NVGA, a descriptor the plane cannot hold): no other route then either */
static int exact_create(struct nvg_device *d, const struct nvg_texture_desc *desc, const struct nvg_surface_plane *p,
                        struct nvg_surface_texture **out, int *tried, char *why, size_t why_len)
{
    *tried = 0;
    *out = NULL;
    struct present_dev *pd = pd_of(d, 1);
    if (!pd) { nvg_say(why, why_len, "no memory"); return VK_ERROR_OUT_OF_HOST_MEMORY; }
    pthread_mutex_lock(&pd->mu);
    const int attached = pd->full;
    const struct nvg_present_kernel k = pd->k;
    pthread_mutex_unlock(&pd->mu);
    if (!attached) { nvg_say(why, why_len, "no NVGAccelerator: IOSurface video memory is reached only through it"); return -1; }
    if (!d->caps.external_memory_fd) { nvg_say(why, why_len, "the driver lacks VK_KHR_external_memory_fd"); return -1; }
    /* NVGA 0.6.43: video memory of the driver's rows for a plane whose own rows it cannot have (64-byte aligned) */
    const uint32_t row = vram_row(&k, p);
    if (row != p->bytes_per_row) {
        /* the image lies on video memory of `row` bytes a row (NVGA converts at every copy): the rules hold for those rows
         * (K1 17-dic: RGBA16Float 38x32, 304 bytes a row, refused as not 32-byte aligned; NVGA gives it 384), and the
         * IOSurface's allocation does not bound them */
        struct nvg_surface_plane pv = *p;
        pv.bytes_per_row = row; pv.alloc = 0; pv.no_cpu = 1;
        if (nvg_present_check(desc, &pv, why, why_len)) return -1;
    } else if (nvg_present_check(desc, p, why, why_len)) return -1;
    *tried = 1;
    uint64_t alloc = 0; uint32_t type = 0;
    if (nvg_present_import_shape(d, desc, row, &alloc, &type, why, why_len)) return -1;
    const uint64_t bytes = (uint64_t)row * p->height;
    /* K1 24H241 (WindowServer abort at the first desktop capture after login, 2026-12-10): a second texture on a plane
     * this process has imported already (the display's surface, as the capture's destination) imported it again; the
     * driver refused the second import (-2, NVGA "bind at grant/export refused") and SkyLight aborted on the nil
     * texture. The plane's memory is imported once per process: a further exact texture is another image on it. */
    {
        struct nvg_surface_texture *x = NULL;
        int *refs = NULL;
        pthread_mutex_lock(&pd->mu);
        for (x = pd->list; x; x = x->next)
            if (x->surface == p->surface && x->plane == p->plane && x->tex && !x->cpu && !x->buf && !x->stale && x->memory &&
                x->bytes == bytes)
                break;
        if (x) {
            if (!x->mem_refs && (x->mem_refs = malloc(sizeof *x->mem_refs)) != NULL) *x->mem_refs = 1;
            if (x->mem_refs) { __atomic_add_fetch(x->mem_refs, 1, __ATOMIC_ACQ_REL); refs = x->mem_refs; }
        }
        const VkDeviceMemory shared = refs ? x->memory : VK_NULL_HANDLE;
        const uint32_t xblock = refs ? x->block : 0;
        const uint64_t xalloc = refs ? x->alloc : 0;
        pthread_mutex_unlock(&pd->mu);
        if (refs) {
            uint32_t seed = 0;
            struct nvg_texture *t = NULL;
            int tr = p->owner ? k.seed(k.ctx, p->owner, &seed) : -1;
            if (tr) nvg_say(why, why_len, "IOSurface %u plane %u: its seed cannot be read", p->surface, p->plane);
            if (!tr)
                tr = nvg_texture_create_on_memory_ex(d, desc, shared, 0, row, VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT,
                                                     &t, why, why_len);
            struct nvg_surface_texture *st = (!tr && t) ? calloc(1, sizeof *st) : NULL;
            if (!st) {
                if (t) nvg_texture_destroy(d, t);
                __atomic_sub_fetch(refs, 1, __ATOMIC_ACQ_REL);   /* the first texture still holds it: never 0 here */
                if (!tr) nvg_say(why, why_len, "no memory");
                return tr ? tr : VK_ERROR_OUT_OF_HOST_MEMORY;
            }
            st->tex = t; st->memory = shared; st->mem_refs = refs; st->surface = p->surface; st->plane = p->plane;
            st->bytes = bytes; st->owner = p->owner; st->seed = seed; st->block = xblock; st->alloc = xalloc; st->mtype = type;
            if (k.log) {
                char line[160];
                snprintf(line, sizeof line, "IOSurface %u plane %u: another texture on the memory this process imported already",
                         p->surface, p->plane);
                k.log(k.ctx, line);
            }
            pthread_mutex_lock(&pd->mu);
            st->next = pd->list; pd->list = st;
            pd->st.textures++;
            pthread_mutex_unlock(&pd->mu);
            *out = st;
            return 0;
        }
    }
    idle_trim(d, pd, 0);
    {
        struct idle_import *e = NULL;
        pthread_mutex_lock(&pd->mu);
        for (struct idle_import **pp = &pd->idle; *pp; pp = &(*pp)->next) {
            struct idle_import *x = *pp;
            if (x->surface == p->surface && x->plane == p->plane && x->bytes == bytes && x->alloc >= alloc && !x->stale) {
                *pp = x->next; e = x; break;
            }
        }
        pthread_mutex_unlock(&pd->mu);
        if (e) {
            struct nvg_texture *t = NULL;
            const int tr = nvg_texture_create_on_memory_ex(d, desc, e->memory, 0, row,
                                                           VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT, &t, why, why_len);
            struct nvg_surface_texture *st = (!tr && t) ? calloc(1, sizeof *st) : NULL;
            if (st) {
                /* seed as the memory last saw it: a CPU write since then is granted again at the first commit */
                st->tex = t; st->memory = e->memory; st->surface = p->surface; st->plane = p->plane; st->bytes = bytes;
                st->alloc = e->alloc; st->owner = p->owner; st->seed = e->seed; st->block = e->block; st->mtype = type;
                if (k.surface_release) k.surface_release(k.ctx, e->owner);
                free(e);
                pthread_mutex_lock(&pd->mu);
                st->next = pd->list; pd->list = st;
                pd->st.textures++;
                pthread_mutex_unlock(&pd->mu);
                *out = st;
                return 0;
            }
            if (t) nvg_texture_destroy(d, t);
            if (nvg_dev_defer_fn(d, free_memory, (void *)e->memory)) { d->vk.DeviceWaitIdle(d->dev); free_memory(d, (void *)e->memory); }
            if (k.surface_release) k.surface_release(k.ctx, e->owner);
            free(e);
        }
    }
    /* The driver's LINEAR image may need more than the plane's bytes: its height is padded (a 1920x1080 BGRA8 image
     * takes 7680 x 1152 bytes on the RTX 5050, 15th K1). Vulkan binds an image only to memory of its full size, so the
     * grant asks NVGA for that much, rounded to a page (NVGA rounds its reservation); the IOSurface's visible size does not change. A plane whose
     * video memory an earlier grant already made smaller cannot grow: refused here, before anything else. */
    uint64_t need = ((alloc > bytes ? alloc : bytes) + NVG_PRESENT_GRANT_ALIGN - 1) / NVG_PRESENT_GRANT_ALIGN * NVG_PRESENT_GRANT_ALIGN;
    {
        struct nvga_surf_state s0 = { .surface = p->surface, .plane = p->plane, .status = UINT32_MAX };
        const int s0e = k.surf_state(k.ctx, &s0);
        /* NVGA 0.6.43: a plane whose video memory has the driver's rows (pitch > bytes_per_row) was reserved at pitch x
         * height, rounded to 64 KiB, while bytes stays the IOSurface's (K1 17-dic: 15x888 refused, 113664 vs 57344) */
        if (!s0e && s0.status == NVGA_ST_OK && s0.pitch_valid && s0.pitch > p->bytes_per_row) {
            const uint64_t pv = ((uint64_t) s0.pitch * p->height + 0xffffull) & ~0xffffull;
            if (pv > s0.bytes) s0.bytes = pv;
        }
        if (!s0e && s0.status == NVGA_ST_OK && s0.bytes && s0.bytes < alloc) {
            pthread_mutex_lock(&pd->mu); pd->st.import_refused++; pthread_mutex_unlock(&pd->mu);
            nvg_say(why, why_len, "IOSurface %u plane %u: the driver's LINEAR image needs alloc %llu vs granted %llu (the plane's video "
                    "memory was made at that size by an earlier grant; %u bytes a row x %u rows)", p->surface, p->plane,
                    (unsigned long long)alloc, (unsigned long long)s0.bytes, p->bytes_per_row, p->height);
            return -1;
        }
        /* a plane an earlier grant (another process, NVGA's CPU cache) already made at least as large as the image needs is
         * asked at exactly that size: NVGA does not grow or shrink a reservation (23rd K1: asked 65536 vs 28672 refused) */
        if (!s0e && s0.status == NVGA_ST_OK && s0.bytes >= alloc) need = s0.bytes;
    }
    const uint64_t granted = need;
    /* the seed before the grant: a CPU write that races with it is granted again at the next commit */
    uint32_t seed = 0;
    if (!p->owner) { nvg_say(why, why_len, "IOSurface %u plane %u: no surface to read its seed from", p->surface, p->plane); return -1; }
    const int se0 = k.seed(k.ctx, p->owner, &seed);
    if (se0) { nvg_say(why, why_len, "IOSurface %u plane %u: its seed cannot be read (errno %d)", p->surface, p->plane, se0); return -1; }
    int fd = -1;
    int e = k.vram_fd(k.ctx, p->surface, p->plane, need, alloc, type, &fd);
    if (e || fd < 0) {
        pthread_mutex_lock(&pd->mu); pd->st.import_refused++; pthread_mutex_unlock(&pd->mu);
        nvg_say(why, why_len, "IOSurface %u plane %u: no descriptor for its video memory (errno %d)", p->surface, p->plane, e);
        return -1;
    }
    VkDeviceMemory mem = VK_NULL_HANDLE;
    VkResult r = (VkResult)nvg_present_import_fd(d, fd, alloc, type, &mem);
    if (r) {
        k.vram_fd_close(k.ctx, fd);
        /* the grant happens inside the import: NVGA's view of the plane says why it was refused, when it has one */
        struct nvga_surf_state s = { .surface = p->surface, .plane = p->plane };
        const int se = k.surf_state(k.ctx, &s);
        pthread_mutex_lock(&pd->mu); pd->st.import_refused++; if (!se && s.status) pd->st.last_status = s.status; pthread_mutex_unlock(&pd->mu);
        nvg_say(why, why_len, "IOSurface %u plane %u: the driver refused the import of its video memory (%d; NVGA status 0x%x; alloc "
                "%llu vs granted %llu, asked %llu)", p->surface, p->plane, r, se ? 0u : s.status, (unsigned long long)alloc,
                (unsigned long long)(se ? 0 : s.bytes), (unsigned long long)need);
        return r;
    }
    struct nvg_texture *t = NULL;
    int tr = nvg_texture_create_on_memory_ex(d, desc, mem, 0, row, VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT,
                                             &t, why, why_len);
    if (tr || !t) { d->vk.FreeMemory(d->dev, mem, NULL); return tr ? tr : -1; }
    struct nvg_surface_texture *st = calloc(1, sizeof *st);
    if (!st) { nvg_texture_destroy(d, t); d->vk.FreeMemory(d->dev, mem, NULL); nvg_say(why, why_len, "no memory"); return VK_ERROR_OUT_OF_HOST_MEMORY; }
    st->tex = t; st->memory = mem; st->surface = p->surface; st->plane = p->plane; st->bytes = bytes;
    st->owner = p->owner; st->seed = seed; st->alloc = alloc; st->mtype = type;
    /* the name of the video memory now: a later DIRTY that names it says MOVED once NVGA moved the plane */
    struct nvga_surf_state s = { .surface = p->surface, .plane = p->plane };
    const int sse = k.surf_state(k.ctx, &s);
    if (!sse && s.status == NVGA_ST_OK) st->block = s.block;
    else say_once(pd, LOG_STATE, "IOSurface %u plane %u: NVGA gave no block after the import (status 0x%x)", p->surface, p->plane, s.status);
    /* every import, for the K1 log: what the image takes against what NVGA gave */
    if (k.log) {
        char line[200];
        snprintf(line, sizeof line, "IOSurface %u plane %u imported: alloc %llu vs granted %llu (NVGA says %llu), %u bytes a row",
                 p->surface, p->plane, (unsigned long long)alloc, (unsigned long long)granted,
                 (unsigned long long)(!sse && s.status == NVGA_ST_OK ? s.bytes : 0), p->bytes_per_row);
        k.log(k.ctx, line);
    }
    pthread_mutex_lock(&pd->mu);
    st->next = pd->list; pd->list = st;
    pd->st.textures++; pd->st.imports++;
    pthread_mutex_unlock(&pd->mu);
    *out = st;
    return 0;
}



static void say_more(char *why, size_t n, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
static void say_more(char *why, size_t n, const char *fmt, ...)
{
    const size_t used = why ? strlen(why) : 0;
    if (!why || used + 1 >= n) return;
    va_list a; va_start(a, fmt); vsnprintf(why + used, n - used, fmt, a); va_end(a);
}

int nvg_present_texture_create(struct nvg_device *d, const struct nvg_texture_desc *desc, const struct nvg_surface_plane *p,
                               struct nvg_surface_texture **out, char *why, size_t why_len)
{
    NVG_GATE(d);
    int tried = 0;
    const int r = exact_create(d, desc, p, out, &tried, why, why_len);
    if (!r) return 0;   /* (VK_ERROR_OUT_OF_HOST_MEMORY is -1 too: a refusal and no memory look alike here) */
    struct present_dev *pd = pd_of(d, 0);
    if (!pd) return r;
    pthread_mutex_lock(&pd->mu);
    const struct nvg_present_kernel k = pd->k;
    const int attached = pd->attached;
    pthread_mutex_unlock(&pd->mu);
    char prior[512];
    snprintf(prior, sizeof prior, "%s", why && why[0] ? why : "refused");
    /* P3: nothing here is NVGA's, so a plane NVGA cannot hold still gets a texture (SkyLight aborts on nil) */
    if (attached && k.seed && k.cpu_begin && k.cpu_end) {
        char why3[256] = "";
        const int r3 = p3_create(d, pd, &k, desc, p, prior, out, why3, sizeof why3);
        if (!r3) {
            if (why && why_len) nvg_say(why, why_len, "ok (CPU route)");
            return 0;
        }
        say_more(prior, sizeof prior, "; the CPU route failed too: %s", why3);
    }
    if (why && why_len) nvg_say(why, why_len, "%s", prior);
    return r;
}

static void free_memory(struct nvg_device *d, void *arg) { d->vk.FreeMemory(d->dev, (VkDeviceMemory)arg, NULL); }

