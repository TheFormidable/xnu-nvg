/* nvg_present_buffers.inc: trozo de nvg_present.c, que lo incluye; no se compila solo. */
/* ---- IOSurface buffers ------------------------------------------------------------------------------------------ */
#define PRESENT_BUFFER_USAGE (VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | \
                              VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT | \
                              VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT)

/* A VkBuffer (OPAQUE_FD, device address) on plane p's video memory, by the same grant as a texture: bytes_per_row x
 * height bytes, registered with the device (foreign). *mem the imported memory, *seed the plane's seed before the grant,
 * *block NVGA's name of the memory (0: not known). 0, a VkResult (< 0) or -1 (why). */
static int import_plane_buffer(struct nvg_device *d, struct present_dev *pd, const struct nvg_present_kernel *k,
                               const struct nvg_surface_plane *p, uint32_t row, void *contents, struct nvg_buffer **out, VkDeviceMemory *out_mem,
                               uint32_t *out_seed, uint32_t *out_block, char *why, size_t why_len)
{
    *out = NULL; *out_mem = VK_NULL_HANDLE; *out_seed = 0; *out_block = 0;
    const uint64_t bytes = (uint64_t)row * p->height;   /* the video memory's rows (vram_row) */
    if (!bytes) { nvg_say(why, why_len, "IOSurface %u: no bytes in plane %u", p->surface, p->plane); return -1; }
    if (!p->owner) { nvg_say(why, why_len, "IOSurface %u: no surface to read its seed from", p->surface); return -1; }
    /* the driver must import an opaque fd into a buffer of these usages (the same question the image path asks) */
    PFN_vkGetPhysicalDeviceExternalBufferProperties ebp =
        (PFN_vkGetPhysicalDeviceExternalBufferProperties)nvg_dev_iproc(d, "vkGetPhysicalDeviceExternalBufferProperties");
    if (!ebp) { nvg_say(why, why_len, "the driver has no vkGetPhysicalDeviceExternalBufferProperties"); return -1; }
    {
        VkPhysicalDeviceExternalBufferInfo ei = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_BUFFER_INFO, NULL, 0,
                                                  PRESENT_BUFFER_USAGE, VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT };
        VkExternalBufferProperties ep = { VK_STRUCTURE_TYPE_EXTERNAL_BUFFER_PROPERTIES, NULL, { 0, 0, 0 } };
        ebp(nvg_device_physical(d), &ei, &ep);
        if (!(ep.externalMemoryProperties.externalMemoryFeatures & VK_EXTERNAL_MEMORY_FEATURE_IMPORTABLE_BIT)) {
            nvg_say(why, why_len, "the driver cannot import an opaque fd into a buffer (features 0x%x)",
                    ep.externalMemoryProperties.externalMemoryFeatures);
            return -1;
        }
    }
    struct nvg_buffer *b = calloc(1, sizeof *b);   /* freed by the device's buffer release (foreign) */
    if (!b) { nvg_say(why, why_len, "no memory"); return VK_ERROR_OUT_OF_HOST_MEMORY; }
    /* the buffer names the handle type its memory is imported with (VUID-vkBindBufferMemory-memory-02727) */
    VkExternalMemoryBufferCreateInfo eb = { VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_BUFFER_CREATE_INFO, NULL,
                                            VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT };
    VkBufferCreateInfo bi = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, &eb, 0, bytes, PRESENT_BUFFER_USAGE,
                              VK_SHARING_MODE_EXCLUSIVE, 0, NULL };
    VkResult r = d->vk.CreateBuffer(d->dev, &bi, NULL, &b->buffer);
    if (r) { free(b); nvg_say(why, why_len, "vkCreateBuffer of %llu bytes: %d", (unsigned long long)bytes, r); return r; }
    VkMemoryRequirements mr;
    d->vk.GetBufferMemoryRequirements(d->dev, b->buffer, &mr);
    const int type = nvg_dev_pick_type(d, mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0, 0);
    if (type < 0) {
        d->vk.DestroyBuffer(d->dev, b->buffer, NULL); free(b);
        nvg_say(why, why_len, "no device-local memory type for a buffer (bits 0x%x)", mr.memoryTypeBits);
        return -1;
    }
    const uint64_t alloc = mr.size;
    uint64_t need = ((alloc > bytes ? alloc : bytes) + NVG_PRESENT_GRANT_ALIGN - 1) / NVG_PRESENT_GRANT_ALIGN * NVG_PRESENT_GRANT_ALIGN;
    {
        struct nvga_surf_state s0 = { .surface = p->surface, .plane = p->plane, .status = UINT32_MAX };
        const int s0e = k->surf_state(k->ctx, &s0);
        if (!s0e && s0.status == NVGA_ST_OK && s0.bytes && s0.bytes < alloc) {
            d->vk.DestroyBuffer(d->dev, b->buffer, NULL); free(b);
            pthread_mutex_lock(&pd->mu); pd->st.import_refused++; pthread_mutex_unlock(&pd->mu);
            nvg_say(why, why_len, "IOSurface %u plane %u: the buffer needs alloc %llu vs granted %llu (made at that size by an "
                    "earlier grant)", p->surface, p->plane, (unsigned long long)alloc, (unsigned long long)s0.bytes);
            return -1;
        }
        /* a plane an earlier grant (another process, NVGA's CPU cache) already made at least as large as the image needs is
         * asked at exactly that size: NVGA does not grow or shrink a reservation (23rd K1: asked 65536 vs 28672 refused) */
        if (!s0e && s0.status == NVGA_ST_OK && s0.bytes >= alloc) need = s0.bytes;
    }
    uint32_t seed = 0;
    const int se0 = k->seed(k->ctx, p->owner, &seed);
    if (se0) {
        d->vk.DestroyBuffer(d->dev, b->buffer, NULL); free(b);
        nvg_say(why, why_len, "IOSurface %u: its seed cannot be read (errno %d)", p->surface, se0);
        return -1;
    }
    int fd = -1;
    const int e = k->vram_fd(k->ctx, p->surface, p->plane, need, alloc, (uint32_t)type, &fd);
    if (e || fd < 0) {
        d->vk.DestroyBuffer(d->dev, b->buffer, NULL); free(b);
        pthread_mutex_lock(&pd->mu); pd->st.import_refused++; pthread_mutex_unlock(&pd->mu);
        nvg_say(why, why_len, "IOSurface %u plane %u: no descriptor for its video memory (errno %d)", p->surface, p->plane, e);
        return -1;
    }
    /* a buffer's gpuAddress needs memory allocated with the device-address flag: nvg_present_import_fd has none */
    VkImportMemoryFdInfoKHR imp = { VK_STRUCTURE_TYPE_IMPORT_MEMORY_FD_INFO_KHR, NULL, VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT, fd };
    VkMemoryAllocateFlagsInfo fl = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO, &imp, VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT, 0 };
    VkMemoryAllocateInfo ai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, &fl, alloc, (uint32_t)type };
    VkDeviceMemory mem = VK_NULL_HANDLE;
    if ((r = d->vk.AllocateMemory(d->dev, &ai, NULL, &mem))) {
        k->vram_fd_close(k->ctx, fd);
        d->vk.DestroyBuffer(d->dev, b->buffer, NULL); free(b);
        struct nvga_surf_state s = { .surface = p->surface, .plane = p->plane };
        const int se = k->surf_state(k->ctx, &s);
        pthread_mutex_lock(&pd->mu); pd->st.import_refused++; if (!se && s.status) pd->st.last_status = s.status; pthread_mutex_unlock(&pd->mu);
        nvg_say(why, why_len, "IOSurface %u plane %u: the driver refused the import of its video memory as a buffer (%d; NVGA status "
                "0x%x; alloc %llu vs granted %llu, asked %llu)", p->surface, p->plane, r, se ? 0u : s.status, (unsigned long long)alloc,
                (unsigned long long)(se ? 0 : s.bytes), (unsigned long long)need);
        return r;
    }
    if ((r = d->vk.BindBufferMemory(d->dev, b->buffer, mem, 0))) {
        d->vk.DestroyBuffer(d->dev, b->buffer, NULL); free(b); d->vk.FreeMemory(d->dev, mem, NULL);
        nvg_say(why, why_len, "IOSurface %u: vkBindBufferMemory: %d", p->surface, r);
        return r;
    }
    VkBufferDeviceAddressInfo bai = { VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO, NULL, b->buffer };
    b->address = d->vk.GetBufferDeviceAddress(d->dev, &bai);
    b->contents = contents;
    b->length = bytes;
    b->storage = NVG_STORAGE_SHARED;
    b->foreign = NVG_BUF_IMPORT;
    b->al.memory = (uint64_t)mem; b->al.offset = 0; b->al.size = alloc; b->al.memory_type = (uint32_t)type;
    if ((r = nvg_dev_buffer_register(d, b))) {   /* on failure it destroyed the VkBuffer and freed b */
        d->vk.FreeMemory(d->dev, mem, NULL);
        nvg_say(why, why_len, "out of resource ids");
        return r;
    }
    struct nvga_surf_state s = { .surface = p->surface, .plane = p->plane };
    const int sse = k->surf_state(k->ctx, &s);
    if (!sse && s.status == NVGA_ST_OK) *out_block = s.block;
    else say_once(pd, LOG_STATE, "IOSurface %u plane %u: NVGA gave no block after the import (status 0x%x)", p->surface, p->plane, s.status);
    if (k->log) {
        char line[200];
        snprintf(line, sizeof line, "IOSurface %u plane %u imported as a buffer of %llu bytes: alloc %llu vs granted %llu (NVGA says %llu)",
                 p->surface, p->plane, (unsigned long long)bytes, (unsigned long long)alloc, (unsigned long long)need,
                 (unsigned long long)(!sse && s.status == NVGA_ST_OK ? s.bytes : 0));
        k->log(k->ctx, line);
    }
    *out = b; *out_mem = mem; *out_seed = seed;
    return 0;
}

/* the list entry for a buffer or a copy-route texture, or the import's release when there is no memory for one */
static struct nvg_surface_texture *st_make(struct nvg_device *d, struct nvg_buffer *b, VkDeviceMemory mem)
{
    struct nvg_surface_texture *st = calloc(1, sizeof *st);
    if (st) return st;
    nvg_buffer_destroy(d, b);
    if (nvg_dev_defer_fn(d, free_memory, (void *)mem)) { d->vk.DeviceWaitIdle(d->dev); free_memory(d, (void *)mem); }
    return NULL;
}

int nvg_present_buffer_create(struct nvg_device *d, const struct nvg_surface_plane *p, void *contents,
                              struct nvg_surface_texture **out, char *why, size_t why_len)
{
    NVG_GATE(d);
    *out = NULL;
    struct present_dev *pd = pd_of(d, 1);
    if (!pd) { nvg_say(why, why_len, "no memory"); return VK_ERROR_OUT_OF_HOST_MEMORY; }
    pthread_mutex_lock(&pd->mu);
    const int attached = pd->full;
    const struct nvg_present_kernel k = pd->k;
    pthread_mutex_unlock(&pd->mu);
    if (!attached) { nvg_say(why, why_len, "no NVGAccelerator: IOSurface video memory is reached only through it"); return -1; }
    if (!d->caps.external_memory_fd) { nvg_say(why, why_len, "the driver lacks VK_KHR_external_memory_fd"); return -1; }
    if (p->planes > 1) {
        nvg_say(why, why_len, "IOSurface %u has %u planes: NVGA keeps each plane's video memory apart, so a buffer over the "
                "whole surface is not one import", p->surface, p->planes);
        return -1;
    }
    if (p->plane) { nvg_say(why, why_len, "IOSurface %u: no plane %u", p->surface, p->plane); return -1; }
    struct nvg_buffer *b = NULL; VkDeviceMemory mem = VK_NULL_HANDLE; uint32_t seed = 0, block = 0;
    /* NVGA 0.6.43: a buffer is the plane's bytes as the IOSurface lays them out; video memory of the driver's rows is
     * not that (the reference driver has no IOSurface buffers at all) */
    const uint32_t row = vram_row(&k, p);
    if (row != p->bytes_per_row) {
        nvg_say(why, why_len, "IOSurface %u: its video memory has rows of %u bytes (the driver's), not the surface's %u: a buffer "
                "would not see the surface's bytes", p->surface, row, p->bytes_per_row);
        return -1;
    }
    const int r = import_plane_buffer(d, pd, &k, p, row, contents, &b, &mem, &seed, &block, why, why_len);
    if (r) return r;
    struct nvg_surface_texture *st = st_make(d, b, mem);
    if (!st) { nvg_say(why, why_len, "no memory"); return VK_ERROR_OUT_OF_HOST_MEMORY; }
    st->buf = b; st->memory = mem; st->surface = p->surface; st->plane = 0; st->bytes = b->length;
    st->owner = p->owner; st->seed = seed; st->block = block;
    pthread_mutex_lock(&pd->mu);
    st->next = pd->list; pd->list = st;
    pd->st.textures++; pd->st.buffers++; pd->st.imports++;
    pthread_mutex_unlock(&pd->mu);
    *out = st;
    return 0;
}

/* out of the device's list (the commit hook no longer sees it), then its resource, then the memory after it */
static void st_unlink(struct nvg_device *d, struct nvg_surface_texture *st)
{
    struct present_dev *pd = pd_of(d, 0);
    if (!pd) return;
    pthread_mutex_lock(&pd->mu);
    for (struct nvg_surface_texture **pp = &pd->list; *pp; pp = &(*pp)->next)
        if (*pp == st) { *pp = st->next; pd->st.textures--; if (st->buf) pd->st.buffers--; break; }
    pthread_mutex_unlock(&pd->mu);
}
/* 1: the exact texture's import is kept for the next one of its plane (it owns st->memory now) */
static int idle_keep(struct nvg_device *d, struct nvg_surface_texture *st)
{
    if (!st->tex || st->buf || st->cpu || st->stale || !st->owner || !st->memory) return 0;
    struct present_dev *pd = pd_of(d, 0);
    if (!pd) return 0;
    pthread_mutex_lock(&pd->mu);
    const struct nvg_present_kernel k = pd->k;
    const int closing = pd->closing;
    pthread_mutex_unlock(&pd->mu);
    if (closing || !k.surface_retain || !k.surface_release) return 0;
    struct idle_import *e = calloc(1, sizeof *e);
    if (!e) return 0;
    *e = (struct idle_import){ .memory = st->memory, .surface = st->surface, .plane = st->plane, .block = st->block,
                               .seed = st->seed, .bytes = st->bytes, .alloc = st->alloc, .idle_ns = now_ns(), .owner = st->owner };
    k.surface_retain(k.ctx, e->owner);
    pthread_mutex_lock(&pd->mu);
    e->next = pd->idle; pd->idle = e;
    pthread_mutex_unlock(&pd->mu);
    return 1;
}
/* the idle imports that are stale, older than NVG_PRESENT_P1_KEEP_NS or beyond the newest NVG_PRESENT_P1_KEEP_MAX;
 * force: all of them. Unlinked under the lock, freed after it. */
static void idle_trim(struct nvg_device *d, struct present_dev *pd, int force)
{
    struct idle_import *gone = NULL;
    const uint64_t now = now_ns();
    pthread_mutex_lock(&pd->mu);
    const struct nvg_present_kernel k = pd->k;
    uint32_t kept = 0;
    for (struct idle_import **pp = &pd->idle; *pp;) {
        struct idle_import *x = *pp;
        if (!force && !x->stale && now - x->idle_ns < NVG_PRESENT_P1_KEEP_NS && kept < NVG_PRESENT_P1_KEEP_MAX) {
            kept++; pp = &x->next; continue;
        }
        *pp = x->next; x->next = gone; gone = x;
    }
    pthread_mutex_unlock(&pd->mu);
    while (gone) {
        struct idle_import *x = gone; gone = x->next;
        if (nvg_dev_defer_fn(d, free_memory, (void *)x->memory)) { d->vk.DeviceWaitIdle(d->dev); free_memory(d, (void *)x->memory); }
        if (k.surface_release) k.surface_release(k.ctx, x->owner);
        free(x);
    }
}

void st_free_memory(struct nvg_device *d, struct nvg_surface_texture *st)
{
    if (st->mem_refs) {   /* shared import: only the last texture on it frees the memory */
        if (__atomic_sub_fetch(st->mem_refs, 1, __ATOMIC_ACQ_REL) != 0) { free(st); return; }
        free(st->mem_refs);
    }
    if (idle_keep(d, st)) { free(st); return; }
    /* queued after the resource's release, so it runs after it: the memory outlives what is bound to it */
    if (nvg_dev_defer_fn(d, free_memory, (void *)st->memory)) {
        /* no memory for the entry: the GPU may still use the memory, so it goes once the device is idle */
        d->vk.DeviceWaitIdle(d->dev);
        free_memory(d, (void *)st->memory);
    }
    free(st);
}


/* the entry and its resources now (the GPU may still use them: the releases are deferred) */
static void st_destroy_now(struct nvg_device *d, struct nvg_surface_texture *st)
{
    st_unlink(d, st);
    if (st->tex) nvg_texture_destroy(d, st->tex);   /* its image and views by the textures package's deferred release */
    if (st->buf) nvg_buffer_destroy(d, st->buf);    /* foreign: the device's deferred release leaves the memory alone */
    st_free_memory(d, st);
}

void nvg_present_texture_destroy(struct nvg_device *d, struct nvg_surface_texture *st)
{
    NVG_GATE(d);
    if (!st) return;
    if (st->cpu) {   /* a P3 image is shared and kept: the texture lets go of it, the cache frees it later */
        struct present_dev *pd = pd_of(d, 0);
        if (pd) p3_unuse(d, pd, st);
        return;
    }
    st_destroy_now(d, st);
}

int nvg_present_buffer_view_create(struct nvg_device *d, const struct nvg_texture_desc *desc, struct nvg_buffer *buf,
                                   uint64_t off, uint32_t bytes_per_row, struct nvg_buffer_view **out, char *why, size_t why_len)
{
    NVG_GATE(d);
    *out = NULL;
    struct present_dev *pd = pd_of(d, 0);
    if (!pd || !pd->attached) { nvg_say(why, why_len, "presentation is not attached (no commit hook for the copies)"); return -1; }
    uint32_t vk = 0, bpe = 0, bw = 0, bh = 0; const char *name = "?";
    if (nvg_present_format(desc->pixel_format, &vk, &bpe, &bw, &bh, &name) || !vk || bw != 1 || bh != 1 || !bpe) {
        nvg_say(why, why_len, "pixel format %u cannot be copied by rows", desc->pixel_format); return -1;
    }
    /* only a plain 2D colour image: a texture buffer (MTLTextureTypeTextureBuffer) has no VkImage to copy into, and a
     * copy to a null image crashed the driver in the app's process (Electron's GPU process, SIGSEGV, K1 0650) */
    if (desc->type != NVG_TEX_2D || desc->mip_levels > 1 || desc->array_length > 1 || desc->sample_count > 1 ||
        desc->depth > 1 || !desc->width || !desc->height) {
        nvg_say(why, why_len, "%s: only one 2D image, one mip level, one sample (type %u)", name, desc->type); return -1;
    }
    const uint64_t last = (uint64_t)bytes_per_row * (desc->height - 1) + (uint64_t)desc->width * bpe;
    if (bytes_per_row % bpe || off % bpe || bytes_per_row / bpe < desc->width || off > buf->length || last > buf->length - off) {
        nvg_say(why, why_len, "%s %ux%u at offset %llu, %u bytes a row, does not fit the buffer of %llu bytes (or is not in texels)",
                name, desc->width, desc->height, (unsigned long long)off, bytes_per_row, (unsigned long long)buf->length);
        return -1;
    }
    struct nvg_buffer_view *v = calloc(1, sizeof *v);
    if (!v) { nvg_say(why, why_len, "no memory"); return VK_ERROR_OUT_OF_HOST_MEMORY; }
    struct nvg_texture_desc pd_desc = *desc;
    pd_desc.storage = NVG_STORAGE_PRIVATE;   /* the image is the device's own; the buffer keeps the bytes the CPU sees */
    int r = nvg_texture_create(d, &pd_desc, &v->tex, why, why_len);
    if (r || !v->tex) { free(v); return r ? r : -1; }
    if (!v->tex->image || v->tex->aspect != VK_IMAGE_ASPECT_COLOR_BIT) {
        nvg_texture_destroy(d, v->tex); free(v);
        nvg_say(why, why_len, "%s: not a colour image the rows can be copied into", name); return -1;
    }
    v->buf = buf; v->off = off; v->row_texels = bytes_per_row / bpe;
    pthread_mutex_lock(&pd->mu);
    v->next = pd->views; pd->views = v;
    pthread_mutex_unlock(&pd->mu);
    *out = v;
    return 0;
}
int nvg_present_cpu_source_add(struct nvg_device *d, struct nvg_texture *tex, void (*refresh)(void *), void *arg,
                               struct nvg_cpu_source **out, char *why, size_t why_len)
{
    *out = NULL;
    struct present_dev *pd = pd_of(d, 0);
    if (!pd || !pd->attached) { nvg_say(why, why_len, "presentation is not attached (no commit hook for the refresh)"); return -1; }
    if (!tex || !refresh) { nvg_say(why, why_len, "no texture or no refresh"); return -1; }
    struct nvg_cpu_source *c = calloc(1, sizeof *c);
    if (!c) { nvg_say(why, why_len, "no memory"); return VK_ERROR_OUT_OF_HOST_MEMORY; }
    c->tex = tex; c->refresh = refresh; c->arg = arg;
    pthread_mutex_lock(&pd->mu);
    c->next = pd->cpu_sources; pd->cpu_sources = c;
    pthread_mutex_unlock(&pd->mu);
    *out = c;
    return 0;
}
void nvg_present_cpu_source_remove(struct nvg_device *d, struct nvg_cpu_source *c)
{
    if (!c) return;
    struct present_dev *pd = pd_of(d, 0);
    if (pd) {
        pthread_mutex_lock(&pd->mu);
        for (struct nvg_cpu_source **pp = &pd->cpu_sources; *pp; pp = &(*pp)->next) if (*pp == c) { *pp = c->next; break; }
        pthread_mutex_unlock(&pd->mu);
    }
    free(c);
}
/* the CPU-made textures this command buffer uses, brought up to date before it is committed (their replace waits for its
 * own copy, so the image holds the samples before this command buffer's first use) */
static void cpu_sources_refresh(struct present_dev *pd, struct nvg_hz *local)
{
    struct { void (*fn)(void *); void *arg; } q[32];
    size_t n = 0;
    pthread_mutex_lock(&pd->mu);
    for (struct nvg_cpu_source *c = pd->cpu_sources; c && n < sizeof q / sizeof *q; c = c->next)
        if (nvg_hz_written(local, c->tex->rid) >= 0) { q[n].fn = c->refresh; q[n++].arg = c->arg; }
    pthread_mutex_unlock(&pd->mu);
    for (size_t i = 0; i < n; i++) q[i].fn(q[i].arg);
}
struct nvg_texture *nvg_present_buffer_view_texture(struct nvg_buffer_view *v) { return v ? v->tex : NULL; }
void nvg_present_buffer_view_destroy(struct nvg_device *d, struct nvg_buffer_view *v)
{
    NVG_GATE(d);
    if (!v) return;
    struct present_dev *pd = pd_of(d, 0);
    if (pd) {
        pthread_mutex_lock(&pd->mu);
        for (struct nvg_buffer_view **pp = &pd->views; *pp; pp = &(*pp)->next) if (*pp == v) { *pp = v->next; break; }
        pthread_mutex_unlock(&pd->mu);
    }
    nvg_texture_destroy(d, v->tex);   /* deferred until the GPU is done with it */
    free(v);
}

void nvg_present_buffer_forget(struct nvg_device *d, struct nvg_surface_texture *st)
{
    if (!st) return;
    st_unlink(d, st);
    st_free_memory(d, st);   /* the owner's nvg_buffer_destroy comes next; vkFreeMemory first is valid, both after the GPU */
}

