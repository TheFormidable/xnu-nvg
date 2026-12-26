/* SPDX-License-Identifier: GPL-3.0-only */
/* nvg-core, package "argumentos" (indirect command buffers): MTLIndirectCommandBuffer for render and compute.
 * Design and limits: README-icb.md.
 *
 *  - The commands live in host memory, written through MTLIndirectRenderCommand / MTLIndirectComputeCommand (CPU
 *    encoding) and by the blit encoder's reset, copy and optimize. executeCommandsInBuffer:withRange: replays the
 *    range into the encoder when it is encoded, through the same paths as the encoder's own draws and dispatches
 *    (nvg_render_*, nvg_compute_*): same barriers, same validation, same pipelines. The encoder's state is put back
 *    afterwards.
 *  - Metal reads an ICB when the GPU executes it. A CPU write to an ICB after one of its executions was encoded and
 *    before that command buffer is committed would be lost here, so the commit fails with the reason instead
 *    (never a stale command run silently). Writes after the commit change nothing already recorded.
 *  - Refused with the reason: encoding from the GPU (command_buffer in shaders, the ICB's gpuResourceID), a range read
 *    by the GPU (executeCommandsInBuffer:indirectBuffer:), patches, mesh draws, stage-in regions, imageblocks,
 *    and raster state in the ICB. Vertex attribute strides are replayed as the encoder's own (attributeStride). */
#ifndef NVG_ICB_H
#define NVG_ICB_H
#include <stddef.h>
#include <stdint.h>
#include "nvg_device.h"
#include "nvg_render.h"   /* struct nvg_depth_stencil_desc (raster state of a command, M12) */

/* MTLIndirectCommandType */
enum {
    NVG_ICB_DRAW = 1, NVG_ICB_DRAW_INDEXED = 2, NVG_ICB_DRAW_PATCHES = 4, NVG_ICB_DRAW_INDEXED_PATCHES = 8,
    NVG_ICB_DISPATCH = 32, NVG_ICB_DISPATCH_THREADS = 64, NVG_ICB_DRAW_MESH = 128, NVG_ICB_DRAW_MESH_THREADS = 256
};
#define NVG_ICB_RENDER_TYPES (NVG_ICB_DRAW | NVG_ICB_DRAW_INDEXED | NVG_ICB_DRAW_PATCHES | NVG_ICB_DRAW_INDEXED_PATCHES | \
                              NVG_ICB_DRAW_MESH | NVG_ICB_DRAW_MESH_THREADS)
#define NVG_ICB_COMPUTE_TYPES (NVG_ICB_DISPATCH | NVG_ICB_DISPATCH_THREADS)
#define NVG_ICB_MAX_EXECUTE 16384u   /* Metal's limit on one execution's range */

struct nvg_icb_desc {                   /* MTLIndirectCommandBufferDescriptor */
    uint32_t types;                     /* NVG_ICB_*: render types or compute types, not both */
    uint32_t inherit_pipeline, inherit_buffers;
    uint32_t max_vertex_buffers, max_fragment_buffers, max_kernel_buffers;   /* each <= 31 */
    uint32_t count;                     /* maxCommandCount */
    uint32_t max_object_buffers;        /* maxObjectBufferBindCount (mesh draws with an object function), <= 31 */
};

/* the kinds of a recorded command */
enum { NVG_ICB_K_NONE = 0, NVG_ICB_K_DRAW = 1, NVG_ICB_K_DRAW_INDEXED = 2, NVG_ICB_K_GROUPS = 3, NVG_ICB_K_THREADS = 4,
       NVG_ICB_K_MESH = 5 };   /* a mesh draw: size = threadgroups, tg = threadsPerMeshThreadgroup */
enum { NVG_ICB_STAGE_VERTEX = 0, NVG_ICB_STAGE_FRAGMENT = 1, NVG_ICB_STAGE_OBJECT = 2, NVG_ICB_STAGE_KERNEL = 0 };

struct nvg_icb_bind { const struct nvg_buffer *b; uint64_t off; };
struct nvg_icb_cmd {
    uint32_t kind, barrier;
    void *pipeline;                     /* struct nvg_render_pipeline * or struct nvg_kernel *; NULL: not set */
    uint32_t set[3];                    /* buffers set: bit i of stage s (vertex/mesh/kernel, fragment, object) */
    /* draws */
    uint32_t primitive, vertex_start, vertex_count, instance_count, base_instance, index_count, index_type;
    int32_t base_vertex;
    const struct nvg_buffer *index_buffer;
    uint64_t index_offset;
    /* dispatches */
    uint32_t size[3], tg[3];
    uint32_t tg_len[NVG_TG_SLOTS];      /* setThreadgroupMemoryLength, or a mesh draw's setObjectThreadgroupMemoryLength (0: not set) */
    uint32_t olocal[3];                 /* a mesh draw's threadsPerObjectThreadgroup */
    /* raster state the command sets (M12, Metal 3.1: the descriptor does not inherit it): NVG_ICB_R_* in rset */
    uint32_t rset;
    struct nvg_depth_stencil_desc ds;
    uint32_t cull, winding, fill, clip;
    float bias, slope, bias_clamp;
    /* setVertexBuffer:offset:attributeStride:atIndex: (supportDynamicAttributeStride): bit i of vstride_set */
    uint32_t vstride_set;
    uint32_t vstride[31];
};
enum { NVG_ICB_R_DS = 1, NVG_ICB_R_BIAS = 2, NVG_ICB_R_CLIP = 4, NVG_ICB_R_CULL = 8, NVG_ICB_R_WINDING = 16, NVG_ICB_R_FILL = 32 };

struct nvg_icb {
    struct nvg_icb_desc desc;
    uint32_t nbind[3];                  /* binding slots per stage (vertex/kernel, fragment, object) */
    struct nvg_icb_cmd *cmd;            /* desc.count */
    struct nvg_icb_bind *bind;          /* desc.count x (nbind[0] + nbind[1] + nbind[2]) */
    uint64_t version;                   /* CPU writes (atomic): checked at commit against every encoded execution */
    struct nvg_device *gd;              /* M12 phase 2: the device of gpu */
    struct nvg_buffer *gpu;             /* the records kernels write (nvg_icb_gpu.h), once the ICB is reachable from shaders */
};

/* 0, or -1 with the reason (types mixing render and compute, a type NVGMetal refuses, more than 31 buffers, no
 * commands), or VK_ERROR_OUT_OF_HOST_MEMORY. Every command starts reset. */
int nvg_icb_create(const struct nvg_icb_desc *desc, struct nvg_icb **out, char *why, size_t why_len);
void nvg_icb_destroy(struct nvg_icb *icb);

/* CPU encoding (MTLIndirectRenderCommand / MTLIndirectComputeCommand at index i): 0, or -1 with the reason (index out
 * of range, a setting the descriptor does not allow, a command type the ICB was not made for). Each write counts as
 * a CPU write (nvg_icb.version). */
int nvg_icb_reset_command(struct nvg_icb *icb, uint32_t i);
int nvg_icb_set_pipeline(struct nvg_icb *icb, uint32_t i, void *pipeline, char *why, size_t why_len);
/* the vertex stage's attributeStride for buffer index of command i (a layout of dynamic stride reads it); 0 or -1 (why) */
int nvg_icb_set_vertex_stride(struct nvg_icb *icb, uint32_t i, uint32_t index, uint32_t stride, char *why, size_t why_len);
int nvg_icb_set_buffer(struct nvg_icb *icb, uint32_t i, uint32_t stage, uint32_t index, const struct nvg_buffer *b, uint64_t off,
                       char *why, size_t why_len);
int nvg_icb_set_barrier(struct nvg_icb *icb, uint32_t i, uint32_t on);
/* a render command's raster state (M12): what (one NVG_ICB_R_*), ds for NVG_ICB_R_DS (NULL: Metal's default), v the mode
 * (cull, winding, fill, clip), f the depth bias (bias, slope, clamp); set at the command's draw, the encoder's put back after */
int nvg_icb_set_raster(struct nvg_icb *icb, uint32_t i, uint32_t what, const struct nvg_depth_stencil_desc *ds, uint32_t v,
                       const float f[3], char *why, size_t why_len);
int nvg_icb_set_threadgroup_length(struct nvg_icb *icb, uint32_t i, uint32_t slot, uint32_t length, char *why, size_t why_len);
int nvg_icb_draw(struct nvg_icb *icb, uint32_t i, uint32_t primitive, uint32_t vertex_start, uint32_t vertex_count,
                 uint32_t instance_count, uint32_t base_instance, char *why, size_t why_len);
/* object_local: threadsPerObjectThreadgroup (used when the pipeline has an object function) */
int nvg_icb_draw_mesh(struct nvg_icb *icb, uint32_t i, const uint32_t groups[3], const uint32_t mesh_local[3],
                      const uint32_t object_local[3], char *why, size_t why_len);
int nvg_icb_draw_indexed(struct nvg_icb *icb, uint32_t i, uint32_t primitive, uint32_t index_count, uint32_t index_type,
                         const struct nvg_buffer *index_buffer, uint64_t index_offset, uint32_t instance_count,
                         int32_t base_vertex, uint32_t base_instance, char *why, size_t why_len);
/* threads: 0 concurrentDispatchThreadgroups (size = groups), 1 concurrentDispatchThreads (size = threads) */
int nvg_icb_dispatch(struct nvg_icb *icb, uint32_t i, int threads, const uint32_t size[3], const uint32_t tg[3],
                     char *why, size_t why_len);

/* The blit encoder's commands, applied when they are encoded (in the command buffer's order, like the executions):
 * not CPU writes. 0, or -1 with the reason in the command buffer's error. */
int nvg_icb_blit_reset(struct nvg_cmd *c, struct nvg_icb *icb, uint32_t first, uint32_t n);
int nvg_icb_blit_copy(struct nvg_cmd *c, const struct nvg_icb *src, uint32_t first, uint32_t n, struct nvg_icb *dst, uint32_t dst_first);
/* optimizeIndirectCommandBuffer: the contents keep their meaning (Metal's contract); the replay already skips empty
 * commands and the render and compute paths skip bindings that do not change. Checks the range. */
int nvg_icb_blit_optimize(struct nvg_cmd *c, struct nvg_icb *icb, uint32_t first, uint32_t n);

/* M12 phase 2: the ICB's memory for kernels (nvg_icb_gpu.h), made on the first call: its address is the command_buffer
 * handle shaders get (gpuResourceID, argument buffers). The commands encoded so far are copied into it, and every
 * later CPU or blit write goes to it too. From then on an execution reads the records on the GPU. 0, or -1/VkResult. */
int nvg_icb_gpu_enable(struct nvg_device *d, struct nvg_icb *icb, uint64_t *address, char *why, size_t why_len);
uint64_t nvg_icb_gpu_address(const struct nvg_icb *icb);   /* 0 until enabled */
/* An execution of an enabled ICB in a render encoder: the records of the range are turned, on the GPU (nvg_icb_gather),
 * into the indirect arguments of each candidate pipeline (cands: those made with supportIndirectCommandBuffers; with
 * an inherited pipeline only the encoder's) and primitive type, and each candidate draws them. The buffers are the
 * encoder's (a command's own buffers need the inherited ones), indexed draws read their indices from a copy. */
int nvg_icb_execute_render_gpu(struct nvg_cmd *c, struct nvg_icb *icb, uint32_t first, uint32_t n, void *const *cands, uint32_t ncand);
/* executeCommandsInBuffer:indirectBuffer: in a render encoder: every slot, through the gather, which skips those outside the
 * {location, length} the GPU wrote at range_off (a CPU-encoded ICB is mirrored first, unless a command sets raster state,
 * attribute strides or draws a mesh: refused) */
int nvg_icb_execute_render_gpu_range(struct nvg_cmd *c, struct nvg_icb *icb, const struct nvg_buffer *range, uint64_t range_off,
                                     void *const *cands, uint32_t ncand);
/* The same in a compute encoder (nvg_icb_gather_compute). A Vulkan dispatch fixes its threadgroup size and threadgroup
 * memory when it is recorded, and a kernel-encoded command has them only on the GPU, so each candidate kernel (cands:
 * those made with supportIndirectCommandBuffers; with an inherited pipeline only the encoder's) runs at the shapes in
 * shapes (nshapes[q] of them for cands[q]: the sizes an encoder normally uses) and at every shape the ICB's records
 * hold when this is encoded (what earlier executions encoded); a command of another shape does not run. Commands run in
 * slot order. range: the {location, length} the GPU wrote (executeCommandsInBuffer:indirectBuffer:), or NULL for
 * first and n. A command's own buffers (inheritBuffers NO) become its own address table. */
int nvg_icb_execute_compute_gpu(struct nvg_cmd *c, struct nvg_icb *icb, uint32_t first, uint32_t n, const struct nvg_buffer *range,
                                uint64_t range_off, struct nvg_kernel *const *cands, const uint32_t (*shapes)[3],
                                const uint32_t *nshapes, uint32_t ncand);
/* executeCommandsInBuffer:withRange: inside a render encoder (nvg_render_begin) or a compute encoder
 * (nvg_compute_begin). -1 when refused (the command buffer's error says why). */
int nvg_icb_execute_render(struct nvg_cmd *c, struct nvg_icb *icb, uint32_t first, uint32_t n);
int nvg_icb_execute_compute(struct nvg_cmd *c, struct nvg_icb *icb, uint32_t first, uint32_t n);
#endif
