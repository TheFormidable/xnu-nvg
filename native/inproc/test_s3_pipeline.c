/* SPDX-License-Identifier: GPL-3.0-only
 * Host test (no GPU) of nvg_s3_pipeline.c's graphics create info: a fake driver behind vkGetDeviceProcAddr records the
 * pNext chain of every vkCreateGraphicsPipelines. NVGMetal's pipelines use dynamic rendering (renderPass
 * VK_NULL_HANDLE + VkPipelineRenderingCreateInfo in pNext): the donation (behind the capture flags) and the creation
 * from binaries (behind VkPipelineBinaryInfoKHR) must both carry it, or the pipeline has no attachments and its keys
 * cover other formats (14th K1: msaa-N and rw-fragment refused with "pNext"). Any other pNext is refused, named. The
 * key cache keeps pipelines with and without a depth/stencil attachment apart (pb43), and not by sample count.
 * usage: test_s3_pipeline <NVuc>  (pb6's z1.nvuc; its stage word is set to vertex and fragment: the fake driver never
 * reads the code) */
#include "nvg_s3_pipeline.h"
#include "nvg_s3_blob.h"
#include "nvg_s3_twin.h"
#include "nvg_s3_tess.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int checks, failures;
#define CHECK(c, ...) do { checks++; if (!(c)) { failures++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* ---- fake driver ---------------------------------------------------------------------------------------------------- */
struct seen { int calls, flags2, binary_info, rendering, ncolor, other; VkFormat color0; VkSampleCountFlagBits samples; };
static struct seen donation, creation;
static uint64_t next_handle = 0x100;
static uint32_t key_serial;
static uint32_t fake_bins = 2;
static int refuse_creations;   /* creations from binaries answered VK_PIPELINE_COMPILE_REQUIRED before one is taken */   /* binaries a pipeline exports: 2 (vertex, fragment), or 4 (tessellation: slots 0, 3, 4, 1) */

static VKAPI_ATTR VkResult VKAPI_CALL f_key(VkDevice d, const VkPipelineCreateInfoKHR *ci, VkPipelineBinaryKeyKHR *k)
{
    (void)d; (void)ci;
    k->keySize = 20; memset(k->key, 0x5a, 20);
    return VK_SUCCESS;
}
static VKAPI_ATTR VkResult VKAPI_CALL f_module(VkDevice d, const VkShaderModuleCreateInfo *ci, const VkAllocationCallbacks *a, VkShaderModule *m)
{ (void)d; (void)ci; (void)a; *m = (VkShaderModule)next_handle++; return VK_SUCCESS; }
static VKAPI_ATTR void VKAPI_CALL f_module_del(VkDevice d, VkShaderModule m, const VkAllocationCallbacks *a) { (void)d; (void)m; (void)a; }
static VKAPI_ATTR VkResult VKAPI_CALL f_layout(VkDevice d, const VkPipelineLayoutCreateInfo *ci, const VkAllocationCallbacks *a, VkPipelineLayout *l)
{ (void)d; (void)ci; (void)a; *l = (VkPipelineLayout)next_handle++; return VK_SUCCESS; }
static VKAPI_ATTR void VKAPI_CALL f_layout_del(VkDevice d, VkPipelineLayout l, const VkAllocationCallbacks *a) { (void)d; (void)l; (void)a; }
static VKAPI_ATTR VkResult VKAPI_CALL f_rp(VkDevice d, const VkRenderPassCreateInfo *ci, const VkAllocationCallbacks *a, VkRenderPass *r)
{ (void)d; (void)ci; (void)a; *r = (VkRenderPass)next_handle++; return VK_SUCCESS; }
static VKAPI_ATTR void VKAPI_CALL f_rp_del(VkDevice d, VkRenderPass r, const VkAllocationCallbacks *a) { (void)d; (void)r; (void)a; }
static VKAPI_ATTR VkResult VKAPI_CALL f_compute(VkDevice d, VkPipelineCache pc, uint32_t n, const VkComputePipelineCreateInfo *ci,
                                                const VkAllocationCallbacks *a, VkPipeline *p)
{ (void)d; (void)pc; (void)ci; (void)a; for (uint32_t i = 0; i < n; i++) p[i] = (VkPipeline)next_handle++; return VK_SUCCESS; }
static VKAPI_ATTR VkResult VKAPI_CALL f_graphics(VkDevice d, VkPipelineCache pc, uint32_t n, const VkGraphicsPipelineCreateInfo *ci,
                                                 const VkAllocationCallbacks *a, VkPipeline *p)
{
    (void)d; (void)pc; (void)a;
    for (uint32_t i = 0; i < n; i++) {
        struct seen s; memset(&s, 0, sizeof s);
        for (const VkBaseInStructure *x = ci[i].pNext; x; x = x->pNext) {
            if (x->sType == VK_STRUCTURE_TYPE_PIPELINE_CREATE_FLAGS_2_CREATE_INFO_KHR) s.flags2++;
            else if (x->sType == VK_STRUCTURE_TYPE_PIPELINE_BINARY_INFO_KHR) s.binary_info++;
            else if (x->sType == VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO) {
                const VkPipelineRenderingCreateInfo *r = (const void *)x;
                s.rendering++; s.ncolor = (int)r->colorAttachmentCount; s.color0 = r->colorAttachmentCount ? r->pColorAttachmentFormats[0] : VK_FORMAT_UNDEFINED;
            } else s.other++;
        }
        s.samples = ci[i].pMultisampleState ? ci[i].pMultisampleState->rasterizationSamples : 0;
        struct seen *to = s.binary_info ? &creation : &donation;
        s.calls = to->calls + 1; *to = s;
        if (s.binary_info && refuse_creations > 0) { refuse_creations--; p[i] = VK_NULL_HANDLE; return VK_PIPELINE_COMPILE_REQUIRED; }
        p[i] = (VkPipeline)next_handle++;
    }
    return VK_SUCCESS;
}
static VKAPI_ATTR void VKAPI_CALL f_pipe_del(VkDevice d, VkPipeline p, const VkAllocationCallbacks *a) { (void)d; (void)p; (void)a; }
/* binaries: of a pipeline, two (vertex, fragment); of keys and data, one per key */
static VKAPI_ATTR VkResult VKAPI_CALL f_bins(VkDevice d, const VkPipelineBinaryCreateInfoKHR *ci, const VkAllocationCallbacks *a,
                                             VkPipelineBinaryHandlesInfoKHR *h)
{
    (void)d; (void)a;
    uint32_t n = ci->pKeysAndDataInfo ? ci->pKeysAndDataInfo->binaryCount : fake_bins;
    if (!h->pPipelineBinaries) { h->pipelineBinaryCount = n; return VK_SUCCESS; }
    for (uint32_t i = 0; i < n && i < h->pipelineBinaryCount; i++) h->pPipelineBinaries[i] = (VkPipelineBinaryKHR)(uintptr_t)(0x1000 + i);
    return VK_SUCCESS;
}
static VKAPI_ATTR VkResult VKAPI_CALL f_bin_data(VkDevice d, const VkPipelineBinaryDataInfoKHR *di, VkPipelineBinaryKeyKHR *k, size_t *sz, void *data)
{
    (void)d; (void)data;
    uint32_t i = (uint32_t)((uintptr_t)di->pipelineBinary - 0x1000);
    k->keySize = NVG_S3_KEY_SIZE; memset(k->key, 0, sizeof k->key);
    static const uint32_t tess_slot[4] = { 0, 3, 4, 1 };
    uint32_t serial = ++key_serial, slot = fake_bins == 4 ? tess_slot[i & 3] : nvg_s3_key_slot(i ? NVG_S3_STAGE_FRAGMENT : NVG_S3_STAGE_VERTEX);
    memcpy(k->key, &serial, 4); memcpy(k->key + 16, &slot, 4);
    *sz = 64;
    return VK_SUCCESS;
}
static VKAPI_ATTR VkResult VKAPI_CALL f_release(VkDevice d, const VkReleaseCapturedPipelineDataInfoKHR *i, const VkAllocationCallbacks *a)
{ (void)d; (void)i; (void)a; return VK_SUCCESS; }
static VKAPI_ATTR void VKAPI_CALL f_bin_del(VkDevice d, VkPipelineBinaryKHR b, const VkAllocationCallbacks *a) { (void)d; (void)b; (void)a; }

static VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL f_gdpa(VkDevice d, const char *n)
{
    (void)d;
    static const struct { const char *n; PFN_vkVoidFunction f; } t[] = {
        { "vkGetPipelineKeyKHR", (PFN_vkVoidFunction)f_key }, { "vkCreateShaderModule", (PFN_vkVoidFunction)f_module },
        { "vkDestroyShaderModule", (PFN_vkVoidFunction)f_module_del }, { "vkCreatePipelineLayout", (PFN_vkVoidFunction)f_layout },
        { "vkDestroyPipelineLayout", (PFN_vkVoidFunction)f_layout_del }, { "vkCreateRenderPass", (PFN_vkVoidFunction)f_rp },
        { "vkDestroyRenderPass", (PFN_vkVoidFunction)f_rp_del }, { "vkCreateComputePipelines", (PFN_vkVoidFunction)f_compute },
        { "vkCreateGraphicsPipelines", (PFN_vkVoidFunction)f_graphics }, { "vkDestroyPipeline", (PFN_vkVoidFunction)f_pipe_del },
        { "vkCreatePipelineBinariesKHR", (PFN_vkVoidFunction)f_bins }, { "vkGetPipelineBinaryDataKHR", (PFN_vkVoidFunction)f_bin_data },
        { "vkReleaseCapturedPipelineDataKHR", (PFN_vkVoidFunction)f_release }, { "vkDestroyPipelineBinaryKHR", (PFN_vkVoidFunction)f_bin_del },
    };
    for (size_t i = 0; i < sizeof t / sizeof *t; i++) if (!strcmp(t[i].n, n)) return t[i].f;
    return NULL;
}

/* ---- the test ------------------------------------------------------------------------------------------------------- */
static uint8_t *vs, *fs;
static size_t uc_len;

static struct nvg_s3_ctx *new_ctx(void)
{
    VkPhysicalDeviceProperties props; memset(&props, 0, sizeof props);
    struct nvg_s3_ctx *c = nvg_s3_ctx_create((VkDevice)(uintptr_t)0x10, f_gdpa, &props, NULL);
    CHECK(c != NULL, "nvg_s3_ctx_create");
    return c;
}

/* one pipeline in context c (the vertex and fragment of every call are the same: only the create info differs) */
static VkResult make_in(struct nvg_s3_ctx *c, const void *next, VkSampleCountFlagBits samples, const char **why)
{
    memset(&donation, 0, sizeof donation); memset(&creation, 0, sizeof creation);
    VkPipelineShaderStageCreateInfo st[2] = {
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_VERTEX_BIT, VK_NULL_HANDLE, "v", NULL },
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_FRAGMENT_BIT, VK_NULL_HANDLE, "f", NULL } };
    VkPipelineMultisampleStateCreateInfo ms = { VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO, NULL, 0, samples, VK_FALSE, 0, NULL, VK_FALSE, VK_FALSE };
    VkGraphicsPipelineCreateInfo ci = { VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, next, 0, 2, st, NULL, NULL, NULL, NULL, NULL, &ms,
                                        NULL, NULL, NULL, (VkPipelineLayout)(uintptr_t)0x20, VK_NULL_HANDLE, 0, VK_NULL_HANDLE, -1 };
    struct nvg_s3_id layout; memset(&layout, 0x11, sizeof layout);
    struct nvg_s3_twin_spec twin; memset(&twin, 0, sizeof twin);
    twin.out_type = NVG_S3_TWIN_F32; twin.out_size = 4;
    VkPipeline p = VK_NULL_HANDLE;
    VkResult r = nvg_s3_graphics_pipeline(c, &ci, &layout, vs, uc_len, fs, uc_len, &twin, &p);
    struct nvg_s3_stats s; nvg_s3_ctx_stats(c, &s);
    static char w[256];
    snprintf(w, sizeof w, "%s", s.why ? s.why : "");
    *why = w;
    return r;
}

static VkResult make(const void *next, VkSampleCountFlagBits samples, const char **why)
{
    struct nvg_s3_ctx *c = new_ctx();
    if (!c) return VK_ERROR_INITIALIZATION_FAILED;
    VkResult r = make_in(c, next, samples, why);
    nvg_s3_ctx_destroy(c);
    return r;
}

static unsigned donations(struct nvg_s3_ctx *c) { struct nvg_s3_stats s; nvg_s3_ctx_stats(c, &s); return s.donations; }

int main(int argc, char **argv)
{
    if (argc != 2) { fprintf(stderr, "usage: %s <NVuc>\n", argv[0]); return 2; }
    FILE *f = fopen(argv[1], "rb");
    if (!f) { perror(argv[1]); return 2; }
    static uint8_t b[1 << 20];
    uc_len = fread(b, 1, sizeof b, f);
    fclose(f);
    vs = malloc(uc_len); fs = malloc(uc_len);
    memcpy(vs, b, uc_len); memcpy(fs, b, uc_len);
    vs[0x10] = NVG_S3_STAGE_VERTEX; vs[0x11] = 0; fs[0x10] = NVG_S3_STAGE_FRAGMENT; fs[0x11] = 0;
    CHECK(nvg_s3_nvuc_stage(vs, uc_len) == NVG_S3_STAGE_VERTEX && nvg_s3_nvuc_stage(fs, uc_len) == NVG_S3_STAGE_FRAGMENT, "NVuc stages");

    const char *why;
    {   /* B5: a context moved to a rebuilt device (same driver, same global key) keeps working */
        struct nvg_s3_ctx *c = new_ctx();
        CHECK(c && nvg_s3_ctx_rebind(c, (VkDevice)(uintptr_t)0x20, f_gdpa) == 0, "rebind");
        CHECK(c && nvg_s3_ctx_rebind(c, VK_NULL_HANDLE, f_gdpa) == -1, "rebind without a device");
        nvg_s3_ctx_destroy(c);
    }
    /* dynamic rendering, 4 samples (msaa-4): the rendering info reaches both the donation and the creation */
    VkFormat rgba8 = VK_FORMAT_R8G8B8A8_UNORM;
    VkPipelineRenderingCreateInfo ri = { VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO, NULL, 0, 1, &rgba8, VK_FORMAT_D32_SFLOAT, VK_FORMAT_UNDEFINED };
    VkResult r = make(&ri, VK_SAMPLE_COUNT_4_BIT, &why);
    CHECK(r == VK_SUCCESS, "dynamic rendering refused: %d %s", (int)r, why);
    CHECK(donation.calls == 1 && donation.flags2 == 1 && donation.rendering == 1 && donation.other == 0 && donation.ncolor == 1 &&
          donation.color0 == VK_FORMAT_R8G8B8A8_UNORM && donation.samples == VK_SAMPLE_COUNT_4_BIT,
          "donation: calls %d flags2 %d rendering %d other %d ncolor %d color0 %d samples %d", donation.calls, donation.flags2,
          donation.rendering, donation.other, donation.ncolor, (int)donation.color0, (int)donation.samples);
    CHECK(creation.calls == 1 && creation.binary_info == 1 && creation.rendering == 1 && creation.other == 0 && creation.ncolor == 1 &&
          creation.color0 == VK_FORMAT_R8G8B8A8_UNORM && creation.samples == VK_SAMPLE_COUNT_4_BIT,
          "creation: calls %d binary_info %d rendering %d other %d ncolor %d color0 %d samples %d", creation.calls, creation.binary_info,
          creation.rendering, creation.other, creation.ncolor, (int)creation.color0, (int)creation.samples);

    /* no pNext (a render pass template): as before, nothing added */
    r = make(NULL, VK_SAMPLE_COUNT_1_BIT, &why);
    CHECK(r == VK_SUCCESS, "no pNext refused: %d %s", (int)r, why);
    CHECK(donation.calls == 1 && donation.rendering == 0 && donation.other == 0 && creation.calls == 1 && creation.rendering == 0 &&
          creation.other == 0, "no pNext: something was added");

    /* any other structure is refused before anything reaches the driver, and named */
    VkPipelineCreateFlags2CreateInfoKHR other = { VK_STRUCTURE_TYPE_PIPELINE_CREATE_FLAGS_2_CREATE_INFO_KHR, NULL, 0 };
    r = make(&other, VK_SAMPLE_COUNT_1_BIT, &why);
    CHECK(r == VK_ERROR_INITIALIZATION_FAILED && strstr(why, "pNext sType") && donation.calls == 0 && creation.calls == 0,
          "other pNext: %d '%s' donation %d creation %d", (int)r, why, donation.calls, creation.calls);
    VkPipelineRenderingCreateInfo chained = ri; chained.pNext = &other;
    r = make(&chained, VK_SAMPLE_COUNT_1_BIT, &why);
    CHECK(r == VK_ERROR_INITIALIZATION_FAILED && strstr(why, "its own pNext") && donation.calls == 0,
          "rendering info with a pNext: %d '%s'", (int)r, why);

    /* 18-dic NMS: the driver refused the keys of a first donation and took those of a second one (same blobs, same
     * create info): one refusal of fresh keys is answered with one more donation; two refusals give the error, named */
    {
        struct nvg_s3_ctx *cr = new_ctx();
        if (cr) {
            refuse_creations = 1;
            r = make_in(cr, &ri, VK_SAMPLE_COUNT_1_BIT, &why);
            CHECK(r == VK_SUCCESS && donations(cr) == 2 && creation.calls == 2 && refuse_creations == 0,
                  "one refusal of fresh keys: %d, %u donations, %d creations '%s'", (int)r, donations(cr), creation.calls, why);
            nvg_s3_ctx_destroy(cr);
        }
        cr = new_ctx();
        if (cr) {
            refuse_creations = 2;
            r = make_in(cr, &ri, VK_SAMPLE_COUNT_1_BIT, &why);
            CHECK(r == VK_PIPELINE_COMPILE_REQUIRED && donations(cr) == 2 && creation.calls == 2 && strstr(why, "two donations") && strstr(why, "; vi:"),
                  "two refusals of fresh keys: %d, %u donations, %d creations '%s'", (int)r, donations(cr), creation.calls, why);
            refuse_creations = 0;
            r = make_in(cr, &ri, VK_SAMPLE_COUNT_1_BIT, &why);
            CHECK(r == VK_SUCCESS, "after two refusals, a third call: %d '%s'", (int)r, why);
            nvg_s3_ctx_destroy(cr);
        }
    }

    /* the cache entry: the same shaders with and without a depth attachment are two entries (pb43: the fragment key
     * changes with depth), D32 and D32S8 two more; the sample count is not (pb43: the keys do not change with it) */
    struct nvg_s3_ctx *c = new_ctx();
    if (c) {
        VkPipelineRenderingCreateInfo plain = { VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO, NULL, 0, 1, &rgba8, VK_FORMAT_UNDEFINED, VK_FORMAT_UNDEFINED };
        VkPipelineRenderingCreateInfo d32 = plain, d32s8 = plain;
        d32.depthAttachmentFormat = VK_FORMAT_D32_SFLOAT;
        d32s8.depthAttachmentFormat = VK_FORMAT_D32_SFLOAT_S8_UINT; d32s8.stencilAttachmentFormat = VK_FORMAT_D32_SFLOAT_S8_UINT;
        r = make_in(c, &plain, VK_SAMPLE_COUNT_1_BIT, &why);
        CHECK(r == VK_SUCCESS && donations(c) == 1, "plain: %d, %u donations", (int)r, donations(c));
        r = make_in(c, &d32, VK_SAMPLE_COUNT_1_BIT, &why);
        CHECK(r == VK_SUCCESS && donations(c) == 2 && donation.calls == 1, "d32 reused the plain entry: %d, %u donations", (int)r, donations(c));
        r = make_in(c, &d32s8, VK_SAMPLE_COUNT_1_BIT, &why);
        CHECK(r == VK_SUCCESS && donations(c) == 3, "d32s8 reused another entry: %d, %u donations", (int)r, donations(c));
        r = make_in(c, &d32, VK_SAMPLE_COUNT_1_BIT, &why);
        CHECK(r == VK_SUCCESS && donations(c) == 3 && donation.calls == 0 && creation.calls == 1, "d32 again: %u donations", donations(c));
        r = make_in(c, &plain, VK_SAMPLE_COUNT_4_BIT, &why);
        CHECK(r == VK_SUCCESS && donations(c) == 3 && donation.calls == 0, "4 samples donated again: %u donations", donations(c));
        r = make_in(c, NULL, VK_SAMPLE_COUNT_1_BIT, &why);   /* no rendering info: the plain entry */
        CHECK(r == VK_SUCCESS && donations(c) == 3, "no pNext donated again: %u donations", donations(c));
        nvg_s3_ctx_destroy(c);
    }

    /* tessellation: four stages, the vertex and control binaries as exported, ours under the evaluation's and fragment's keys */
    {
        uint8_t *te = malloc(uc_len); memcpy(te, b, uc_len); te[0x10] = NVG_S3_STAGE_TESS_EVAL; te[0x11] = 0;
        struct nvg_s3_tess_spec sp; memset(&sp, 0, sizeof sp); sp.n_attrs = 1;
        sp.attr[0] = (struct nvg_s3_tess_attr){ 0, 4, NVG_S3_TWIN_F32, 15 }; sp.domain = 2; sp.control_points = 4; sp.per_patch = 1;
        struct nvg_s3_twin_spec tw; memset(&tw, 0, sizeof tw); tw.out_type = NVG_S3_TWIN_F32; tw.out_size = 4;
        VkPipelineShaderStageCreateInfo st[4] = {
            { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_VERTEX_BIT, VK_NULL_HANDLE, "v", NULL },
            { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT, VK_NULL_HANDLE, "c", NULL },
            { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT, VK_NULL_HANDLE, "e", NULL },
            { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_FRAGMENT_BIT, VK_NULL_HANDLE, "f", NULL } };
        VkPipelineTessellationStateCreateInfo ts = { VK_STRUCTURE_TYPE_PIPELINE_TESSELLATION_STATE_CREATE_INFO, NULL, 0, 4 };
        VkGraphicsPipelineCreateInfo ci = { VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, &ri, 0, 4, st, NULL, NULL, &ts, NULL, NULL, NULL,
                                            NULL, NULL, NULL, (VkPipelineLayout)(uintptr_t)0x20, VK_NULL_HANDLE, 0, VK_NULL_HANDLE, -1 };
        struct nvg_s3_id layout; memset(&layout, 0x11, sizeof layout);
        struct nvg_s3_ctx *tc = new_ctx();
        if (tc) {
            VkPipeline p = VK_NULL_HANDLE;
            fake_bins = 4; memset(&donation, 0, sizeof donation); memset(&creation, 0, sizeof creation);
            r = nvg_s3_tess_pipeline(tc, &ci, &layout, &sp, te, uc_len, fs, uc_len, &tw, NULL, NULL, &p);
            struct nvg_s3_stats ss; nvg_s3_ctx_stats(tc, &ss);
            CHECK(r == VK_SUCCESS && p, "tessellation: %d %s", (int)r, ss.why ? ss.why : "");
            CHECK(donation.calls == 1 && donation.flags2 == 1 && donation.rendering == 1 && creation.calls == 1 && creation.binary_info == 1 &&
                  creation.rendering == 1, "tessellation: donation %d creation %d", donation.calls, creation.calls);
            /* refusals: a stage out of order, an NVuc of another stage, no tessellation state */
            VkPipelineShaderStageCreateInfo sw[4] = { st[1], st[0], st[2], st[3] };
            VkGraphicsPipelineCreateInfo bad = ci; bad.pStages = sw;
            CHECK(nvg_s3_tess_pipeline(tc, &bad, &layout, &sp, te, uc_len, fs, uc_len, &tw, NULL, NULL, &p) == VK_ERROR_INITIALIZATION_FAILED, "stage order");
            CHECK(nvg_s3_tess_pipeline(tc, &ci, &layout, &sp, vs, uc_len, fs, uc_len, &tw, NULL, NULL, &p) == VK_ERROR_INITIALIZATION_FAILED, "vertex NVuc as evaluation");
            bad = ci; bad.pTessellationState = NULL;
            CHECK(nvg_s3_tess_pipeline(tc, &bad, &layout, &sp, te, uc_len, fs, uc_len, &tw, NULL, NULL, &p) == VK_ERROR_INITIALIZATION_FAILED, "no tessellation state");
            struct nvg_s3_tess_spec bs = sp; bs.domain = 0;
            CHECK(nvg_s3_tess_pipeline(tc, &ci, &layout, &bs, te, uc_len, fs, uc_len, &tw, NULL, NULL, &p) == VK_ERROR_INITIALIZATION_FAILED, "bad spec");
            fake_bins = 2;
            nvg_s3_ctx_destroy(tc);
        }
        free(te);
    }

    free(vs); free(fs);
    printf("test_s3_pipeline: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
