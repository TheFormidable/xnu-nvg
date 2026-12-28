/* SPDX-License-Identifier: GPL-3.0-only */
/* nvg-core heaps (nvg_heap.h). */
#include "nvg_heap.h"
#include "nvg_heap_math.h"
#include "nvg_texture_pkg.h"
#include <stdlib.h>
#include <string.h>

#define HEAP_GRAIN NVG_HEAP_GRAIN     /* a heap's size and memory alignment: the GMMU's big page */

struct range { uint64_t off, size; };
/* a piece of the heap's memory: chunks [first, first + n) of the heap, one allocation; live = resources bound in it */
struct seg { struct nvg_allocation al; uint8_t *map; uint64_t first, n, bytes; uint64_t live; };
struct nvg_heap {
    struct nvg_device *d;
    struct nvg_heap_info info;
    int lazy;                         /* automatic heap of NVG_HEAP_LAZY_MIN or more: memory taken piece by piece */
    uint64_t chunk, nchunks;          /* lazy: NVG_HEAP_CHUNK and size / chunk; else one chunk, the heap's size */
    struct seg **segs;                /* per chunk: the piece backing it, or NULL (lazy, nothing there yet) */
    uint64_t allocated;               /* bytes of memory the pieces hold */
    uint32_t type;                    /* memory type */
    int textures_ok;                  /* optimal images can live in this memory type */
    pthread_mutex_t mu;
    struct range *free; size_t nfree, capfree;   /* automatic: free ranges, by offset */
    uint64_t used;
    atomic_int refs;                  /* the owner + every live resource */
};
struct hres { struct nvg_heap *h; uint64_t off, size; int aliasable; };

/* ---- the automatic heap's ranges ------------------------------------------------------------------------------------ */
static uint64_t up(uint64_t v, uint64_t a) { return (v + a - 1) / a * a; }
/* where a resource can go in free range i, or UINT64_MAX. A lazy heap keeps a resource of a piece or less inside one
 * piece, and gives a larger one whole pieces nothing backs yet (one allocation for all of them). */
static uint64_t range_fit(const struct nvg_heap *h, size_t i, uint64_t size, uint64_t align)
{
    const struct range *r = &h->free[i];
    uint64_t o = up(r->off, align);
    for (;;) {
        if (o < r->off || o - r->off > r->size || r->size - (o - r->off) < size) return UINT64_MAX;
        if (!h->lazy) return o;
        if (size <= h->chunk) {
            uint64_t c = o / h->chunk;
            if ((o + size - 1) / h->chunk == c) return o;
            o = up((c + 1) * h->chunk, align);
            continue;
        }
        uint64_t a = up(up(o, h->chunk), align);
        if (a != o) { if (a < o) return UINT64_MAX; o = a; continue; }
        uint64_t c0 = o / h->chunk, c1 = (o + size - 1) / h->chunk, k = c0;
        while (k <= c1 && !h->segs[k]) k++;
        if (k > c1) return o;
        o = up((k + 1) * h->chunk, align);
    }
}
static int range_take(struct nvg_heap *h, uint64_t size, uint64_t align, uint64_t *off)
{
    for (size_t i = 0; i < h->nfree; i++) {
        struct range *r = &h->free[i];
        uint64_t o = range_fit(h, i, size, align);
        if (o == UINT64_MAX) continue;
        uint64_t head = o - r->off, tail = r->size - head - size;
        if (head && tail) {
            if (nvg_grow((void **)&h->free, &h->capfree, h->nfree + 1, sizeof *h->free)) return -1;
            r = &h->free[i];
            memmove(&h->free[i + 2], &h->free[i + 1], (h->nfree - i - 1) * sizeof *h->free);
            h->free[i + 1] = (struct range){ o + size, tail };
            r->size = head;
            h->nfree++;
        } else if (head) r->size = head;
        else if (tail) { r->off = o + size; r->size = tail; }
        else { memmove(&h->free[i], &h->free[i + 1], (h->nfree - i - 1) * sizeof *h->free); h->nfree--; }
        *off = o;
        return 0;
    }
    return 1;
}
static void range_give(struct nvg_heap *h, uint64_t off, uint64_t size)
{
    size_t i = 0;
    while (i < h->nfree && h->free[i].off < off) i++;
    int prev = i > 0 && h->free[i - 1].off + h->free[i - 1].size == off;
    int next = i < h->nfree && off + size == h->free[i].off;
    if (prev && next) {
        h->free[i - 1].size += size + h->free[i].size;
        memmove(&h->free[i], &h->free[i + 1], (h->nfree - i - 1) * sizeof *h->free);
        h->nfree--;
    } else if (prev) h->free[i - 1].size += size;
    else if (next) { h->free[i].off = off; h->free[i].size += size; }
    else if (!nvg_grow((void **)&h->free, &h->capfree, h->nfree + 1, sizeof *h->free)) {
        memmove(&h->free[i + 1], &h->free[i], (h->nfree - i) * sizeof *h->free);
        h->free[i] = (struct range){ off, size };
        h->nfree++;
    }   /* no memory: the range stays lost until the heap goes, which is only less room */
}

/* ---- life ---------------------------------------------------------------------------------------------------------- */
/* the piece for chunks [c, c + n): 0, or the allocator's error (h->mu held) */
static int seg_new(struct nvg_heap *h, uint64_t c, uint64_t n)
{
    struct seg *g = calloc(1, sizeof *g);
    if (!g) return VK_ERROR_OUT_OF_HOST_MEMORY;
    void *map = NULL;
    uint64_t bytes = n * h->chunk;
    if (bytes > h->info.size - c * h->chunk) bytes = h->info.size - c * h->chunk;   /* the last piece ends with the heap */
    int r = nvg_dev_alloc_memory(h->d, h->type, bytes, HEAP_GRAIN, &g->al, &map);
    if (r) { free(g); return r; }
    g->map = h->info.storage == NVG_STORAGE_PRIVATE ? NULL : map;
    g->first = c; g->n = n; g->bytes = bytes;
    for (uint64_t k = 0; k < n; k++) h->segs[c + k] = g;
    h->allocated += bytes;
    return 0;
}
static void seg_free(struct nvg_heap *h, struct seg *g)
{
    for (uint64_t k = 0; k < g->n; k++) h->segs[g->first + k] = NULL;
    h->allocated -= g->bytes;
    nvg_dev_free_memory(h->d, &g->al);
    free(g);
}
/* a resource at [off, off + size) takes its memory: the piece there, made now when nothing backs it (h->mu held) */
static int back(struct nvg_heap *h, uint64_t off, uint64_t size, struct seg **out)
{
    uint64_t c = off / h->chunk;
    if (!h->segs[c]) { int r = seg_new(h, c, (off + size - 1) / h->chunk - c + 1); if (r) return r; }
    *out = h->segs[c];
    (*out)->live++;
    return 0;
}
/* a resource there is gone and the GPU is done with it: a lazy heap's piece goes back with its last one */
static void unback(struct nvg_heap *h, uint64_t off)
{
    pthread_mutex_lock(&h->mu);
    struct seg *g = h->segs[off / h->chunk];
    if (g && g->live && !--g->live && h->lazy) seg_free(h, g);
    pthread_mutex_unlock(&h->mu);
}
static void heap_free(struct nvg_device *d, void *arg)
{
    struct nvg_heap *h = arg;
    (void)d;
    for (uint64_t c = 0; c < h->nchunks; c++) if (h->segs[c]) seg_free(h, h->segs[c]);
    free(h->segs);
    pthread_mutex_destroy(&h->mu);
    free(h->free);
    free(h);
}
/* called once the GPU is done with whatever held the reference (or by the owner) */
static void heap_unref(struct nvg_device *d, struct nvg_heap *h, int gpu_done)
{
    if (atomic_fetch_sub(&h->refs, 1) != 1) return;
    if (gpu_done) { heap_free(d, h); return; }
    if (nvg_dev_defer_fn(d, heap_free, h)) { d->vk.DeviceWaitIdle(d->dev); heap_free(d, h); }
}

int nvg_heap_create(struct nvg_device *d, const struct nvg_heap_info *info, struct nvg_heap **out, char *why, size_t n)
{
    if (!d) { *out = NULL; nvg_say(why, n, "no GPU device"); return -1; }
    NVG_GATE(d);
    *out = NULL;
    nvg_say(why, n, "ok");
    struct tdev *td = nvg_tex_dev(d);
    if (!td) { nvg_say(why, n, "the driver lacks an image entry point, or no memory"); return VK_ERROR_INITIALIZATION_FAILED; }
    if (info->type == NVG_HEAP_SPARSE) {
        nvg_say(why, n, "MTLHeapTypeSparse: the tile binds exist (nvg_sparse.c), the queue has no vkQueueBindSparse path yet; not implemented");
        return -1;
    }
    if (info->type > NVG_HEAP_SPARSE) { nvg_say(why, n, "unknown MTLHeapType %u", info->type); return -1; }
    if (info->storage == NVG_STORAGE_MANAGED) { nvg_say(why, n, "a heap cannot be MTLStorageModeManaged (Metal's rule)"); return -1; }
    if (info->storage > NVG_STORAGE_PRIVATE) { nvg_say(why, n, "MTLStorageModeMemoryless heaps need tile memory, which this GPU does not have"); return -1; }
    if (!info->size) { nvg_say(why, n, "heap size 0"); return -1; }
    uint64_t rounded_size;
    if (nvg_heap_round_size(info->size, &rounded_size)) {
        nvg_say(why, n, "heap size overflows 64 KiB alignment");
        return -1;
    }
    struct nvg_heap *h = calloc(1, sizeof *h);
    if (!h) { nvg_say(why, n, "out of memory"); return VK_ERROR_OUT_OF_HOST_MEMORY; }
    h->d = d; h->info = *info;
    h->info.size = rounded_size;
    h->type = nvg_dev_storage_type(d, (int)info->storage);
    {   /* can optimal images live in it? asked of the driver with a typical image */
        VkImageCreateInfo ci = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, NULL, 0, VK_IMAGE_TYPE_2D, VK_FORMAT_R8G8B8A8_UNORM, { 64, 64, 1 },
                                 1, 1, VK_SAMPLE_COUNT_1_BIT, VK_IMAGE_TILING_OPTIMAL,
                                 VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, VK_SHARING_MODE_EXCLUSIVE, 0, NULL,
                                 VK_IMAGE_LAYOUT_UNDEFINED };
        VkDeviceImageMemoryRequirements q = { VK_STRUCTURE_TYPE_DEVICE_IMAGE_MEMORY_REQUIREMENTS, NULL, &ci, 0 };
        VkMemoryRequirements2 r = { VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2, NULL, { 0, 0, 0 } };
        td->vk.GetDeviceImageMemoryRequirements(d->dev, &q, &r);
        h->textures_ok = (r.memoryRequirements.memoryTypeBits >> h->type) & 1;
    }
    /* a large automatic heap takes its memory as resources land in it (Metal places them, so only the used pieces need
     * memory); a placement heap's offsets are the app's, and a small heap is one piece, taken now */
    h->lazy = info->type == NVG_HEAP_AUTOMATIC && h->info.size >= NVG_HEAP_LAZY_MIN;
    h->chunk = h->lazy ? NVG_HEAP_CHUNK : h->info.size;
    h->nchunks = (h->info.size + h->chunk - 1) / h->chunk;
    h->segs = calloc(h->nchunks, sizeof *h->segs);
    if (!h->segs) { free(h); nvg_say(why, n, "out of memory"); return VK_ERROR_OUT_OF_HOST_MEMORY; }
    if (!h->lazy) {
        int r = seg_new(h, 0, 1);
        if (r) { nvg_say(why, n, "heap memory of %llu bytes: %d", (unsigned long long)h->info.size, r); free(h->segs); free(h); return r; }
        h->segs[0]->live = 1;   /* the heap's own: never goes before the heap */
    }
    pthread_mutex_init(&h->mu, NULL);
    atomic_init(&h->refs, 1);
    if (info->type == NVG_HEAP_AUTOMATIC) {
        if (nvg_grow((void **)&h->free, &h->capfree, 1, sizeof *h->free)) {
            heap_free(d, h);
            nvg_say(why, n, "out of memory"); return VK_ERROR_OUT_OF_HOST_MEMORY;
        }
        h->free[0] = (struct range){ 0, h->info.size };
        h->nfree = 1;
    }
    *out = h;
    return 0;
}
void nvg_heap_destroy(struct nvg_device *d, struct nvg_heap *h) { NVG_GATE(d); if (h) heap_unref(d, h, 0); }
uint64_t nvg_heap_size(const struct nvg_heap *h) { return h->info.size; }
uint32_t nvg_heap_type(const struct nvg_heap *h) { return h->info.type; }
uint32_t nvg_heap_storage(const struct nvg_heap *h) { return h->info.storage; }
uint64_t nvg_heap_used(struct nvg_heap *h)
{
    pthread_mutex_lock(&h->mu); uint64_t u = h->used; pthread_mutex_unlock(&h->mu);
    return u;
}
uint64_t nvg_heap_allocated(struct nvg_heap *h)
{
    pthread_mutex_lock(&h->mu); uint64_t a = h->allocated; pthread_mutex_unlock(&h->mu);
    return a;
}
uint64_t nvg_heap_max_available(struct nvg_heap *h, uint64_t align)
{
    if (!align || (align & (align - 1))) return 0;
    uint64_t best = 0;
    pthread_mutex_lock(&h->mu);
    if (h->info.type == NVG_HEAP_PLACEMENT) best = h->info.size > h->used ? h->info.size - h->used : 0;
    for (size_t i = 0; i < h->nfree; i++) {
        uint64_t o = (h->free[i].off + align - 1) / align * align, skip = o - h->free[i].off;
        if (skip < h->free[i].size && h->free[i].size - skip > best) best = h->free[i].size - skip;
    }
    pthread_mutex_unlock(&h->mu);
    return best;
}

/* a range for a resource: automatic (offset NVG_HEAP_AUTO_OFFSET) or the placement heap's offset. 0, or -1 (why) */
struct where { VkDeviceMemory mem; uint64_t at; uint8_t *map; };
static int place(struct nvg_heap *h, uint64_t size, uint64_t align, uint64_t offset, uint64_t *off, struct where *w,
                 char *why, size_t n)
{
    if (h->info.type == NVG_HEAP_AUTOMATIC) {
        if (offset != NVG_HEAP_AUTO_OFFSET) { nvg_say(why, n, "an offset in an automatic heap (Metal places resources there)"); return -1; }
        pthread_mutex_lock(&h->mu);
        int r = range_take(h, size, align, off), e = 0;
        struct seg *g = NULL;
        if (!r && (e = back(h, *off, size, &g)) != 0) range_give(h, *off, size);
        if (!r && !e) {
            h->used += size;
            uint64_t in = *off - g->first * h->chunk;
            *w = (struct where){ (VkDeviceMemory)g->al.memory, g->al.offset + in, g->map ? g->map + in : NULL };
        }
        pthread_mutex_unlock(&h->mu);
        if (r) { nvg_say(why, n, "the heap has no free range of %llu bytes at alignment %llu", (unsigned long long)size, (unsigned long long)align); return -1; }
        if (e) { nvg_say(why, n, "heap memory of %llu bytes for a resource there: %d", (unsigned long long)size, e); return e; }
        return 0;
    }
    if (offset == NVG_HEAP_AUTO_OFFSET) { nvg_say(why, n, "a placement heap needs the resource's offset"); return -1; }
    if (offset % align || offset > h->info.size || size > h->info.size - offset) {
        nvg_say(why, n, "offset %llu (alignment %llu, %llu bytes) does not fit the heap of %llu", (unsigned long long)offset,
                (unsigned long long)align, (unsigned long long)size, (unsigned long long)h->info.size);
        return -1;
    }
    pthread_mutex_lock(&h->mu); h->used += size; h->segs[0]->live++; pthread_mutex_unlock(&h->mu);
    struct seg *g = h->segs[0];
    *w = (struct where){ (VkDeviceMemory)g->al.memory, g->al.offset + offset, g->map ? g->map + offset : NULL };
    *off = offset;
    return 0;
}
/* the resource's range back (automatic heaps) and its count */
static void unplace(struct nvg_heap *h, uint64_t off, uint64_t size, int give)
{
    pthread_mutex_lock(&h->mu);
    if (give && h->info.type == NVG_HEAP_AUTOMATIC) range_give(h, off, size);
    h->used = h->used > size ? h->used - size : 0;
    pthread_mutex_unlock(&h->mu);
}

/* ---- textures ------------------------------------------------------------------------------------------------------ */
static void texture_gone(struct nvg_device *d, void *arg)   /* inside the texture's deferred release: the GPU is done */
{
    struct hres *r = arg;
    if (!r->aliasable) unplace(r->h, r->off, r->size, 1);   /* an aliasable one gave its range back already */
    unback(r->h, r->off);
    heap_unref(d, r->h, 1);
    free(r);
}

int nvg_heap_new_texture(struct nvg_device *d, struct nvg_heap *h, const struct nvg_texture_desc *desc, uint64_t offset,
                         struct nvg_texture **out, uint64_t *offset_out, char *why, size_t n)
{
    NVG_GATE(d);
    *out = NULL;
    if (!h->textures_ok) { nvg_say(why, n, "the driver keeps optimal images out of this heap's memory type (%s heap)",
                                   h->info.storage == NVG_STORAGE_PRIVATE ? "Private" : "Shared"); return -1; }
    if (desc->storage != h->info.storage) { nvg_say(why, n, "a texture's storage mode must be its heap's"); return -1; }
    uint64_t size, align, off;
    if (nvg_texture_requirements(d, desc, &size, &align, why, n)) return -1;
    struct where w;
    int pe = place(h, size, align, offset, &off, &w, why, n);
    if (pe) return pe;
    struct hres *r = calloc(1, sizeof *r);
    if (!r) { unplace(h, off, size, 1); unback(h, off); nvg_say(why, n, "out of memory"); return VK_ERROR_OUT_OF_HOST_MEMORY; }
    *r = (struct hres){ h, off, size, 0 };
    int e = nvg_tex_new(d, desc, NVG_TEX_MEM_DEVICE, w.mem, w.at, size, 0, 0, out, why, n);
    if (e) { unplace(h, off, size, 1); unback(h, off); free(r); return e; }
    atomic_fetch_add(&h->refs, 1);
    nvg_tex_on_release(*out, texture_gone, r);
    tpkg(*out)->bytes = size;
    if (offset_out) *offset_out = off;
    return 0;
}
void nvg_heap_texture_make_aliasable(struct nvg_texture *t)
{
    struct tpkg *p = tpkg(tpkg(t)->root);
    if (p->on_release != texture_gone) return;
    struct hres *r = p->on_release_arg;
    if (r->aliasable) return;
    r->aliasable = 1;
    nvg_heap_make_aliasable(r->h, r->off, r->size);
}
int nvg_heap_texture_is_aliasable(const struct nvg_texture *t)
{
    const struct tpkg *p = tpkg(tpkg(t)->root);
    return p->on_release == texture_gone && ((const struct hres *)p->on_release_arg)->aliasable;
}

int nvg_heap_sparse_memory(struct nvg_heap *h, uint64_t tile, uint64_t count, VkDeviceMemory *memory, uint64_t *offset)
{
    if (!h || h->info.type != NVG_HEAP_PLACEMENT || !h->segs[0]) return -1;
    const uint64_t n = h->info.size / NVG_PSPARSE_TILE;
    if (tile > n || count > n - tile || h->segs[0]->al.offset % NVG_PSPARSE_TILE) return -1;
    *memory = nvg_dev_memory(h->d, h->segs[0]->al.memory);
    *offset = h->segs[0]->al.offset + tile * NVG_PSPARSE_TILE;
    return *memory ? 0 : -1;
}

/* ---- buffers ------------------------------------------------------------------------------------------------------- */
uint64_t nvg_heap_buffer_size(struct nvg_device *d, uint64_t length)
{
    uint64_t size = 0, align = 0;
    if (nvg_buffer_requirements(d, length ? length : 1, &size, &align)) return 0;
    return size;
}

/* The buffer is a struct nvg_buffer like any other (rid, hazards, address), released by nvg_buffer_destroy; it lives
 * on the heap's memory (nvg_buffer_create_on_memory: its release never frees that memory), and its range goes back to
 * the heap through nvg_heap_buffer_release, once the GPU is done. */
int nvg_heap_new_buffer(struct nvg_device *d, struct nvg_heap *h, uint64_t length, uint64_t offset, struct nvg_buffer **out,
                        uint64_t *offset_out, char *why, size_t n)
{
    NVG_GATE(d);
    *out = NULL;
    uint64_t size = 0, align = 0, off;
    if (!length || nvg_buffer_requirements(d, length, &size, &align)) { nvg_say(why, n, "buffer of %llu bytes", (unsigned long long)length); return -1; }
    struct where w;
    int pe = place(h, size, align, offset, &off, &w, why, n);
    if (pe) return pe;
    struct nvg_buffer *b = NULL;
    int r = nvg_buffer_create_on_memory(d, w.mem, w.at, length, h->info.storage, w.map, &b);
    if (r) { unplace(h, off, size, 1); unback(h, off); nvg_say(why, n, "heap buffer: %d", r); return r; }
    atomic_fetch_add(&h->refs, 1);
    *out = b;
    if (offset_out) *offset_out = off;
    return 0;
}

struct bgone { struct nvg_heap *h; uint64_t off, size; int give; };
static void buffer_gone(struct nvg_device *d, void *arg)
{
    struct bgone *g = arg;
    if (g->give) unplace(g->h, g->off, g->size, 1);
    unback(g->h, g->off);
    heap_unref(d, g->h, 1);
    free(g);
}
void nvg_heap_buffer_release(struct nvg_device *d, struct nvg_heap *h, uint64_t offset, uint64_t size, int aliasable)
{
    NVG_GATE(d);
    struct bgone *g = malloc(sizeof *g);
    if (!g) { d->vk.DeviceWaitIdle(d->dev); if (!aliasable) unplace(h, offset, size, 1); unback(h, offset); heap_unref(d, h, 1); return; }
    *g = (struct bgone){ h, offset, size, !aliasable };
    if (nvg_dev_defer_fn(d, buffer_gone, g)) { d->vk.DeviceWaitIdle(d->dev); buffer_gone(d, g); }
}
void nvg_heap_make_aliasable(struct nvg_heap *h, uint64_t offset, uint64_t size)
{
    pthread_mutex_lock(&h->mu);
    if (h->info.type == NVG_HEAP_AUTOMATIC) range_give(h, offset, size);
    h->used = h->used > size ? h->used - size : 0;
    pthread_mutex_unlock(&h->mu);
}
