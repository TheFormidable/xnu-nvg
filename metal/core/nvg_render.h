/* SPDX-License-Identifier: GPL-3.0-only */
/* nvg-core render (NVGMetal F2, package "render"): render pipelines, depth-stencil state, render passes and the render
 * command encoder, in C, over the proprietary driver's Vulkan 1.3 (dynamic rendering, synchronization2, extended dynamic
 * state). What MTLRenderPipelineState, MTLDepthStencilState and MTLRenderCommandEncoder of the frontal call.
 *
 *  - Pipelines: an MTLRenderPipelineDescriptor (vertex descriptor, color attachments with blending and write masks,
 *    depth and stencil formats, sample count, alpha to coverage, rasterization enabled, input primitive topology) is
 *    checked against Metal's rules and the device's, then built by the caller's callback (NVGMetal:
 *    nvg_shader_render_pipeline, AIR -> NVVM -> S3; host tests: SPIR-V stand-ins) against the graphics layout. The
 *    pipeline-state keys of the GLVC come with it (struct nvg_render_state, nvg_glvc_state.h). A pipeline has variants
 *    for what Vulkan bakes and Metal sets on the encoder: the topology class (when Metal's is Unspecified), the fill mode
 *    and the depth clip mode.
 *  - Everything else Metal sets on the encoder is Vulkan 1.3 dynamic state: viewport (negative height: Metal's clip
 *    space has y up, its framebuffer y down, as Vulkan's), scissor, cull mode, front face, depth bias, blend color,
 *    stencil reference, the whole depth-stencil state (MTLDepthStencilState is plain data here), topology, primitive
 *    restart (Metal: always on for strips, indexed draws).
 *  - Graphics layout: the integrator's (nvg_device_graphics_layout): set 0 = vertex function, set 1 = fragment function
 *    (air2nvvm's sets), each with every band of nvg_binding_abi.h and the address table at 640 (uniform buffer,
 *    dynamic), set 2 the argument-buffer heap. Textures, samplers and the heap are bound by their packages through the
 *    device's argument hooks; this package asks them at each draw, for both stages. Vertex attributes come through
 *    Vulkan's vertex input: location = Metal attribute index (air2nvvm reads slot 19 + location), binding = the
 *    [[buffer(n)]] index.
 *  - Encoder: recorded into a secondary VkCommandBuffer per segment, so that the barriers for everything the encoder
 *    uses (attachments, vertex, index and shader buffers, textures, what useResource names) are recorded before
 *    vkCmdBeginRendering, as Metal tracks hazards per encoder. memoryBarrier ends a segment: the pass is ended, the
 *    barriers recorded and the pass begun again with its attachments loaded (load actions apply to the first segment,
 *    store and resolve actions to the last one).
 *
 * Optional features (dual-source blending, independent blending of different attachments, Lines fill, depth clamp,
 * alpha to one, depth bias clamp, instance step rates other than 1) are used when the device has them
 * (nvg_device_caps) and refused with a reason when it does not. Refused with a reason (never emulated): more than one
 * viewport (not implemented yet), tessellation (patch step
 * functions), visibility results (occlusion queries), separate depth and stencil textures (Vulkan needs one image),
 * Memoryless attachments, programmable sample positions, vertex amplification above 1. */
#ifndef NVG_RENDER_H
#define NVG_RENDER_H
#include <stddef.h>
#include <stdint.h>
#include <vulkan/vulkan_core.h>
#include "nvg_device.h"
#include "nvg_glvc_state.h"
#include "nvg_render_fmt.h"

struct nvg_texture;

/* ---- Metal enumerations (Apple metal-cpp) ------------------------------------------------------------------------- */
enum { NVG_PRIM_POINT = 0, NVG_PRIM_LINE = 1, NVG_PRIM_LINE_STRIP = 2, NVG_PRIM_TRIANGLE = 3, NVG_PRIM_TRIANGLE_STRIP = 4,
       NVG_PRIM_PATCH = 5 /* drawPatches: only a tessellated pipeline (desc.tess.control_points != 0) draws it, and it draws nothing else */ };
enum { NVG_TOPO_UNSPECIFIED = 0, NVG_TOPO_POINT = 1, NVG_TOPO_LINE = 2, NVG_TOPO_TRIANGLE = 3 };   /* MTLPrimitiveTopologyClass */
enum { NVG_STEP_CONSTANT = 0, NVG_STEP_PER_VERTEX = 1, NVG_STEP_PER_INSTANCE = 2, NVG_STEP_PER_PATCH = 3,
       NVG_STEP_PER_PATCH_CONTROL_POINT = 4 };                                                       /* MTLVertexStepFunction */
enum { NVG_TESS_PARTITION_POW2 = 0, NVG_TESS_PARTITION_INTEGER = 1, NVG_TESS_PARTITION_FRACTIONAL_ODD = 2,
       NVG_TESS_PARTITION_FRACTIONAL_EVEN = 3 };                                                     /* MTLTessellationPartitionMode */
enum { NVG_TESS_FACTOR_CONSTANT = 0, NVG_TESS_FACTOR_PER_PATCH = 1, NVG_TESS_FACTOR_PER_INSTANCE = 2,
       NVG_TESS_FACTOR_PER_PATCH_AND_INSTANCE = 3 };                                                 /* MTLTessellationFactorStepFunction */
enum { NVG_TESS_FACTOR_HALF = 0 };                                                                   /* MTLTessellationFactorFormat */
enum { NVG_TESS_CP_INDEX_NONE = 0, NVG_TESS_CP_INDEX_UINT16 = 1, NVG_TESS_CP_INDEX_UINT32 = 2 };      /* MTLTessellationControlPointIndexType */
enum { NVG_TESS_DOMAIN_TRIANGLE = 1, NVG_TESS_DOMAIN_QUAD = 2 };   /* the patch kind of the post-tessellation vertex function ([[patch(triangle|quad, n)]]) */
enum { NVG_INDEX_UINT16 = 0, NVG_INDEX_UINT32 = 1 };                                                 /* MTLIndexType */
enum { NVG_CULL_NONE = 0, NVG_CULL_FRONT = 1, NVG_CULL_BACK = 2 };                                   /* MTLCullMode */
enum { NVG_WINDING_CLOCKWISE = 0, NVG_WINDING_COUNTER_CLOCKWISE = 1 };                               /* MTLWinding */
enum { NVG_FILL_FILL = 0, NVG_FILL_LINES = 1 };                                                      /* MTLTriangleFillMode */
enum { NVG_DEPTH_CLIP = 0, NVG_DEPTH_CLAMP = 1 };                                                     /* MTLDepthClipMode */
enum { NVG_LOAD_DONT_CARE = 0, NVG_LOAD_LOAD = 1, NVG_LOAD_CLEAR = 2 };                               /* MTLLoadAction */
enum { NVG_STORE_DONT_CARE = 0, NVG_STORE_STORE = 1, NVG_STORE_RESOLVE = 2, NVG_STORE_STORE_AND_RESOLVE = 3,
       NVG_STORE_UNKNOWN = 4, NVG_STORE_CUSTOM_RESOLVE = 5 };                                        /* MTLStoreAction */
enum { NVG_DEPTH_RESOLVE_SAMPLE0 = 0, NVG_DEPTH_RESOLVE_MIN = 1, NVG_DEPTH_RESOLVE_MAX = 2 };          /* MTLMultisampleDepthResolveFilter */
enum { NVG_STENCIL_RESOLVE_SAMPLE0 = 0, NVG_STENCIL_RESOLVE_DEPTH_RESOLVED_SAMPLE = 1 };              /* MTLMultisampleStencilResolveFilter */
enum { NVG_RENDER_STAGE_VERTEX = 1, NVG_RENDER_STAGE_FRAGMENT = 2, NVG_RENDER_STAGE_OBJECT = 8 };                                 /* MTLRenderStages */
/* MTLVertexFormat values are Apple's (1 UChar2 ... 55 FloatRGB9E5); MTLBlendFactor, MTLBlendOperation, MTLCompareFunction,
 * MTLStencilOperation and MTLColorWriteMask too. */

/* VkFormat of an MTLVertexFormat, VK_FORMAT_UNDEFINED for Invalid or an unknown value; *bytes its size */
VkFormat nvg_vertex_format(uint32_t mtl_vertex_format, uint32_t *bytes);


/* ---- graphics layout ------------------------------------------------------------------------------------------------ */
#define NVG_RENDER_SET_VERTEX   0u
#define NVG_RENDER_SET_FRAGMENT 1u
#define NVG_RENDER_VERTEX_BUFFERS 31u
/* The layout every render pipeline is built against: the integrator's nvg_device_graphics_layout (set 0 vertex, set 1
 * fragment, set 2 the argument-buffer heap, 48 bytes of push), with its create infos for nvg_s3_layout_id. */
VkPipelineLayout nvg_render_layout(struct nvg_device *d, const VkDescriptorSetLayoutCreateInfo *sets[NVG_PIPELINE_SETS],
                                   const VkPushConstantRange **push);
/* the layout of pipelines with an object function (sets 0, 1, heap, object set 3; push range with the task stage), or none */
VkPipelineLayout nvg_render_object_layout(struct nvg_device *d, const VkDescriptorSetLayoutCreateInfo *sets[4], const VkPushConstantRange **push);

/* ---- render pipelines --------------------------------------------------------------------------------------------- */
struct nvg_render_color_desc {
    uint32_t pixel_format;            /* MTLPixelFormat, 0 = no attachment */
    uint32_t write_mask;              /* MTLColorWriteMask (red 8, green 4, blue 2, alpha 1) */
    int blending;
    uint32_t rgb_op, alpha_op, src_rgb, dst_rgb, src_alpha, dst_alpha;
};
struct nvg_vertex_attribute_desc { uint32_t format, offset, buffer_index; };   /* format 0: unused attribute */
struct nvg_vertex_layout_desc { uint32_t stride, step_function, step_rate; };
/* The tessellation state of a render pipeline (MTLRenderPipelineDescriptor's tessellation properties and the post-tessellation
 * vertex function's patch kind). control_points 0: not tessellated. A tessellated pipeline is a vertex stage that passes the control
 * points through, a control stage that reads Metal's factor buffer (half) and writes the Vulkan levels, and the evaluation stage
 * (Metal's vertex function); NVGMetal needs the device layout with the tessellation stages (NVG_TESSELLATION=1, nvg_device_caps.tess_layout).
 * pow2 partitioning is integer partitioning of factors the control stage rounds up to a power of two. Refused: a per-instance factor step, a factor format other than half, isolines (Metal has
 * none), per-patch vertex step functions. */
struct nvg_tess_desc {
    uint32_t control_points;      /* maxPatchControlPoints of the pipeline (the patch's control points), 1-32 */
    uint32_t domain;              /* NVG_TESS_DOMAIN_* */
    uint32_t partition;           /* NVG_TESS_PARTITION_* */
    uint32_t factor_step;         /* NVG_TESS_FACTOR_*: constant (every patch reads the first entry) or per patch */
    uint32_t factor_format;       /* NVG_TESS_FACTOR_HALF */
    uint32_t winding;             /* tessellationOutputWindingOrder: NVG_WINDING_* */
    uint32_t cp_index_type;       /* NVG_TESS_CP_INDEX_*: tessellationControlPointIndexType (the draw's index buffer) */
    uint32_t max_factor;          /* maxTessellationFactor (0 = Metal's default 16, at most 64) */
};
/* Where the control stage finds what the encoder set: push words (the address table has no free entry) */
#define NVG_STENCIL_PUSH_WORD 7u    /* [[stencil]] export: the bit the draw writes (0: the first pass), air2nvvm kStencilPushWord */
#define NVG_TESS_PUSH_SCALE   8u    /* the factor scale, float bits */
#define NVG_TESS_PUSH_FACTORS 10u   /* the factor buffer's device address, low and high words (for a constant step, already the first entry) */
/* an object function's address table: its device address, low and high words (air2nvvm --table-push). Set 3's table reaches
 * the task stage wrong on the proprietary driver: with a dynamic uniform buffer in the task and another in the mesh stage
 * the task reads the mesh's, and a plain one hangs the GPU once the layout's other sets are NVGMetal's (K1 rondas 45-53,
 * shader/nvvm_graphics/pb/task); push words reach it. Mesh and tessellation never share a pipeline, so the words are free. */
#define NVG_OBJECT_PUSH_TABLE 10u
#define NVG_RENDER_VIEWPORTS 16   /* Metal's most viewports and scissor rectangles */
struct nvg_render_pipeline_desc {
    struct nvg_tess_desc tess;
    struct nvg_render_color_desc color[8];
    uint32_t depth_format, stencil_format;   /* MTLPixelFormat, 0 = none */
    uint32_t samples;                        /* rasterSampleCount (0 = 1) */
    int alpha_to_coverage, alpha_to_one;
    int rasterization;                       /* rasterizationEnabled */
    int has_fragment;                        /* a fragment function was given */
    uint32_t topology_class;                 /* inputPrimitiveTopology */
    int has_vertex_descriptor;
    struct nvg_vertex_attribute_desc attr[31];
    struct nvg_vertex_layout_desc layout[31];
    uint32_t dynamic_stride_mask;            /* bit b: buffer b's stride is MTLBufferLayoutStrideDynamic (the encoder's attributeStride:) */
    int per_sample;                          /* the fragment runs per sample (from its reflection; 0 when unknown) */
    uint32_t max_vertex_amplification;       /* 0 or 1, or the multiview count (M10) */
    int viewport_index;                      /* the vertex (or mesh) function writes [[viewport_array_index]] (air2nvvm_info) */
    uint32_t fetch_mask;                     /* [[color(n)]] framebuffer fetch: bit n when the fragment function reads attachment n */
    int stencil_export;                      /* the fragment writes [[stencil]] (air2nvvm_info.stencil_export): emulated by the encoder */
    int mesh;                                /* a mesh pipeline (MTLMeshRenderPipelineDescriptor): mesh + fragment, no vertex descriptor,
                                                built per threadsPerMeshThreadgroup of the draws (nvg_render_mesh_pipeline_create) */
    int object;                              /* ... with an object function (M11): Vulkan's task stage, its own set 3 and the
                                                object layout (nvg_render_object_layout); built per threadsPerObjectThreadgroup too */
    uint8_t fetch_slot[8];                   /* ... and the fragment texture slot (binding 32 + slot) it reads that attachment's copy at
                                                (air2nvvm_info.fetch_slot): the encoder copies the attachment to a scratch image
                                                before the draw and binds it there */
};

/* Builds one variant. ci is complete except its stages (stageCount 0): the callback adds the vertex and fragment
 * stages (NVGMetal: nvg_shader_render_pipeline with rs) and creates the pipeline. Returns a VkResult; why (may be NULL)
 * takes the callback's reason. */
typedef VkResult (*nvg_render_build_fn)(void *ctx, const VkGraphicsPipelineCreateInfo *ci, const struct nvg_render_state *rs,
                                        VkPipeline *out, char *why, size_t why_len);

/* Builds one variant of a mesh pipeline: as nvg_render_build_fn, for the draws' threadsPerMeshThreadgroup (mesh_local[0..2], each
 * >= 1), threadsPerObjectThreadgroup (mesh_local[3..5], each >= 1 with an object function, else 0) and the object function's
 * threadgroup memory per [[threadgroup(n)]] index (mesh_local[6 + n], setObjectThreadgroupMemoryLength; 0 where unset) */
#define NVG_MESH_KEY_WORDS (6u + NVG_TG_SLOTS)
typedef VkResult (*nvg_render_mesh_build_fn)(void *ctx, const VkGraphicsPipelineCreateInfo *ci, const struct nvg_render_state *rs,
                                             const uint32_t mesh_local[NVG_MESH_KEY_WORDS], VkPipeline *out, char *why, size_t why_len);

struct nvg_render_pipeline;
/* A mesh pipeline (desc->mesh 1): checks the descriptor only (the stages are compiled per threadgroup size, at the first draw that
 * uses it). Needs caps.mesh_layout (NVG_MESH=1). 0, or -1 when refused (why). */
int nvg_render_mesh_pipeline_create(struct nvg_device *d, const struct nvg_render_pipeline_desc *desc, nvg_render_mesh_build_fn build,
                                    void *ctx, struct nvg_render_pipeline **out, char *why, size_t why_len);
/* Checks the descriptor and builds the default variant now, so a pipeline Metal or the device refuses fails here.
 * 0, or a VkResult (< 0) from the build, or -1 for a descriptor refused (why). The callback and ctx stay the caller's
 * until nvg_render_pipeline_destroy. */
int nvg_render_pipeline_create(struct nvg_device *d, const struct nvg_render_pipeline_desc *desc, nvg_render_build_fn build,
                               void *ctx, struct nvg_render_pipeline **out, char *why, size_t why_len);
/* pipelines are destroyed after the command buffers using them completed */
void nvg_render_pipeline_destroy(struct nvg_device *d, struct nvg_render_pipeline *p);
const struct nvg_render_state *nvg_render_pipeline_state(const struct nvg_render_pipeline *p);
unsigned nvg_render_pipeline_variant_count(const struct nvg_render_pipeline *p);

/* ---- depth-stencil state (plain data: Vulkan 1.3 sets all of it dynamically) --------------------------------------- */
struct nvg_stencil_desc {
    uint32_t compare;                         /* MTLCompareFunction */
    uint32_t stencil_fail, depth_fail, pass;  /* MTLStencilOperation: stencilFailure, depthFailure, depthStencilPass */
    uint32_t read_mask, write_mask;
};
struct nvg_depth_stencil_desc {
    uint32_t depth_compare;                   /* MTLCompareFunction (Always and no write: no depth test) */
    int depth_write;
    int front_enabled, back_enabled;          /* frontFaceStencil / backFaceStencil given */
    struct nvg_stencil_desc front, back;
};
/* Metal's defaults: Always, no write, no stencil (Always, Keep x3, masks 0xff) */
void nvg_depth_stencil_default(struct nvg_depth_stencil_desc *ds);

/* ---- render passes ---------------------------------------------------------------------------------------------------- */
struct nvg_render_attachment {
    struct nvg_texture *texture;              /* NULL: none */
    uint32_t level, slice, depth_plane;
    uint32_t load, store;                     /* NVG_LOAD_*, NVG_STORE_* */
    struct nvg_texture *resolve;
    uint32_t resolve_level, resolve_slice, resolve_depth_plane;
    uint32_t resolve_filter;                  /* depth: NVG_DEPTH_RESOLVE_*, stencil: NVG_STENCIL_RESOLVE_* */
    double clear[4];                          /* color; depth in clear[0] */
    uint32_t clear_stencil;
};
struct nvg_render_pass_desc {
    struct nvg_render_attachment color[8], depth, stencil;
    uint32_t width, height;                   /* renderTargetWidth/Height: 0 = from the attachments */
    uint32_t layers;                          /* renderTargetArrayLength: 0 = 1 */
    uint32_t default_samples;                 /* defaultRasterSampleCount, for a pass without attachments */
    const struct nvg_buffer *visibility_buffer; /* retained by the frontal until completion */
    uint32_t nsample_positions;               /* setSamplePositions:count: other than the standard ones (0: none) */
    float sample_positions[16][2];            /* x, y in [0, 15/16] of the pixel, top-left origin */
};

/* Begins a render encoder: checks the descriptor (why on failure; the command buffer is not failed: Metal returns nil
 * from renderCommandEncoderWithDescriptor:). 0, -1 refused, or a VkResult. */
int nvg_render_begin(struct nvg_cmd *c, const struct nvg_render_pass_desc *pass, char *why, size_t why_len);
/* endEncoding: the last segment runs with the store and resolve actions */
void nvg_render_end(struct nvg_cmd *c);
/* Counting visibility (64-bit precise sample count); Boolean normalization and accumulation across
 * encoder barriers are not implemented yet and fail explicitly. */
void nvg_render_set_visibility(struct nvg_cmd *c, uint32_t mode, uint64_t offset);
/* memoryBarrierWithScope / memoryBarrierWithResources: ends the segment, so the next one's barriers order after it */
void nvg_render_memory_barrier(struct nvg_cmd *c);
/* setColorAttachmentMap: map[n] = the attachment logical colour index n goes to (0..7); NULL: identity */
void nvg_render_set_color_map(struct nvg_cmd *c, const uint8_t map[8]);
struct nvg_texture;
/* dispatchThreadsPerTile: between two segments of the pass (nvg_render.c): begin gives the area and the textures the tile
 * kernel writes, and opens compute state; dispatch with nvg_compute_*; end copies back and resumes */
int nvg_render_tile_begin(struct nvg_cmd *c, uint32_t samples, uint32_t *width, uint32_t *height, struct nvg_texture *tex[8], char *why, size_t why_len);
void nvg_render_tile_end(struct nvg_cmd *c);
/* Commands of other packages inside the pass (waitForFence:beforeStages:, sampleCountersInBuffer:atSampleIndex:
 * withBarrier:): ends the segment when it has draws, so what the caller records next into the primary command buffer
 * (nvg_cmd_fence_wait, nvg_cmd_sample_counter) runs after the draws before it and before the ones after it. 0, or -1
 * outside a render encoder or after an error (what names the call in the error). */
int nvg_render_break(struct nvg_cmd *c, const char *what);
/* setVertexAmplificationCount:viewMappings: (M10): count views as a multiview pass; map[i] = { render target array
 * index offset, viewport array index offset } (NULL: Metal's default, view i to slice i); only the identity routing to
 * viewport 0 maps to multiview, another fails the command buffer */
void nvg_render_set_amplification(struct nvg_cmd *c, uint32_t count, const uint32_t (*map)[2]);
/* The next sub-encoder of a parallel render encoder: Metal's default state, no buffers, and the packages' per-encoder
 * bindings (textures, samplers, useResource) forgotten; same pass, same segment. */
void nvg_render_reset_state(struct nvg_cmd *c);
/* setColorStoreAction:atIndex: (0-7), setDepthStoreAction: (8), setStencilStoreAction: (9): for an attachment begun
 * with NVG_STORE_UNKNOWN (an Unknown still there at endEncoding stores) */
#define NVG_RENDER_ATTACHMENT_DEPTH 8u
#define NVG_RENDER_ATTACHMENT_STENCIL 9u
void nvg_render_set_store_action(struct nvg_cmd *c, uint32_t attachment, uint32_t store);

/* state */
void nvg_render_set_pipeline(struct nvg_cmd *c, struct nvg_render_pipeline *p);
void nvg_render_set_depth_stencil(struct nvg_cmd *c, const struct nvg_depth_stencil_desc *ds);   /* NULL: Metal's default */
void nvg_render_set_viewport(struct nvg_cmd *c, double x, double y, double w, double h, double znear, double zfar);
void nvg_render_set_scissor(struct nvg_cmd *c, uint32_t x, uint32_t y, uint32_t w, uint32_t h);
/* setViewports:count: and setScissorRects:count: (1 to NVG_RENDER_VIEWPORTS): v[6i..] = x, y, w, h, znear, zfar; r[4i..] = x, y, w, h */
void nvg_render_set_viewports(struct nvg_cmd *c, const double *v, uint32_t n);
void nvg_render_set_scissors(struct nvg_cmd *c, const uint32_t *r, uint32_t n);
void nvg_render_set_cull(struct nvg_cmd *c, uint32_t mode);
void nvg_render_set_primitive_restart(struct nvg_cmd *c, int on);
void nvg_render_set_winding(struct nvg_cmd *c, uint32_t winding);
void nvg_render_set_fill(struct nvg_cmd *c, uint32_t mode);
void nvg_render_set_depth_clip(struct nvg_cmd *c, uint32_t mode);
void nvg_render_set_depth_bias(struct nvg_cmd *c, float bias, float slope, float clamp);
void nvg_render_set_depth_bounds(struct nvg_cmd *c, float lo, float hi);   /* [0, 1]: no test */
void nvg_render_set_blend_color(struct nvg_cmd *c, float r, float g, float b, float a);
void nvg_render_set_stencil_ref(struct nvg_cmd *c, uint32_t front, uint32_t back);
/* per stage (NVG_RENDER_STAGE_VERTEX or _FRAGMENT): [[buffer(n)]], also a vertex buffer binding n when the pipeline's
 * vertex descriptor reads buffer n */
void nvg_render_set_buffer(struct nvg_cmd *c, uint32_t stage, uint32_t index, const struct nvg_buffer *b, uint64_t offset);
/* setVertexBuffer:offset:attributeStride:atIndex: (and the bytes/offset forms): the stride of vertex buffer index, read by
 * pipelines whose vertex descriptor gives that buffer MTLBufferLayoutStrideDynamic */
void nvg_render_set_vertex_stride(struct nvg_cmd *c, uint32_t index, uint32_t stride);
void nvg_render_set_offset(struct nvg_cmd *c, uint32_t stage, uint32_t index, uint64_t offset);
int nvg_render_set_bytes(struct nvg_cmd *c, uint32_t stage, uint32_t index, const void *data, size_t len);
/* Textures and samplers of a stage are the textures package's (it binds them through the device's argument hooks,
 * nvg_device_internal.h); every draw asks the hooks of both stages for their writes, uses and set 2. */
/* useResource:usage:stages: (argument buffers' resources): the uses join the current segment's barrier point */
int nvg_render_use(struct nvg_cmd *c, const struct nvg_hz_use *u, size_t n);

/* draws: -1 when refused or after an error recorded in the command buffer (nvg_cmd_error) */
int nvg_render_draw(struct nvg_cmd *c, uint32_t primitive, uint32_t vertex_start, uint32_t vertex_count,
                    uint32_t instance_count, uint32_t base_instance);
int nvg_render_draw_indexed(struct nvg_cmd *c, uint32_t primitive, uint32_t index_count, uint32_t index_type,
                            const struct nvg_buffer *index_buffer, uint64_t index_offset, uint32_t instance_count,
                            int32_t base_vertex, uint32_t base_instance);
/* setTessellationFactorBuffer:offset:instanceStride: and setTessellationFactorScale:. The factors are half: 6 per patch of a quad domain
 * (4 edges, 2 inside), 4 of a triangle one. A non-zero instance stride and a scale other than 1 are held for the control stage. */
int nvg_render_set_tess_factors(struct nvg_cmd *c, const struct nvg_buffer *b, uint64_t offset, uint64_t instance_stride);
void nvg_render_set_tess_factor_scale(struct nvg_cmd *c, float scale);
/* drawPatches:patchIndexBuffer:...: needs a tessellated pipeline. patch_start must be 0 (what Metal numbers patches from with a start
 * is not measured) and no patch index buffer (patchIndexBuffer nil); cp_index is the control point index buffer or NULL. -1 when refused. */
int nvg_render_draw_patches(struct nvg_cmd *c, uint32_t patch_start, uint32_t patch_count, const struct nvg_buffer *patch_index,
                            const struct nvg_buffer *cp_index, uint64_t cp_index_offset, uint32_t instance_count, uint32_t base_instance);

/* drawMeshThreadgroups:threadsPerObjectThreadgroup:threadsPerMeshThreadgroup: with a mesh pipeline: groups[3] mesh threadgroups
 * of mesh_local[3] threads, or with an object function groups[3] object threadgroups of object_local[3] threads (ignored, may be
 * NULL, without one). -1 when refused. */
int nvg_render_draw_mesh(struct nvg_cmd *c, const uint32_t groups[3], const uint32_t mesh_local[3], const uint32_t object_local[3]);
/* setObjectThreadgroupMemoryLength:atIndex: (rounded up to 16 bytes, as Metal); the encoder's later mesh draws build their
 * variant with it. -1 when refused (index past NVG_TG_SLOTS, or past the device's task shared memory) */
int nvg_render_set_object_threadgroup_bytes(struct nvg_cmd *c, uint32_t index, uint32_t len);
/* drawMeshThreadgroupsWithIndirectBuffer: three uint32 threadgroup counts at off (M11) */
int nvg_render_draw_mesh_indirect(struct nvg_cmd *c, const struct nvg_buffer *b, uint64_t off, const uint32_t mesh_local[3],
                                  const uint32_t object_local[3]);

/* For the indirect draws of the arguments package: everything a draw binds (pipeline, state, tables, vertex and index
 * buffers, their uses), then the secondary command buffer to record the draw into; VK_NULL_HANDLE after nvg_cmd_fail.
 * index_buffer NULL for a non-indexed draw. */
VkCommandBuffer nvg_render_prepare_draw(struct nvg_cmd *c, uint32_t primitive, const struct nvg_buffer *index_buffer,
                                        uint64_t index_offset, uint32_t index_type);

/* The encoder's pipeline and both stages' buffers (setBuffer, setBytes): saved before an indirect command buffer that
 * changes them is replayed (executeCommandsInBuffer:withRange:), restored after it. nvg_render_save: NULL after
 * nvg_cmd_fail (outside an encoder, no memory). nvg_render_restore reapplies the state and frees s (NULL: nothing). */
struct nvg_render_saved;
struct nvg_render_saved *nvg_render_save(struct nvg_cmd *c);
void nvg_render_restore(struct nvg_cmd *c, struct nvg_render_saved *s);

/* drawPrimitives:indirectBuffer:indirectBufferOffset: and drawIndexedPrimitives:indexType:indexBuffer:indexBufferOffset:
 * indirectBuffer:indirectBufferOffset:: the indirect buffer's use joins the segment, then nvg_render_prepare_draw and
 * the arguments package's nvg_args_draw_indirect / nvg_args_draw_indexed_indirect (nvg_args.h). Without that package
 * linked the command buffer fails with the reason. -1 when refused. */
int nvg_render_draw_indirect(struct nvg_cmd *c, uint32_t primitive, const struct nvg_buffer *indirect, uint64_t offset);
/* count indirect records of stride bytes (VkDrawIndirectCommand, or VkDrawIndexedIndirectCommand with index buffer ib of
 * itype at offset 0): an execution of a GPU-encoded ICB (M12 phase 2) */
int nvg_render_pipeline_has_vertex_descriptor(const struct nvg_render_pipeline *p);
uint32_t nvg_render_pipeline_topology_class(const struct nvg_render_pipeline *p);   /* MTLPrimitiveTopologyClass */
/* M12 phase 2: the stage's address table the next draw binds (32 entries, unbound filled), and drawing with another one */
int nvg_render_stage_table(struct nvg_cmd *c, uint32_t stage, uint64_t out[32]);
void nvg_render_stage_table_at(struct nvg_cmd *c, uint32_t stage, VkBuffer buf, uint64_t off, VkDeviceAddress va);
void nvg_render_stage_table_release(struct nvg_cmd *c, uint32_t stage);
int nvg_render_draw_indirect_n(struct nvg_cmd *c, uint32_t prim, uint32_t itype, const struct nvg_buffer *ib, const struct nvg_buffer *b,
                               uint64_t off, uint32_t count, uint32_t stride);
int nvg_render_draw_indexed_indirect(struct nvg_cmd *c, uint32_t primitive, uint32_t index_type, const struct nvg_buffer *index_buffer,
                                     uint64_t index_offset, const struct nvg_buffer *indirect, uint64_t offset);

/* the render package's statistics for tests: segments begun, argument sets made, draws, bindings not recorded again */
/* sets: argument sets made; sets_reused: draws that kept the last set with the packages' bindings (the same writes);
 * unbound: address table entries written with the zero buffer's address (nothing bound there: nvg_dev_zero_address) */
struct nvg_render_stats { uint64_t segments, sets, draws, binds_skipped, breaks, sets_reused, unbound; };
struct nvg_render_stats nvg_render_stats(struct nvg_cmd *c);
/* Draws that read [[color(n)]] so far in this process: through copies of the attachments, and without copies (caps.fetch_local) */
void nvg_render_fetch_counts(uint64_t *copies, uint64_t *local);

#endif
