/* SPDX-License-Identifier: GPL-3.0-only
 * S3 keys donated by the driver: see nvg_s3_keys.h. */
#include "nvg_s3_keys.h"
#include "nvg_s3_donor_spv.h"
#include <stdlib.h>
#include <string.h>

static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static void wr32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }

int nvg_s3_keys_index(int stage) {
    return stage == NVG_S3_STAGE_VERTEX ? NVG_S3_KEY_VERTEX : stage == NVG_S3_STAGE_FRAGMENT ? NVG_S3_KEY_FRAGMENT
         : stage == NVG_S3_STAGE_COMPUTE ? NVG_S3_KEY_COMPUTE : stage == NVG_S3_STAGE_MESH ? NVG_S3_KEY_MESH
         : stage == NVG_S3_STAGE_TASK ? NVG_S3_KEY_TASK : -1;
}
static const int stage_of[NVG_S3_KEY_COUNT] = { NVG_S3_STAGE_VERTEX, NVG_S3_STAGE_FRAGMENT, NVG_S3_STAGE_COMPUTE, NVG_S3_STAGE_MESH,
                                                NVG_S3_STAGE_TASK };

static int zero_key(const uint8_t *b) { for (unsigned i = 0; i < NVG_S3_KEY_SIZE; i++) if (b[i]) return 0; return 1; }

int nvg_s3_keys_has(const struct nvg_s3_keys *k, int i) {
    return i >= 0 && i < NVG_S3_KEY_COUNT && !zero_key(k->key[i]) && rd32(k->key[i] + 16) == nvg_s3_key_slot(stage_of[i]);
}

const uint8_t *nvg_s3_keys_for(const struct nvg_s3_keys *k, int stage) {
    int i = nvg_s3_keys_index(stage);
    return nvg_s3_keys_has(k, i) ? k->key[i] : NULL;
}

int nvg_s3_keys_global(VkDevice dev, PFN_vkGetDeviceProcAddr gdpa, struct nvg_s3_keys *k, VkResult *vk_result) {
    PFN_vkGetPipelineKeyKHR key = (PFN_vkGetPipelineKeyKHR)gdpa(dev, "vkGetPipelineKeyKHR");
    if (!key) return NVG_S3_KEYS_NO_EXTENSION;
    VkPipelineBinaryKeyKHR g = { VK_STRUCTURE_TYPE_PIPELINE_BINARY_KEY_KHR };
    VkResult r = key(dev, NULL, &g);
    if (vk_result) *vk_result = r;
    if (r) return NVG_S3_KEYS_DRIVER;
    if (!g.keySize || g.keySize > NVG_S3_KEYS_GLOBAL_MAX) return NVG_S3_KEYS_SHAPE;
    k->global_size = g.keySize;
    memset(k->global, 0, sizeof k->global);
    memcpy(k->global, g.key, g.keySize);
    return NVG_S3_KEYS_OK;
}

struct fns {
    PFN_vkCreateShaderModule CreateShaderModule; PFN_vkDestroyShaderModule DestroyShaderModule;
    PFN_vkCreatePipelineLayout CreatePipelineLayout; PFN_vkDestroyPipelineLayout DestroyPipelineLayout;
    PFN_vkCreateRenderPass CreateRenderPass; PFN_vkDestroyRenderPass DestroyRenderPass;
    PFN_vkCreateComputePipelines CreateComputePipelines; PFN_vkCreateGraphicsPipelines CreateGraphicsPipelines;
    PFN_vkDestroyPipeline DestroyPipeline;
    PFN_vkCreatePipelineBinariesKHR CreatePipelineBinariesKHR; PFN_vkGetPipelineBinaryDataKHR GetPipelineBinaryDataKHR;
    PFN_vkReleaseCapturedPipelineDataKHR ReleaseCapturedPipelineDataKHR; PFN_vkDestroyPipelineBinaryKHR DestroyPipelineBinaryKHR;
};

/* every binary of pipe: its key filed by its slot (data size asked only, never the data) */
static int file_keys(VkDevice dev, const struct fns *f, VkPipeline pipe, struct nvg_s3_keys *k, unsigned *have, VkResult *vr) {
    VkPipelineBinaryKHR bins[4];
    VkPipelineBinaryHandlesInfoKHR hi = { VK_STRUCTURE_TYPE_PIPELINE_BINARY_HANDLES_INFO_KHR };
    VkPipelineBinaryCreateInfoKHR bci = { VK_STRUCTURE_TYPE_PIPELINE_BINARY_CREATE_INFO_KHR, NULL, NULL, pipe, NULL };
    VkResult r = f->CreatePipelineBinariesKHR(dev, &bci, NULL, &hi);
    if (!r && (!hi.pipelineBinaryCount || hi.pipelineBinaryCount > 4)) { *vr = VK_SUCCESS; return NVG_S3_KEYS_SHAPE; }
    uint32_t nb = hi.pipelineBinaryCount;
    if (!r) { hi.pPipelineBinaries = bins; r = f->CreatePipelineBinariesKHR(dev, &bci, NULL, &hi); }
    int st = NVG_S3_KEYS_OK;
    if (r) { *vr = r; st = NVG_S3_KEYS_DRIVER; nb = 0; }
    for (uint32_t i = 0; i < nb; i++) {
        VkPipelineBinaryDataInfoKHR di = { VK_STRUCTURE_TYPE_PIPELINE_BINARY_DATA_INFO_KHR, NULL, bins[i] };
        VkPipelineBinaryKeyKHR key = { VK_STRUCTURE_TYPE_PIPELINE_BINARY_KEY_KHR };
        size_t sz = 0;
        if (st == NVG_S3_KEYS_OK && (r = f->GetPipelineBinaryDataKHR(dev, &di, &key, &sz, NULL))) { *vr = r; st = NVG_S3_KEYS_DRIVER; }
        if (st == NVG_S3_KEYS_OK) {
            int idx = -1;
            if (key.keySize == NVG_S3_KEY_SIZE)
                for (int j = 0; j < NVG_S3_KEY_COUNT; j++)
                    if (rd32(key.key + 16) == nvg_s3_key_slot(stage_of[j])) idx = j;
            if (idx < 0) st = NVG_S3_KEYS_SHAPE;
            else { memcpy(k->key[idx], key.key, NVG_S3_KEY_SIZE); *have |= 1u << idx; }
        }
        f->DestroyPipelineBinaryKHR(dev, bins[i], NULL);
    }
    VkReleaseCapturedPipelineDataInfoKHR rel = { VK_STRUCTURE_TYPE_RELEASE_CAPTURED_PIPELINE_DATA_INFO_KHR, NULL, pipe };
    f->ReleaseCapturedPipelineDataKHR(dev, &rel, NULL);
    return st;
}

int nvg_s3_keys_donate(VkDevice dev, PFN_vkGetDeviceProcAddr gdpa, struct nvg_s3_keys *k, VkResult *vk_result) {
    return nvg_s3_keys_donate_like(dev, gdpa, NULL, NULL, k, vk_result);
}

int nvg_s3_keys_donate_like(VkDevice dev, PFN_vkGetDeviceProcAddr gdpa, const VkComputePipelineCreateInfo *ctmpl,
                            const VkGraphicsPipelineCreateInfo *gtmpl, struct nvg_s3_keys *k, VkResult *vk_result) {
    return nvg_s3_keys_donate_spv(dev, gdpa, ctmpl, gtmpl, NULL, 0, NULL, 0, NULL, 0, k, vk_result);
}

static int donate_spv(VkDevice dev, PFN_vkGetDeviceProcAddr gdpa, const VkComputePipelineCreateInfo *ctmpl,
                      const VkGraphicsPipelineCreateInfo *gtmpl, const uint32_t *cs, size_t cs_size,
                      const uint32_t *vs, size_t vs_size, const uint32_t *fs, size_t fs_size,
                      const uint32_t *ts, size_t ts_size, struct nvg_s3_keys *k, VkResult *vk_result);
int nvg_s3_keys_donate_spv(VkDevice dev, PFN_vkGetDeviceProcAddr gdpa, const VkComputePipelineCreateInfo *ctmpl,
                           const VkGraphicsPipelineCreateInfo *gtmpl, const uint32_t *cs, size_t cs_size,
                           const uint32_t *vs, size_t vs_size, const uint32_t *fs, size_t fs_size,
                           struct nvg_s3_keys *k, VkResult *vk_result) {
    return donate_spv(dev, gdpa, ctmpl, gtmpl, cs, cs_size, vs, vs_size, fs, fs_size, NULL, 0, k, vk_result);
}

size_t nvg_s3_spv_salt(const uint32_t *in, size_t words, uint64_t salt, uint32_t *out, size_t cap) {
    if (words < 5 || in[0] != 0x07230203u) return 0;
    uint32_t bound = in[3], uint_id = 0;
    size_t at = 5, fn = 0;
    while (at < words) {   /* the 32-bit unsigned integer type if there is one, and where the first function starts */
        uint32_t wc = in[at] >> 16, op = in[at] & 0xffffu;
        if (!wc || at + wc > words) return 0;
        if (op == 21 && wc == 4 && in[at + 2] == 32 && in[at + 3] == 0) uint_id = in[at + 1];   /* OpTypeInt 32 0 */
        if (op == 54) { fn = at; break; }                                                       /* OpFunction */
        at += wc;
    }
    if (!fn) return 0;
    size_t need = words + (uint_id ? 0 : 4) + 8;
    if (!out || cap < need) return need;
    memcpy(out, in, fn * 4);
    size_t o = fn;
    if (!uint_id) { uint_id = bound++; out[o++] = 4u << 16 | 21; out[o++] = uint_id; out[o++] = 32; out[o++] = 0; }
    out[o++] = 4u << 16 | 43; out[o++] = uint_id; out[o++] = bound++; out[o++] = (uint32_t)salt;           /* OpConstant */
    out[o++] = 4u << 16 | 43; out[o++] = uint_id; out[o++] = bound++; out[o++] = (uint32_t)(salt >> 32);
    memcpy(out + o, in + fn, (words - fn) * 4);
    out[3] = bound;
    return need;
}

static int donate_salted(VkDevice dev, PFN_vkGetDeviceProcAddr gdpa, const VkComputePipelineCreateInfo *ctmpl,
                         const VkGraphicsPipelineCreateInfo *gtmpl, const uint32_t *fs, size_t fs_size, const uint32_t *ts,
                         size_t ts_size, uint64_t salt, struct nvg_s3_keys *k, VkResult *vk_result);
int nvg_s3_keys_donate_salted(VkDevice dev, PFN_vkGetDeviceProcAddr gdpa, const VkComputePipelineCreateInfo *ctmpl,
                              const VkGraphicsPipelineCreateInfo *gtmpl, const uint32_t *fs, size_t fs_size, uint64_t salt,
                              struct nvg_s3_keys *k, VkResult *vk_result) {
    return donate_salted(dev, gdpa, ctmpl, gtmpl, fs, fs_size, NULL, 0, salt, k, vk_result);
}
int nvg_s3_keys_donate_salted_task(VkDevice dev, PFN_vkGetDeviceProcAddr gdpa, const VkGraphicsPipelineCreateInfo *gtmpl,
                                   const uint32_t *fs, size_t fs_size, const uint32_t *ts, size_t ts_size, uint64_t salt,
                                   struct nvg_s3_keys *k, VkResult *vk_result) {
    return donate_salted(dev, gdpa, NULL, gtmpl, fs, fs_size, ts, ts_size, salt, k, vk_result);
}
const uint32_t *nvg_s3_donor_task_table(size_t *size) { *size = sizeof nvg_s3_donor_tt; return nvg_s3_donor_tt; }
const uint32_t *nvg_s3_donor_vertex(size_t *size) { *size = sizeof nvg_s3_donor_v; return nvg_s3_donor_v; }
static int donate_salted(VkDevice dev, PFN_vkGetDeviceProcAddr gdpa, const VkComputePipelineCreateInfo *ctmpl,
                         const VkGraphicsPipelineCreateInfo *gtmpl, const uint32_t *fs, size_t fs_size, const uint32_t *ts,
                         size_t ts_size, uint64_t salt, struct nvg_s3_keys *k, VkResult *vk_result) {
    if (!ctmpl == !gtmpl) return NVG_S3_KEYS_SHAPE;
    int task = gtmpl && gtmpl->stageCount == 3 && gtmpl->pStages[0].stage == VK_SHADER_STAGE_TASK_BIT_EXT;
    int mesh = gtmpl && (task || gtmpl->pStages[0].stage == VK_SHADER_STAGE_MESH_BIT_EXT);
    const uint32_t *src[4] = { nvg_s3_donor_c, mesh ? nvg_s3_donor_m : nvg_s3_donor_v, fs ? fs : nvg_s3_donor_f, ts ? ts : nvg_s3_donor_t };
    size_t len[4] = { sizeof nvg_s3_donor_c / 4, (mesh ? sizeof nvg_s3_donor_m : sizeof nvg_s3_donor_v) / 4,
                      fs ? fs_size / 4 : sizeof nvg_s3_donor_f / 4, ts ? ts_size / 4 : sizeof nvg_s3_donor_t / 4 };
    uint32_t *s[4] = { NULL, NULL, NULL, NULL }; size_t n[4] = { 0, 0, 0, 0 };
    int st = NVG_S3_KEYS_OK;
    for (int i = 0; i < 4 && !st; i++) {
        if (ctmpl ? i != 0 : i == 0 || (i == 3 && !task)) continue;
        size_t need = nvg_s3_spv_salt(src[i], len[i], salt, NULL, 0);
        if (!need || !(s[i] = malloc(need * 4)) || nvg_s3_spv_salt(src[i], len[i], salt, s[i], need) != need) st = NVG_S3_KEYS_SHAPE;
        n[i] = need * 4;
    }
    if (!st) st = donate_spv(dev, gdpa, ctmpl, gtmpl, s[0], n[0], s[1], n[1], s[2], n[2], s[3], n[3], k, vk_result);
    for (int i = 0; i < 4; i++) free(s[i]);
    return st;
}

static int donate_spv(VkDevice dev, PFN_vkGetDeviceProcAddr gdpa, const VkComputePipelineCreateInfo *ctmpl,
                      const VkGraphicsPipelineCreateInfo *gtmpl, const uint32_t *cs, size_t cs_size,
                      const uint32_t *vs, size_t vs_size, const uint32_t *fs, size_t fs_size,
                      const uint32_t *ts, size_t ts_size, struct nvg_s3_keys *k, VkResult *vk_result) {
    int task = gtmpl && gtmpl->stageCount == 3 && gtmpl->pStages[0].stage == VK_SHADER_STAGE_TASK_BIT_EXT &&
               gtmpl->pStages[1].stage == VK_SHADER_STAGE_MESH_BIT_EXT && gtmpl->pStages[2].stage == VK_SHADER_STAGE_FRAGMENT_BIT;
    int mesh = task || (gtmpl && gtmpl->stageCount == 2 && gtmpl->pStages[0].stage == VK_SHADER_STAGE_MESH_BIT_EXT);
    if (!cs) { cs = nvg_s3_donor_c; cs_size = sizeof nvg_s3_donor_c; }
    if (!vs && mesh) { vs = nvg_s3_donor_m; vs_size = sizeof nvg_s3_donor_m; }
    if (!vs) { vs = nvg_s3_donor_v; vs_size = sizeof nvg_s3_donor_v; }
    if (!fs) { fs = nvg_s3_donor_f; fs_size = sizeof nvg_s3_donor_f; }
    if (!ts) { ts = nvg_s3_donor_t; ts_size = sizeof nvg_s3_donor_t; }
    VkResult dummy; if (!vk_result) vk_result = &dummy;
    *vk_result = VK_SUCCESS;
    struct fns f;
#define G(n) f.n = (PFN_vk##n)gdpa(dev, "vk" #n);
    G(CreateShaderModule) G(DestroyShaderModule) G(CreatePipelineLayout) G(DestroyPipelineLayout) G(CreateRenderPass)
    G(DestroyRenderPass) G(CreateComputePipelines) G(CreateGraphicsPipelines) G(DestroyPipeline) G(CreatePipelineBinariesKHR)
    G(GetPipelineBinaryDataKHR) G(ReleaseCapturedPipelineDataKHR) G(DestroyPipelineBinaryKHR)
#undef G
    if (!f.CreatePipelineBinariesKHR || !f.GetPipelineBinaryDataKHR || !f.ReleaseCapturedPipelineDataKHR ||
        !f.DestroyPipelineBinaryKHR || !f.CreateShaderModule || !f.CreateComputePipelines || !f.CreateGraphicsPipelines)
        return NVG_S3_KEYS_NO_EXTENSION;
    int full = !ctmpl && !gtmpl;   /* the built-in donors: all three keys, the struct reset; templates: their stages only */
    if (full) memset(k, 0, sizeof *k);
    if (gtmpl && !task && (gtmpl->stageCount != 2 || (gtmpl->pStages[0].stage != VK_SHADER_STAGE_VERTEX_BIT && !mesh) ||
                           gtmpl->pStages[1].stage != VK_SHADER_STAGE_FRAGMENT_BIT)) return NVG_S3_KEYS_SHAPE;
    int st = nvg_s3_keys_global(dev, gdpa, k, vk_result);
    if (st) return st;

    VkShaderModule cm = VK_NULL_HANDLE, vm = VK_NULL_HANDLE, fm = VK_NULL_HANDLE, tm = VK_NULL_HANDLE;
    VkPipelineLayout pl = VK_NULL_HANDLE; VkRenderPass rp = VK_NULL_HANDLE;
    VkPipeline cp = VK_NULL_HANDLE, gp = VK_NULL_HANDLE;
    unsigned have = 0; VkResult r;
    VkShaderModuleCreateInfo ci = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, NULL, 0, cs_size, cs };
    VkShaderModuleCreateInfo vi = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, NULL, 0, vs_size, vs };
    VkShaderModuleCreateInfo fi = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, NULL, 0, fs_size, fs };
    VkShaderModuleCreateInfo ti = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, NULL, 0, ts_size, ts };
    VkPipelineLayoutCreateInfo plci = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, NULL, 0, 0, NULL, 0, NULL };
    if ((r = f.CreateShaderModule(dev, &ci, NULL, &cm)) || (r = f.CreateShaderModule(dev, &vi, NULL, &vm)) ||
        (r = f.CreateShaderModule(dev, &fi, NULL, &fm)) || (task && (r = f.CreateShaderModule(dev, &ti, NULL, &tm))) ||
        (r = f.CreatePipelineLayout(dev, &plci, NULL, &pl))) {
        *vk_result = r; st = NVG_S3_KEYS_DRIVER; goto out;
    }
    VkPipelineCreateFlags2CreateInfoKHR fl = { VK_STRUCTURE_TYPE_PIPELINE_CREATE_FLAGS_2_CREATE_INFO_KHR, NULL,
                                               VK_PIPELINE_CREATE_2_CAPTURE_DATA_BIT_KHR };
    VkComputePipelineCreateInfo cpci = { VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO, &fl, 0,
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_COMPUTE_BIT, cm, "main", NULL }, pl, VK_NULL_HANDLE, -1 };
    if (ctmpl) { cpci = *ctmpl; cpci.pNext = &fl; cpci.flags = 0; cpci.stage.module = cm; cpci.stage.pName = "main";
                 cpci.stage.pSpecializationInfo = NULL; cpci.stage.pNext = NULL; cpci.basePipelineHandle = VK_NULL_HANDLE; cpci.basePipelineIndex = -1; }
    if (full || ctmpl) {
        if ((r = f.CreateComputePipelines(dev, VK_NULL_HANDLE, 1, &cpci, NULL, &cp))) { *vk_result = r; st = NVG_S3_KEYS_DRIVER; goto out; }
        if ((st = file_keys(dev, &f, cp, k, &have, vk_result))) goto out;
    }
    if (!full && !gtmpl) goto out;

    VkAttachmentDescription ad = { 0, VK_FORMAT_R32_UINT, VK_SAMPLE_COUNT_1_BIT, VK_ATTACHMENT_LOAD_OP_DONT_CARE,
        VK_ATTACHMENT_STORE_OP_STORE, VK_ATTACHMENT_LOAD_OP_DONT_CARE, VK_ATTACHMENT_STORE_OP_DONT_CARE, VK_IMAGE_LAYOUT_UNDEFINED,
        VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
    VkAttachmentReference ar = { 0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
    VkSubpassDescription sd = { 0, VK_PIPELINE_BIND_POINT_GRAPHICS, 0, NULL, 1, &ar, NULL, NULL, 0, NULL };
    VkRenderPassCreateInfo rpci = { VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO, NULL, 0, 1, &ad, 1, &sd, 0, NULL };
    if ((r = f.CreateRenderPass(dev, &rpci, NULL, &rp))) { *vk_result = r; st = NVG_S3_KEYS_DRIVER; goto out; }
    VkPipelineShaderStageCreateInfo stg[3] = {
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, mesh ? VK_SHADER_STAGE_MESH_BIT_EXT : VK_SHADER_STAGE_VERTEX_BIT,
          vm, "main", NULL },
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_FRAGMENT_BIT, fm, "main", NULL },
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_TASK_BIT_EXT, tm, "main", NULL } };
    if (task) {   /* the template's order: task, mesh, fragment */
        VkPipelineShaderStageCreateInfo t = stg[2]; stg[2] = stg[1]; stg[1] = stg[0]; stg[0] = t;
    }
    VkPipelineVertexInputStateCreateInfo vis = { VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
    VkPipelineInputAssemblyStateCreateInfo ia = { VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, NULL, 0,
        VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, VK_FALSE };
    VkViewport vp = { 0, 0, 1, 1, 0, 1 };
    VkRect2D sc = { { 0, 0 }, { 1, 1 } };
    VkPipelineViewportStateCreateInfo vps = { VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, NULL, 0, 1, &vp, 1, &sc };
    VkPipelineRasterizationStateCreateInfo rs = { VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO, NULL, 0, VK_FALSE, VK_FALSE,
        VK_POLYGON_MODE_FILL, VK_CULL_MODE_NONE, VK_FRONT_FACE_COUNTER_CLOCKWISE, VK_FALSE, 0, 0, 0, 1.0f };
    VkPipelineMultisampleStateCreateInfo ms = { VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO, NULL, 0, VK_SAMPLE_COUNT_1_BIT };
    VkPipelineColorBlendAttachmentState ba = { VK_FALSE, 0, 0, 0, 0, 0, 0, VK_COLOR_COMPONENT_R_BIT };
    VkPipelineColorBlendStateCreateInfo cb = { VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO, NULL, 0, VK_FALSE, 0, 1, &ba, { 0 } };
    VkGraphicsPipelineCreateInfo gpci = { VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, &fl, 0, 2, stg, &vis, &ia, NULL, &vps, &rs, &ms,
        NULL, &cb, NULL, pl, rp, 0, VK_NULL_HANDLE, -1 };
    if (gtmpl) { fl.pNext = gtmpl->pNext;   /* dynamic rendering: the template's VkPipelineRenderingCreateInfo, kept */
                 gpci = *gtmpl; gpci.pNext = &fl; gpci.flags = 0; gpci.stageCount = task ? 3 : 2; gpci.pStages = stg; gpci.basePipelineHandle = VK_NULL_HANDLE;
                 gpci.basePipelineIndex = -1; }
    if ((r = f.CreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &gpci, NULL, &gp))) { *vk_result = r; st = NVG_S3_KEYS_DRIVER; goto out; }
    if ((st = file_keys(dev, &f, gp, k, &have, vk_result))) goto out;

out:
    if (!st) {
        unsigned want = full ? (1u << NVG_S3_KEY_COMPUTE) | (1u << NVG_S3_KEY_VERTEX) | (1u << NVG_S3_KEY_FRAGMENT)
                             : (ctmpl ? 1u << NVG_S3_KEY_COMPUTE : 0) |
                               (gtmpl ? 1u << (mesh ? NVG_S3_KEY_MESH : NVG_S3_KEY_VERTEX) | 1u << NVG_S3_KEY_FRAGMENT : 0) |
                               (task ? 1u << NVG_S3_KEY_TASK : 0);
        if ((have & want) != want) st = NVG_S3_KEYS_SHAPE;
    }
    if (gp) f.DestroyPipeline(dev, gp, NULL);
    if (cp) f.DestroyPipeline(dev, cp, NULL);
    if (rp) f.DestroyRenderPass(dev, rp, NULL);
    if (pl) f.DestroyPipelineLayout(dev, pl, NULL);
    if (fm) f.DestroyShaderModule(dev, fm, NULL);
    if (tm) f.DestroyShaderModule(dev, tm, NULL);
    if (vm) f.DestroyShaderModule(dev, vm, NULL);
    if (cm) f.DestroyShaderModule(dev, cm, NULL);
    return st;
}

#define FILE_HDR 16u
#define V1_KEYS 3u   /* version 1: vertex, fragment, compute */
#define V2_KEYS 4u   /* version 2: and mesh */
size_t nvg_s3_keys_serialize(const struct nvg_s3_keys *k, uint8_t *out, size_t cap) {
    size_t n = FILE_HDR + k->global_size + NVG_S3_KEY_COUNT * NVG_S3_KEY_SIZE;
    if (!out || cap < n || k->global_size > NVG_S3_KEYS_GLOBAL_MAX) return n;
    memcpy(out, "NVGS3KEY", 8); wr32(out + 8, 3); wr32(out + 12, k->global_size);
    memcpy(out + FILE_HDR, k->global, k->global_size);
    memcpy(out + FILE_HDR + k->global_size, k->key, NVG_S3_KEY_COUNT * NVG_S3_KEY_SIZE);
    return n;
}

int nvg_s3_keys_parse(const uint8_t *p, size_t n, const struct nvg_s3_keys *want_global, struct nvg_s3_keys *k) {
    if (n < FILE_HDR || memcmp(p, "NVGS3KEY", 8) || rd32(p + 8) < 1 || rd32(p + 8) > 3) return NVG_S3_KEYS_BAD_FILE;
    uint32_t nk = rd32(p + 8) == 1 ? V1_KEYS : rd32(p + 8) == 2 ? V2_KEYS : NVG_S3_KEY_COUNT;
    uint32_t gs = rd32(p + 12);
    if (!gs || gs > NVG_S3_KEYS_GLOBAL_MAX || n != FILE_HDR + gs + (size_t)nk * NVG_S3_KEY_SIZE) return NVG_S3_KEYS_BAD_FILE;
    struct nvg_s3_keys t; memset(&t, 0, sizeof t);
    t.global_size = gs; memcpy(t.global, p + FILE_HDR, gs);
    memcpy(t.key, p + FILE_HDR + gs, (size_t)nk * NVG_S3_KEY_SIZE);
    /* vertex, fragment and compute are always donated together (nvg_s3_keys_donate); the mesh and task keys may be absent */
    for (uint32_t i = 0; i < nk; i++)
        if (!((i == NVG_S3_KEY_MESH || i == NVG_S3_KEY_TASK) && zero_key(t.key[i])) && rd32(t.key[i] + 16) != nvg_s3_key_slot(stage_of[i])) return NVG_S3_KEYS_SHAPE;
    if (want_global && (want_global->global_size != gs || memcmp(want_global->global, t.global, gs))) return NVG_S3_KEYS_STALE;
    *k = t;
    return NVG_S3_KEYS_OK;
}

/* ---- tessellation donation ------------------------------------------------------------------------------------------- */
static const int tess_slot[4] = { 0, 3, 4, 1 };   /* vertex, control, evaluation, fragment (nvg_s3_key_slot) */

void nvg_s3_tess_donation_free(struct nvg_s3_tess_donation *d) {
    for (int i = 0; i < 4; i++) { free(d->data[i]); d->data[i] = NULL; d->size[i] = 0; }
}

/* every binary of pipe: key and data of each, filed by slot */
static int file_tess(VkDevice dev, const struct fns *f, VkPipeline pipe, struct nvg_s3_tess_donation *d, unsigned *have, VkResult *vr) {
    VkPipelineBinaryKHR bins[8];
    VkPipelineBinaryHandlesInfoKHR hi = { VK_STRUCTURE_TYPE_PIPELINE_BINARY_HANDLES_INFO_KHR };
    VkPipelineBinaryCreateInfoKHR bci = { VK_STRUCTURE_TYPE_PIPELINE_BINARY_CREATE_INFO_KHR, NULL, NULL, pipe, NULL };
    VkResult r = f->CreatePipelineBinariesKHR(dev, &bci, NULL, &hi);
    if (!r && (!hi.pipelineBinaryCount || hi.pipelineBinaryCount > 8)) { *vr = VK_SUCCESS; return NVG_S3_KEYS_SHAPE; }
    uint32_t nb = hi.pipelineBinaryCount;
    if (!r) { hi.pPipelineBinaries = bins; r = f->CreatePipelineBinariesKHR(dev, &bci, NULL, &hi); }
    int st = NVG_S3_KEYS_OK;
    if (r) { *vr = r; st = NVG_S3_KEYS_DRIVER; nb = 0; }
    for (uint32_t i = 0; i < nb; i++) {
        VkPipelineBinaryDataInfoKHR di = { VK_STRUCTURE_TYPE_PIPELINE_BINARY_DATA_INFO_KHR, NULL, bins[i] };
        VkPipelineBinaryKeyKHR key = { VK_STRUCTURE_TYPE_PIPELINE_BINARY_KEY_KHR };
        size_t sz = 0; uint8_t *data = NULL;
        if (st == NVG_S3_KEYS_OK && (r = f->GetPipelineBinaryDataKHR(dev, &di, &key, &sz, NULL))) { *vr = r; st = NVG_S3_KEYS_DRIVER; }
        if (st == NVG_S3_KEYS_OK && (!sz || !(data = malloc(sz)))) st = NVG_S3_KEYS_SHAPE;
        if (st == NVG_S3_KEYS_OK) {
            size_t got = sz;
            if ((r = f->GetPipelineBinaryDataKHR(dev, &di, &key, &got, data))) { *vr = r; st = NVG_S3_KEYS_DRIVER; }
            else if (got != sz) st = NVG_S3_KEYS_SHAPE;
        }
        if (st == NVG_S3_KEYS_OK) {
            int idx = -1;
            if (key.keySize == NVG_S3_KEY_SIZE)
                for (int j = 0; j < 4; j++)
                    if (rd32(key.key + 16) == (uint32_t)tess_slot[j]) idx = j;
            if (idx < 0 || (*have >> idx & 1)) st = NVG_S3_KEYS_SHAPE;
            else { memcpy(d->key[idx], key.key, NVG_S3_KEY_SIZE); d->data[idx] = data; d->size[idx] = sz; data = NULL; *have |= 1u << idx; }
        }
        free(data);
        f->DestroyPipelineBinaryKHR(dev, bins[i], NULL);
    }
    VkReleaseCapturedPipelineDataInfoKHR rel = { VK_STRUCTURE_TYPE_RELEASE_CAPTURED_PIPELINE_DATA_INFO_KHR, NULL, pipe };
    f->ReleaseCapturedPipelineDataKHR(dev, &rel, NULL);
    return st;
}

int nvg_s3_keys_donate_tess(VkDevice dev, PFN_vkGetDeviceProcAddr gdpa, const VkGraphicsPipelineCreateInfo *gtmpl,
                            const uint32_t *const spv[4], const size_t words[4], uint64_t salt, struct nvg_s3_tess_donation *out,
                            VkResult *vk_result) {
    static const VkShaderStageFlagBits stages[4] = { VK_SHADER_STAGE_VERTEX_BIT, VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT,
        VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT, VK_SHADER_STAGE_FRAGMENT_BIT };
    VkResult dummy; if (!vk_result) vk_result = &dummy;
    *vk_result = VK_SUCCESS;
    memset(out, 0, sizeof *out);
    if (!gtmpl || gtmpl->stageCount != 4 || !gtmpl->pTessellationState) return NVG_S3_KEYS_SHAPE;
    for (int i = 0; i < 4; i++) if (gtmpl->pStages[i].stage != stages[i] || !spv[i] || !words[i]) return NVG_S3_KEYS_SHAPE;
    struct fns f;
#define G(n) f.n = (PFN_vk##n)gdpa(dev, "vk" #n);
    G(CreateShaderModule) G(DestroyShaderModule) G(CreateGraphicsPipelines) G(DestroyPipeline) G(CreatePipelineBinariesKHR)
    G(GetPipelineBinaryDataKHR) G(ReleaseCapturedPipelineDataKHR) G(DestroyPipelineBinaryKHR)
#undef G
    if (!f.CreatePipelineBinariesKHR || !f.GetPipelineBinaryDataKHR || !f.ReleaseCapturedPipelineDataKHR ||
        !f.DestroyPipelineBinaryKHR || !f.CreateShaderModule || !f.DestroyShaderModule || !f.CreateGraphicsPipelines || !f.DestroyPipeline)
        return NVG_S3_KEYS_NO_EXTENSION;
    uint32_t *salted[4] = { NULL, NULL, NULL, NULL }; size_t sw[4] = { 0, 0, 0, 0 };
    VkShaderModule mod[4] = { VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE };
    VkPipeline gp = VK_NULL_HANDLE;
    int st = NVG_S3_KEYS_OK; unsigned have = 0; VkResult r;
    for (int i = 0; i < 4 && !st; i++) {
        size_t need = nvg_s3_spv_salt(spv[i], words[i], salt, NULL, 0);
        if (!need || !(salted[i] = malloc(need * 4)) || nvg_s3_spv_salt(spv[i], words[i], salt, salted[i], need) != need) st = NVG_S3_KEYS_SHAPE;
        sw[i] = need;
    }
    VkPipelineShaderStageCreateInfo stg[4];
    for (int i = 0; i < 4 && !st; i++) {
        VkShaderModuleCreateInfo mi = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, NULL, 0, sw[i] * 4, salted[i] };
        if ((r = f.CreateShaderModule(dev, &mi, NULL, &mod[i]))) { *vk_result = r; st = NVG_S3_KEYS_DRIVER; break; }
        stg[i] = (VkPipelineShaderStageCreateInfo){ VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, stages[i], mod[i], "main", NULL };
    }
    if (!st) {
        VkPipelineCreateFlags2CreateInfoKHR fl = { VK_STRUCTURE_TYPE_PIPELINE_CREATE_FLAGS_2_CREATE_INFO_KHR, gtmpl->pNext, VK_PIPELINE_CREATE_2_CAPTURE_DATA_BIT_KHR };
        VkGraphicsPipelineCreateInfo g = *gtmpl;
        g.pNext = &fl; g.flags = 0; g.pStages = stg; g.basePipelineHandle = VK_NULL_HANDLE; g.basePipelineIndex = -1;
        if ((r = f.CreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &g, NULL, &gp))) { *vk_result = r; st = NVG_S3_KEYS_DRIVER; }
        else st = file_tess(dev, &f, gp, out, &have, vk_result);
    }
    if (!st && have != 15u) st = NVG_S3_KEYS_SHAPE;
    if (gp) f.DestroyPipeline(dev, gp, NULL);
    for (int i = 0; i < 4; i++) { if (mod[i]) f.DestroyShaderModule(dev, mod[i], NULL); free(salted[i]); }
    if (st) nvg_s3_tess_donation_free(out);
    return st;
}
