/* SPDX-License-Identifier: GPL-3.0-only */
/* nvg-core heaps (MTLHeap), package "texturas". A heap is one range of device memory from the device's allocator (a
 * dedicated VkDeviceMemory above 4 MiB); its textures and buffers are bound inside it.
 *  - Automatic heaps place each resource themselves (first fit at the driver's alignment) and take its range back once
 *    the GPU is done with it, or at once on makeAliasable (Metal leaves the order to the app's fences then).
 *  - Placement heaps take the app's offset; resources may alias, as in Metal.
 *  - Sparse heaps (MTLHeapTypeSparse): refused for now; nvg_sparse.c has the binds, the queue has no sparse path yet.
 *  - Every heap resource is hazard-tracked like any other (correct for Untracked too, at the cost of barriers Metal
 *    would leave to the app's fences); measured before it changes.
 *  - The heap's memory lives until the heap and every resource made in it are gone and the GPU is done with them. */
#ifndef NVG_HEAP_H
#define NVG_HEAP_H
#include "nvg_texture.h"

struct nvg_heap;
enum { NVG_HEAP_AUTOMATIC = 0, NVG_HEAP_PLACEMENT = 1, NVG_HEAP_SPARSE = 2 };   /* MTLHeapType */
#define NVG_HEAP_AUTO_OFFSET UINT64_MAX
#define NVG_HEAP_CHUNK (64ull << 20)      /* a large automatic heap's piece of memory */
#define NVG_HEAP_LAZY_MIN (256ull << 20)  /* automatic heaps from this size take their memory piece by piece */

struct nvg_heap_info {
    uint64_t size;
    uint32_t storage;            /* enum nvg_storage (Shared or Private; Managed is refused, as in Metal) */
    uint32_t type;               /* NVG_HEAP_* */
};
/* 0, or a VkResult, or -1 with the reason */
int nvg_heap_create(struct nvg_device *d, const struct nvg_heap_info *info, struct nvg_heap **out, char *why, size_t why_len);
/* the owner's reference ends */
void nvg_heap_destroy(struct nvg_device *d, struct nvg_heap *h);
uint64_t nvg_heap_size(const struct nvg_heap *h);
uint64_t nvg_heap_used(struct nvg_heap *h);                    /* usedSize: bytes held by live resources */
/* currentAllocatedSize: device memory the heap holds now (an automatic heap of NVG_HEAP_LAZY_MIN bytes or more takes
 * its memory in NVG_HEAP_CHUNK pieces as resources land there, not all of it at creation) */
uint64_t nvg_heap_allocated(struct nvg_heap *h);
uint64_t nvg_heap_max_available(struct nvg_heap *h, uint64_t alignment);   /* maxAvailableSizeWithAlignment: */
uint32_t nvg_heap_type(const struct nvg_heap *h);
uint32_t nvg_heap_storage(const struct nvg_heap *h);

/* A texture in the heap at offset (placement heaps) or where the heap puts it (NVG_HEAP_AUTO_OFFSET, automatic heaps).
 * Destroyed with nvg_texture_destroy. *offset_out: where it went. */
int nvg_heap_new_texture(struct nvg_device *d, struct nvg_heap *h, const struct nvg_texture_desc *desc, uint64_t offset,
                         struct nvg_texture **out, uint64_t *offset_out, char *why, size_t why_len);
/* A buffer in the heap. Destroy it with nvg_heap_buffer_release (its range, and the heap's reference) AND
 * nvg_buffer_destroy (the buffer). size: nvg_heap_buffer_size(length). */
int nvg_heap_new_buffer(struct nvg_device *d, struct nvg_heap *h, uint64_t length, uint64_t offset, struct nvg_buffer **out,
                        uint64_t *offset_out, char *why, size_t why_len);
void nvg_heap_buffer_release(struct nvg_device *d, struct nvg_heap *h, uint64_t offset, uint64_t size, int aliasable);
/* makeAliasable: the range goes back to an automatic heap now (later resources may take it). A buffer's caller then
 * passes aliasable = 1 to nvg_heap_buffer_release; a texture remembers it. */
void nvg_heap_make_aliasable(struct nvg_heap *h, uint64_t offset, uint64_t size);
void nvg_heap_texture_make_aliasable(struct nvg_texture *t);
int nvg_heap_texture_is_aliasable(const struct nvg_texture *t);
/* the range a heap buffer of this length takes there (its size in the heap) */
uint64_t nvg_heap_buffer_size(struct nvg_device *d, uint64_t length);
#endif
