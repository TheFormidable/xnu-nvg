/* SPDX-License-Identifier: Apache-2.0
 * S3 pipelines with a per-shape cache of donated keys: see nvg_s3_pipeline.h. */
#include "nvg_s3_pipeline.h"
#include "nvg_s3_blob.h"
#include <stdlib.h>
#include <string.h>

struct shape {
    struct shape *next;
    int graphics;
    VkPipelineLayout layout;
    VkRenderPass render_pass; uint32_t subpass;
    struct nvg_s3_twin_spec twin;   /* zeroed for compute */
    uint8_t key[2][NVG_S3_KEY_SIZE];   /* compute: [0]; graphics: [0] vertex, [1] fragment */
};

struct nvg_s3_ctx {
    VkDevice dev; PFN_vkGetDeviceProcAddr gdpa;
    PFN_vkCreatePipelineBinariesKHR create_bins; PFN_vkDestroyPipelineBinaryKHR destroy_bin;
    PFN_vkCreateComputePipelines create_compute; PFN_vkCreateGraphicsPipelines create_graphics;
    struct shape *shapes; unsigned donations;
};

struct nvg_s3_ctx *nvg_s3_ctx_create(VkDevice dev, PFN_vkGetDeviceProcAddr gdpa) {
    struct nvg_s3_ctx *c = calloc(1, sizeof *c);
    if (!c) return NULL;
    c->dev = dev; c->gdpa = gdpa;
    c->create_bins = (PFN_vkCreatePipelineBinariesKHR)gdpa(dev, "vkCreatePipelineBinariesKHR");
    c->destroy_bin = (PFN_vkDestroyPipelineBinaryKHR)gdpa(dev, "vkDestroyPipelineBinaryKHR");
    c->create_compute = (PFN_vkCreateComputePipelines)gdpa(dev, "vkCreateComputePipelines");
    c->create_graphics = (PFN_vkCreateGraphicsPipelines)gdpa(dev, "vkCreateGraphicsPipelines");
    if (!c->create_bins || !c->destroy_bin || !c->create_compute || !c->create_graphics) { free(c); return NULL; }
    return c;
}

void nvg_s3_ctx_destroy(struct nvg_s3_ctx *c) {
    if (!c) return;
    for (struct shape *s = c->shapes, *n; s; s = n) { n = s->next; free(s); }
    free(c);
}

unsigned nvg_s3_ctx_donations(const struct nvg_s3_ctx *c) { return c->donations; }

static struct shape *find(struct nvg_s3_ctx *c, const struct shape *want) {
    for (struct shape *s = c->shapes; s; s = s->next)
        if (s->graphics == want->graphics && s->layout == want->layout && s->render_pass == want->render_pass &&
            s->subpass == want->subpass && !memcmp(&s->twin, &want->twin, sizeof s->twin))
            return s;
    return NULL;
}

/* binaries from (key, blob) pairs, then the pipeline from them; the binaries are released after creation */
static VkResult from_binaries(struct nvg_s3_ctx *c, uint32_t n, const uint8_t (*keys)[NVG_S3_KEY_SIZE], uint8_t **blobs,
                              const size_t *sizes, const VkComputePipelineCreateInfo *cci,
                              const VkGraphicsPipelineCreateInfo *gci, VkPipeline *out) {
    VkPipelineBinaryKeyKHR k[2]; VkPipelineBinaryDataKHR d[2]; VkPipelineBinaryKHR b[2] = { VK_NULL_HANDLE, VK_NULL_HANDLE };
    for (uint32_t i = 0; i < n; i++) {
        k[i] = (VkPipelineBinaryKeyKHR){ VK_STRUCTURE_TYPE_PIPELINE_BINARY_KEY_KHR, NULL, NVG_S3_KEY_SIZE, { 0 } };
        memcpy(k[i].key, keys[i], NVG_S3_KEY_SIZE);
        d[i] = (VkPipelineBinaryDataKHR){ sizes[i], blobs[i] };
    }
    VkPipelineBinaryKeysAndDataKHR kd = { n, k, d };
    VkPipelineBinaryHandlesInfoKHR h = { VK_STRUCTURE_TYPE_PIPELINE_BINARY_HANDLES_INFO_KHR, NULL, n, b };
    VkPipelineBinaryCreateInfoKHR bc = { VK_STRUCTURE_TYPE_PIPELINE_BINARY_CREATE_INFO_KHR, NULL, &kd, VK_NULL_HANDLE, NULL };
    VkResult r = c->create_bins(c->dev, &bc, NULL, &h);
    if (r) return r;
    VkPipelineBinaryInfoKHR pbi = { VK_STRUCTURE_TYPE_PIPELINE_BINARY_INFO_KHR, NULL, n, b };
    if (cci) {
        VkComputePipelineCreateInfo ci = *cci; ci.pNext = &pbi; ci.stage.module = VK_NULL_HANDLE; ci.stage.pSpecializationInfo = NULL;
        r = c->create_compute(c->dev, VK_NULL_HANDLE, 1, &ci, NULL, out);
    } else {
        VkPipelineShaderStageCreateInfo st[2] = { gci->pStages[0], gci->pStages[1] };
        st[0].module = st[1].module = VK_NULL_HANDLE; st[0].pSpecializationInfo = st[1].pSpecializationInfo = NULL;
        VkGraphicsPipelineCreateInfo ci = *gci; ci.pNext = &pbi; ci.pStages = st;
        r = c->create_graphics(c->dev, VK_NULL_HANDLE, 1, &ci, NULL, out);
    }
    for (uint32_t i = 0; i < n; i++) c->destroy_bin(c->dev, b[i], NULL);
    return r;
}

static VkResult keys_status(int st, VkResult vr) {
    if (st == NVG_S3_KEYS_DRIVER) return vr ? vr : VK_ERROR_UNKNOWN;
    return st == NVG_S3_KEYS_NO_EXTENSION ? VK_ERROR_EXTENSION_NOT_PRESENT : VK_ERROR_UNKNOWN;
}

static uint8_t *blob_of(const uint8_t *nvuc, size_t len, int graphics, const uint32_t local[3], uint32_t tg, size_t *size) {
    *size = 0;
    int st = graphics ? nvg_s3_blob_build_graphics(nvuc, len, NULL, size)
                      : nvg_s3_blob_build(nvuc, len, NULL, local[0], local[1], local[2], tg, NULL, size);
    if (st != NVG_S3_NO_SPACE || !*size) return NULL;
    uint8_t *b = malloc(*size);
    if (!b) return NULL;
    st = graphics ? nvg_s3_blob_build_graphics(nvuc, len, b, size)
                  : nvg_s3_blob_build(nvuc, len, NULL, local[0], local[1], local[2], tg, b, size);
    if (st) { free(b); return NULL; }
    return b;
}

VkResult nvg_s3_compute_pipeline(struct nvg_s3_ctx *c, const VkComputePipelineCreateInfo *ci, const uint8_t *nvuc,
                                 size_t nvuc_len, const uint32_t local[3], uint32_t threadgroup_bytes, VkPipeline *out) {
    if (ci->pNext || nvg_s3_nvuc_stage(nvuc, nvuc_len) != NVG_S3_STAGE_COMPUTE) return VK_ERROR_INITIALIZATION_FAILED;
    size_t n; uint8_t *blob = blob_of(nvuc, nvuc_len, 0, local, threadgroup_bytes, &n);
    if (!blob) return VK_ERROR_INITIALIZATION_FAILED;
    struct shape want; memset(&want, 0, sizeof want); want.layout = ci->layout;
    struct shape *s = find(c, &want); int fresh = 0;
    if (!s) {
        struct nvg_s3_keys k; VkResult vr = VK_SUCCESS; memset(&k, 0, sizeof k);
        VkComputePipelineCreateInfo t = *ci; t.stage.module = VK_NULL_HANDLE;
        int st = nvg_s3_keys_donate_like(c->dev, c->gdpa, &t, NULL, &k, &vr);
        c->donations++;
        if (st) { free(blob); return keys_status(st, vr); }
        if (!(s = malloc(sizeof *s))) { free(blob); return VK_ERROR_OUT_OF_HOST_MEMORY; }
        *s = want; memcpy(s->key[0], k.key[NVG_S3_KEY_COMPUTE], NVG_S3_KEY_SIZE); fresh = 1;
    }
    VkResult r = from_binaries(c, 1, (const uint8_t (*)[NVG_S3_KEY_SIZE])s->key, &blob, &n, ci, NULL, out);
    if (fresh) { if (r == VK_SUCCESS) { s->next = c->shapes; c->shapes = s; } else free(s); }
    free(blob);
    return r;
}

VkResult nvg_s3_graphics_pipeline(struct nvg_s3_ctx *c, const VkGraphicsPipelineCreateInfo *ci, const uint8_t *vs_nvuc,
                                  size_t vs_len, const uint8_t *fs_nvuc, size_t fs_len, const struct nvg_s3_twin_spec *twin,
                                  VkPipeline *out) {
    if (ci->pNext || ci->stageCount != 2 || ci->pStages[0].stage != VK_SHADER_STAGE_VERTEX_BIT ||
        ci->pStages[1].stage != VK_SHADER_STAGE_FRAGMENT_BIT || nvg_s3_nvuc_stage(vs_nvuc, vs_len) != NVG_S3_STAGE_VERTEX ||
        nvg_s3_nvuc_stage(fs_nvuc, fs_len) != NVG_S3_STAGE_FRAGMENT)
        return VK_ERROR_INITIALIZATION_FAILED;
    static const uint32_t none[3] = { 0, 0, 0 };
    size_t n[2]; uint8_t *blob[2] = { blob_of(vs_nvuc, vs_len, 1, none, 0, &n[0]), blob_of(fs_nvuc, fs_len, 1, none, 0, &n[1]) };
    VkResult r = VK_ERROR_INITIALIZATION_FAILED;
    if (!blob[0] || !blob[1]) goto done;
    struct shape want; memset(&want, 0, sizeof want);
    want.graphics = 1; want.layout = ci->layout; want.render_pass = ci->renderPass; want.subpass = ci->subpass;
    /* field by field into the zeroed shape: padding and unused input slots of the caller's spec must not split the cache */
    want.twin.n_inputs = twin->n_inputs > NVG_S3_TWIN_MAX_INPUTS ? NVG_S3_TWIN_MAX_INPUTS : twin->n_inputs;
    for (unsigned i = 0; i < want.twin.n_inputs; i++) {
        const struct nvg_s3_twin_input *a = &twin->in[i]; struct nvg_s3_twin_input *b = &want.twin.in[i];
        b->location = a->location; b->size = a->size; b->read = a->read; b->type = a->type; b->interp = a->interp; b->aux = a->aux;
    }
    want.twin.frag_coord = twin->frag_coord; want.twin.point_coord = twin->point_coord; want.twin.builtins = twin->builtins;
    want.twin.out_type = twin->out_type; want.twin.out_size = twin->out_size;
    struct shape *s = find(c, &want); int fresh = 0;
    if (!s) {
        uint32_t spv[1024]; size_t words = nvg_s3_twin_spirv(&want.twin, spv, 1024);
        if (!words || words > 1024) goto done;
        struct nvg_s3_keys k; VkResult vr = VK_SUCCESS; memset(&k, 0, sizeof k);
        int st = nvg_s3_keys_donate_spv(c->dev, c->gdpa, NULL, ci, NULL, 0, NULL, 0, spv, words * 4, &k, &vr);
        c->donations++;
        if (st) { r = keys_status(st, vr); goto done; }
        if (!(s = malloc(sizeof *s))) { r = VK_ERROR_OUT_OF_HOST_MEMORY; goto done; }
        *s = want;
        memcpy(s->key[0], k.key[NVG_S3_KEY_VERTEX], NVG_S3_KEY_SIZE); memcpy(s->key[1], k.key[NVG_S3_KEY_FRAGMENT], NVG_S3_KEY_SIZE);
        fresh = 1;
    }
    r = from_binaries(c, 2, (const uint8_t (*)[NVG_S3_KEY_SIZE])s->key, blob, n, NULL, ci, out);
    if (fresh) { if (r == VK_SUCCESS) { s->next = c->shapes; c->shapes = s; } else free(s); }
done:
    free(blob[0]); free(blob[1]);
    return r;
}
