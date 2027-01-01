/* SPDX-License-Identifier: GPL-3.0-only
 *
 * NVGMetal's shader compiler: a Metal function's AIR to a VkPipeline of NVIDIA's proprietary driver in one call, in
 * NVGMetal's own process, through the only production path (Isaac, 2026-12-04 06:10Z): AIR -> NVVM -> S3.
 *
 *   1. libair2nvvm (shader/nvvm_graphics/air2nvvm/air2nvvm_api.h): the AIR into NVVM and the GLVC, with the device
 *      template's dp/cgopts (no SPIR-V, no driver GLVC);
 *   2. metal/core nvg_glvc_with_state: the GLVC's pipeline-state keys from the Metal render pipeline (pb32, pb35);
 *   3. nvg_s3_compile: NVIDIA's own compiler (libnvidia-glvkspirv + libnvidia-gpucomp, unmodified) to NVuc;
 *   4. nvg_s3_pipeline: the NVuc as a pipeline binary with keys donated once per layout and interface (persistent
 *      cache), the fragment twin generated from the fragment's reflected interface.
 *
 * Every step is one that ran on the RTX 5050 on its own (pb25-pb38); this file only chains them, in the order a
 * pipeline needs: the fragment first (its live reads give the vertex or mesh stage's dead outputs and the twin, its
 * varying locations the other stage's --link), then the vertex or mesh stage, then the object stage.
 *
 * Varyings: Metal links a vertex or mesh output to a fragment input by name. The fragment's inputs take locations 0..n-1
 * in the order the fragment declares them (air2nvvm --link-auto); the other stage gets those, and its outputs the
 * fragment does not read take the next free ones. MetalTest's own assignments in the payload (scene, raster2) are the same.
 *
 * Not measured, so not claimed: a twin output other than one u32 (every GPU round's render target was R32Uint; the
 * output type and size are taken from color attachment 0's format, see nvg_shader_twin_output). */
#ifndef NVG_SHADER_H
#define NVG_SHADER_H
#include <stddef.h>
#include <stdint.h>
#include <vulkan/vulkan.h>
#include "air2nvvm_api.h"
#include "nvg_glvc_state.h"
#include "nvg_s3_compile.h"
#include "nvg_s3_pipeline.h"

struct nvg_shader_fn {
    const void *air; size_t air_len;   /* a metallib or a .air file's bytes */
    const char *entry;                 /* the function, or NULL when the module has one */
    uint32_t local[3];                 /* threads per threadgroup: needed for mesh and object functions; a kernel's
                                          own [[max_total_threads_per_threadgroup]] when 0 */
    int argc; const char *const *argv; /* further air2nvvm options: --fc, --tg-len, --buffers, --ssbo, --tex-heap, ... */
};

struct nvg_shader;   /* the templates and the compiler: one per device */

/* templates, dp_templates: air2nvvm's GLVC templates and the device templates (shipped with NVGMetal); opt: the GLVC's
 * glvOptLevel (2, as every S3 round). The compiler stays the caller's. NULL on no memory. */
struct nvg_shader *nvg_shader_create(struct nvg_s3_compiler *cc, const char *templates, const char *dp_templates, int opt);
void nvg_shader_destroy(struct nvg_shader *s);
/* The card the driver opened (VkPhysicalDeviceProperties.deviceID): what air2nvvm compiles for. */
void nvg_shader_set_card(struct nvg_shader *s, uint32_t device_id);
/* The card's compute capability as the driver gives it: the compiler's NVVM_ARCH_<family>_<major>_<minor>. Returns 0
 * (nothing set) for 0.0 or a major NVIDIA's compiler of 620.85.02 has no family for. */
int nvg_shader_set_arch(struct nvg_shader *s, uint32_t major, uint32_t minor);

enum { NVG_SHADER_OK = 0, NVG_SHADER_REFUSED = 1 /* air2nvvm refused the function: error says why */,
       NVG_SHADER_WRONG_STAGE = 2, NVG_SHADER_STATE = 3, NVG_SHADER_COMPILE = 4, NVG_SHADER_NO_MEMORY = 5,
       NVG_SHADER_PIPELINE = 6 /* nvg_s3_* returned an error */,
       NVG_SHADER_ARCHIVE_MISS = 7 /* the pipeline's archives lack the stage and it asked to fail then (nvg_shader_cache.h) */ };

struct nvg_shader_stage {
    uint8_t *nvuc; size_t nvuc_len;    /* normalized NVuc (nvg_s3_compile) */
    uint8_t *glvc; size_t glvc_len;    /* the GLVC compiled, state keys set; NULL when the result came from the pipeline
                                          cache (nvg_shader_cache.h: nvg_shader_set_cache, nvg_shader_scope_push) */
    struct air2nvvm_info info;
    char *links;                       /* the varyings' locations ("name=loc,..."), or NULL */
    int reads_table;                   /* a kernel that loads the address table (its reflection's buffer_mask is not 0) */
    uint32_t use;                      /* a kernel of the compute layout: what its S3 state follows (NVG_SHADER_USE_*,
                                          nvg_s3_blob.h nvg_s3_state_compute_used); kept in the pipeline cache */
    char *error;                       /* on any error: what failed */
};
void nvg_shader_stage_free(struct nvg_shader_stage *st);
/* a function the caller's own air2nvvm call refused (the frontal's reflection): kept for replay as nvg_shader keeps the
 * stages it refuses (NVG_REFUSED_DIR, tools/refused_shaders.sh); what names the record's stage */
void nvg_shader_keep_refused(const void *air, size_t air_len, int argc, const char *const *argv, const char *what, const char *error);
/* stage.use: the descriptor banks the kernel binds past the address table (from its reflection's resources and each
 * binding's descriptor kind in the compute layout), one bit for a binding whose bank no export has shown, and in the
 * high half the compiler's bank-0 extent in 16-byte units (nvg_s3_compile_info) */
#define NVG_SHADER_USE_TABLE 0x1u
#define NVG_SHADER_USE_BANK0 0x2u
#define NVG_SHADER_USE_BANK3 0x4u
#define NVG_SHADER_USE_BANK4 0x8u
#define NVG_SHADER_USE_UNMEASURED 0x10u
#define NVG_SHADER_USE_BANK0_16(u) ((u) >> 16)

/* Called after a stage was translated and compiled here (not served from an archive or the app cache), with the inputs
 * nvg_shader_stage_nvuc got. NVGMetal records them (nvg_shader_recipes.h) so that a new NVGMetal or driver compiles
 * them again before the app asks (WindowServer's first frames). NULL turns it off. */
typedef void (*nvg_shader_compiled_fn)(void *ctx, int stage, const struct nvg_shader_fn *fn, const struct nvg_render_state *rs,
                                       const struct nvg_fragment_reads *reads, const char *link);
void nvg_shader_on_compiled(struct nvg_shader *s, nvg_shader_compiled_fn fn, void *ctx);

/* One function to NVuc. stage: the AIR2NVVM_* the caller expects (refused otherwise). rs: the render pipeline (graphics
 * stages; NULL for a kernel); reads: the fragment's live reads (vertex and mesh stages); link: the --link of the
 * varyings already placed (NULL: none), every other varying placed by --link-auto. */
int nvg_shader_stage_nvuc(struct nvg_shader *s, const struct nvg_shader_fn *fn, int stage, const struct nvg_render_state *rs,
                          const struct nvg_fragment_reads *reads, const char *link, struct nvg_shader_stage *out);

/* A function's reflection alone (air2nvvm without templates: no GLVC, no compiler), as a compute pipeline reads its own
 * threadgroup memory and [[max_total_threads_per_threadgroup]] before it compiles: from the pipeline cache when it holds
 * it (nvg_shader_cache.h), else translated and stored. fn->local is not used. 0, or an NVG_SHADER_* code with *error
 * malloc'd. */
int nvg_shader_function_info(struct nvg_shader *s, const struct nvg_shader_fn *fn, struct air2nvvm_info *info, char **error);
/* The same for a vertex function (air2nvvm with --link-auto, which a vertex function needs to be read alone): its patch kind and
 * control point count (info.patch_kind, patch_control_points: [[patch(quad, 4)]] makes it a post-tessellation vertex function)
 * and the control point reads that make up the tessellation interface. */
int nvg_shader_function_info_graphics(struct nvg_shader *s, const struct nvg_shader_fn *fn, struct air2nvvm_info *info, char **error);

/* the fragment's live reads (for the stage before the rasterizer) and its twin (for the keys), from its reflection */
void nvg_shader_fragment_reads(const struct air2nvvm_info *frag, struct nvg_fragment_reads *out);
void nvg_shader_twin(const struct air2nvvm_info *frag, const struct nvg_render_state *rs, struct nvg_s3_twin_spec *out);
/* color attachment 0's format as the twin's output: u32 for a *Uint format, i32 for *Sint, else f32; its component
 * count (1 when it has no color attachment) */
void nvg_shader_twin_output(const struct nvg_render_state *rs, uint8_t *type, uint8_t *size);

/* The resolved words of a kernel's type records (CONTRACT §11e: where the pipeline layout put each resource) for the
 * compute pipeline layout every kernel of this nvg_shader uses: rules from tools/derive_resolved.py --no-lower --c-rules
 * and the ICD's descriptor layout entries of that layout as the air2nvvm hook dumped them (NVG_AIR2NVVM_LOWERDUMP,
 * N-5-main.lower.txt). A layout whose fingerprint is not one the rules name is refused at compile time; nothing is
 * guessed. Both NULL: records keep air2nvvm's words (no buffer through the table reaches the GPU then). -1 when a
 * file cannot be read or parsed. */
int nvg_shader_set_compute_layout(struct nvg_shader *s, const char *rules, const char *lowerdump);
/* The same for vertex and fragment stages: rules (pb41's carry models 0 and 4) and the graphics layout's entries as each
 * stage's compile got them (payload/nvgmetal/layout-vertex.txt, layout-fragment.txt). All NULL: as before. */
int nvg_shader_set_graphics_layout(struct nvg_shader *s, const char *rules, const char *vertex, const char *fragment);
/* After it, with the widened layout (NVG_TESSELLATION=1, rules with the models 1 and 2): the layout entries of the tessellation
 * evaluation stage's compile (model 2, graphics-layout-tess/tese.txt). Without it a post-tessellation vertex function is refused. */
int nvg_shader_set_tess_layout(struct nvg_shader *s, const char *tese);
/* After it, with the object layout (caps.task_stage; rules with model 5267): the layout entries of an object function's compile
 * (graphics-layout/object.txt, pb41m otask). Without it an object function is refused. */
int nvg_shader_set_object_layout(struct nvg_shader *s, const char *object);

/* Everything a compute pipeline decides before the driver is called (no Vulkan, so the CPU can run it: tools/ws_pipelines):
 * the kernel's NVuc in *k and, with a compute layout set, the checks on its measured S3 state and the state itself
 * (*has_state 1; 0 without a layout, where nvg_s3_compute_pipeline takes the template state). On failure *k is freed and
 * *error malloc'd. On success the caller frees *k. */
VkResult nvg_shader_compute_plan(struct nvg_shader *s, const struct nvg_shader_fn *kernel, struct nvg_shader_stage *k,
                                 uint8_t state[NVG_S3_STATE_SIZE], int *has_state, char **error);
/* The same for a vertex + fragment render pipeline: both NVuc (fragment first, its links and reads for the vertex
 * stage), the twin, and with the graphics layout set each stage's measured state (*has_state 1). */
VkResult nvg_shader_render_plan(struct nvg_shader *s, const struct nvg_render_state *rs, const struct nvg_shader_fn *vertex,
                                const struct nvg_shader_fn *fragment, struct nvg_shader_stage *v, struct nvg_shader_stage *f,
                                struct nvg_s3_twin_spec *twin, uint8_t vstate[NVG_S3_STATE_SIZE],
                                uint8_t fstate[NVG_S3_STATE_SIZE], int *has_state, char **error);

/* Everything a tessellated render pipeline decides before the driver is called: the evaluation stage (the post-tessellation
 * vertex function: Metal's vertex function with [[patch(triangle|quad, n)]], compiled as model 2 with the pipeline's spacing and
 * winding) and the fragment's NVuc, the fragment twin, the interface (nvg_s3_tess.h) the donation's vertex, control and
 * evaluation twin stages are built from (its read components from the function: air2nvvm_info.patch), and the evaluation's and
 * fragment's state words. vertex_formats: the Metal vertex format (MTLVertexFormat, 0 unused) of each attribute index of the pipeline's
 * vertex descriptor, which gives the pass-through stage's input types. rs->tess_* must be set (a tessellated pipeline); needs nvg_shader_set_tess_layout. On failure both
 * stages are freed and *error malloc'd. */
VkResult nvg_shader_tess_plan(struct nvg_shader *s, const struct nvg_render_state *rs, const uint32_t vertex_formats[31],
                              const struct nvg_shader_fn *evaluation, const struct nvg_shader_fn *fragment, struct nvg_shader_stage *e, struct nvg_shader_stage *f,
                              struct nvg_s3_twin_spec *twin, struct nvg_s3_tess_spec *spec, uint8_t estate[NVG_S3_STATE_SIZE],
                              uint8_t fstate[NVG_S3_STATE_SIZE], char **error);
/* A tessellated pipeline: ci's stages vertex, control, evaluation, fragment (modules ignored), patch list, tessellation state. */
VkResult nvg_shader_tess_pipeline(struct nvg_shader *s, struct nvg_s3_ctx *c, const VkGraphicsPipelineCreateInfo *ci,
                                  const struct nvg_s3_id *layout, const struct nvg_render_state *rs, const uint32_t vertex_formats[31],
                                  const struct nvg_shader_fn *evaluation, const struct nvg_shader_fn *fragment, VkPipeline *out,
                                  char **error);

/* A compute pipeline from a kernel: ci's stage module is ignored, ci->pNext NULL; layout: the id of ci->layout. */
VkResult nvg_shader_compute_pipeline(struct nvg_shader *s, struct nvg_s3_ctx *c, const VkComputePipelineCreateInfo *ci,
                                     const struct nvg_s3_id *layout, const struct nvg_shader_fn *kernel, VkPipeline *out,
                                     char **error);

/* A render pipeline: vertex + fragment, mesh + fragment, or object + mesh + fragment (object non-NULL, mesh 1). ci's
 * stages in the order nvg_s3_graphics_pipeline / nvg_s3_task_pipeline take them, modules ignored; rs: the same pipeline
 * as Metal describes it (rs->object_stage must say whether object is given). error: malloc'd text on failure. */
VkResult nvg_shader_render_pipeline(struct nvg_shader *s, struct nvg_s3_ctx *c, const VkGraphicsPipelineCreateInfo *ci,
                                    const struct nvg_s3_id *layout, const struct nvg_render_state *rs,
                                    const struct nvg_shader_fn *object, const struct nvg_shader_fn *vertex_or_mesh, int mesh,
                                    const struct nvg_shader_fn *fragment, VkPipeline *out, char **error);

#endif
