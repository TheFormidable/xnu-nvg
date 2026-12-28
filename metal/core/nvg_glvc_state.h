/* SPDX-License-Identifier: GPL-3.0-only */
/* nvg-core: the pipeline-state keys of a GLVC (the YAML NVIDIA's compiler takes with air2nvvm's NVVM), computed from a
 * Metal render pipeline descriptor instead of read from the driver's own GLVC of a SPIR-V shader.
 *
 * tools/dp_template.py splits every dp/cgopts key into device (a per-model template), shader (ours) and state. The
 * state keys are what the ICD derives from the pipeline create info; S3 has no driver GLVC to take them from, so NVGMetal
 * computes them here. Every rule is measured: pb32 (shader/nvvm_graphics/pb/p17_sweep.c, 35 pipelines under the hook,
 * metal/caps/glvc-state-pb32.txt) against the driver's GLVC of each, and the code effect of each key checked on the
 * driver's NVuc of the same shader:
 *
 *   fragmentOutputMask   4 bits per render target (component c of target t at bit 4t + c): the attachment's color write
 *                        mask within its format's components; 0 for an absent attachment. Vertex and mesh: 0xFFFFFFFF.
 *                        Changes code (masked components and what fed them are dropped).
 *   blendOptParams       8 entries (mode, format), fragment only (vertex: none, count 0). Unused past the last
 *                        attachment or for a write mask of 0; None for an attachment without blending. With blending,
 *                        two measured optimizations make the compiler kill fragments that cannot change the target:
 *                        AlphaZero (SourceAlpha, OneMinusSourceAlpha, Add; Unorm8 and Unorm10: kill when alpha is below
 *                        half a unit) and AlphaAndColorZero (One, One, Add; Unorm8 and FP16). Anything not measured is
 *                        None, which is always correct (no kill), only not optimized. Changes code.
 *   blendOptHasDepthStencilWrites  depth writes, or stencil writes, enabled. No code change alone.
 *   perSampleShading     the fragment runs per sample. Changes code; it also makes the position's x and y live.
 *   deadOutputMask       the stage before the rasterizer (vertex, mesh): 256 bits, attribute slot s component c at bit
 *                        4s + c, set when the fragment does not read it. Slot 0 (position) keeps w live always and x, y,
 *                        z live as the fragment reads gl_FragCoord (x, y measured: pb30; also under per-sample shading); the
 *                        primitive id (slot 2, component 0) live as the fragment reads it (pb35, a mesh stage); location L is slot
 *                        19 + L. With rasterization disabled, all zero. Fragment and compute: all zero.
 *   vertexMode           NVVM_VERTEX_MODE_AB for every vertex and mesh stage of a graphics pipeline (pb28, pb30, pb32).
 *   meshUsesTaskShader   true in the mesh stage of a pipeline with an object (task) stage, false in every other stage
 *                        (pb35: ctask's mesh true; its task and fragment, and cclip/cprim's mesh, false).
 *
 * Not measured, so not claimed: blending of other formats and factors (None), implicit per-sample shading from a
 * sample_id read (the caller says per_sample), fragment reads of builtins other than the position (unmeasured is set). */
#ifndef NVG_GLVC_STATE_H
#define NVG_GLVC_STATE_H
#include <stddef.h>
#include <stdint.h>

/* Metal enumerations (Apple metal-cpp, Metal/MTLRenderPipeline.hpp). */
enum { NVG_MTL_BLEND_ZERO = 0, NVG_MTL_BLEND_ONE = 1, NVG_MTL_BLEND_SOURCE_ALPHA = 4, NVG_MTL_BLEND_ONE_MINUS_SOURCE_ALPHA = 5 };
enum { NVG_MTL_BLEND_OP_ADD = 0 };
enum { NVG_MTL_WRITE_RED = 8, NVG_MTL_WRITE_GREEN = 4, NVG_MTL_WRITE_BLUE = 2, NVG_MTL_WRITE_ALPHA = 1 };

struct nvg_color_attachment_state {
    uint32_t pixel_format;   /* MTLPixelFormat; 0 (Invalid): no attachment */
    uint32_t write_mask;     /* MTLColorWriteMask */
    int blending;
    uint32_t rgb_op, alpha_op, src_rgb, dst_rgb, src_alpha, dst_alpha;   /* MTLBlendOperation, MTLBlendFactor */
};
struct nvg_render_state {
    uint32_t color_count;    /* attachments 0..color_count-1 (Metal: the highest with a pixel format, plus one) */
    struct nvg_color_attachment_state color[8];
    int depth_write;         /* a depth attachment with depth writes enabled */
    int stencil_write;       /* a stencil attachment whose state can write it (a write mask and an op other than keep) */
    uint32_t samples;        /* rasterSampleCount */
    int alpha_to_coverage;
    int per_sample;          /* the fragment runs per sample (reads sample_id or a sample-interpolated input) */
    int rasterization;       /* rasterizationEnabled */
    int object_stage;        /* a mesh pipeline with an object function (Metal's objectFunction) */
    uint32_t amplification;  /* vertex amplification count of a multiview pipeline (0: none): air2nvvm --amplification */
    /* tessellation (all zero when the pipeline is not): the stages are vertex (pass through), control, evaluation (Metal's vertex function) */
    uint32_t tess_control_points;
    uint32_t tess_domain;    /* 1 triangles, 2 quads (NVG_TESS_DOMAIN_*) */
    uint32_t tess_spacing;   /* 0 equal (integer partitioning), 1 fractional odd, 2 fractional even */
    uint32_t tess_ccw;       /* the tessellator's output winding is counter-clockwise */
    uint32_t tess_factor_step;   /* 0 constant, 1 per patch: how the control stage indexes the factor buffer */
    uint32_t tess_max_factor;
    uint32_t tess_pow2;      /* pow2 partitioning: equal spacing (0) with every factor rounded up to a power of two in the control stage */
    /* setColorAttachmentMap: when mapped, color[] above is by attachment and the fragment's [[color(n)]] output goes to
     * attachment color_map[n] (8: to none): air2nvvm --color-map */
    uint8_t mapped, color_map[8];
};

/* what the fragment reads live (air2nvvm's fragment_twin reflection, made with --output-mask = fragment_output_mask) */
struct nvg_fragment_reads {
    uint32_t frag_coord;     /* components of the position read (x 1, y 2, z 4, w 8) */
    uint32_t point_coord, builtins;   /* builtins: the twin's bits (front facing 1, primitive id 2, sample id 4, ...) */
    uint32_t count;
    struct { uint32_t location, read; } in[32];
};

#define NVG_FRAG_READS_PRIMITIVE_ID 2u   /* measured (pb35); every other builtin read sets unmeasured */

enum { NVG_BLENDOPT_UNUSED = 0, NVG_BLENDOPT_NONE, NVG_BLENDOPT_ALPHA_ZERO, NVG_BLENDOPT_ALPHA_AND_COLOR_ZERO };
enum { NVG_BLENDFMT_UNUSED = 0, NVG_BLENDFMT_UNORM8, NVG_BLENDFMT_UNORM10, NVG_BLENDFMT_FP16 };
enum { NVG_GLVC_FRAGMENT = 0, NVG_GLVC_PRE_RASTER = 1 };   /* fragment; vertex or mesh */

struct nvg_glvc_state {
    uint32_t fragment_output_mask;
    int per_sample_shading, has_depth_stencil_writes;
    uint8_t blend_mode[8], blend_format[8];
    uint32_t dead_output[8];
    int mesh_uses_task_shader;
    uint32_t view_mask;      /* vertex amplification (multiview): the pass's view mask, 0 none (oracle omv: both stages
                                multiviewInShaderViewInstancing, the pre-raster stage multiviewMask) */
    int unmeasured;          /* an input outside the measured rules was met; the keys are the conservative ones */
};

/* the components of a color MTLPixelFormat (red 1, green 2, blue 4, alpha 8); 0 for Invalid or a non-color format */
uint32_t nvg_color_components(uint32_t mtl_pixel_format);

/* the fragment stage's keys (dead_output zero) */
void nvg_glvc_fragment_state(const struct nvg_render_state *rs, struct nvg_glvc_state *out);
/* the vertex or mesh stage's keys: fragment_output_mask all ones, no blend params, dead outputs from reads;
 * meshUsesTaskShader as rs->object_stage */
void nvg_glvc_pre_raster_state(const struct nvg_render_state *rs, const struct nvg_fragment_reads *reads, struct nvg_glvc_state *out);
/* an object stage's keys (written with NVG_GLVC_PRE_RASTER): as a compute stage's, dead outputs all zero (pb35 ctask) */
void nvg_glvc_object_state(struct nvg_glvc_state *out);

/* The state keys, each as the driver writes it in its GLVC: the key's line with its continuation lines, two-space
 * indent, a newline at the end (the extent of the hook's key_block, which splices it). The section is dp or cgopts. */
enum { NVG_GLVC_PER_SAMPLE_SHADING, NVG_GLVC_FRAGMENT_OUTPUT_MASK, NVG_GLVC_NUM_DEAD_OUTPUT_MASK, NVG_GLVC_DEAD_OUTPUT_MASK,
       NVG_GLVC_BLEND_OPT_MODE, NVG_GLVC_BLEND_OPT_EPSILON, NVG_GLVC_BLEND_OPT_NUM_PARAMS, NVG_GLVC_BLEND_OPT_PARAMS,
       NVG_GLVC_BLEND_OPT_HAS_DS_WRITES, NVG_GLVC_VERTEX_MODE, NVG_GLVC_MESH_USES_TASK_SHADER,
       NVG_GLVC_MULTIVIEW_IN_SHADER, NVG_GLVC_MULTIVIEW_MASK, NVG_GLVC_VIEW_INDEX_FROM_LAYER, NVG_GLVC_NKEYS };
const char *nvg_glvc_key_section(int key);
const char *nvg_glvc_key_name(int key);
/* the text of one key for a stage (NVG_GLVC_FRAGMENT or NVG_GLVC_PRE_RASTER); returns its length as snprintf does
 * (truncated past cap), 0 for a key the stage does not have (blendOptParams before the rasterizer) */
size_t nvg_glvc_state_block(const struct nvg_glvc_state *s, int stage, int key, char *out, size_t cap);

/* A GLVC v4 container (shader/nvvm_graphics/tools/glvc.py): 24-byte header (version 4, entry points, binding
 * records, bitcode length, mode, tag) | YAML, NUL | binary tables | bitcode. */
struct nvg_glvc_view { size_t yaml_end; /* offset of the YAML's NUL */ uint32_t bc_len; };
int nvg_glvc_view(const uint8_t *glvc, size_t n, struct nvg_glvc_view *v);   /* 0, or -1 when it is not one */

/* The GLVC with each state key of its dp and cgopts sections replaced by nvg_glvc_state_block's text for the stage,
 * everything else byte for byte (what the hook's "state" splice does with a driver GLVC, without one). Returns the
 * size of the result (written when it fits in cap), or 0 when glvc is not a GLVC or lacks a key the stage has: a
 * GLVC made from the device templates (tools/dp_template.py) has every one. */
size_t nvg_glvc_with_state(const uint8_t *glvc, size_t n, const struct nvg_glvc_state *s, int stage, uint8_t *out, size_t cap);

#endif
