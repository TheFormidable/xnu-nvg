/* SPDX-License-Identifier: GPL-3.0-only */
/* Placement sparse mappings (nvg_psparse.h): Metal's tile operations turned into the driver's sparse binds. */
#include <stdio.h>
#include "nvg_device_internal.h"
#include "nvg_texture_pkg.h"

#define FAIL(...) do { snprintf(why, len, __VA_ARGS__); goto fail; } while (0)

/* the binds of one call, grown as they come */
struct binds {
    VkSparseMemoryBind *mem; size_t nmem, capmem;          /* buffer ranges, or an image's mip tail */
    VkSparseImageMemoryBind *img; size_t nimg, capimg;
};
static void *more(void *arr, size_t n, size_t *cap, size_t elem)
{
    if (n < *cap) return arr;
    void *p = realloc(arr, (*cap ? *cap * 2 : 16) * elem);
    if (p) *cap = *cap ? *cap * 2 : 16;
    return p;
}
/* count resource tiles from resource offset `at` onto the heap tiles from p (NULL heap: unmap), in b->mem */
static int add_range(struct binds *b, uint64_t at, uint64_t count, struct nvg_ptile p)
{
    VkSparseMemoryBind m = { at, count * NVG_PSPARSE_TILE, VK_NULL_HANDLE, 0, 0 };
    if (p.heap && nvg_heap_sparse_memory(p.heap, p.tile, count, &m.memory, &m.memoryOffset)) return -1;
    VkSparseMemoryBind *a = more(b->mem, b->nmem, &b->capmem, sizeof m);
    if (!a) return -1;
    b->mem = a; a[b->nmem++] = m;
    return 0;
}
static uint32_t dim(uint32_t d, uint32_t level) { d >>= level; return d ? d : 1; }
/* the tiles of a level below the tail */
static void level_tiles(const struct nvg_texture *t, const struct nvg_psparse *s, uint32_t level, uint64_t out[3])
{
    out[0] = (dim(t->desc.width, level) + s->gran_w - 1) / s->gran_w;
    out[1] = (dim(t->desc.height, level) + s->gran_h - 1) / s->gran_h;
    out[2] = (dim(t->desc.depth, level) + s->gran_d - 1) / s->gran_d;
}
/* one tile (or one run of the tail) of the texture onto p; records it in the table */
static int texture_tile(struct binds *b, struct nvg_texture *t, uint32_t level, uint32_t slice, uint64_t x, uint64_t y, uint64_t z,
                        struct nvg_ptile p)
{
    struct nvg_psparse *s = tpkg(t)->sp;
    if (slice >= s->layers) return -1;
    if (level >= s->tail_lod) {
        if (x >= s->tail_tiles || y || z) return -1;
        if (add_range(b, s->tail_offset + slice * s->tail_stride + x * NVG_PSPARSE_TILE, 1, p)) return -1;
        s->map[slice * s->per_layer + s->level_base[s->tail_lod] + x] = p;
        return 0;
    }
    uint64_t n[3];
    level_tiles(t, s, level, n);
    if (x >= n[0] || y >= n[1] || z >= n[2]) return -1;
    VkSparseImageMemoryBind m = { { t->aspect, level, slice }, { (int32_t)(x * s->gran_w), (int32_t)(y * s->gran_h), (int32_t)(z * s->gran_d) },
                                  { s->gran_w, s->gran_h, s->gran_d }, VK_NULL_HANDLE, 0, 0 };
    /* the level's last tiles end with the level */
    const uint32_t w = dim(t->desc.width, level) - m.offset.x, h = dim(t->desc.height, level) - m.offset.y,
                   dp = dim(t->desc.depth, level) - m.offset.z;
    if (w < m.extent.width) m.extent.width = w;
    if (h < m.extent.height) m.extent.height = h;
    if (dp < m.extent.depth) m.extent.depth = dp;
    uint64_t at = 0;
    if (p.heap && nvg_heap_sparse_memory(p.heap, p.tile, 1, &m.memory, &at)) return -1;
    m.memoryOffset = at;
    VkSparseImageMemoryBind *a = more(b->img, b->nimg, &b->capimg, sizeof m);
    if (!a) return -1;
    b->img = a; a[b->nimg++] = m;
    s->map[slice * s->per_layer + s->level_base[level] + (z * n[1] + y) * n[0] + x] = p;
    return 0;
}
static int texture_entry(const struct nvg_texture *t, uint32_t level, uint32_t slice, uint64_t x, uint64_t y, uint64_t z, struct nvg_ptile *p)
{
    const struct nvg_psparse *s = tpkg(t)->sp;
    if (slice >= s->layers) return -1;
    if (level >= s->tail_lod) {
        if (x >= s->tail_tiles || y || z) return -1;
        *p = s->map[slice * s->per_layer + s->level_base[s->tail_lod] + x];
        return 0;
    }
    uint64_t n[3];
    level_tiles(t, s, level, n);
    if (x >= n[0] || y >= n[1] || z >= n[2]) return -1;
    *p = s->map[slice * s->per_layer + s->level_base[level] + (z * n[1] + y) * n[0] + x];
    return 0;
}
static int submit_buffer(struct nvg_device *d, struct nvg_buffer *buf, struct binds *b)
{
    if (!b->nmem) return 0;
    VkSparseBufferMemoryBindInfo bb = { buf->buffer, (uint32_t)b->nmem, b->mem };
    VkBindSparseInfo bi = { VK_STRUCTURE_TYPE_BIND_SPARSE_INFO };
    bi.bufferBindCount = 1; bi.pBufferBinds = &bb;
    return nvg_pq_bind_sparse(d->pq, &bi);
}
static int submit_image(struct nvg_device *d, struct nvg_texture *t, struct binds *b)
{
    if (!b->nmem && !b->nimg) return 0;
    VkSparseImageMemoryBindInfo ib = { t->image, (uint32_t)b->nimg, b->img };
    VkSparseImageOpaqueMemoryBindInfo ob = { t->image, (uint32_t)b->nmem, b->mem };
    VkBindSparseInfo bi = { VK_STRUCTURE_TYPE_BIND_SPARSE_INFO };
    if (b->nimg) { bi.imageBindCount = 1; bi.pImageBinds = &ib; }
    if (b->nmem) { bi.imageOpaqueBindCount = 1; bi.pImageOpaqueBinds = &ob; }
    return nvg_pq_bind_sparse(d->pq, &bi);
}

int nvg_sparse_buffer_update(struct nvg_device *d, struct nvg_buffer *buf, const struct nvg_sparse_map_op *ops, size_t n, char *why, size_t len)
{
    struct binds b = { 0 };
    if (!buf || !buf->sp) FAIL("not a placement sparse buffer");
    for (size_t i = 0; i < n; i++) {
        const struct nvg_sparse_map_op *o = &ops[i];
        if (o->x > buf->sp->ntiles || o->w > buf->sp->ntiles - o->x) FAIL("tiles %llu+%llu of %llu", (unsigned long long)o->x,
                                                                          (unsigned long long)o->w, (unsigned long long)buf->sp->ntiles);
        if (!o->w) continue;
        if (add_range(&b, o->x * NVG_PSPARSE_TILE, o->w, (struct nvg_ptile){ o->heap, o->heap_tile })) FAIL("heap tiles %llu+%llu do not fit the heap", (unsigned long long)o->heap_tile, (unsigned long long)o->w);
        for (uint64_t k = 0; k < o->w; k++) buf->sp->map[o->x + k] = (struct nvg_ptile){ o->heap, o->heap ? o->heap_tile + k : 0 };
    }
    int r = submit_buffer(d, buf, &b);
    if (r) FAIL("vkQueueBindSparse: %d", r);
    free(b.mem);
    return 0;
fail:
    free(b.mem);
    return -1;
}
int nvg_sparse_texture_update(struct nvg_device *d, struct nvg_texture *t, const struct nvg_sparse_map_op *ops, size_t n, char *why, size_t len)
{
    struct binds b = { 0 };
    if (!t || !tpkg(t)->sp) FAIL("not a placement sparse texture");
    for (size_t i = 0; i < n; i++) {
        const struct nvg_sparse_map_op *o = &ops[i];
        uint64_t k = 0;
        for (uint64_t z = 0; z < o->d; z++)
            for (uint64_t y = 0; y < o->h; y++)
                for (uint64_t x = 0; x < o->w; x++, k++)
                    if (texture_tile(&b, t, o->level, o->slice, o->x + x, o->y + y, o->z + z,
                                     (struct nvg_ptile){ o->heap, o->heap ? o->heap_tile + k : 0 }))
                        FAIL("level %u slice %u: tile (%llu,%llu,%llu) is outside the texture or its heap tile outside the heap",
                             o->level, o->slice, (unsigned long long)(o->x + x), (unsigned long long)(o->y + y), (unsigned long long)(o->z + z));
    }
    int r = submit_image(d, t, &b);
    if (r) FAIL("vkQueueBindSparse: %d", r);
    free(b.mem); free(b.img);
    return 0;
fail:
    free(b.mem); free(b.img);
    return -1;
}
int nvg_sparse_buffer_copy(struct nvg_device *d, struct nvg_buffer *src, struct nvg_buffer *dst, const struct nvg_sparse_copy_op *ops,
                           size_t n, char *why, size_t len)
{
    struct binds b = { 0 };
    if (!src || !src->sp || !dst || !dst->sp) FAIL("not placement sparse buffers");
    for (size_t i = 0; i < n; i++) {
        const struct nvg_sparse_copy_op *o = &ops[i];
        if (o->x > src->sp->ntiles || o->w > src->sp->ntiles - o->x || o->dx > dst->sp->ntiles || o->w > dst->sp->ntiles - o->dx)
            FAIL("tile range outside a buffer");
        for (uint64_t k = 0; k < o->w; k++) {
            const struct nvg_ptile p = src->sp->map[o->x + k];
            if (add_range(&b, (o->dx + k) * NVG_PSPARSE_TILE, 1, p)) FAIL("a mapped heap tile is gone");
            dst->sp->map[o->dx + k] = p;
        }
    }
    int r = submit_buffer(d, dst, &b);
    if (r) FAIL("vkQueueBindSparse: %d", r);
    free(b.mem);
    return 0;
fail:
    free(b.mem);
    return -1;
}
int nvg_sparse_texture_copy(struct nvg_device *d, struct nvg_texture *src, struct nvg_texture *dst, const struct nvg_sparse_copy_op *ops,
                            size_t n, char *why, size_t len)
{
    struct binds b = { 0 };
    if (!src || !tpkg(src)->sp || !dst || !tpkg(dst)->sp) FAIL("not placement sparse textures");
    for (size_t i = 0; i < n; i++) {
        const struct nvg_sparse_copy_op *o = &ops[i];
        for (uint64_t z = 0; z < o->d; z++)
            for (uint64_t y = 0; y < o->h; y++)
                for (uint64_t x = 0; x < o->w; x++) {
                    struct nvg_ptile p;
                    if (texture_entry(src, o->level, o->slice, o->x + x, o->y + y, o->z + z, &p) ||
                        texture_tile(&b, dst, o->dlevel, o->dslice, o->dx + x, o->dy + y, o->dz + z, p))
                        FAIL("a tile is outside a texture");
                }
    }
    int r = submit_image(d, dst, &b);
    if (r) FAIL("vkQueueBindSparse: %d", r);
    free(b.mem); free(b.img);
    return 0;
fail:
    free(b.mem); free(b.img);
    return -1;
}
void nvg_sparse_texture_info(const struct nvg_texture *t, uint32_t *tail_lod, uint64_t *tail_bytes, uint32_t tile[3])
{
    const struct nvg_psparse *s = t ? tpkg(tpkg(t)->root)->sp : NULL;
    *tail_lod = s ? s->tail_lod : 0;
    *tail_bytes = s ? s->tail_tiles * NVG_PSPARSE_TILE : 0;
    tile[0] = s ? s->gran_w : 0; tile[1] = s ? s->gran_h : 0; tile[2] = s ? s->gran_d : 0;
}
