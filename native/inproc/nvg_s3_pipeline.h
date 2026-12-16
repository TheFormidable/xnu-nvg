/* SPDX-License-Identifier: Apache-2.0
 *
 * S3 pipelines, S3's production path (metal/docs/03 §5; Isaac, 2026-12-04: donor keys fixed per driver version, a
 * fragment twin generated per interface for graphics, and at 05:28Z option A as the production architecture with a
 * persistent key cache): a VkPipeline from NVuc that NVIDIA's own compiler made from air2nvvm's NVVM, through
 * VK_KHR_pipeline_binary, with no SPIR-V of the shader and no hook. What NVGMetal calls.
 *
 *   compute:  nvg_s3_blob_build (state with the local size) + the compute key donated with the pipeline's own layout
 *             (pb20: the key follows the layout, not the shader)
 *   graphics: nvg_s3_blob_build_graphics per stage + the vertex and fragment keys donated with the pipeline's own
 *             create info, the donor vertex shader and the twin of the fragment's live reads (pb21-pb25); a mesh
 *             pipeline the same with the mesh donor (pb31's exports: mesh slot 7, state as graphics)
 *
 * Donated keys go to a nvg_s3_kc (nvg_s3_keycache.h) under (kind, layout id, twin id), so a donation (5-120 ms,
 * pb20/pb26) happens once per layout and live fragment interface, and with a cache path once per GPU and driver
 * version across processes. The layout id comes from the caller (nvg_s3_layout_id over the create infos it made the
 * layout from): a VkPipelineLayout handle says nothing across processes, and pb26 c1 showed two equal layouts made
 * apart costing two donations when keyed by handle.
 *
 * Whatever else of a graphics create info enters a key (render pass, vertex input, blend, dynamic state) is not
 * measured (pb21: render pass and viewport do not); so a cached key the driver refuses (VK_PIPELINE_COMPILE_REQUIRED)
 * is dropped, donated again with this create info and retried once. The driver's check is the only check. */
#ifndef NVG_S3_PIPELINE_H
#define NVG_S3_PIPELINE_H
#include "nvg_s3_keycache.h"
#include "nvg_s3_tess.h"

struct nvg_s3_ctx;

/* props: the device's VkPhysicalDeviceProperties (vendor, device, driver version, pipelineCacheUUID), which with the
 * driver's global key make the cache's identity. cache_path: the persistent key cache, or NULL for none; a missing,
 * stale (other GPU or driver) or damaged file is not an error, it is replaced at the next donation. NULL if the device
 * lacks VK_KHR_pipeline_binary entry points, the global key cannot be read, or memory runs out. */
struct nvg_s3_ctx *nvg_s3_ctx_create(VkDevice dev, PFN_vkGetDeviceProcAddr gdpa, const VkPhysicalDeviceProperties *props,
                                     const char *cache_path);
void nvg_s3_ctx_destroy(struct nvg_s3_ctx *c);
/* B5: the context on a rebuilt device of the same GPU (its entry points and VkDevice); the key cache is kept when the
 * driver's global key is the same, started again otherwise. 0, or -1 (the context is left as it was). */
int nvg_s3_ctx_rebind(struct nvg_s3_ctx *c, VkDevice dev, PFN_vkGetDeviceProcAddr gdpa);

struct nvg_s3_stats {
    unsigned donations;   /* keys donated in this context */
    unsigned refusals;    /* cached keys the driver refused (then donated again) */
    unsigned loaded;      /* entries the cache file held at creation */
    int load_status;      /* nvg_s3_kc_status of that load (NO_FILE on a first run, STALE after a driver update) */
    int save_status;      /* of the last save (NVG_S3_KC_OK when nothing was saved) */
    const char *why;      /* what refused the last call that failed (owned by the context, valid until its next
                             failure or its destruction), NULL while none has */
};
void nvg_s3_ctx_stats(const struct nvg_s3_ctx *c, struct nvg_s3_stats *s);
/* Task pipelines' key donation with a task donor that reads set 3 binding 640 (NVGMetal's object layout, its address
 * table) in place of the trivial one. K1 15-dic rondas 32-41: with the trivial donor an object function's table loads hung
 * the GPU (Xid 109); NVGMetal's NVuc and state run in a pipeline whose keys a table-reading donor gave (pb/task inject),
 * and hang the same way when that binding holds zeros (inject-b0). Only for a layout with that binding. */
void nvg_s3_ctx_task_table(struct nvg_s3_ctx *c, int on);

/* ci->stage.module and pSpecializationInfo are ignored (the NVuc is the code); ci->pNext must be NULL. layout: the id of
 * ci->layout. local size and threadgroup bytes go into the state block (nvg_s3_blob_build). */
VkResult nvg_s3_compute_pipeline(struct nvg_s3_ctx *c, const VkComputePipelineCreateInfo *ci, const struct nvg_s3_id *layout,
                                 const uint8_t *nvuc, size_t nvuc_len, const uint32_t local[3], uint32_t threadgroup_bytes,
                                 VkPipeline *out);
/* The same with the state block given (NVG_S3_STATE_SIZE bytes: nvg_s3_state_compute_table for NVGMetal's table
 * layout), its local size set to local and its tail words zeroed; threadgroup bytes as the state holds them. */
VkResult nvg_s3_compute_pipeline_state(struct nvg_s3_ctx *c, const VkComputePipelineCreateInfo *ci, const struct nvg_s3_id *layout,
                                       const uint8_t *nvuc, size_t nvuc_len, const uint32_t local[3], const uint8_t *state,
                                       VkPipeline *out);

/* ci has exactly a vertex (or mesh, VK_EXT_mesh_shader) and a fragment stage (modules ignored); its pNext is NULL or
 * exactly one VkPipelineRenderingCreateInfo (dynamic rendering), which the donation and the creation from binaries both
 * carry (any other pNext is refused, named); layout:
 * the id of ci->layout; twin describes what the fragment NVuc reads live (air2nvvm's fragment_twin reflection) and its
 * location-0 output. vs_nvuc is the vertex or mesh NVuc (stage word 1 or 9, pb31); a mesh pipeline's keys are donated
 * with the mesh donor and filed as NVG_S3_KC_MESH. Mesh: not yet run on the GPU through this function. */
VkResult nvg_s3_graphics_pipeline(struct nvg_s3_ctx *c, const VkGraphicsPipelineCreateInfo *ci, const struct nvg_s3_id *layout,
                                  const uint8_t *vs_nvuc, size_t vs_len, const uint8_t *fs_nvuc, size_t fs_len,
                                  const struct nvg_s3_twin_spec *twin, VkPipeline *out);
/* The same with each stage's state block (nvg_s3_blob.h nvg_s3_state_graphics_used); NULL: nvg_s3_state_graphics. */
VkResult nvg_s3_graphics_pipeline_state(struct nvg_s3_ctx *c, const VkGraphicsPipelineCreateInfo *ci, const struct nvg_s3_id *layout,
                                        const uint8_t *vs_nvuc, size_t vs_len, const uint8_t *fs_nvuc, size_t fs_len,
                                        const struct nvg_s3_twin_spec *twin, const uint8_t *vs_state, const uint8_t *fs_state,
                                        VkPipeline *out);

/* A task (Metal object) + mesh + fragment pipeline (pNext as nvg_s3_graphics_pipeline): ci's stages exactly task, mesh, fragment (VK_EXT_mesh_shader with
 * taskShader), the NVuc of each (stage words 10, 9, 2: pb35 ctask's exports), keys donated with the task and mesh donors
 * and the fragment twin and filed as NVG_S3_KC_TASK. Not yet run on the GPU through this function. */
VkResult nvg_s3_task_pipeline(struct nvg_s3_ctx *c, const VkGraphicsPipelineCreateInfo *ci, const struct nvg_s3_id *layout,
                              const uint8_t *ts_nvuc, size_t ts_len, const uint8_t *ms_nvuc, size_t ms_len,
                              const uint8_t *fs_nvuc, size_t fs_len, const struct nvg_s3_twin_spec *twin, VkPipeline *out);
/* The same with each stage's state block (task, mesh, fragment; NULL: nvg_s3_state_graphics): ronda 30 otask exports differ from
 * the default only in +0x2dc = 5 (a task stage that reads device memory), as nvg_s3_state_graphics_used gives it. */
VkResult nvg_s3_task_pipeline_state(struct nvg_s3_ctx *c, const VkGraphicsPipelineCreateInfo *ci, const struct nvg_s3_id *layout,
                                    const uint8_t *ts_nvuc, size_t ts_len, const uint8_t *ms_nvuc, size_t ms_len,
                                    const uint8_t *fs_nvuc, size_t fs_len, const struct nvg_s3_twin_spec *twin,
                                    const uint8_t *ts_state, const uint8_t *ms_state, const uint8_t *fs_state, VkPipeline *out);

/* A tessellated pipeline (pNext as nvg_s3_graphics_pipeline): ci's stages exactly vertex, control, evaluation, fragment with a
 * tessellation state; the NVuc of the evaluation (stage word 7) and fragment, the interface in spec (nvg_s3_tess.h: the vertex and control
 * stages are made by the driver's compiler from SPIR-V built from it, in a donation per pipeline), twin the fragment's
 * live reads. State blocks as nvg_s3_graphics_pipeline_state; tes_state NULL: nvg_s3_state_tess_eval of spec. Not yet run on the GPU. */
VkResult nvg_s3_tess_pipeline(struct nvg_s3_ctx *c, const VkGraphicsPipelineCreateInfo *ci, const struct nvg_s3_id *layout,
                              const struct nvg_s3_tess_spec *spec, const uint8_t *tes_nvuc, size_t tes_len, const uint8_t *fs_nvuc,
                              size_t fs_len, const struct nvg_s3_twin_spec *twin, const uint8_t *tes_state, const uint8_t *fs_state,
                              VkPipeline *out);

#endif
