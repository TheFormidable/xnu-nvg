/* SPDX-License-Identifier: Apache-2.0
 *
 * S3 pipelines (design metal/docs/03 §5, Isaac's decisions of 2026-12-04: donor keys fixed per driver version, and
 * for graphics a fragment twin generated per interface): a VkPipeline from NVuc that NVIDIA's own compiler made from
 * air2nvvm's NVVM, through VK_KHR_pipeline_binary, with no SPIR-V of the shader and no hook. What NVGMetal calls.
 *
 *   compute:  nvg_s3_blob_build (state with the local size) + the compute key donated with the pipeline's own layout
 *             (pb20: the key follows the layout, not the shader)
 *   graphics: nvg_s3_blob_build_graphics per stage + the vertex and fragment keys donated with the pipeline's own
 *             create info, the donor vertex shader and the twin of the fragment's live reads (pb21-pb25)
 *
 * Donated keys are cached in the context by the create-info shape they were donated for (pipeline layout, render
 * pass and subpass, and the twin's spec), so a donation (5-120 ms, pb20/pb21) happens once per shape. A shape is
 * compared by handle: a context lives with its device. Whether more of a graphics create info enters a key (vertex
 * input, blend, dynamic state) is not measured yet; any key the driver refuses comes back as
 * VK_PIPELINE_COMPILE_REQUIRED and nothing is cached for it. */
#ifndef NVG_S3_PIPELINE_H
#define NVG_S3_PIPELINE_H
#include "nvg_s3_keys.h"
#include "nvg_s3_twin.h"

struct nvg_s3_ctx;

/* NULL if the device lacks VK_KHR_pipeline_binary entry points or memory runs out. */
struct nvg_s3_ctx *nvg_s3_ctx_create(VkDevice dev, PFN_vkGetDeviceProcAddr gdpa);
void nvg_s3_ctx_destroy(struct nvg_s3_ctx *c);
/* donations so far (for tests and telemetry) */
unsigned nvg_s3_ctx_donations(const struct nvg_s3_ctx *c);

/* ci->stage.module and pSpecializationInfo are ignored (the NVuc is the code); ci->pNext must be NULL. local size and
 * threadgroup bytes go into the state block (nvg_s3_blob_build). */
VkResult nvg_s3_compute_pipeline(struct nvg_s3_ctx *c, const VkComputePipelineCreateInfo *ci, const uint8_t *nvuc,
                                 size_t nvuc_len, const uint32_t local[3], uint32_t threadgroup_bytes, VkPipeline *out);

/* ci has exactly a vertex and a fragment stage (modules ignored) and pNext NULL; twin describes what the fragment NVuc
 * reads live (air2nvvm's fragment_twin reflection). */
VkResult nvg_s3_graphics_pipeline(struct nvg_s3_ctx *c, const VkGraphicsPipelineCreateInfo *ci, const uint8_t *vs_nvuc,
                                  size_t vs_len, const uint8_t *fs_nvuc, size_t fs_len, const struct nvg_s3_twin_spec *twin,
                                  VkPipeline *out);

#endif
