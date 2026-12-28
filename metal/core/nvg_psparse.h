/* SPDX-License-Identifier: GPL-3.0-only */
/* Placement sparse resources (Metal 4): buffers and textures without memory of their own, whose 64 KiB tiles the app maps
 * onto placement heaps. The driver does the mapping (vkQueueBindSparse, residency with unmapped reads returning zero);
 * here is the table of which heap tile each resource tile holds, for the copy operations. */
#ifndef NVG_PSPARSE_H
#define NVG_PSPARSE_H
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <vulkan/vulkan_core.h>

#define NVG_PSPARSE_TILE 65536ull
#define NVG_SPARSE_BUFFER_FLAGS (VK_BUFFER_CREATE_SPARSE_BINDING_BIT | VK_BUFFER_CREATE_SPARSE_RESIDENCY_BIT | \
                                 VK_BUFFER_CREATE_SPARSE_ALIASED_BIT)
#define NVG_SPARSE_IMAGE_FLAGS (VK_IMAGE_CREATE_SPARSE_BINDING_BIT | VK_IMAGE_CREATE_SPARSE_RESIDENCY_BIT | \
                                VK_IMAGE_CREATE_SPARSE_ALIASED_BIT)

struct nvg_device;
struct nvg_buffer;
struct nvg_texture;
struct nvg_heap;
struct nvg_ptile { struct nvg_heap *heap; uint64_t tile; };   /* heap NULL: unmapped */
struct nvg_psparse {
    /* images: the driver's layout; buffers: only ntiles and map */
    uint32_t gran_w, gran_h, gran_d, tail_lod, mips, layers;
    uint64_t tail_offset, tail_stride, tail_tiles;           /* tail_tiles per layer */
    uint64_t level_base[17];                                 /* first map entry of a level, within a layer */
    uint64_t per_layer, ntiles;
    struct nvg_ptile *map;
};
static inline struct nvg_psparse *nvg_psparse_new(uint64_t ntiles)
{
    struct nvg_psparse *s = calloc(1, sizeof *s);
    if (s && !(s->map = calloc(ntiles ? ntiles : 1, sizeof *s->map))) { free(s); return NULL; }
    if (s) s->ntiles = ntiles;
    return s;
}
static inline void nvg_psparse_free(struct nvg_psparse *s) { if (s) { free(s->map); free(s); } }
static inline void nvg_psparse_forget(struct nvg_psparse *s) { memset(s->map, 0, s->ntiles * sizeof *s->map); }

/* One mapping operation, in tiles. heap NULL unmaps. Textures: a region of a level and slice; at the first level of the
 * mip tail, x and w count the tail's tiles. Buffers use x and w only. */
struct nvg_sparse_map_op { uint32_t level, slice; uint64_t x, y, z, w, h, d; struct nvg_heap *heap; uint64_t heap_tile; };
/* Copy of the mapping of a region of src onto dst at (dx, dy, dz) of dlevel, dslice. */
struct nvg_sparse_copy_op { uint32_t level, slice, dlevel, dslice; uint64_t x, y, z, w, h, d, dx, dy, dz; };

/* 0, or -1 with the reason in why (nothing bound) */
int nvg_sparse_buffer_update(struct nvg_device *d, struct nvg_buffer *b, const struct nvg_sparse_map_op *ops, size_t n, char *why, size_t len);
int nvg_sparse_texture_update(struct nvg_device *d, struct nvg_texture *t, const struct nvg_sparse_map_op *ops, size_t n, char *why, size_t len);
int nvg_sparse_buffer_copy(struct nvg_device *d, struct nvg_buffer *src, struct nvg_buffer *dst, const struct nvg_sparse_copy_op *ops,
                           size_t n, char *why, size_t len);
int nvg_sparse_texture_copy(struct nvg_device *d, struct nvg_texture *src, struct nvg_texture *dst, const struct nvg_sparse_copy_op *ops,
                            size_t n, char *why, size_t len);
/* the texture's first mip level in the tail and the tail's size in bytes per slice; 0 for a texture that is not sparse */
void nvg_sparse_texture_info(const struct nvg_texture *t, uint32_t *tail_lod, uint64_t *tail_bytes, uint32_t tile[3]);
/* the memory of count tiles of a placement heap from tile: 0, or -1 (not a placement heap, past its end) (nvg_heap.c) */
int nvg_heap_sparse_memory(struct nvg_heap *h, uint64_t tile, uint64_t count, VkDeviceMemory *memory, uint64_t *offset);
#endif
