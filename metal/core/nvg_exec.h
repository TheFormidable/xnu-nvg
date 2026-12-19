/* SPDX-License-Identifier: Apache-2.0 */
/* nvg-core execution model, first slice (NVGMetal M3; design metal/docs/02-modelo-ejecucion.md):
 *
 *  - Resource ids (§2.2): the 64-bit MTLResourceID of every resource. A slot is never reused while GPU work that may
 *    reference it is pending: freeing parks the slot until the device timeline passes the value given at free time.
 *  - Hazards (§5): automatic tracking of MTLHazardTrackingModeTracked resources. Each barrier point (an encoder that
 *    opens, or a serial dispatch inside a compute encoder) declares the resources its work uses; the tracker returns
 *    ONE aggregated memory barrier for every buffer and image without a layout change, plus one image barrier per
 *    image subresource range whose layout changes. Correctness barriers only: there is no diagnostic barrier here.
 *    The state is per physical VkQueue: pipeline barriers order against earlier submissions to the same queue.
 *  - Allocator (§6.2): one device allocator; blocks of NVG_ALLOC_BLOCK bytes per memory type, buddy suballocation for
 *    requests up to NVG_ALLOC_DEDICATED_MAX, a dedicated allocation above. Blocks come from a callback (the frontal
 *    calls vkAllocateMemory); nothing here talks to the driver.
 *
 * Pure C11, no Vulkan or Objective-C dependency: tested on Linux (metal/core/test_core.sh). The stage and access bits
 * are the exact VkPipelineStageFlagBits2 / VkAccessFlagBits2 values, and layouts are VkImageLayout values, so the
 * frontal copies them into VkMemoryBarrier2 / VkImageMemoryBarrier2 without translation. */
#ifndef NVG_EXEC_H
#define NVG_EXEC_H
#include <stddef.h>
#include <stdint.h>

/* ---- resource ids ------------------------------------------------------------------------------------------------ */
/* id = (epoch << 32) | (slot + 1), epoch >= 1: an id is never 0 or 1 (the hazard tracker's empty and tombstone keys). */
typedef uint64_t nvg_rid;
struct nvg_rid_table;
struct nvg_rid_table *nvg_rid_table_create(uint32_t max_slots);
void nvg_rid_table_destroy(struct nvg_rid_table *t);
/* Returns 0 when every slot is live or parked. */
nvg_rid nvg_rid_alloc(struct nvg_rid_table *t, void *object);
/* The object of a live id; NULL for a freed, parked or stale id (older epoch of the slot). */
void *nvg_rid_lookup(const struct nvg_rid_table *t, nvg_rid id);
/* The id dies now (lookups fail) but its slot is parked until nvg_rid_retire() sees `until` completed.
 * Returns -1 for an id that is not live. */
int nvg_rid_free(struct nvg_rid_table *t, nvg_rid id, uint64_t until);
/* The device timeline reached `completed`: parked slots whose value is <= completed become free with a new epoch.
 * Returns how many slots were released. */
uint32_t nvg_rid_retire(struct nvg_rid_table *t, uint64_t completed);
uint32_t nvg_rid_live(const struct nvg_rid_table *t);
uint32_t nvg_rid_parked(const struct nvg_rid_table *t);

/* ---- hazards ----------------------------------------------------------------------------------------------------- */
/* VkPipelineStageFlagBits2 */
#define NVG_STAGE_DRAW_INDIRECT         0x00000002ull
#define NVG_STAGE_VERTEX_INPUT          0x00000004ull
#define NVG_STAGE_VERTEX_SHADER         0x00000008ull
#define NVG_STAGE_FRAGMENT_SHADER       0x00000080ull
#define NVG_STAGE_EARLY_FRAGMENT_TESTS  0x00000100ull
#define NVG_STAGE_LATE_FRAGMENT_TESTS   0x00000200ull
#define NVG_STAGE_COLOR_ATTACHMENT_OUT  0x00000400ull
#define NVG_STAGE_COMPUTE_SHADER        0x00000800ull
#define NVG_STAGE_TRANSFER              0x00001000ull   /* VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT */
#define NVG_STAGE_HOST                  0x00004000ull
#define NVG_STAGE_TASK_SHADER           0x00080000ull
#define NVG_STAGE_MESH_SHADER           0x00100000ull
#define NVG_STAGE_AS_BUILD              0x02000000ull   /* VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR */
/* copies and compacted-size queries run in the BUILD stage: the COPY stage exists only with VK_KHR_ray_tracing_maintenance1,
 * which nvg_device does not enable (a validation layer rejects it otherwise) */
#define NVG_STAGE_AS_COPY               NVG_STAGE_AS_BUILD
/* VkAccessFlagBits2 */
#define NVG_ACCESS_INDIRECT_COMMAND_READ   0x00000001ull
#define NVG_ACCESS_INDEX_READ              0x00000002ull
#define NVG_ACCESS_VERTEX_ATTRIBUTE_READ   0x00000004ull
#define NVG_ACCESS_UNIFORM_READ            0x00000008ull
#define NVG_ACCESS_SHADER_READ             0x00000020ull
#define NVG_ACCESS_SHADER_WRITE            0x00000040ull
#define NVG_ACCESS_COLOR_ATTACHMENT_READ   0x00000080ull
#define NVG_ACCESS_COLOR_ATTACHMENT_WRITE  0x00000100ull
#define NVG_ACCESS_DEPTH_STENCIL_READ      0x00000200ull
#define NVG_ACCESS_DEPTH_STENCIL_WRITE     0x00000400ull
#define NVG_ACCESS_TRANSFER_READ           0x00000800ull
#define NVG_ACCESS_TRANSFER_WRITE          0x00001000ull
#define NVG_ACCESS_HOST_READ               0x00002000ull
#define NVG_ACCESS_HOST_WRITE              0x00004000ull
#define NVG_ACCESS_AS_READ                 0x00200000ull   /* VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR */
#define NVG_ACCESS_AS_WRITE                0x00400000ull
#define NVG_ACCESS_WRITE_MASK (NVG_ACCESS_SHADER_WRITE | NVG_ACCESS_COLOR_ATTACHMENT_WRITE | \
                               NVG_ACCESS_DEPTH_STENCIL_WRITE | NVG_ACCESS_TRANSFER_WRITE | NVG_ACCESS_HOST_WRITE | NVG_ACCESS_AS_WRITE)
/* VkImageLayout */
#define NVG_LAYOUT_UNDEFINED          0u
#define NVG_LAYOUT_GENERAL            1u
#define NVG_LAYOUT_COLOR_ATTACHMENT   2u
#define NVG_LAYOUT_DEPTH_STENCIL      3u
#define NVG_LAYOUT_SHADER_READ_ONLY   5u
#define NVG_LAYOUT_TRANSFER_SRC       6u
#define NVG_LAYOUT_TRANSFER_DST       7u
#define NVG_LAYOUT_PRESENT_SRC        1000001002u

/* One resource as the work of a barrier point uses it. Buffers: mip_count = layer_count = 0 and layout ignored.
 * Images: a range of mip levels x array layers (cube faces count as layers); layout is what the work needs. */
struct nvg_hz_use {
    nvg_rid rid;
    uint32_t base_mip, mip_count, base_layer, layer_count;
    uint64_t stages, access;
    uint32_t layout;
};
struct nvg_hz_image_barrier {
    nvg_rid rid;
    uint32_t base_mip, mip_count, base_layer, layer_count;
    uint64_t src_stages, src_access, dst_stages, dst_access;
    uint32_t old_layout, new_layout;
};
struct nvg_hz_barriers {
    /* the aggregated VkMemoryBarrier2: present when src_stages != 0 */
    uint64_t src_stages, src_access, dst_stages, dst_access;
    size_t image_count;                       /* entries written to image[] */
    size_t image_needed;                      /* entries the point needed (> image_count: grow and call again) */
    struct nvg_hz_image_barrier *image;       /* caller's array */
    size_t image_cap;
};
struct nvg_hz;
/* One tracker per physical queue. Images are declared once with their full shape and initial layout (UNDEFINED for a
 * new texture: its first use is a transition that keeps nothing). */
struct nvg_hz *nvg_hz_create(void);
void nvg_hz_destroy(struct nvg_hz *h);
int nvg_hz_add_buffer(struct nvg_hz *h, nvg_rid rid);
int nvg_hz_add_image(struct nvg_hz *h, nvg_rid rid, uint32_t mips, uint32_t layers, uint32_t layout);
void nvg_hz_remove(struct nvg_hz *h, nvg_rid rid);
/* Entries the table has room for (tests: it follows the resources alive, not every one it ever saw). */
size_t nvg_hz_capacity(const struct nvg_hz *h);
/* The barriers that must run before work using uses[0..n). The state is committed only when every image barrier fit
 * (image_needed <= image_cap); otherwise nothing changes and the call returns 1 so the caller can grow the array.
 * Returns -1 for an unknown resource or a range outside the image, 0 on success. Two uses of one resource in the
 * same point merge (their stages and access are joined); two different layouts for one subresource are an error. */
int nvg_hz_point(struct nvg_hz *h, const struct nvg_hz_use *uses, size_t n, struct nvg_hz_barriers *out);
/* A command buffer's local tracker. Metal records command buffers of one queue on any threads and in any order, so a
 * command buffer cannot see the queue's state while it records: its first use of each subresource needs no barrier
 * and is kept, the rest of its barriers are computed inside it as usual, and nvg_hz_resolve() turns the first uses
 * into the prologue barriers when the command buffer is submitted (in queue order). The shape callback returns a
 * resource's mips and layers (0, 0 for a buffer) from the queue's tracker, or -1 for an unknown resource; it is
 * called once per resource and command buffer. */
typedef int (*nvg_hz_shape_fn)(void *ctx, nvg_rid rid, uint32_t *mips, uint32_t *layers);
struct nvg_hz *nvg_hz_create_local(nvg_hz_shape_fn shape, void *ctx);
/* Submit time, in queue order: the barriers to run before the command buffer, then the queue's state becomes what the
 * command buffer left. Same return codes and same two-phase rule as nvg_hz_point. The local tracker is not changed
 * (destroy it, or keep it for nothing: a command buffer is submitted once). */
int nvg_hz_resolve(struct nvg_hz *queue, const struct nvg_hz *cb, struct nvg_hz_barriers *out);
/* The shape a tracker knows for a resource (mips, layers; 0, 0 for a buffer); -1 when unknown. */
int nvg_hz_shape(const struct nvg_hz *h, nvg_rid rid, uint32_t *mips, uint32_t *layers);
/* 1 when any subresource of rid was written in this tracker (a command buffer's local tracker: by this command
 * buffer), 0 when only read, -1 when the tracker does not know rid. Presentation: hold and mark dirty only what the
 * GPU wrote. */
int nvg_hz_written(const struct nvg_hz *h, nvg_rid rid);
/* Union of the NVG_ACCESS_* bits this tracker saw for rid over all its subresources (last write, visible access and,
 * in a local tracker, the first use); 0 when the tracker does not know rid. */
uint64_t nvg_hz_access(const struct nvg_hz *h, nvg_rid rid);
/* The layout an image subresource has now (for presentation and for tests); UINT32_MAX when unknown. */
uint32_t nvg_hz_layout(const struct nvg_hz *h, nvg_rid rid, uint32_t mip, uint32_t layer);

/* ---- allocator --------------------------------------------------------------------------------------------------- */
#define NVG_ALLOC_BLOCK         (64ull << 20)
#define NVG_ALLOC_DEDICATED_MAX (4ull << 20)
#define NVG_ALLOC_MIN           256ull
typedef int (*nvg_block_alloc_fn)(void *ctx, uint32_t memory_type, uint64_t size, uint64_t *out_handle);
typedef void (*nvg_block_free_fn)(void *ctx, uint32_t memory_type, uint64_t handle);
struct nvg_allocation {
    uint64_t memory;        /* the handle the callback returned (a VkDeviceMemory) */
    uint64_t offset, size;  /* size as requested */
    uint32_t memory_type;
    uint32_t dedicated;     /* 1: memory is this allocation's own */
    uint32_t block, node;   /* internal */
    uint64_t dsize;         /* dedicated: the size of the memory itself (requests are rounded up to whole MiB) */
};
struct nvg_alloc_stats { uint64_t blocks, block_bytes, dedicated, dedicated_bytes, used_bytes, allocations, pooled, pooled_bytes,
                         kept_dedicated, kept_dedicated_bytes; };
#define NVG_ALLOC_KEEP_DEDICATED 8u   /* freed dedicated allocations kept for reuse, within the pool's bytes */
struct nvg_allocator;
struct nvg_allocator *nvg_allocator_create(nvg_block_alloc_fn alloc, nvg_block_free_fn release, void *ctx);
/* Frees every block; the caller has freed its allocations first (they are counted as leaks in the return value). */
uint64_t nvg_allocator_destroy(struct nvg_allocator *a);
/* align must be a power of two (VkMemoryRequirements::alignment). Returns 0, or the callback's error, or -1 for a
 * bad argument. */
int nvg_alloc(struct nvg_allocator *a, uint32_t memory_type, uint64_t size, uint64_t align, struct nvg_allocation *out);
/* Releases the range. A block that becomes empty is kept for reuse while fewer than the pool's maximum are kept
 * (nvg_alloc_set_pool; 0 at creation: given back at once) and given back to the driver otherwise. A dedicated
 * allocation is kept too (up to NVG_ALLOC_KEEP_DEDICATED, and no more bytes than the pool's blocks would be): a request
 * of the same type it fits with at most a quarter to spare takes it instead of a new one from the driver. Allocating and
 * freeing the memory of a frame's large staging copy each frame cost WindowServer a third of its CPU in the RM. */
void nvg_free(struct nvg_allocator *a, const struct nvg_allocation *al);
/* The most empty blocks kept for reuse (the unified memory manager sets it from the driver's budget, nvg_memmgr.h);
 * lowering it gives the surplus back now. */
void nvg_alloc_set_pool(struct nvg_allocator *a, uint32_t max_blocks);
/* Growing blocks: the first block of each memory type is `bytes` (a power of two from NVG_ALLOC_DEDICATED_MAX up to
 * NVG_ALLOC_BLOCK; anything else is rounded down into that range) and every later one of the type twice the last,
 * up to NVG_ALLOC_BLOCK. 0 or NVG_ALLOC_BLOCK (the default at creation): every block is NVG_ALLOC_BLOCK. A block is
 * suballocated as before; a smaller one is the same tree with only its first `bytes` free. Call it before the first
 * allocation of a type: blocks already made keep their size. */
void nvg_alloc_set_first_block(struct nvg_allocator *a, uint64_t bytes);
/* Gives back what has been kept for reuse and not reused for idle_ms: empty blocks and freed dedicated memory. An
 * entry is stamped with now_ms the first time a call sees it, so it goes at the first call at least idle_ms after
 * that one (the caller's clock, in ms; it must not go backwards). Returns the bytes given back. */
uint64_t nvg_alloc_age(struct nvg_allocator *a, uint64_t now_ms, uint64_t idle_ms);
/* Gives back every kept empty block (a request the driver refused is retried after this by nvg_alloc itself).
 * Returns how many were released. */
uint32_t nvg_alloc_trim(struct nvg_allocator *a);
struct nvg_alloc_stats nvg_alloc_stats(const struct nvg_allocator *a);

#endif
