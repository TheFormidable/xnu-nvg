/* SPDX-License-Identifier: Apache-2.0
 * S3 pipelines with a persistent cache of donated keys: see nvg_s3_pipeline.h. */
#define _POSIX_C_SOURCE 200809L
#include "nvg_s3_pipeline.h"
#include "nvg_s3_blob.h"
#include "nvg_s3_tess.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

struct nvg_s3_ctx {
    VkDevice dev; PFN_vkGetDeviceProcAddr gdpa;
    PFN_vkCreatePipelineBinariesKHR create_bins; PFN_vkDestroyPipelineBinaryKHR destroy_bin;
    PFN_vkCreateComputePipelines create_compute; PFN_vkCreateGraphicsPipelines create_graphics;
    struct nvg_s3_kc kc;
    char *path;
    struct nvg_s3_stats st;
    char why[192];
    int task_table;   /* nvg_s3_ctx_task_table: task donors read the address table */
};

/* r, with what refused the call kept for nvg_s3_ctx_stats */
static VkResult refuse(struct nvg_s3_ctx *c, VkResult r, const char *f, ...) {
    va_list a; va_start(a, f); vsnprintf(c->why, sizeof c->why, f, a); va_end(a);
    c->st.why = c->why;
    return r;
}

/* What a graphics create info may carry in pNext: nothing, or exactly one VkPipelineRenderingCreateInfo (dynamic
 * rendering, renderPass VK_NULL_HANDLE: NVGMetal's every pipeline). It goes into the donation and the creation from
 * binaries alike, so the keys cover the same attachment formats and samples; anything else is refused, named. */
static VkResult graphics_next(struct nvg_s3_ctx *c, const VkGraphicsPipelineCreateInfo *ci, const char *who) {
    const VkBaseInStructure *n = ci->pNext;
    if (!n) return VK_SUCCESS;
    if (n->sType != VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO)
        return refuse(c, VK_ERROR_INITIALIZATION_FAILED, "%s: pNext sType %d (only VkPipelineRenderingCreateInfo is taken)", who, (int)n->sType);
    if (n->pNext)
        return refuse(c, VK_ERROR_INITIALIZATION_FAILED, "%s: VkPipelineRenderingCreateInfo with its own pNext (sType %d)", who,
                      (int)n->pNext->sType);
    return VK_SUCCESS;
}

/* The attachments that enter the driver's keys into the cache entry's id (pb43: the fragment key changes with a depth
 * attachment, D32 and D32S8 alike; not with the sample count). Without them a pipeline with depth reused the keys a
 * pipeline without depth donated for the same shaders (one entry per twin and binaries). Nothing is mixed in when the
 * pipeline has neither depth nor stencil, so the entries of such pipelines keep their ids. */
static void attachments_id(const VkGraphicsPipelineCreateInfo *ci, struct nvg_s3_id *id) {
    const VkPipelineRenderingCreateInfo *r = ci->pNext;   /* graphics_next: NULL or exactly this */
    if (!r || (r->depthAttachmentFormat == VK_FORMAT_UNDEFINED && r->stencilAttachmentFormat == VK_FORMAT_UNDEFINED)) return;
    uint8_t b[16] = { 'd', 's', 'f', 'm', 't', '1' };
    uint32_t df = (uint32_t)r->depthAttachmentFormat, sf = (uint32_t)r->stencilAttachmentFormat;
    for (int i = 0; i < 4; i++) { b[8 + i] = (uint8_t)(df >> (8 * i)); b[12 + i] = (uint8_t)(sf >> (8 * i)); }
    const uint8_t *blob = b; size_t size = sizeof b;
    nvg_s3_binary_id(id, 1, &blob, &size, id);
}

struct nvg_s3_ctx *nvg_s3_ctx_create(VkDevice dev, PFN_vkGetDeviceProcAddr gdpa, const VkPhysicalDeviceProperties *props,
                                     const char *cache_path) {
    struct nvg_s3_ctx *c = calloc(1, sizeof *c);
    if (!c) return NULL;
    c->dev = dev; c->gdpa = gdpa;
    c->create_bins = (PFN_vkCreatePipelineBinariesKHR)gdpa(dev, "vkCreatePipelineBinariesKHR");
    c->destroy_bin = (PFN_vkDestroyPipelineBinaryKHR)gdpa(dev, "vkDestroyPipelineBinaryKHR");
    c->create_compute = (PFN_vkCreateComputePipelines)gdpa(dev, "vkCreateComputePipelines");
    c->create_graphics = (PFN_vkCreateGraphicsPipelines)gdpa(dev, "vkCreateGraphicsPipelines");
    struct nvg_s3_keys g; memset(&g, 0, sizeof g);
    if (!c->create_bins || !c->destroy_bin || !c->create_compute || !c->create_graphics || !props ||
        nvg_s3_keys_global(dev, gdpa, &g, NULL)) { free(c); return NULL; }
    struct nvg_s3_device_id id; memset(&id, 0, sizeof id);
    id.vendor = props->vendorID; id.device = props->deviceID; id.driver = props->driverVersion;
    memcpy(id.uuid, props->pipelineCacheUUID, 16);
    id.global_size = g.global_size; memcpy(id.global, g.global, sizeof id.global);
    nvg_s3_kc_init(&c->kc, &id);
    c->st.load_status = NVG_S3_KC_NO_FILE;
    if (cache_path) {
        if (!(c->path = strdup(cache_path))) { free(c); return NULL; }
        c->st.load_status = nvg_s3_kc_load(&c->kc, cache_path);
        c->st.loaded = (unsigned)c->kc.n;
    }
    return c;
}

int nvg_s3_ctx_rebind(struct nvg_s3_ctx *c, VkDevice dev, PFN_vkGetDeviceProcAddr gdpa) {
    if (!c || !dev || !gdpa) return -1;
    struct nvg_s3_keys g; memset(&g, 0, sizeof g);
    PFN_vkCreatePipelineBinariesKHR cb = (PFN_vkCreatePipelineBinariesKHR)gdpa(dev, "vkCreatePipelineBinariesKHR");
    PFN_vkDestroyPipelineBinaryKHR db = (PFN_vkDestroyPipelineBinaryKHR)gdpa(dev, "vkDestroyPipelineBinaryKHR");
    PFN_vkCreateComputePipelines cc = (PFN_vkCreateComputePipelines)gdpa(dev, "vkCreateComputePipelines");
    PFN_vkCreateGraphicsPipelines cg = (PFN_vkCreateGraphicsPipelines)gdpa(dev, "vkCreateGraphicsPipelines");
    if (!cb || !db || !cc || !cg || nvg_s3_keys_global(dev, gdpa, &g, NULL)) return -1;
    c->dev = dev; c->gdpa = gdpa; c->create_bins = cb; c->destroy_bin = db; c->create_compute = cc; c->create_graphics = cg;
    /* the keys hold for the same global key only: another one starts the cache again (donated anew) */
    if (g.global_size != c->kc.dev.global_size || memcmp(g.global, c->kc.dev.global, g.global_size)) {
        struct nvg_s3_device_id id = c->kc.dev;
        id.global_size = g.global_size; memcpy(id.global, g.global, sizeof id.global);
        nvg_s3_kc_free(&c->kc);
        nvg_s3_kc_init(&c->kc, &id);
    }
    return 0;
}

void nvg_s3_ctx_destroy(struct nvg_s3_ctx *c) {
    if (!c) return;
    nvg_s3_kc_free(&c->kc);
    free(c->path);
    free(c);
}

void nvg_s3_ctx_task_table(struct nvg_s3_ctx *c, int on) { if (c) c->task_table = on != 0; }

void nvg_s3_ctx_stats(const struct nvg_s3_ctx *c, struct nvg_s3_stats *s) { *s = c->st; }

static const char *const stage_name[] = { "?", "vertex", "fragment", "?", "?", "compute", "?", "?", "?", "mesh", "task" };
static const char *sname(const uint8_t *uc, size_t len) {
    int s = nvg_s3_nvuc_stage(uc, len);
    return s >= 0 && s <= 10 ? stage_name[s] : "not an NVuc";
}

/* binaries from (key, blob) pairs, then the pipeline from them; the binaries are released after creation */
static VkResult from_binaries(struct nvg_s3_ctx *c, uint32_t n, const uint8_t (*keys)[NVG_S3_KEY_SIZE], uint8_t **blobs,
                              const size_t *sizes, const VkComputePipelineCreateInfo *cci,
                              const VkGraphicsPipelineCreateInfo *gci, VkPipeline *out) {
    VkPipelineBinaryKeyKHR k[4]; VkPipelineBinaryDataKHR d[4]; VkPipelineBinaryKHR b[4] = { VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE };
    if (n > 4) return VK_ERROR_INITIALIZATION_FAILED;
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
        /* the entry name the keys were donated with (nvg_s3_keys_donate_*: "main"): the pipeline key covers it, so a
         * caller's own name (NVGMetal passes the Metal function's) made the driver refuse the fresh keys
         * (VK_PIPELINE_COMPILE_REQUIRED, 13th K1 nvgmetal_compute); the binary has no SPIR-V to look the name up in */
        VkComputePipelineCreateInfo ci = *cci; ci.pNext = &pbi; ci.stage.module = VK_NULL_HANDLE; ci.stage.pSpecializationInfo = NULL;
        ci.stage.pName = "main";
        r = c->create_compute(c->dev, VK_NULL_HANDLE, 1, &ci, NULL, out);
    } else {
        VkPipelineShaderStageCreateInfo st[4];
        for (uint32_t i = 0; i < gci->stageCount && i < 4; i++) { st[i] = gci->pStages[i]; st[i].module = VK_NULL_HANDLE; st[i].pSpecializationInfo = NULL;
                                                              st[i].pName = "main"; }
        pbi.pNext = gci->pNext;   /* VkPipelineRenderingCreateInfo (graphics_next): the attachments the keys were donated with */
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

/* diagnostics: with NVG_S3_DUMP_REFUSED=<directory>, a refused NVuc is written there as refused-<pid>-<n>.nvuc (the
 * compiler's own output, normalized), so a section the blob builder does not know can be read offline (nvuc.py) */
static void dump_refused(const uint8_t *nvuc, size_t len) {
    static unsigned n;
    const char *dir = getenv("NVG_S3_DUMP_REFUSED");
    if (!dir || !*dir || !nvuc || !len) return;
    char path[1024];
    snprintf(path, sizeof path, "%s/refused-%d-%u.nvuc", dir, (int)getpid(), n++);
    FILE *f = fopen(path, "wb");
    if (!f) return;
    fwrite(nvuc, 1, len, f);
    fclose(f);
}

/* diagnostics: with NVG_S3_DUMP_REFUSED=<directory>, a pipeline whose freshly donated keys the driver refused
 * (and with NVG_S3_DUMP_ALL=1 also one it took, as ok-<pid>-<n>.*)
 * (VK_PIPELINE_COMPILE_REQUIRED) leaves fresh-<pid>-<n>.s<i>.blob (each stage's blob as handed to the driver),
 * .s<i>.key (the donated key) and .twin.spv (the fragment twin the donor compiled), to compare with a pipeline of the
 * same function that the driver took (12-dic: QuartzCore fixed_frag_lp{h,f}_cpf with some constants) */
static void dump_fresh_refused(const char *tag, uint32_t n, const uint8_t (*keys)[NVG_S3_KEY_SIZE], uint8_t *const *blobs, const size_t *sizes,
                               const struct nvg_s3_twin_spec *twin) {
    static unsigned seq;
    const char *dir = getenv("NVG_S3_DUMP_REFUSED");
    if (!dir || !*dir) return;
    unsigned id = seq++;
    char path[1024];
    for (uint32_t i = 0; i < n; i++) {
        const struct { const char *ext; const void *p; size_t len; } w[2] = { { "blob", blobs[i], sizes[i] }, { "key", keys[i], NVG_S3_KEY_SIZE } };
        for (int j = 0; j < 2; j++) {
            snprintf(path, sizeof path, "%s/%s-%d-%u.s%u.%s", dir, tag, (int)getpid(), id, i, w[j].ext);
            FILE *f = fopen(path, "wb");
            if (f) { fwrite(w[j].p, 1, w[j].len, f); fclose(f); }
        }
    }
    if (twin) {
        uint32_t spv[1024]; size_t words = nvg_s3_twin_spirv(twin, spv, 1024);
        if (words && words <= 1024) {
            snprintf(path, sizeof path, "%s/%s-%d-%u.twin.spv", dir, tag, (int)getpid(), id);
            FILE *f = fopen(path, "wb");
            if (f) { fwrite(spv, 4, words, f); fclose(f); }
        }
    }
}

static uint8_t *blob_of(struct nvg_s3_ctx *c, const uint8_t *nvuc, size_t len, int graphics, const uint32_t local[3], uint32_t tg,
                        const uint8_t *state, size_t *size) {
    *size = 0;
    int st = graphics ? nvg_s3_blob_build_graphics_state(nvuc, len, state, NULL, size)
                      : nvg_s3_blob_build(nvuc, len, state, local[0], local[1], local[2], tg, NULL, size);
    uint8_t *b = st == NVG_S3_NO_SPACE && *size ? malloc(*size) : NULL;
    if (b) {
        st = graphics ? nvg_s3_blob_build_graphics_state(nvuc, len, state, b, size)
                      : nvg_s3_blob_build(nvuc, len, state, local[0], local[1], local[2], tg, b, size);
        if (!st) {
            /* diagnostics: NVG_S3_DUMP_ALL=<directory> (or =1 with NVG_S3_DUMP_REFUSED's directory) keeps every blob handed to the driver (all-<pid>-<n>.blob), to diff
             * its state words with a driver export (pb oracles; pb51 ray query) */
            const char *dir = getenv("NVG_S3_DUMP_ALL");
            if (dir && !strcmp(dir, "1")) dir = getenv("NVG_S3_DUMP_REFUSED");   /* =1 is the switch of the ok-* dump: same dir */
            if (dir && *dir) {
                static unsigned n; char path[1024];
                snprintf(path, sizeof path, "%s/all-%d-%u.blob", dir, (int)getpid(), n++);
                FILE *f = fopen(path, "wb");
                if (f) { fwrite(b, 1, *size, f); fclose(f); }
            }
            return b;
        }
        free(b);
    }
    uint32_t k = 0;
    dump_refused(nvuc, len);
    if (st == NVG_S3_UNSUPPORTED && nvg_s3_nvuc_unknown_kind(nvuc, len, &k)) {
        char what[512];
        nvg_s3_nvuc_describe(nvuc, len, what, sizeof what);
        refuse(c, VK_ERROR_INITIALIZATION_FAILED, "%s NVuc: section kind %u (0x%x) no driver export of that stage has shown (%s)",
               sname(nvuc, len), k, k, what);
    }
    else refuse(c, VK_ERROR_INITIALIZATION_FAILED, "%s NVuc: blob builder status %d", sname(nvuc, len), st);
    return NULL;
}

/* the fixed state of a graphics pipeline the driver refused, for the log: the donor shares it */
static const char *gfx_state(const VkGraphicsPipelineCreateInfo *gci, char *st, size_t n) {
    st[0] = 0;
    if (!gci) return st;
    const VkPipelineRenderingCreateInfo *ri = NULL;
    for (const VkBaseInStructure *x = gci->pNext; x; x = x->pNext)
        if (x->sType == VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO) ri = (const VkPipelineRenderingCreateInfo *)x;
    snprintf(st, n, "; flags 0x%x samples %d topology %d colors %u format %d depth %d stencil %d dynamic %u stageflags 0x%x/0x%x",
             gci->flags, gci->pMultisampleState ? (int)gci->pMultisampleState->rasterizationSamples : 0,
             gci->pInputAssemblyState ? (int)gci->pInputAssemblyState->topology : -1,
             ri ? ri->colorAttachmentCount : 0, ri && ri->colorAttachmentCount ? (int)ri->pColorAttachmentFormats[0] : 0,
             ri ? (int)ri->depthAttachmentFormat : 0, ri ? (int)ri->stencilAttachmentFormat : 0,
             gci->pDynamicState ? gci->pDynamicState->dynamicStateCount : 0,
             gci->pStages[0].flags, gci->stageCount > 1 ? gci->pStages[1].flags : 0);
    return st;
}

/* The keys of a donation with this create info: compute with cci, graphics with gci and the twin's SPIR-V. */
static VkResult donate(struct nvg_s3_ctx *c, const VkComputePipelineCreateInfo *cci, const VkGraphicsPipelineCreateInfo *gci,
                       const struct nvg_s3_twin_spec *twin, struct nvg_s3_kc_entry *e) {
    struct nvg_s3_keys k; VkResult vr = VK_SUCCESS; int st; memset(&k, 0, sizeof k);
    /* donors salted with the binaries' id (e->twin): keys of their own for every distinct binary (nvgm-c3, 13th K1:
     * kernels that shared one compute key all ran the binary of the first pipeline alive with it, and the one that
     * bound no buffer(1) read address 0: Xid 13) */
    uint64_t salt = 0;
    for (int i = 0; i < 8; i++) salt |= (uint64_t)e->twin.b[i] << (8 * i);
    if (cci) {
        VkComputePipelineCreateInfo t = *cci; t.stage.module = VK_NULL_HANDLE;
        st = nvg_s3_keys_donate_salted(c->dev, c->gdpa, &t, NULL, NULL, 0, salt, &k, &vr);
    } else {
        uint32_t spv[1024]; size_t words = nvg_s3_twin_spirv(twin, spv, 1024);
        if (!words || words > 1024) return refuse(c, VK_ERROR_INITIALIZATION_FAILED, "twin: SPIR-V of %zu words (0: a spec it cannot express)", words);
        size_t tn = 0; const uint32_t *ts = c->task_table && e->kind == NVG_S3_KC_TASK ? nvg_s3_donor_task_table(&tn) : NULL;
        st = ts ? nvg_s3_keys_donate_salted_task(c->dev, c->gdpa, gci, spv, words * 4, ts, tn, salt, &k, &vr)
                : nvg_s3_keys_donate_salted(c->dev, c->gdpa, NULL, gci, spv, words * 4, salt, &k, &vr);
    }
    c->st.donations++;
    char fixed[256];
    if (st) return refuse(c, keys_status(st, vr), "donation: nvg_s3_keys status %d, vk %d%s", st, (int)vr, gfx_state(gci, fixed, sizeof fixed));
    if (cci) memcpy(e->key[0], k.key[NVG_S3_KEY_COMPUTE], NVG_S3_KEY_SIZE);
    else if (e->kind == NVG_S3_KC_TASK) {
        memcpy(e->key[0], k.key[NVG_S3_KEY_TASK], NVG_S3_KEY_SIZE);
        memcpy(e->key[1], k.key[NVG_S3_KEY_MESH], NVG_S3_KEY_SIZE);
        memcpy(e->key[2], k.key[NVG_S3_KEY_FRAGMENT], NVG_S3_KEY_SIZE);
    } else {
        memcpy(e->key[0], k.key[e->kind == NVG_S3_KC_MESH ? NVG_S3_KEY_MESH : NVG_S3_KEY_VERTEX], NVG_S3_KEY_SIZE);
        memcpy(e->key[1], k.key[NVG_S3_KEY_FRAGMENT], NVG_S3_KEY_SIZE);
    }
    return VK_SUCCESS;
}

/* cached keys first; on a miss, or a refusal of cached keys, donate and retry once; file the keys only once a
 * pipeline took them */
static VkResult with_keys(struct nvg_s3_ctx *c, struct nvg_s3_kc_entry *want, const VkComputePipelineCreateInfo *cci,
                          const VkGraphicsPipelineCreateInfo *gci, const struct nvg_s3_twin_spec *twin, uint8_t **blobs,
                          const size_t *sizes, VkPipeline *out) {
    uint32_t n = cci ? 1 : gci->stageCount;
    struct nvg_s3_kc_entry *have = nvg_s3_kc_find(&c->kc, want->kind, &want->layout, &want->twin);
    if (have) {
        VkResult r = from_binaries(c, n, (const uint8_t (*)[NVG_S3_KEY_SIZE])have->key, blobs, sizes, cci, gci, out);
        if (r != VK_PIPELINE_COMPILE_REQUIRED) return r;
        c->st.refusals++;
        nvg_s3_kc_drop(&c->kc, want->kind, &want->layout, &want->twin);
    }
    VkResult r = donate(c, cci, gci, twin, want);
    /* K1 24H241 18:03: one donor pipeline answered VK_ERROR_UNKNOWN once and CoreAnimation lost its pipeline: once more */
    if (r == VK_ERROR_UNKNOWN) r = donate(c, cci, gci, twin, want);
    if (r) return r;
    /* keys another binary already holds would run that binary in place of this one (nvgm-c3): refused, never used */
    for (size_t i = 0; i < c->kc.n; i++) {
        const struct nvg_s3_kc_entry *o = &c->kc.e[i];
        /* the same binaries (twin id, salted by them) under another layout id: the driver would run the same binaries,
         * so the shared key is not another binary's (K1 15-dic, NVG_MESH=1: nvg_vis_sum refused against itself) */
        if (o->kind == want->kind && !memcmp(&o->twin, &want->twin, sizeof o->twin))
            continue;
        for (uint32_t a = 0; a < n; a++)
            for (uint32_t b = 0; b < 3; b++)
                if (!memcmp(want->key[a], o->key[b], NVG_S3_KEY_SIZE))
                    return refuse(c, VK_ERROR_INITIALIZATION_FAILED, "donation: the salted donor gave a key another binary "
                                  "already holds (stage %u): the driver would run that binary in its place", a);
    }
    r = from_binaries(c, n, (const uint8_t (*)[NVG_S3_KEY_SIZE])want->key, blobs, sizes, cci, gci, out);
    if (r) {
        char fixed[256];
        if (r == VK_PIPELINE_COMPILE_REQUIRED) dump_fresh_refused("fresh", n, (const uint8_t (*)[NVG_S3_KEY_SIZE])want->key, blobs, sizes, cci ? NULL : twin);
        refuse(c, r, "pipeline from the binaries with keys donated just now: vk %d%s%s", (int)r,
               r == VK_PIPELINE_COMPILE_REQUIRED ? " (the driver refused the fresh keys)" : "", gfx_state(gci, fixed, sizeof fixed));
    }
    if (r == VK_SUCCESS && getenv("NVG_S3_DUMP_ALL") && *getenv("NVG_S3_DUMP_ALL") == '1')   /* the accepted side, to compare */
        dump_fresh_refused("ok", n, (const uint8_t (*)[NVG_S3_KEY_SIZE])want->key, blobs, sizes, cci ? NULL : twin);
    if (r == VK_SUCCESS) {
        if (nvg_s3_kc_put(&c->kc, want) == NVG_S3_KC_OK && c->path) c->st.save_status = nvg_s3_kc_save(&c->kc, c->path);
    }
    return r;
}

static uint32_t rd32le(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static void wr32le(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
static VkResult compute_pipeline(struct nvg_s3_ctx *c, const VkComputePipelineCreateInfo *ci, const struct nvg_s3_id *layout,
                                 const uint8_t *nvuc, size_t nvuc_len, const uint32_t local[3], uint32_t threadgroup_bytes,
                                 const uint8_t *state, VkPipeline *out);
VkResult nvg_s3_compute_pipeline(struct nvg_s3_ctx *c, const VkComputePipelineCreateInfo *ci, const struct nvg_s3_id *layout,
                                 const uint8_t *nvuc, size_t nvuc_len, const uint32_t local[3], uint32_t threadgroup_bytes,
                                 VkPipeline *out) {
    return compute_pipeline(c, ci, layout, nvuc, nvuc_len, local, threadgroup_bytes, NULL, out);
}

VkResult nvg_s3_compute_pipeline_state(struct nvg_s3_ctx *c, const VkComputePipelineCreateInfo *ci, const struct nvg_s3_id *layout,
                                       const uint8_t *nvuc, size_t nvuc_len, const uint32_t local[3], const uint8_t *state,
                                       VkPipeline *out) {
    if (!state) return refuse(c, VK_ERROR_INITIALIZATION_FAILED, "compute: no state block");
    return compute_pipeline(c, ci, layout, nvuc, nvuc_len, local, 0, state, out);
}

static VkResult compute_pipeline(struct nvg_s3_ctx *c, const VkComputePipelineCreateInfo *ci, const struct nvg_s3_id *layout,
                                 const uint8_t *nvuc, size_t nvuc_len, const uint32_t local[3], uint32_t threadgroup_bytes,
                                 const uint8_t *state, VkPipeline *out) {
    if (ci->pNext || !layout || nvg_s3_nvuc_stage(nvuc, nvuc_len) != NVG_S3_STAGE_COMPUTE)
        return refuse(c, VK_ERROR_INITIALIZATION_FAILED, "compute: pNext, layout, or a %s NVuc", sname(nvuc, nvuc_len));
    /* section 60 (nvg_s3_blob.c kind_known, pb52): the launch word holds at least the shared memory the NVuc declares */
    uint8_t raised[NVG_S3_STATE_SIZE];
    const uint32_t shared = nvg_s3_nvuc_shared_bytes(nvuc, nvuc_len);
    if (shared > threadgroup_bytes) threadgroup_bytes = shared;
    if (shared && state && rd32le(state + NVG_S3_STATE_THREADGROUP) < shared) {
        memcpy(raised, state, sizeof raised);
        wr32le(raised + NVG_S3_STATE_THREADGROUP, shared); wr32le(raised + 0x54, 0x1000000); wr32le(raised + 0x58, 0x100);
        state = raised;
    }
    size_t n; uint8_t *blob = blob_of(c, nvuc, nvuc_len, 0, local, threadgroup_bytes, state, &n);
    if (!blob) return VK_ERROR_INITIALIZATION_FAILED;
    struct nvg_s3_kc_entry want; memset(&want, 0, sizeof want);
    want.kind = NVG_S3_KC_COMPUTE; want.layout = *layout; nvg_s3_binary_id(NULL, 1, (const uint8_t *const *)&blob, &n, &want.twin);
    VkResult r = with_keys(c, &want, ci, NULL, NULL, &blob, &n, out);
    free(blob);
    return r;
}

VkResult nvg_s3_graphics_pipeline(struct nvg_s3_ctx *c, const VkGraphicsPipelineCreateInfo *ci, const struct nvg_s3_id *layout,
                                  const uint8_t *vs_nvuc, size_t vs_len, const uint8_t *fs_nvuc, size_t fs_len,
                                  const struct nvg_s3_twin_spec *twin, VkPipeline *out) {
    return nvg_s3_graphics_pipeline_state(c, ci, layout, vs_nvuc, vs_len, fs_nvuc, fs_len, twin, NULL, NULL, out);
}

VkResult nvg_s3_graphics_pipeline_state(struct nvg_s3_ctx *c, const VkGraphicsPipelineCreateInfo *ci, const struct nvg_s3_id *layout,
                                        const uint8_t *vs_nvuc, size_t vs_len, const uint8_t *fs_nvuc, size_t fs_len,
                                        const struct nvg_s3_twin_spec *twin, const uint8_t *vs_state, const uint8_t *fs_state,
                                        VkPipeline *out) {
    if (!layout || !twin || ci->stageCount != 2)
        return refuse(c, VK_ERROR_INITIALIZATION_FAILED, "graphics: no layout, no twin, or a stage count other than 2");
    if (graphics_next(c, ci, "graphics")) return VK_ERROR_INITIALIZATION_FAILED;
    int mesh = ci->pStages[0].stage == VK_SHADER_STAGE_MESH_BIT_EXT;
    if ((ci->pStages[0].stage != VK_SHADER_STAGE_VERTEX_BIT && !mesh) || ci->pStages[1].stage != VK_SHADER_STAGE_FRAGMENT_BIT ||
        nvg_s3_nvuc_stage(vs_nvuc, vs_len) != (mesh ? NVG_S3_STAGE_MESH : NVG_S3_STAGE_VERTEX) ||
        nvg_s3_nvuc_stage(fs_nvuc, fs_len) != NVG_S3_STAGE_FRAGMENT)
        return refuse(c, VK_ERROR_INITIALIZATION_FAILED, "graphics: stages %s + %s for create-info stages 0x%x + 0x%x",
                      sname(vs_nvuc, vs_len), sname(fs_nvuc, fs_len), (unsigned)ci->pStages[0].stage, (unsigned)ci->pStages[1].stage);
    static const uint32_t none[3] = { 0, 0, 0 };
    size_t n[2]; uint8_t *blob[2] = { blob_of(c, vs_nvuc, vs_len, 1, none, 0, vs_state, &n[0]),
                         blob_of(c, fs_nvuc, fs_len, 1, none, 0, fs_state, &n[1]) };
    VkResult r = VK_ERROR_INITIALIZATION_FAILED;
    if (blob[0] && blob[1]) {
        struct nvg_s3_kc_entry want; memset(&want, 0, sizeof want);
        want.kind = mesh ? NVG_S3_KC_MESH : NVG_S3_KC_GRAPHICS; want.layout = *layout; nvg_s3_twin_id(twin, &want.twin);
        nvg_s3_binary_id(&want.twin, 2, (const uint8_t *const *)blob, n, &want.twin);
        attachments_id(ci, &want.twin);
        r = with_keys(c, &want, NULL, ci, twin, blob, n, out);
    }
    free(blob[0]); free(blob[1]);
    return r;
}

VkResult nvg_s3_task_pipeline(struct nvg_s3_ctx *c, const VkGraphicsPipelineCreateInfo *ci, const struct nvg_s3_id *layout,
                              const uint8_t *ts_nvuc, size_t ts_len, const uint8_t *ms_nvuc, size_t ms_len,
                              const uint8_t *fs_nvuc, size_t fs_len, const struct nvg_s3_twin_spec *twin, VkPipeline *out) {
    return nvg_s3_task_pipeline_state(c, ci, layout, ts_nvuc, ts_len, ms_nvuc, ms_len, fs_nvuc, fs_len, twin, NULL, NULL, NULL, out);
}

VkResult nvg_s3_task_pipeline_state(struct nvg_s3_ctx *c, const VkGraphicsPipelineCreateInfo *ci, const struct nvg_s3_id *layout,
                                    const uint8_t *ts_nvuc, size_t ts_len, const uint8_t *ms_nvuc, size_t ms_len,
                                    const uint8_t *fs_nvuc, size_t fs_len, const struct nvg_s3_twin_spec *twin,
                                    const uint8_t *ts_state, const uint8_t *ms_state, const uint8_t *fs_state, VkPipeline *out) {
    if (graphics_next(c, ci, "task")) return VK_ERROR_INITIALIZATION_FAILED;
    if (!layout || !twin || ci->stageCount != 3 || ci->pStages[0].stage != VK_SHADER_STAGE_TASK_BIT_EXT ||
        ci->pStages[1].stage != VK_SHADER_STAGE_MESH_BIT_EXT || ci->pStages[2].stage != VK_SHADER_STAGE_FRAGMENT_BIT ||
        nvg_s3_nvuc_stage(ts_nvuc, ts_len) != NVG_S3_STAGE_TASK || nvg_s3_nvuc_stage(ms_nvuc, ms_len) != NVG_S3_STAGE_MESH ||
        nvg_s3_nvuc_stage(fs_nvuc, fs_len) != NVG_S3_STAGE_FRAGMENT)
        return refuse(c, VK_ERROR_INITIALIZATION_FAILED, "task: no layout, no twin, or stages other than task, mesh, fragment");
    static const uint32_t none[3] = { 0, 0, 0 };
    size_t n[3];
    uint8_t *blob[3] = { blob_of(c, ts_nvuc, ts_len, 1, none, 0, ts_state, &n[0]), blob_of(c, ms_nvuc, ms_len, 1, none, 0, ms_state, &n[1]),
                         blob_of(c, fs_nvuc, fs_len, 1, none, 0, fs_state, &n[2]) };
    VkResult r = VK_ERROR_INITIALIZATION_FAILED;
    if (blob[0] && blob[1] && blob[2]) {
        struct nvg_s3_kc_entry want; memset(&want, 0, sizeof want);
        want.kind = NVG_S3_KC_TASK; want.layout = *layout; nvg_s3_twin_id(twin, &want.twin);
        nvg_s3_binary_id(&want.twin, 3, (const uint8_t *const *)blob, n, &want.twin);
        attachments_id(ci, &want.twin);
        if (c->task_table) want.twin.b[15] ^= 0x5a;   /* keys of the table-reading task donor: never a trivial donor's filed before */
        r = with_keys(c, &want, NULL, ci, twin, blob, n, out);
    }
    free(blob[0]); free(blob[1]); free(blob[2]);
    return r;
}

/* A tessellated pipeline: vertex, control, evaluation and fragment stages in that order, patch list with its tessellation
 * state. The evaluation (air2nvvm's post-tessellation vertex function, stage word 7) and fragment NVuc are the shaders; the
 * vertex and control stages are made by the driver's compiler from nvg_s3_tess's SPIR-V of spec, in a donation that also
 * gives the keys the NVuc go under (pb52: the keys follow what each stage reads of the one before, so the donation's
 * evaluation twin reads spec's attributes as spec says the evaluation reads them, and the fragment twin what the real
 * fragment reads). The donation is made for every pipeline (salted with the binaries' id, so no two pipelines share a key); nothing
 * of it is cached across processes. tes_state and fs_state: the stages' state blocks (nvg_s3_state_tess_eval, NULL: its
 * defaults for the spec). */
VkResult nvg_s3_tess_pipeline(struct nvg_s3_ctx *c, const VkGraphicsPipelineCreateInfo *ci, const struct nvg_s3_id *layout,
                              const struct nvg_s3_tess_spec *spec, const uint8_t *tes_nvuc, size_t tes_len, const uint8_t *fs_nvuc,
                              size_t fs_len, const struct nvg_s3_twin_spec *twin, const uint8_t *tes_state, const uint8_t *fs_state,
                              VkPipeline *out) {
    if (!layout || !spec || !twin || ci->stageCount != 4 || !ci->pTessellationState)
        return refuse(c, VK_ERROR_INITIALIZATION_FAILED, "tessellation: no layout, spec or twin, a stage count other than 4, or no tessellation state");
    if (graphics_next(c, ci, "tessellation")) return VK_ERROR_INITIALIZATION_FAILED;
    if (ci->pStages[0].stage != VK_SHADER_STAGE_VERTEX_BIT || ci->pStages[1].stage != VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT ||
        ci->pStages[2].stage != VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT || ci->pStages[3].stage != VK_SHADER_STAGE_FRAGMENT_BIT ||
        nvg_s3_nvuc_stage(tes_nvuc, tes_len) != NVG_S3_STAGE_TESS_EVAL || nvg_s3_nvuc_stage(fs_nvuc, fs_len) != NVG_S3_STAGE_FRAGMENT)
        return refuse(c, VK_ERROR_INITIALIZATION_FAILED, "tessellation: stages %s + %s for a vertex, control, evaluation and fragment create info",
                      sname(tes_nvuc, tes_len), sname(fs_nvuc, fs_len));
    uint8_t st[NVG_S3_STATE_SIZE];
    if (!tes_state) {
        struct nvg_s3_tess t = { spec->domain == 2 ? NVG_S3_TESS_QUADS : NVG_S3_TESS_TRIANGLES, spec->spacing, spec->ccw, spec->point_mode };
        if (nvg_s3_state_tess_eval(st, &t, 0)) return refuse(c, VK_ERROR_INITIALIZATION_FAILED, "tessellation: state out of range");
        tes_state = st;
    }
    static const uint32_t none[3] = { 0, 0, 0 };
    size_t n[4]; uint8_t *blob[4] = { NULL, NULL, NULL, NULL };
    uint32_t *spv[4] = { NULL, NULL, NULL, NULL }; size_t words[4] = { 0, 0, 0, 0 };
    struct nvg_s3_tess_donation don; memset(&don, 0, sizeof don);
    VkResult r = VK_ERROR_INITIALIZATION_FAILED;
    blob[2] = blob_of(c, tes_nvuc, tes_len, 1, none, 0, tes_state, &n[2]);
    blob[3] = blob_of(c, fs_nvuc, fs_len, 1, none, 0, fs_state, &n[3]);
    if (blob[2] && blob[3]) {
        struct nvg_s3_id id;
        nvg_s3_twin_id(twin, &id);
        const uint8_t *bl[2] = { blob[2], blob[3] }; size_t bn[2] = { n[2], n[3] };
        nvg_s3_binary_id(&id, 2, bl, bn, &id);
        attachments_id(ci, &id);
        uint64_t salt = 0;
        for (int i = 0; i < 8; i++) salt |= (uint64_t)id.b[i] << (8 * i);
        size_t cap[4] = { 4096, 4096, 16384, 1024 };
        for (int i = 0; i < 4; i++) if (!(spv[i] = malloc(cap[i] * 4))) { r = VK_ERROR_OUT_OF_HOST_MEMORY; goto done; }
        words[0] = nvg_s3_tess_vs_spirv(spec, spv[0], cap[0]);
        words[1] = nvg_s3_tess_tcs_spirv(spec, spv[1], cap[1]);
        words[2] = nvg_s3_tess_twin_spirv(spec, twin, spv[2], cap[2]);
        words[3] = nvg_s3_twin_spirv(twin, spv[3], cap[3]);
        for (int i = 0; i < 4; i++)
            if (!words[i] || words[i] > cap[i]) {
                r = refuse(c, VK_ERROR_INITIALIZATION_FAILED, "tessellation: SPIR-V of stage %d: %zu words (0: a spec it cannot express)", i, words[i]);
                goto done;
            }
        const uint32_t *sp[4] = { spv[0], spv[1], spv[2], spv[3] };
        VkResult vr = VK_SUCCESS;
        int ks = nvg_s3_keys_donate_tess(c->dev, c->gdpa, ci, sp, words, salt, &don, &vr);
        c->st.donations++;
        if (ks) {
            r = refuse(c, keys_status(ks, vr), "tessellation donation: nvg_s3_keys status %d, vk %d", ks, (int)vr);
            goto done;
        }
        /* the vertex and control binaries as the driver made them, then our evaluation and fragment under their keys */
        uint8_t keys[4][NVG_S3_KEY_SIZE];
        for (int i = 0; i < 4; i++) memcpy(keys[i], don.key[i], NVG_S3_KEY_SIZE);
        uint8_t *bins[4] = { don.data[0], don.data[1], blob[2], blob[3] };
        size_t sizes[4] = { don.size[0], don.size[1], n[2], n[3] };
        r = from_binaries(c, 4, (const uint8_t (*)[NVG_S3_KEY_SIZE])keys, bins, sizes, NULL, ci, out);
        if (r) {
            char fixed[256];
            refuse(c, r, "tessellation pipeline from the binaries with keys donated just now: vk %d%s%s", (int)r,
                   r == VK_PIPELINE_COMPILE_REQUIRED ? " (the driver refused the fresh keys)" : "", gfx_state(ci, fixed, sizeof fixed));
        }
    }
done:
    nvg_s3_tess_donation_free(&don);
    for (int i = 0; i < 4; i++) { free(spv[i]); free(blob[i]); }
    return r;
}
