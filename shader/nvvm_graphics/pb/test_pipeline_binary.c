/* Group A, S3 probe: does NVIDIA's proprietary ICD (libnvg_vulkan.dylib, in process) export and re-accept
 * pipeline and shader binaries through the public API, and what is inside them? Read-only use of the API: nothing
 * here writes the vendor image, and every binary given back to the driver is one this same driver exported, unless
 * NVG_PB_IN names a file (phase P5), which is how a later round will hand it a binary carrying air2nvvm's own code.
 *
 *   P0  properties: pipelineCacheUUID, VkPhysicalDevicePipelineBinaryPropertiesKHR, shaderBinaryUUID/version
 *   P1  compute pipeline from SPIR-V (pb.comp: d[g] = g*mul + add, push constants), CAPTURE_DATA; dispatch, check
 *       every word; vkGetPipelineKeyKHR (global and of this pipeline); vkCreatePipelineBinariesKHR from the pipeline;
 *       vkGetPipelineBinaryDataKHR -> pb-<i>.key / pb-<i>.bin in the current directory
 *   P2  the binaries re-created from those files (VkPipelineBinaryKeysAndDataKHR), a pipeline from them
 *       (VkPipelineBinaryInfoKHR) with the SPIR-V stage still given; dispatch with other push values, check
 *   P3  (NVG_PB_NOSPIRV=1) the same, the stage's module VK_NULL_HANDLE: the spec ignores the stage when binaries are
 *       given; if the driver agrees, no SPIR-V reaches it at all
 *   P4  VK_EXT_shader_object: vkCreateShadersEXT from SPIR-V, vkGetShaderBinaryDataEXT -> so-0.bin, a shader re-created
 *       from that binary (VK_SHADER_CODE_TYPE_BINARY_EXT), bound with vkCmdBindShadersEXT; dispatch, check
 *   P6  (not with NVG_PB_IN) tex.comp: storage texel buffers at bindings 0, 2 and 5 and a 64x64 r32ui storage image at
 *       binding 3 of a sparse set, from SPIR-V; dispatch, check all four outputs. Under the hook's capture with
 *       NVG_AIR2NVVM_LOWERDUMP=1 this is the second pipeline layout for derive_resolved.py: binding parity and the bank
 *       slot of an inline texture word disagree here, which MetalTest's layout cannot show (the open w28)
 *   P7  (not with NVG_PB_IN / NVG_PB_INJ_IN) inj.comp: air2nvvm's resource ABI (storage buffers at bindings 0 and 1,
 *       the 12-word dispatch region in push constants, zero base), d[g] = g*q[0] + q[1] with q = {3, 1}, from SPIR-V
 *       with CAPTURE_DATA; dispatch, check against g*3 + 1 + NVG_PB_INJ_BIAS; export inj-0.{key,bin}. Under the hook
 *       with a map that substitutes payload/inj.glvc (air2nvvm's GLVC of payload/inj.ll, which adds 100000), the
 *       pipeline runs air2nvvm's code and the exported binary carries it
 *   P8  (NVG_PB_INJ_IN=<prefix>, alone after P0) a pipeline from that inj binary with no SPIR-V module; dispatch,
 *       check against g*3 + 1 + NVG_PB_INJ_BIAS: air2nvvm's NVuc through the public API, no compiler, no hook
 *   P9  (NVG_PB_P9=1, alone after P0) P7 for s1-s4.comp (threadgroup memory of 256 B and 16 KiB with a barrier, a
 *       subgroup broadcast, local size 8x4x2): from SPIR-V with CAPTURE_DATA, dispatch, check, export <name>-0.{key,bin}:
 *       the driver's state block for kernels pb2-pb7 never had (pb8), which nvg_s3_state_compute must reproduce
 *   P11 (NVG_PB_GFX=1, alone after P0; 2: P12 alone, from an earlier process's files) graphics: g.vert/g.frag into a 64x64 R32_UINT target, from SPIR-V with
 *       CAPTURE_DATA, drawn and checked, exported as gfx-<i>.{key,bin}; P12 the same pipeline from those files, no modules
 *   P13 (NVG_PB_DONOR=1, before the other branches; pb19) nvg_s3_keys_donate: the driver's own keys for trivial compute,
 *       vertex and fragment shaders, written as donor.keys; 2: donor.keys of an earlier process, checked against the
 *       global key. P8 and P12 then give each binary the donor key of its slot instead of its file's key; 3 (pb20): as
 *       1, then P8/P12 donate again with their own pipeline's create info (nvg_s3_keys_donate_like) before loading
 *   P14 (NVG_PB_GFX=4, NVG_PB_GKEY=<v>,<f>; pb21) the keys of P11's create info with other vertex/fragment shaders,
 *       then P12 with them (NVG_PB_DONOR_SLOTS=<mask>: only those slots take the new key)
 *   P5  (NVG_PB_IN=<prefix>, reading <prefix>.key and <prefix>.bin) a pipeline from that binary alone (stage module
 *       VK_NULL_HANDLE when NVG_PB_NOSPIRV=1); dispatch mul 3, add 1, expecting g*3 + 1 + NVG_PB_BIAS
 *
 * Timings of every create are printed: a pipeline from a binary should not compile. Under NVG_LINK_INTERPOSE with
 * the air2nvvm hook in capture mode, the hook's log says whether P2..P5 lowered any SPIR-V (it must not).
 * Any failed submission or fence exits 3 at once, without freeing objects the GPU may still use. */
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "pb_spv.h"
#include "nvg_s3_keys.h"
#include "nvg_s3_donor_spv.h"
#include "nvg_s3_twin.h"
#include "nvg_s3_pipeline.h"
#include "nvg_s3_compile.h"
#include "nvg_s3_blob.h"
#ifdef NVG_PB_SHADER
#include "nvg_shader.h"   /* P18 (pb39): built with -DNVG_PB_SHADER, libair2nvvm and LLVM (build_macos.sh with NVG_PB_SHADER=1) */
#endif

#ifndef VK_KHR_pipeline_binary
#error "these Vulkan headers have no VK_KHR_pipeline_binary (set NVG_VULKAN_INCLUDE to newer headers)"
#endif

typedef PFN_vkVoidFunction (*PFN_icd_gipa)(VkInstance, const char *);
#define N 4096u
#define FAIL(...) do { printf("PB FAIL " __VA_ARGS__); printf("\n"); fflush(stdout); return 2; } while (0)
#define UNCERTAIN(...) do { printf("PB UNCERTAIN " __VA_ARGS__); printf("\n"); fflush(stdout); _exit(3); } while (0)

static double now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }
static void hex(const char *label, const uint8_t *p, size_t n) {
    printf("%s=", label); for (size_t i = 0; i < n; i++) printf("%02x", p[i]); printf("\n");
}
/* P13 (NVG_PB_DONOR): keys donated by the driver for trivial shaders (nvg_s3_keys.c). When set, P8 and P12 hand the
 * driver each binary with the donor key of that binary's slot instead of the key in its file */
static int save(const char *path, const void *p, size_t n);
/* NVG_PB_TWIN = "frag_coord,point_coord,builtins;loc:size:read:type:interp:aux,..." (pb25: payload/blobs/a3.twin, from
 * an air2nvvm reflection's fragment_twin) as a twin spec with a u32 output */
static int parse_twin(const char *q, struct nvg_s3_twin_spec *tj) {
    memset(tj, 0, sizeof *tj); tj->out_type = NVG_S3_TWIN_U32; tj->out_size = 1;
    unsigned fc, pc, bi; int used = 0;
    if (!q || sscanf(q, "%u,%u,%u%n", &fc, &pc, &bi, &used) != 3) return 1;
    tj->frag_coord = (uint8_t)fc; tj->point_coord = (uint8_t)pc; tj->builtins = bi; q += used;
    if (*q == ';') q++;
    while (*q && tj->n_inputs < NVG_S3_TWIN_MAX_INPUTS) {
        unsigned a[6]; int u = 0;
        if (sscanf(q, "%u:%u:%u:%u:%u:%u%n", &a[0], &a[1], &a[2], &a[3], &a[4], &a[5], &u) != 6) return 1;
        tj->in[tj->n_inputs++] = (struct nvg_s3_twin_input){ (uint8_t)a[0], (uint8_t)a[1], (uint8_t)a[2], (uint8_t)a[3], (uint8_t)a[4], (uint8_t)a[5] };
        q += u; if (*q == ',') q++;
    }
    return 0;
}
/* P15 (pb26, NVG_PB_API=1): nvg_s3_pipeline, what NVGMetal calls. The NVuc (and, for compute, the local size and
 * threadgroup bytes of its state block) are taken back out of a blob file of ours (raw blocks) */
static struct nvg_s3_ctx *api_ctx;
static VkPhysicalDeviceProperties api_props;
/* pb27: NVG_PB_KCACHE=<file> is the persistent key cache (nvg_s3_keycache), shared by the processes of a round */
static struct nvg_s3_ctx *api_create(VkDevice dev, PFN_vkGetDeviceProcAddr gdpa) {
    if (api_ctx) return api_ctx;
    const char *kc = getenv("NVG_PB_KCACHE");
    api_ctx = nvg_s3_ctx_create(dev, gdpa, &api_props, kc && *kc ? kc : NULL);
    if (api_ctx) {
        struct nvg_s3_stats st; nvg_s3_ctx_stats(api_ctx, &st);
        printf("P15 context cache=%s load_status=%d loaded=%u\n", kc && *kc ? kc : "none", st.load_status, st.loaded);
    }
    return api_ctx;
}
static void api_report(const char *what, int idx, VkResult r, double ms) {
    struct nvg_s3_stats st; nvg_s3_ctx_stats(api_ctx, &st);
    printf("P15 %s %d rc=%d in %.3f ms, donations %u refusals %u loaded %u save_status %d%s%s\n", what, idx, r, ms, st.donations,
           st.refusals, st.loaded, st.save_status, r && st.why ? ": " : "", r && st.why ? st.why : "");
}
/* pb33 (NVG_PB_GLVC_IN=<prefix>): NVIDIA's compiler called in this process (nvg_s3_compile) through the ICD facade's
 * vendor-symbol export, the GLVC <prefix>-<i>.glvc compiled here instead of read as NVuc from the blob */
static void *g_icd;
static void *load(const char *path, size_t *n);
static struct nvg_s3_compiler *inproc_cc(void) {
    static struct nvg_s3_compiler *cc; static int tried;
    if (!tried) {
        tried = 1;
        void *(*vs)(const char *, const char *) = (void *(*)(const char *, const char *))dlsym(g_icd, "nvg_backend_vendor_symbol_v1");
        nvg_s3_lookup_fn lk = vs ? (nvg_s3_lookup_fn)vs("libnvidia-glvkspirv.so.620.70.06", "__nvvm_p9Q27wN5qg") : NULL;
        nvg_s3_getif_fn gi = vs ? (nvg_s3_getif_fn)vs("libnvidia-gpucomp.so.620.70.06", "nvGetCompilerInterface") : NULL;
        double t0 = now_ms();
        cc = nvg_s3_compiler_create(lk, gi);
        printf("P15 inproc compiler export=%s lookup=%s getif=%s create=%s in %.3f ms\n", vs ? "yes" : "no", lk ? "yes" : "no",
               gi ? "yes" : "no", cc ? "ok" : "refused", now_ms() - t0);
    }
    return cc;
}
static uint8_t *inproc_nvuc(const char *glvc_path, const uint8_t *cloud, size_t cloud_n, size_t *n) {
    struct nvg_s3_compiler *cc = inproc_cc();
    if (!cc) return NULL;
    size_t gn = 0; uint8_t *g = load(glvc_path, &gn), *u = NULL;
    if (!g) { printf("P15 inproc read %s failed\n", glvc_path); return NULL; }
    double t0 = now_ms();
    int rc = nvg_s3_compile(cc, g, gn, &u, n);
    printf("P15 inproc compile %s rc=%d %zu bytes in %.3f ms, %s the cloud's NVuc\n", glvc_path, rc, rc ? 0 : *n, now_ms() - t0,
           !rc && *n == cloud_n && !memcmp(u, cloud, cloud_n) ? "same as" : "NOT the same as");
    free(g);
    return rc ? NULL : u;
}
static const uint8_t *api_nvuc(const uint8_t *blob, size_t n, uint8_t *scratch, size_t cap, size_t *uc_len, uint32_t local[3], uint32_t *tg) {
    size_t in_n = 0; const uint8_t *in = nvg_s3_blob_inner(blob, n, scratch, cap, &in_n);
    if (!in || in_n < 8 + 0x20 || memcmp(in, "NVDANVVM", 8)) return NULL;
    const uint8_t *uc = in + 8; uint32_t total; memcpy(&total, uc + 0x18, 4);
    if (8 + (size_t)total + NVG_S3_STATE_SIZE > in_n) return NULL;
    *uc_len = total;
    const uint8_t *st = uc + total;
    if (local) for (int i = 0; i < 3; i++) memcpy(&local[i], st + NVG_S3_STATE_LOCAL + 4 * i, 4);
    if (tg) memcpy(tg, st + NVG_S3_STATE_THREADGROUP, 4);
    return uc;
}
static struct nvg_s3_keys donor_keys; static int have_donor, donor_mode;
static unsigned donor_slots = ~0u;   /* NVG_PB_DONOR_SLOTS (pb21): bit n set = a binary of slot n gets the donor key */
/* NVG_PB_DONOR=3 (pb20): before P8/P12 load a binary, donate the key of that pipeline's own create info (its layout
 * and state, the donor shaders as stages: nvg_s3_keys_donate_like) and write donor.keys again */
static int donate_like(VkDevice dev, PFN_vkGetDeviceProcAddr gdpa, const char *ph, const VkComputePipelineCreateInfo *c,
                       const VkGraphicsPipelineCreateInfo *g) {
    if (donor_mode != 3) return 0;
    VkResult vr = VK_SUCCESS; double t0 = now_ms();
    int st = nvg_s3_keys_donate_like(dev, gdpa, c, g, &donor_keys, &vr);
    printf("%s donate_like rc=%d vk=%d in %.3f ms\n", ph, st, vr, now_ms() - t0);
    if (st) return 1;
    for (int i = 0; i < NVG_S3_KEY_COUNT; i++) { char l[32]; snprintf(l, sizeof l, "%s like key %d", ph, i); hex(l, donor_keys.key[i], NVG_S3_KEY_SIZE); }
    uint8_t file[128]; size_t fn = nvg_s3_keys_serialize(&donor_keys, file, sizeof file);
    return fn > sizeof file || save("donor.keys", file, fn) ? 1 : 0;
}
static void donor_key(const char *ph, void *kb, size_t kn) {
    if (!have_donor || kn != NVG_S3_KEY_SIZE) return;
    const uint8_t *b = kb; uint32_t slot = (uint32_t)b[16] | (uint32_t)b[17] << 8 | (uint32_t)b[18] << 16 | (uint32_t)b[19] << 24;
    if (slot < 32 && !((donor_slots >> slot) & 1)) { printf("%s slot %u: file key kept (NVG_PB_DONOR_SLOTS)\n", ph, slot); return; }
    for (int i = 0; i < NVG_S3_KEY_COUNT; i++)
        if (nvg_s3_keys_has(&donor_keys, i) && !memcmp(donor_keys.key[i] + 16, b + 16, 4)) {
            memcpy(kb, donor_keys.key[i], NVG_S3_KEY_SIZE);
            printf("%s slot %u: donor key ", ph, slot); hex("key", donor_keys.key[i], NVG_S3_KEY_SIZE);
            return;
        }
    printf("%s slot %u: no donor key, file key kept\n", ph, slot);
}
static int save(const char *path, const void *p, size_t n) {
    FILE *f = fopen(path, "wb"); if (!f) return -1;
    size_t w = fwrite(p, 1, n, f); return fclose(f) || w != n ? -1 : 0;
}
static void *load(const char *path, size_t *n) {
    FILE *f = fopen(path, "rb"); if (!f) return NULL;
    fseek(f, 0, SEEK_END); long l = ftell(f); fseek(f, 0, SEEK_SET);
    void *p = l > 0 ? malloc((size_t)l) : NULL;
    if (!p || fread(p, 1, (size_t)l, f) != (size_t)l) { free(p); fclose(f); return NULL; }
    fclose(f); *n = (size_t)l; return p;
}
/* where a few known byte strings sit in a blob: the SPIR-V magic, our SPIR-V itself, ELF, and short ASCII runs */
static void scan(const char *label, const uint8_t *p, size_t n) {
    static const uint8_t spv_magic[4] = { 0x03, 0x02, 0x23, 0x07 }, elf[4] = { 0x7f, 'E', 'L', 'F' };
    printf("%s bytes=%zu", label, n);
    for (size_t i = 0; i + 4 <= n; i++) {
        if (!memcmp(p + i, spv_magic, 4)) printf(" spirv_magic@0x%zx", i);
        if (!memcmp(p + i, elf, 4)) printf(" elf@0x%zx", i);
        if (i + sizeof pb_spv <= n && !memcmp(p + i, pb_spv, sizeof pb_spv)) printf(" our_spirv@0x%zx", i);
    }
    printf("\n%s ascii:", label);
    int shown = 0;
    for (size_t i = 0; i < n && shown < 24;) {
        size_t j = i; while (j < n && p[j] >= 0x20 && p[j] < 0x7f) j++;
        if (j - i >= 6) { printf(" @0x%zx'%.*s'", i, (int)(j - i > 40 ? 40 : j - i), (const char *)p + i); shown++; }
        i = j + 1;
    }
    printf("\n");
    hex(label, p, n < 64 ? n : 64);
}

struct ctx {
    VkDevice dev; VkQueue q; VkCommandPool pool; VkBuffer buf; VkDeviceMemory mem; uint32_t *ptr;
    VkDescriptorSetLayout dsl; VkPipelineLayout pl; VkDescriptorSet set;
    PFN_vkAllocateCommandBuffers AllocateCommandBuffers; PFN_vkBeginCommandBuffer BeginCommandBuffer;
    PFN_vkEndCommandBuffer EndCommandBuffer; PFN_vkCmdBindPipeline CmdBindPipeline;
    PFN_vkCmdBindDescriptorSets CmdBindDescriptorSets; PFN_vkCmdPushConstants CmdPushConstants;
    PFN_vkCmdDispatch CmdDispatch; PFN_vkCmdPipelineBarrier CmdPipelineBarrier; PFN_vkCreateFence CreateFence;
    PFN_vkQueueSubmit QueueSubmit; PFN_vkWaitForFences WaitForFences; PFN_vkDestroyFence DestroyFence;
    PFN_vkFreeCommandBuffers FreeCommandBuffers; PFN_vkCmdBindShadersEXT CmdBindShadersEXT;
};

/* one dispatch of N invocations with the pipeline or the compute shader object, then every word checked */
static int run(struct ctx *c, const char *phase, VkPipeline pipe, VkShaderEXT sh, uint32_t mul, uint32_t add, uint32_t bias) {
    memset(c->ptr, 0x5a, N * 4);
    VkCommandBufferAllocateInfo cai = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, NULL, c->pool, 0, 1 };
    VkCommandBuffer cmd; if (c->AllocateCommandBuffers(c->dev, &cai, &cmd)) FAIL("%s command buffer", phase);
    VkCommandBufferBeginInfo cbi = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, NULL, 1, NULL };
    c->BeginCommandBuffer(cmd, &cbi);
    if (pipe) c->CmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pipe);
    else { VkShaderStageFlagBits st = VK_SHADER_STAGE_COMPUTE_BIT; c->CmdBindShadersEXT(cmd, 1, &st, &sh); }
    c->CmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, c->pl, 0, 1, &c->set, 0, NULL);
    uint32_t pc[2] = { mul, add };
    c->CmdPushConstants(cmd, c->pl, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof pc, pc);
    c->CmdDispatch(cmd, N / 64, 1, 1);
    VkMemoryBarrier mb = { VK_STRUCTURE_TYPE_MEMORY_BARRIER, NULL, VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_HOST_READ_BIT };
    c->CmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &mb, 0, NULL, 0, NULL);
    c->EndCommandBuffer(cmd);
    VkFenceCreateInfo fci = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
    VkFence fence; if (c->CreateFence(c->dev, &fci, NULL, &fence)) FAIL("%s fence", phase);
    VkSubmitInfo si = { VK_STRUCTURE_TYPE_SUBMIT_INFO, NULL, 0, NULL, NULL, 1, &cmd, 0, NULL };
    VkResult r;
    if ((r = c->QueueSubmit(c->q, 1, &si, fence))) UNCERTAIN("%s submit %d", phase, r);
    if ((r = c->WaitForFences(c->dev, 1, &fence, VK_TRUE, 5000000000ull))) UNCERTAIN("%s fence %d", phase, r);
    c->DestroyFence(c->dev, fence, NULL); c->FreeCommandBuffers(c->dev, c->pool, 1, &cmd);
    uint32_t ok = 0, first_bad = UINT32_MAX;
    for (uint32_t i = 0; i < N; i++) { if (c->ptr[i] == i * mul + add + bias) ok++; else if (first_bad == UINT32_MAX) first_bad = i; }
    printf("%s dispatch mul=%u add=%u%s: %u/%u words", phase, mul, add, bias ? " (+bias)" : "", ok, N);
    if (first_bad != UINT32_MAX) printf(" (first wrong word %u = 0x%08x)", first_bad, c->ptr[first_bad]);
    printf("\n"); fflush(stdout);
    return ok == N ? 0 : 1;
}

/* P6: tex.comp through its own sparse layout; outputs land in four 16 KiB regions of one host buffer */
static int p6(struct ctx *c, PFN_vkGetDeviceProcAddr gdpa, const VkPhysicalDeviceMemoryProperties *mp) {
    VkDevice dev = c->dev; VkResult r;
#define E(n) PFN_vk##n n = (PFN_vk##n)gdpa(dev, "vk" #n); if (!n) FAIL("missing vk" #n);
    E(CreateBuffer) E(GetBufferMemoryRequirements) E(AllocateMemory) E(BindBufferMemory) E(MapMemory) E(CreateBufferView)
    E(CreateImage) E(GetImageMemoryRequirements) E(BindImageMemory) E(CreateImageView) E(CreateDescriptorSetLayout)
    E(CreatePipelineLayout) E(CreateDescriptorPool) E(AllocateDescriptorSets) E(UpdateDescriptorSets) E(CreateShaderModule)
    E(CreateComputePipelines) E(CmdCopyImageToBuffer) E(DestroyPipeline)
    const VkDeviceSize region = N * 4;
    VkBufferCreateInfo bi = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, NULL, 0, 4 * region,
        VK_BUFFER_USAGE_STORAGE_TEXEL_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, 0, 0, NULL };
    VkBuffer buf; if (CreateBuffer(dev, &bi, NULL, &buf)) FAIL("P6 buffer");
    VkMemoryRequirements req; GetBufferMemoryRequirements(dev, buf, &req);
    uint32_t mt = UINT32_MAX;
    for (uint32_t i = 0; i < mp->memoryTypeCount; i++)
        if ((req.memoryTypeBits & (1u << i)) && (mp->memoryTypes[i].propertyFlags & 6) == 6) { mt = i; break; }
    VkMemoryAllocateInfo mai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, NULL, req.size, mt };
    VkDeviceMemory mem; uint32_t *ptr;
    if (mt == UINT32_MAX || AllocateMemory(dev, &mai, NULL, &mem) || BindBufferMemory(dev, buf, mem, 0) ||
        MapMemory(dev, mem, 0, 4 * region, 0, (void **)&ptr)) FAIL("P6 buffer memory");
    memset(ptr, 0x5a, 4 * region);
    VkBufferView views[3];
    for (int k = 0; k < 3; k++) {
        VkBufferViewCreateInfo vci = { VK_STRUCTURE_TYPE_BUFFER_VIEW_CREATE_INFO, NULL, 0, buf, VK_FORMAT_R32_UINT, k * region, region };
        if ((r = CreateBufferView(dev, &vci, NULL, &views[k]))) FAIL("P6 buffer view %d: %d", k, r);
    }
    VkImageCreateInfo ii = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, NULL, 0, VK_IMAGE_TYPE_2D, VK_FORMAT_R32_UINT, { 64, N / 64, 1 }, 1, 1,
        VK_SAMPLE_COUNT_1_BIT, VK_IMAGE_TILING_OPTIMAL, VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, 0, 0, NULL,
        VK_IMAGE_LAYOUT_UNDEFINED };
    VkImage img; if (CreateImage(dev, &ii, NULL, &img)) FAIL("P6 image");
    VkMemoryRequirements ireq; GetImageMemoryRequirements(dev, img, &ireq);
    uint32_t it = UINT32_MAX;
    for (uint32_t i = 0; i < mp->memoryTypeCount; i++)
        if ((ireq.memoryTypeBits & (1u << i)) && (mp->memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)) { it = i; break; }
    VkMemoryAllocateInfo iai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, NULL, ireq.size, it };
    VkDeviceMemory imem;
    if (it == UINT32_MAX || AllocateMemory(dev, &iai, NULL, &imem) || BindImageMemory(dev, img, imem, 0)) FAIL("P6 image memory");
    VkImageViewCreateInfo ivci = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, NULL, 0, img, VK_IMAGE_VIEW_TYPE_2D, VK_FORMAT_R32_UINT,
        { 0 }, { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
    VkImageView iv; if (CreateImageView(dev, &ivci, NULL, &iv)) FAIL("P6 image view");
    VkDescriptorSetLayoutBinding b[4] = {
        { 0, VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, NULL },
        { 2, VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, NULL },
        { 3, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, NULL },
        { 5, VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, NULL } };
    VkDescriptorSetLayoutCreateInfo dlci = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, NULL, 0, 4, b };
    VkDescriptorSetLayout dsl; if (CreateDescriptorSetLayout(dev, &dlci, NULL, &dsl)) FAIL("P6 set layout");
    VkPushConstantRange pcr = { VK_SHADER_STAGE_COMPUTE_BIT, 0, 8 };
    VkPipelineLayoutCreateInfo plci = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, NULL, 0, 1, &dsl, 1, &pcr };
    VkPipelineLayout pl; if (CreatePipelineLayout(dev, &plci, NULL, &pl)) FAIL("P6 pipeline layout");
    VkDescriptorPoolSize ps[2] = { { VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER, 3 }, { VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1 } };
    VkDescriptorPoolCreateInfo dpci = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, NULL, 0, 1, 2, ps };
    VkDescriptorPool dpool; if (CreateDescriptorPool(dev, &dpci, NULL, &dpool)) FAIL("P6 descriptor pool");
    VkDescriptorSetAllocateInfo dsai = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, NULL, dpool, 1, &dsl };
    VkDescriptorSet set; if (AllocateDescriptorSets(dev, &dsai, &set)) FAIL("P6 descriptor set");
    VkDescriptorImageInfo dii = { VK_NULL_HANDLE, iv, VK_IMAGE_LAYOUT_GENERAL };
    VkWriteDescriptorSet w[4] = {
        { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, set, 0, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER, NULL, NULL, &views[0] },
        { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, set, 2, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER, NULL, NULL, &views[1] },
        { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, set, 3, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &dii, NULL, NULL },
        { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, set, 5, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER, NULL, NULL, &views[2] } };
    UpdateDescriptorSets(dev, 4, w, 0, NULL);
    VkShaderModuleCreateInfo smci = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, NULL, 0, sizeof tex_spv, tex_spv };
    VkShaderModule sm; if (CreateShaderModule(dev, &smci, NULL, &sm)) FAIL("P6 shader module");
    VkComputePipelineCreateInfo cpci = { VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO, NULL, 0,
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_COMPUTE_BIT, sm, "main", NULL }, pl, VK_NULL_HANDLE, -1 };
    VkPipeline pipe; double t0 = now_ms();
    if ((r = CreateComputePipelines(dev, VK_NULL_HANDLE, 1, &cpci, NULL, &pipe))) FAIL("P6 pipeline %d", r);
    printf("P6 pipeline from SPIR-V created in %.3f ms\n", now_ms() - t0);
    VkCommandBufferAllocateInfo cai = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, NULL, c->pool, 0, 1 };
    VkCommandBuffer cmd; if (c->AllocateCommandBuffers(dev, &cai, &cmd)) FAIL("P6 command buffer");
    VkCommandBufferBeginInfo cbi = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, NULL, 1, NULL };
    c->BeginCommandBuffer(cmd, &cbi);
    VkImageMemoryBarrier ib = { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, NULL, 0, VK_ACCESS_SHADER_WRITE_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
        VK_IMAGE_LAYOUT_GENERAL, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, img, { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
    c->CmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 0, NULL, 0, NULL, 1, &ib);
    c->CmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pipe);
    c->CmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pl, 0, 1, &set, 0, NULL);
    uint32_t pc[2] = { 3, 1 };
    c->CmdPushConstants(cmd, pl, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof pc, pc);
    c->CmdDispatch(cmd, N / 64, 1, 1);
    VkMemoryBarrier mb = { VK_STRUCTURE_TYPE_MEMORY_BARRIER, NULL, VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_HOST_READ_BIT };
    c->CmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT | VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &mb, 0, NULL, 0, NULL);
    VkBufferImageCopy cp = { 3 * region, 0, 0, { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, { 0, 0, 0 }, { 64, N / 64, 1 } };
    CmdCopyImageToBuffer(cmd, img, VK_IMAGE_LAYOUT_GENERAL, buf, 1, &cp);
    VkMemoryBarrier hb = { VK_STRUCTURE_TYPE_MEMORY_BARRIER, NULL, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_HOST_READ_BIT };
    c->CmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &hb, 0, NULL, 0, NULL);
    c->EndCommandBuffer(cmd);
    VkFenceCreateInfo fci = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
    VkFence fence; if (c->CreateFence(dev, &fci, NULL, &fence)) FAIL("P6 fence");
    VkSubmitInfo si = { VK_STRUCTURE_TYPE_SUBMIT_INFO, NULL, 0, NULL, NULL, 1, &cmd, 0, NULL };
    if ((r = c->QueueSubmit(c->q, 1, &si, fence))) UNCERTAIN("P6 submit %d", r);
    if ((r = c->WaitForFences(dev, 1, &fence, VK_TRUE, 5000000000ull))) UNCERTAIN("P6 fence %d", r);
    c->DestroyFence(dev, fence, NULL); c->FreeCommandBuffers(dev, c->pool, 1, &cmd);
    static const uint32_t extra[4] = { 0, 2, 5, 3 };   /* region k holds binding 0, 2, 5, then the image (binding 3) */
    static const char *const names[4] = { "t0", "t2", "t5", "i3" };
    int bad = 0;
    for (int k = 0; k < 4; k++) {
        uint32_t ok = 0; const uint32_t *q = ptr + k * N;
        for (uint32_t i = 0; i < N; i++) ok += q[i] == i * 3 + 1 + extra[k];
        printf("P6 %s (binding %u): %u/%u words\n", names[k], extra[k], ok, N);
        bad |= ok != N;
    }
    DestroyPipeline(dev, pipe, NULL);
    return bad;
}

/* P7 (in == NULL: from SPIR-V, export) and P8 (in: from <in>.key/.bin alone) with inj.comp's layout; P9 the same
 * as P7 for the kernels of pb8 (s1-s4.comp), which share that layout: each one's expected word and export name */
struct kern { const char *name; const uint32_t *spv; size_t size; uint32_t (*want)(uint32_t g); };
static uint32_t want_inj(uint32_t g) { return g * 3 + 1; }
static uint32_t want_s1(uint32_t g) { return ((g & ~63u) + 63 - (g & 63)) * 3 + 1; }
static uint32_t want_s2(uint32_t g) { return ((g & ~63u) + 63 - (g & 63) + 1) * 3 + 1; }
static uint32_t want_s3(uint32_t g) { return (g & ~31u) * 3 + 1; }
static const struct kern k_inj = { "inj", inj_spv, sizeof inj_spv, want_inj };
static const struct kern k_p9[] = { { "s1", s1_spv, sizeof s1_spv, want_s1 }, { "s2", s2_spv, sizeof s2_spv, want_s2 },
                                    { "s3", s3_spv, sizeof s3_spv, want_s3 }, { "s4", s4_spv, sizeof s4_spv, want_inj } };
struct pbfns { PFN_vkCreatePipelineBinariesKHR create; PFN_vkGetPipelineBinaryDataKHR data;
               PFN_vkReleaseCapturedPipelineDataKHR release; PFN_vkDestroyPipelineBinaryKHR destroy;
               PFN_vkGetPipelineKeyKHR key; };
/* P11/P12 (NVG_PB_GFX=1, alone after P0; pb12; NVG_PB_GFX=2: P12 alone from the files of an earlier process, or
 * from NVG_PB_GFX_IN=<prefix>-<i>.{key,bin}: pb13's blobs rebuilt by nvg_s3_blob): a graphics pipeline. g.vert draws a fullscreen triangle, g.frag writes
 * (x + 64*y)*3 + 1 into a 64x64 R32_UINT target (render pass, no vertex input, empty layout). P11: from SPIR-V with
 * CAPTURE_DATA, drawn and checked, its binaries exported as gfx-<i>.{key,bin}. P12: a pipeline from those binaries
 * re-created from the files, both stages with no module, drawn and checked: the binary format of a graphics pipeline */
struct gfx { VkImage img; VkBuffer buf; uint32_t *ptr; VkRenderPass rp; VkFramebuffer fb; VkPipelineLayout pl;
             PFN_vkCmdBeginRenderPass begin; PFN_vkCmdEndRenderPass end; PFN_vkCmdDraw draw;
             PFN_vkCmdCopyImageToBuffer copy; PFN_vkCmdDrawMeshTasksEXT mesh; /* P16: one mesh workgroup instead of draw */ };
static int gfx_draw(struct ctx *c, struct gfx *g, const char *ph, VkPipeline pipe) {
    VkDevice dev = c->dev; VkResult r;
    memset(g->ptr, 0x5a, N * 4);
    VkCommandBufferAllocateInfo cai = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, NULL, c->pool, 0, 1 };
    VkCommandBuffer cmd; if (c->AllocateCommandBuffers(dev, &cai, &cmd)) FAIL("%s command buffer", ph);
    VkCommandBufferBeginInfo cbi = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, NULL, 1, NULL };
    c->BeginCommandBuffer(cmd, &cbi);
    VkClearValue cv; memset(&cv, 0, sizeof cv); cv.color.uint32[0] = 0x5a5a5a5au;
    VkRenderPassBeginInfo rbi = { VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO, NULL, g->rp, g->fb, { { 0, 0 }, { 64, N / 64 } }, 1, &cv };
    g->begin(cmd, &rbi, VK_SUBPASS_CONTENTS_INLINE);
    c->CmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe);
    if (g->mesh) g->mesh(cmd, 1, 1, 1); else g->draw(cmd, 3, 1, 0, 0);
    g->end(cmd);
    VkBufferImageCopy cp = { 0, 0, 0, { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, { 0, 0, 0 }, { 64, N / 64, 1 } };
    g->copy(cmd, g->img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, g->buf, 1, &cp);
    VkMemoryBarrier hb = { VK_STRUCTURE_TYPE_MEMORY_BARRIER, NULL, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_HOST_READ_BIT };
    c->CmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &hb, 0, NULL, 0, NULL);
    c->EndCommandBuffer(cmd);
    VkFenceCreateInfo fci = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
    VkFence fence; if (c->CreateFence(dev, &fci, NULL, &fence)) FAIL("%s fence", ph);
    VkSubmitInfo si = { VK_STRUCTURE_TYPE_SUBMIT_INFO, NULL, 0, NULL, NULL, 1, &cmd, 0, NULL };
    if ((r = c->QueueSubmit(c->q, 1, &si, fence))) UNCERTAIN("%s submit %d", ph, r);
    if ((r = c->WaitForFences(dev, 1, &fence, VK_TRUE, 5000000000ull))) UNCERTAIN("%s fence %d", ph, r);
    c->DestroyFence(dev, fence, NULL); c->FreeCommandBuffers(dev, c->pool, 1, &cmd);
    uint32_t ok = 0, first_bad = UINT32_MAX;
    for (uint32_t i = 0; i < N; i++) { if (g->ptr[i] == i * 3 + 1) ok++; else if (first_bad == UINT32_MAX) first_bad = i; }
    printf("%s draw (expected (x + 64*y)*3 + 1): %u/%u pixels", ph, ok, N);
    if (first_bad != UINT32_MAX) printf(" (first wrong pixel %u = %u)", first_bad, g->ptr[first_bad]);
    printf("\n");
    return ok == N ? 0 : 1;
}
#include "p17_sweep.c"
static int p11(struct ctx *c, PFN_vkGetDeviceProcAddr gdpa, const VkPhysicalDeviceMemoryProperties *mp, const struct pbfns *pb,
               int mode) {
    VkDevice dev = c->dev; VkResult r;
    E(CreateBuffer) E(GetBufferMemoryRequirements) E(AllocateMemory) E(BindBufferMemory) E(MapMemory) E(CreateImage)
    E(GetImageMemoryRequirements) E(BindImageMemory) E(CreateImageView) E(CreateRenderPass) E(CreateFramebuffer)
    E(CreatePipelineLayout) E(CreateShaderModule) E(CreateGraphicsPipelines) E(DestroyPipeline) E(CmdBeginRenderPass)
    E(CmdEndRenderPass) E(CmdDraw) E(CmdCopyImageToBuffer)
    struct gfx g = { 0 };
    g.begin = CmdBeginRenderPass; g.end = CmdEndRenderPass; g.draw = CmdDraw; g.copy = CmdCopyImageToBuffer;
    /* P16 (pb30, NVG_PB_GFX=6): P11/P12 with g.mesh in place of g.vert (VK_EXT_mesh_shader), binaries as mesh-<i>;
     * NVG_PB_GFX=7 (pb31): P12 alone from the mesh-<i> files (or NVG_PB_GFX_IN's) of an earlier process;
     * NVG_PB_GFX=9 (pb34): P15 with a mesh stage, nvg_s3_graphics_pipeline on a mesh and a fragment NVuc;
     * NVG_PB_GFX=10 (pb39): P18, the pipeline from AIR in this process (nvg_shader), mesh with NVG_PB_MESH_SET */
    int shader = mode == 10;
    if (shader) mode = getenv("NVG_PB_MESH_SET") && *getenv("NVG_PB_MESH_SET") ? 9 : 5;
    int meshm = mode == 6 || mode == 7 || mode == 9;
    if (meshm) { mode = mode == 9 ? 5 : mode == 7 ? 2 : 1; if (!(g.mesh = (PFN_vkCmdDrawMeshTasksEXT)gdpa(dev, "vkCmdDrawMeshTasksEXT"))) FAIL("missing vkCmdDrawMeshTasksEXT"); }
    VkBufferCreateInfo bi = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, NULL, 0, N * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT, 0, 0, NULL };
    if (CreateBuffer(dev, &bi, NULL, &g.buf)) FAIL("P11 buffer");
    VkMemoryRequirements req; GetBufferMemoryRequirements(dev, g.buf, &req);
    uint32_t mt = UINT32_MAX;
    for (uint32_t i = 0; i < mp->memoryTypeCount; i++)
        if ((req.memoryTypeBits & (1u << i)) && (mp->memoryTypes[i].propertyFlags & 6) == 6) { mt = i; break; }
    VkMemoryAllocateInfo mai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, NULL, req.size, mt };
    VkDeviceMemory mem;
    if (mt == UINT32_MAX || AllocateMemory(dev, &mai, NULL, &mem) || BindBufferMemory(dev, g.buf, mem, 0) ||
        MapMemory(dev, mem, 0, N * 4, 0, (void **)&g.ptr)) FAIL("P11 buffer memory");
    VkImageCreateInfo ii = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, NULL, 0, VK_IMAGE_TYPE_2D, VK_FORMAT_R32_UINT, { 64, N / 64, 1 }, 1, 1,
        VK_SAMPLE_COUNT_1_BIT, VK_IMAGE_TILING_OPTIMAL, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, 0, 0, NULL,
        VK_IMAGE_LAYOUT_UNDEFINED };
    if (CreateImage(dev, &ii, NULL, &g.img)) FAIL("P11 image");
    VkMemoryRequirements ireq; GetImageMemoryRequirements(dev, g.img, &ireq);
    uint32_t it = UINT32_MAX;
    for (uint32_t i = 0; i < mp->memoryTypeCount; i++)
        if ((ireq.memoryTypeBits & (1u << i)) && (mp->memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)) { it = i; break; }
    VkMemoryAllocateInfo iai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, NULL, ireq.size, it };
    VkDeviceMemory imem;
    if (it == UINT32_MAX || AllocateMemory(dev, &iai, NULL, &imem) || BindImageMemory(dev, g.img, imem, 0)) FAIL("P11 image memory");
    VkImageViewCreateInfo ivci = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, NULL, 0, g.img, VK_IMAGE_VIEW_TYPE_2D, VK_FORMAT_R32_UINT,
        { 0 }, { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
    VkImageView iv; if (CreateImageView(dev, &ivci, NULL, &iv)) FAIL("P11 image view");
    VkAttachmentDescription ad = { 0, VK_FORMAT_R32_UINT, VK_SAMPLE_COUNT_1_BIT, VK_ATTACHMENT_LOAD_OP_CLEAR, VK_ATTACHMENT_STORE_OP_STORE,
        VK_ATTACHMENT_LOAD_OP_DONT_CARE, VK_ATTACHMENT_STORE_OP_DONT_CARE, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL };
    VkAttachmentReference ar = { 0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
    VkSubpassDescription sd = { 0, VK_PIPELINE_BIND_POINT_GRAPHICS, 0, NULL, 1, &ar, NULL, NULL, 0, NULL };
    VkSubpassDependency dep = { 0, VK_SUBPASS_EXTERNAL, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
        VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT, 0 };
    VkRenderPassCreateInfo rpci = { VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO, NULL, 0, 1, &ad, 1, &sd, 1, &dep };
    if (CreateRenderPass(dev, &rpci, NULL, &g.rp)) FAIL("P11 render pass");
    VkFramebufferCreateInfo fbci = { VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO, NULL, 0, g.rp, 1, &iv, 64, N / 64, 1 };
    if (CreateFramebuffer(dev, &fbci, NULL, &g.fb)) FAIL("P11 framebuffer");
    VkPipelineLayoutCreateInfo plci = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, NULL, 0, 0, NULL, 0, NULL };
    if (CreatePipelineLayout(dev, &plci, NULL, &g.pl)) FAIL("P11 pipeline layout");
    /* NVG_PB_GFX_SET=3 (pb22): g3.vert/g3.frag, the same words through two varyings, instead of g.vert/g.frag */
    int set3 = getenv("NVG_PB_GFX_SET") && atoi(getenv("NVG_PB_GFX_SET")) == 3;
    VkShaderModuleCreateInfo vci = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, NULL, 0, set3 ? sizeof g3v_spv : sizeof gv_spv,
                                     set3 ? g3v_spv : gv_spv };
    if (meshm) { vci.codeSize = sizeof gm_spv; vci.pCode = gm_spv; }
    /* pb35, NVG_PB_MESH_SET: task (g.task + gmt.mesh, three stages), clip (gmc.mesh), prim (gmp.mesh + gp.frag) */
    const char *mset = meshm && getenv("NVG_PB_MESH_SET") ? getenv("NVG_PB_MESH_SET") : "";
    int task = !strcmp(mset, "task");
    if (task) { vci.codeSize = sizeof gmt_spv; vci.pCode = gmt_spv; }
    else if (!strcmp(mset, "clip")) { vci.codeSize = sizeof gmc_spv; vci.pCode = gmc_spv; }
    else if (!strcmp(mset, "prim")) { vci.codeSize = sizeof gmp_spv; vci.pCode = gmp_spv; }
    else if (*mset) FAIL("P16 NVG_PB_MESH_SET %s", mset);
    VkShaderModuleCreateInfo fci = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, NULL, 0, set3 ? sizeof g3f_spv : sizeof gf_spv,
                                     set3 ? g3f_spv : gf_spv };
    if (!strcmp(mset, "prim")) { fci.codeSize = sizeof gpf_spv; fci.pCode = gpf_spv; }
    VkShaderModuleCreateInfo tci = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, NULL, 0, sizeof gtk_spv, gtk_spv };
    VkShaderModule vs = VK_NULL_HANDLE, fs = VK_NULL_HANDLE, ts = VK_NULL_HANDLE;   /* mode 2: no module at all */
    if (mode != 2 && (CreateShaderModule(dev, &vci, NULL, &vs) || CreateShaderModule(dev, &fci, NULL, &fs) ||
                      (task && CreateShaderModule(dev, &tci, NULL, &ts)))) FAIL("P11 shader modules");
    VkPipelineShaderStageCreateInfo st[3] = {
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, meshm ? VK_SHADER_STAGE_MESH_BIT_EXT : VK_SHADER_STAGE_VERTEX_BIT, vs, "main", NULL },
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_FRAGMENT_BIT, fs, "main", NULL },
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_TASK_BIT_EXT, ts, "main", NULL } };
    VkPipelineVertexInputStateCreateInfo vi = { VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
    VkPipelineInputAssemblyStateCreateInfo ia = { VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, NULL, 0,
        VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, VK_FALSE };
    VkViewport vp = { 0, 0, 64, N / 64, 0, 1 };
    VkRect2D sc = { { 0, 0 }, { 64, N / 64 } };
    VkPipelineViewportStateCreateInfo vps = { VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, NULL, 0, 1, &vp, 1, &sc };
    VkPipelineRasterizationStateCreateInfo rs = { VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO, NULL, 0, VK_FALSE, VK_FALSE,
        VK_POLYGON_MODE_FILL, VK_CULL_MODE_NONE, VK_FRONT_FACE_COUNTER_CLOCKWISE, VK_FALSE, 0, 0, 0, 1.0f };
    VkPipelineMultisampleStateCreateInfo ms = { VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO, NULL, 0, VK_SAMPLE_COUNT_1_BIT };
    VkPipelineColorBlendAttachmentState ba = { VK_FALSE, 0, 0, 0, 0, 0, 0, VK_COLOR_COMPONENT_R_BIT };
    VkPipelineColorBlendStateCreateInfo cb = { VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO, NULL, 0, VK_FALSE, 0, 1, &ba, { 0 } };
    VkPipelineCreateFlags2CreateInfoKHR fl = { VK_STRUCTURE_TYPE_PIPELINE_CREATE_FLAGS_2_CREATE_INFO_KHR, NULL,
                                               VK_PIPELINE_CREATE_2_CAPTURE_DATA_BIT_KHR };
    VkGraphicsPipelineCreateInfo gpci = { VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, &fl, 0, 2, st, &vi, &ia, NULL, &vps, &rs, &ms,
        NULL, &cb, NULL, g.pl, g.rp, 0, VK_NULL_HANDLE, -1 };
    if (meshm) { gpci.pVertexInputState = NULL; gpci.pInputAssemblyState = NULL; }   /* mesh pipelines have neither */
    if (task) gpci.stageCount = 3;
    int bad = 0; uint32_t nb = 0; double t0;
#ifdef NVG_PB_SHADER
    if (shader) {
        /* P18 (pb39, NVG_PB_GFX=10): NVGMetal's shader compiler in this process, from Apple's AIR to the pipeline with
         * nothing made in the cloud: nvg_shader_render_pipeline (libair2nvvm, nvg_glvc_with_state, nvg_s3_compile,
         * nvg_s3_*_pipeline) on NVG_PB_AIR's functions NVG_PB_ENTRIES ([object,]vertex|mesh,fragment; object 2x1x1 and
         * mesh 4x1x1 threads, meshobj's), the render state P11's (one R32Uint target, red written), twice: 4096/4096 each,
         * keys donated once (NVG_PB_KCACHE) */
        const char *ap = getenv("NVG_PB_AIR"), *ents = getenv("NVG_PB_ENTRIES");
        size_t an = 0; uint8_t *air = ap ? load(ap, &an) : NULL;
        char e[3][128]; int ne = ents ? sscanf(ents, "%127[^,],%127[^,],%127s", e[0], e[1], e[2]) : 0;
        if (!air || ne != (task ? 3 : 2)) FAIL("P18 NVG_PB_AIR / NVG_PB_ENTRIES (%d entries)", ne);
        struct nvg_s3_compiler *cc = inproc_cc();
        struct nvg_shader *sh = cc ? nvg_shader_create(cc, getenv("NVG_PB_TEMPLATES"), getenv("NVG_PB_DP_TEMPLATES"), 2) : NULL;
        if (!sh) FAIL("P18 nvg_shader_create (NVG_PB_TEMPLATES, NVG_PB_DP_TEMPLATES)");
        if (!api_create(dev, gdpa)) FAIL("P15 context");
        struct nvg_render_state rs; memset(&rs, 0, sizeof rs);
        rs.color_count = 1; rs.color[0].pixel_format = 53; rs.color[0].write_mask = NVG_MTL_WRITE_RED;
        rs.samples = 1; rs.rasterization = 1; rs.object_stage = task;
        struct nvg_shader_fn fo = { air, an, e[0], { 2, 1, 1 }, 0, NULL }, fv = { air, an, e[task], { meshm ? 4 : 0, 1, 1 }, 0, NULL },
                             ff = { air, an, e[task + 1], { 0, 0, 0 }, 0, NULL };
        VkGraphicsPipelineCreateInfo g0 = gpci; g0.pNext = NULL;
        VkPipelineShaderStageCreateInfo st3[3] = { st[2], st[0], st[1] };
        if (task) g0.pStages = st3;
        /* pb54 (NVG_PB_DEPTH=<VkFormat>,<samples>,<MTLPixelFormat>): the same pipeline with a depth (and stencil)
         * attachment by dynamic rendering, depth test and write on, created only (WebGL's refused Graphite pipelines:
         * D16 at 1 sample, D32S8 at 4) */
        VkFormat cfmt = VK_FORMAT_R32_UINT; int dvk = 0, dsm = 1, dmtl = 0;
        if (getenv("NVG_PB_DEPTH") && sscanf(getenv("NVG_PB_DEPTH"), "%d,%d,%d", &dvk, &dsm, &dmtl) != 3) FAIL("P18 NVG_PB_DEPTH");
        int dst = dvk == VK_FORMAT_D32_SFLOAT_S8_UINT || dvk == VK_FORMAT_D24_UNORM_S8_UINT;
        VkPipelineRenderingCreateInfo dren = { VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO, NULL, 0, 1, &cfmt, (VkFormat)dvk,
                                               dst ? (VkFormat)dvk : VK_FORMAT_UNDEFINED };
        VkPipelineDepthStencilStateCreateInfo dds = { .sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO,
            .depthTestEnable = VK_TRUE, .depthWriteEnable = VK_TRUE, .depthCompareOp = VK_COMPARE_OP_LESS, .maxDepthBounds = 1 };
        VkPipelineMultisampleStateCreateInfo dms = ms; dms.rasterizationSamples = (VkSampleCountFlagBits)dsm;
        if (dvk) {
            g0.pNext = &dren; g0.renderPass = VK_NULL_HANDLE; g0.pDepthStencilState = &dds; g0.pMultisampleState = &dms;
            rs.depth_write = 1; rs.stencil_write = dst; rs.samples = (uint32_t)dsm; (void)dmtl;   /* nvg_render.c: writes = the attachment exists */
            printf("P18 depth VkFormat %d samples %d MTLPixelFormat %d (created only, not drawn)\n", dvk, dsm, dmtl);
        }
        struct nvg_s3_id lid; nvg_s3_layout_id(0, NULL, 0, NULL, &lid);
        int bad5 = 0;
        for (int round = 0; round < 2; round++) {
            VkPipeline p5; char *err = NULL; t0 = now_ms();
            r = nvg_shader_render_pipeline(sh, api_ctx, &g0, &lid, &rs, task ? &fo : NULL, &fv, meshm, &ff, &p5, &err);
            printf("P18 %s from AIR (%s) round %d rc=%d in %.3f ms%s%s\n", task ? "object+mesh+fragment" : meshm ? "mesh+fragment" : "vertex+fragment",
                   ents, round, r, now_ms() - t0, err ? ": " : "", err ? err : "");
            free(err);
            api_report("shader pipeline", round, r, now_ms() - t0);
            if (r) return 1;
            if (!dvk) bad5 |= gfx_draw(c, &g, "P18", p5);
            DestroyPipeline(dev, p5, NULL);
        }
        nvg_shader_destroy(sh); free(air);
        return bad5;
    }
#else
    if (shader) FAIL("P18 needs a build with NVG_PB_SHADER (libair2nvvm)");
#endif
    if (mode == 5) {
        /* P15 (pb26, NVG_PB_GFX=5): <gin>-0/-1 through nvg_s3_graphics_pipeline, twice (the second must reuse the cached
         * keys), each drawn and checked; pb38 (NVG_PB_GFX=9 NVG_PB_MESH_SET=task): <gin>-0/-1/-2 (task, mesh, fragment
         * in any order, placed by their NVuc stage words) through nvg_s3_task_pipeline */
        static uint8_t scratch[3][1 << 20]; uint8_t *bb[3] = { NULL, NULL, NULL }; const uint8_t *uc[3] = { NULL, NULL, NULL };
        size_t ucn[3] = { 0, 0, 0 };
        const char *gp = getenv("NVG_PB_GFX_IN") ? getenv("NVG_PB_GFX_IN") : "gfx";
        for (int i = 0; i < (task ? 3 : 2); i++) {
            char path[600]; size_t dn = 0, n1 = 0; snprintf(path, sizeof path, "%s-%d.bin", gp, i);
            if (!(bb[i] = load(path, &dn))) FAIL("P15 read %s", path);
            const uint8_t *u = api_nvuc(bb[i], dn, scratch[i], sizeof scratch[i], &n1, NULL, NULL);
            if (!u) FAIL("P15 NVuc of %s", path);
            int sw = nvg_s3_nvuc_stage(u, n1);   /* [0] vertex or mesh, [1] fragment, [2] task */
            int at = sw == (meshm ? NVG_S3_STAGE_MESH : NVG_S3_STAGE_VERTEX) ? 0 : sw == NVG_S3_STAGE_TASK ? 2 : 1;
            if (uc[at]) FAIL("P15 two NVuc of stage word %d", sw);
            uc[at] = u; ucn[at] = n1;
            if (getenv("NVG_PB_GLVC_IN")) {
                snprintf(path, sizeof path, "%s-%d.glvc", getenv("NVG_PB_GLVC_IN"), i);
                /* pb34, pb38: only the mesh and task stages have a GLVC (the fragment is g.frag, from SPIR-V in pb31) */
                if (meshm && access(path, R_OK)) { printf("P15 no %s: the blob's NVuc\n", path); continue; }
                size_t on = 0; uint8_t *own = inproc_nvuc(path, u, n1, &on);
                if (!own) FAIL("P15 inproc compile of %s", path);
                uc[at] = own; ucn[at] = on;   /* the pipeline runs this process's compile, not the cloud's */
            }
        }
        if (!uc[0] || !uc[1] || (task && !uc[2])) FAIL("P15 need one %s%s and one fragment NVuc", task ? "task, one " : "", meshm ? "mesh" : "vertex");
        struct nvg_s3_twin_spec tj;
        if (parse_twin(getenv("NVG_PB_TWIN"), &tj)) FAIL("P15 NVG_PB_TWIN");
        if (!api_create(dev, gdpa)) FAIL("P15 context");
        VkGraphicsPipelineCreateInfo g0 = gpci; g0.pNext = NULL;
        VkPipelineShaderStageCreateInfo st3[3] = { st[2], st[0], st[1] };   /* nvg_s3_task_pipeline: task, mesh, fragment */
        if (task) g0.pStages = st3;
        struct nvg_s3_id lid; nvg_s3_layout_id(0, NULL, 0, NULL, &lid);   /* P11's layout: no sets, no push constants */
        int bad5 = 0;
        for (int round = 0; round < 2; round++) {
            VkPipeline p5; t0 = now_ms();
            r = task ? nvg_s3_task_pipeline(api_ctx, &g0, &lid, uc[2], ucn[2], uc[0], ucn[0], uc[1], ucn[1], &tj, &p5)
                     : nvg_s3_graphics_pipeline(api_ctx, &g0, &lid, uc[0], ucn[0], uc[1], ucn[1], &tj, &p5);
            api_report(task ? "task pipeline" : "graphics pipeline", round, r, now_ms() - t0);
            if (r) return 1;
            bad5 |= gfx_draw(c, &g, "P15", p5);
            DestroyPipeline(dev, p5, NULL);
        }
        free(bb[0]); free(bb[1]); free(bb[2]);
        return bad5;
    }
    if (mode == 4) {
        /* P14 (pb21, NVG_PB_GFX=4 NVG_PB_GKEY=<v>,<f> with v in gv, gv2, g3v, tv, dv and f in gf, gf2, g3f, tf, tf2, tf3, twg, tw3, df): the keys of a pipeline of
         * P11's create info with those shaders (dv/df: nvg_s3_keys' donors), never run; then P12 as mode 2 with them */
        const char *gk = getenv("NVG_PB_GKEY") ? getenv("NVG_PB_GKEY") : "dv,df";
        /* pb24: twg / tw3, the twins nvg_s3_twin generates from g.frag's and g3.frag's interfaces (what each reads live:
         * gl_FragCoord.xy; and uv.x smooth at location 0, k flat uint at location 1) */
        static uint32_t tw[2][1024]; size_t twn[2];
        struct nvg_s3_twin_spec ts = { 0 }; ts.frag_coord = 3; ts.out_type = NVG_S3_TWIN_U32; ts.out_size = 1;
        twn[0] = nvg_s3_twin_spirv(&ts, tw[0], 1024);
        ts.n_inputs = 2;
        ts.in[0] = (struct nvg_s3_twin_input){ 0, 2, 1, NVG_S3_TWIN_F32, NVG_S3_TWIN_SMOOTH, 0 };
        ts.in[1] = (struct nvg_s3_twin_input){ 1, 1, 1, NVG_S3_TWIN_U32, NVG_S3_TWIN_FLAT, 0 };
        twn[1] = nvg_s3_twin_spirv(&ts, tw[1], 1024);
        /* pb25: twj, the twin of NVG_PB_TWIN = "frag_coord,point_coord,builtins;loc:size:read:type:interp:aux,..." (an
         * air2nvvm reflection's fragment_twin, payload/blobs/make_a.sh) */
        static uint32_t twj[1024]; size_t twjn = 0;
        if (getenv("NVG_PB_TWIN")) {
            struct nvg_s3_twin_spec tj;
            if (parse_twin(getenv("NVG_PB_TWIN"), &tj)) FAIL("P14 NVG_PB_TWIN %s", getenv("NVG_PB_TWIN"));
            twjn = nvg_s3_twin_spirv(&tj, twj, 1024);
            printf("P14 twj from %s: %zu words\n", getenv("NVG_PB_TWIN"), twjn);
            if (!twjn || twjn > 1024) FAIL("P14 twj");
        }
        if (!twn[0] || twn[0] > 1024 || !twn[1] || twn[1] > 1024) FAIL("P14 twin");
        const struct { const char *n; const uint32_t *p; size_t sz; } sh[] = {
            { "gv", gv_spv, sizeof gv_spv }, { "gv2", gv2_spv, sizeof gv2_spv }, { "g3v", g3v_spv, sizeof g3v_spv },
            { "tv", tvv_spv, sizeof tvv_spv }, { "dv", nvg_s3_donor_v, sizeof nvg_s3_donor_v },
            { "gf", gf_spv, sizeof gf_spv }, { "gf2", gf2_spv, sizeof gf2_spv }, { "g3f", g3f_spv, sizeof g3f_spv },
            { "twg", tw[0], twn[0] * 4 }, { "tw3", tw[1], twn[1] * 4 }, { "twj", twj, twjn * 4 },
            { "tf", tff_spv, sizeof tff_spv }, { "tf2", tf2f_spv, sizeof tf2f_spv }, { "tf3", tf3f_spv, sizeof tf3f_spv }, { "df", nvg_s3_donor_f, sizeof nvg_s3_donor_f } };
        const uint32_t *v = nvg_s3_donor_v, *f = nvg_s3_donor_f; size_t vn = sizeof nvg_s3_donor_v, fn = sizeof nvg_s3_donor_f;
        const char *fs_ = strchr(gk, ',') ? strchr(gk, ',') + 1 : "df";
        size_t vl = strchr(gk, ',') ? (size_t)(strchr(gk, ',') - gk) : strlen(gk);
        for (size_t i = 0; i < sizeof sh / sizeof sh[0]; i++) {
            if (strlen(sh[i].n) == vl && !strncmp(gk, sh[i].n, vl)) { v = sh[i].p; vn = sh[i].sz; }
            if (!strcmp(fs_, sh[i].n)) { f = sh[i].p; fn = sh[i].sz; }
        }
        VkResult vr = VK_SUCCESS; double tk = now_ms();
        int ks = nvg_s3_keys_donate_spv(dev, gdpa, NULL, &gpci, NULL, 0, v, vn, f, fn, &donor_keys, &vr);
        printf("P14 keys of %s rc=%d vk=%d in %.3f ms\n", gk, ks, vr, now_ms() - tk);
        if (ks) FAIL("P14 keys %d", ks);
        hex("P14 vertex key", donor_keys.key[NVG_S3_KEY_VERTEX], NVG_S3_KEY_SIZE);
        hex("P14 fragment key", donor_keys.key[NVG_S3_KEY_FRAGMENT], NVG_S3_KEY_SIZE);
        have_donor = 1; mode = 2;
    }
    const char *gin = meshm && !(mode == 2 && getenv("NVG_PB_GFX_IN")) ? "mesh" : mode == 2 && getenv("NVG_PB_GFX_IN") ? getenv("NVG_PB_GFX_IN") : "gfx";   /* pb13: <prefix>-<i> */
    if (donate_like(dev, gdpa, "P12", NULL, &gpci)) FAIL("P12 donate_like");
    if (mode == 2) {   /* P12 alone, in a process that never compiled the shaders: the files of an earlier process */
        char path[600];
        for (nb = 0; nb < 8; nb++) { snprintf(path, sizeof path, "%s-%u.key", gin, nb); if (access(path, R_OK)) break; }
        printf("P12 binaries on disk=%u\n", nb);
        if (!nb) FAIL("P12 no %s-0.key", gin);
        goto reimport;
    }
    VkPipeline pipe; t0 = now_ms();
    if ((r = CreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &gpci, NULL, &pipe))) FAIL("P11 pipeline from SPIR-V %d", r);
    printf("P11 pipeline from SPIR-V created in %.3f ms\n", now_ms() - t0);
    bad = gfx_draw(c, &g, "P11", pipe);
    VkPipelineBinaryHandlesInfoKHR hi = { VK_STRUCTURE_TYPE_PIPELINE_BINARY_HANDLES_INFO_KHR };
    VkPipelineBinaryCreateInfoKHR bci = { VK_STRUCTURE_TYPE_PIPELINE_BINARY_CREATE_INFO_KHR, NULL, NULL, pipe, NULL };
    if ((r = pb->create(dev, &bci, NULL, &hi))) FAIL("P11 count binaries %d", r);
    nb = hi.pipelineBinaryCount;
    printf("P11 binaries=%u\n", nb);
    if (!nb || nb > 8) FAIL("P11 unexpected binary count %u", nb);
    VkPipelineBinaryKHR bins[8]; hi.pPipelineBinaries = bins;
    if ((r = pb->create(dev, &bci, NULL, &hi))) FAIL("P11 create binaries %d", r);
    for (uint32_t i = 0; i < nb; i++) {
        VkPipelineBinaryDataInfoKHR di = { VK_STRUCTURE_TYPE_PIPELINE_BINARY_DATA_INFO_KHR, NULL, bins[i] };
        VkPipelineBinaryKeyKHR key = { VK_STRUCTURE_TYPE_PIPELINE_BINARY_KEY_KHR };
        size_t sz = 0; void *data = NULL;
        if ((r = pb->data(dev, &di, &key, &sz, NULL)) || !(data = malloc(sz)) || (r = pb->data(dev, &di, &key, &sz, data)))
            FAIL("P11 binary %u data %d", i, r);
        char kn[32], bn[32];
        snprintf(kn, sizeof kn, "%s-%u.key", gin, i); snprintf(bn, sizeof bn, "%s-%u.bin", gin, i);
        printf("P11 binary %u ", i); hex("key", key.key, key.keySize);
        scan("P11 binary", data, sz);
        if (save(kn, key.key, key.keySize) || save(bn, data, sz)) FAIL("write %s", bn);
        free(data);
        pb->destroy(dev, bins[i], NULL);
    }
    VkReleaseCapturedPipelineDataInfoKHR rel = { VK_STRUCTURE_TYPE_RELEASE_CAPTURED_PIPELINE_DATA_INFO_KHR, NULL, pipe };
    pb->release(dev, &rel, NULL);
    DestroyPipeline(dev, pipe, NULL);
    /* P12: from the files, no modules */
reimport:;
    VkPipelineBinaryKeyKHR k2[8]; VkPipelineBinaryDataKHR d2[8]; void *buf2[8];
    for (uint32_t i = 0; i < nb; i++) {
        char path[600]; size_t kn = 0, dn = 0;
        snprintf(path, sizeof path, "%s-%u.key", gin, i); void *kb = load(path, &kn);
        snprintf(path, sizeof path, "%s-%u.bin", gin, i); buf2[i] = load(path, &dn);
        if (!kb || !buf2[i] || kn > VK_MAX_PIPELINE_BINARY_KEY_SIZE_KHR) FAIL("P12 read %s-%u", gin, i);
        donor_key("P12", kb, kn);
        printf("P12 binary %u from %s (%zu bytes)\n", i, path, dn);
        k2[i] = (VkPipelineBinaryKeyKHR){ VK_STRUCTURE_TYPE_PIPELINE_BINARY_KEY_KHR, NULL, (uint32_t)kn };
        memcpy(k2[i].key, kb, kn); free(kb);
        d2[i] = (VkPipelineBinaryDataKHR){ dn, buf2[i] };
    }
    VkPipelineBinaryKeysAndDataKHR kd = { nb, k2, d2 };
    VkPipelineBinaryKHR b2[8];
    VkPipelineBinaryHandlesInfoKHR h2 = { VK_STRUCTURE_TYPE_PIPELINE_BINARY_HANDLES_INFO_KHR, NULL, nb, b2 };
    VkPipelineBinaryCreateInfoKHR bc2 = { VK_STRUCTURE_TYPE_PIPELINE_BINARY_CREATE_INFO_KHR, NULL, &kd, VK_NULL_HANDLE, NULL };
    if ((r = pb->create(dev, &bc2, NULL, &h2))) { printf("P12 binaries from data rc=%d\n", r); return 1; }
    VkPipelineBinaryInfoKHR pbi = { VK_STRUCTURE_TYPE_PIPELINE_BINARY_INFO_KHR, NULL, nb, b2 };
    st[0].module = st[1].module = st[2].module = VK_NULL_HANDLE;
    VkGraphicsPipelineCreateInfo g2 = gpci; g2.pNext = &pbi;
    VkPipeline p2; t0 = now_ms();
    r = CreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &g2, NULL, &p2);
    printf("P12 pipeline from binaries (no modules) rc=%d in %.3f ms\n", r, now_ms() - t0);
    if (r) return 1;
    bad |= gfx_draw(c, &g, "P12", p2);
    DestroyPipeline(dev, p2, NULL);
    for (uint32_t i = 0; i < nb; i++) { pb->destroy(dev, b2[i], NULL); free(buf2[i]); }
    return bad;
}

static int p7(struct ctx *c, PFN_vkGetDeviceProcAddr gdpa, const VkPhysicalDeviceMemoryProperties *mp, const struct pbfns *pb,
              const char *in, uint32_t bias, const struct kern *k) {
    VkDevice dev = c->dev; VkResult r;
    const char *ph = in ? "P8" : k != &k_inj ? "P9" : "P7";
    E(CreateBuffer) E(GetBufferMemoryRequirements) E(AllocateMemory) E(BindBufferMemory) E(MapMemory)
    E(CreateDescriptorSetLayout) E(CreatePipelineLayout) E(CreateDescriptorPool) E(AllocateDescriptorSets)
    E(UpdateDescriptorSets) E(CreateShaderModule) E(CreateComputePipelines) E(DestroyPipeline)
    VkBufferCreateInfo bi = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, NULL, 0, N * 4 + 256, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, 0, 0, NULL };
    VkBuffer buf; if (CreateBuffer(dev, &bi, NULL, &buf)) FAIL("%s buffer", ph);
    VkMemoryRequirements req; GetBufferMemoryRequirements(dev, buf, &req);
    uint32_t mt = UINT32_MAX;
    for (uint32_t i = 0; i < mp->memoryTypeCount; i++)
        if ((req.memoryTypeBits & (1u << i)) && (mp->memoryTypes[i].propertyFlags & 6) == 6) { mt = i; break; }
    VkMemoryAllocateInfo mai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, NULL, req.size, mt };
    VkDeviceMemory mem; uint32_t *ptr;
    if (mt == UINT32_MAX || AllocateMemory(dev, &mai, NULL, &mem) || BindBufferMemory(dev, buf, mem, 0) ||
        MapMemory(dev, mem, 0, N * 4 + 256, 0, (void **)&ptr)) FAIL("%s buffer memory", ph);
    memset(ptr, 0x5a, N * 4);
    ptr[N] = 3; ptr[N + 1] = 1;   /* q at offset N*4 (16 KiB, aligned for any storage-buffer offset alignment) */
    VkDescriptorSetLayoutBinding b[2] = { { 0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, NULL },
                                          { 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, NULL } };
    VkDescriptorSetLayoutCreateInfo dlci = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, NULL, 0, 2, b };
    VkDescriptorSetLayout dsl; if (CreateDescriptorSetLayout(dev, &dlci, NULL, &dsl)) FAIL("%s set layout", ph);
    VkPushConstantRange pcr = { VK_SHADER_STAGE_COMPUTE_BIT, 0, 48 };
    VkPipelineLayoutCreateInfo plci = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, NULL, 0, 1, &dsl, 1, &pcr };
    VkPipelineLayout pl; if (CreatePipelineLayout(dev, &plci, NULL, &pl)) FAIL("%s pipeline layout", ph);
    VkDescriptorPoolSize ps = { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 2 };
    VkDescriptorPoolCreateInfo dpci = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, NULL, 0, 1, 1, &ps };
    VkDescriptorPool dpool; if (CreateDescriptorPool(dev, &dpci, NULL, &dpool)) FAIL("%s descriptor pool", ph);
    VkDescriptorSetAllocateInfo dsai = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, NULL, dpool, 1, &dsl };
    VkDescriptorSet set; if (AllocateDescriptorSets(dev, &dsai, &set)) FAIL("%s descriptor set", ph);
    VkDescriptorBufferInfo d0 = { buf, 0, N * 4 }, d1 = { buf, N * 4, 256 };
    VkWriteDescriptorSet w[2] = {
        { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, set, 0, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, NULL, &d0, NULL },
        { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, set, 1, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, NULL, &d1, NULL } };
    UpdateDescriptorSets(dev, 2, w, 0, NULL);
    VkShaderModule sm = VK_NULL_HANDLE;
    VkPipeline pipe; double t0;
    VkPipelineBinaryKHR bin = VK_NULL_HANDLE;
    void *kb = NULL, *db = NULL;
    if (!in) {
        VkShaderModuleCreateInfo smci = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, NULL, 0, k->size, k->spv };
        if (CreateShaderModule(dev, &smci, NULL, &sm)) FAIL("%s %s shader module", ph, k->name);
        VkPipelineCreateFlags2CreateInfoKHR fl = { VK_STRUCTURE_TYPE_PIPELINE_CREATE_FLAGS_2_CREATE_INFO_KHR, NULL,
                                                   VK_PIPELINE_CREATE_2_CAPTURE_DATA_BIT_KHR };
        VkComputePipelineCreateInfo cpci = { VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO, pb ? &fl : NULL, 0,
            { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_COMPUTE_BIT, sm, "main", NULL }, pl, VK_NULL_HANDLE, -1 };
        t0 = now_ms();
        if ((r = CreateComputePipelines(dev, VK_NULL_HANDLE, 1, &cpci, NULL, &pipe))) FAIL("%s %s pipeline from SPIR-V %d", ph, k->name, r);
        printf("%s %s pipeline from SPIR-V created in %.3f ms\n", ph, k->name, now_ms() - t0);
    } else if (getenv("NVG_PB_API") && atoi(getenv("NVG_PB_API"))) {
        char path[512]; size_t dn = 0;
        snprintf(path, sizeof path, "%s.bin", in); db = load(path, &dn);
        static uint8_t scratch[1 << 20]; size_t ucn = 0; uint32_t local[3], tg = 0;
        const uint8_t *uc = db ? api_nvuc(db, dn, scratch, sizeof scratch, &ucn, local, &tg) : NULL;
        if (!uc) FAIL("P15 NVuc of %s", path);
        if (!api_create(dev, gdpa)) FAIL("P15 context");
        /* the layout's id from the create infos it was made from: equal layouts made apart share their keys (pb26 c1
         * keyed them by handle and donated twice) */
        const VkDescriptorSetLayoutCreateInfo *sl[1] = { &dlci }; struct nvg_s3_id lid; nvg_s3_layout_id(1, sl, 1, &pcr, &lid);
        VkComputePipelineCreateInfo ci = { VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO, NULL, 0,
            { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_COMPUTE_BIT, VK_NULL_HANDLE, "main", NULL },
            pl, VK_NULL_HANDLE, -1 };
        t0 = now_ms();
        r = nvg_s3_compute_pipeline(api_ctx, &ci, &lid, uc, ucn, local, tg, &pipe);
        printf("P15 compute pipeline from %s's NVuc (%zu bytes, local %u,%u,%u)\n", in, ucn, local[0], local[1], local[2]);
        api_report("compute pipeline", 0, r, now_ms() - t0);
        if (r) return 1;
    } else {
        VkComputePipelineCreateInfo like = { VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO, NULL, 0,
            { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_COMPUTE_BIT, VK_NULL_HANDLE, "main", NULL },
            pl, VK_NULL_HANDLE, -1 };
        if (donate_like(dev, gdpa, "P8", &like, NULL)) FAIL("P8 donate_like");
        char path[512]; size_t kn = 0, dn = 0;
        snprintf(path, sizeof path, "%s.key", in); kb = load(path, &kn);
        snprintf(path, sizeof path, "%s.bin", in); db = load(path, &dn);
        if (!kb || !db || kn > VK_MAX_PIPELINE_BINARY_KEY_SIZE_KHR) FAIL("P8 read %s.{key,bin}", in);
        donor_key("P8", kb, kn);
        VkPipelineBinaryKeyKHR k = { VK_STRUCTURE_TYPE_PIPELINE_BINARY_KEY_KHR, NULL, (uint32_t)kn };
        memcpy(k.key, kb, kn);
        scan("P8 input", db, dn);
        VkPipelineBinaryDataKHR dd = { dn, db };
        VkPipelineBinaryKeysAndDataKHR kd = { 1, &k, &dd };
        VkPipelineBinaryHandlesInfoKHR h = { VK_STRUCTURE_TYPE_PIPELINE_BINARY_HANDLES_INFO_KHR, NULL, 1, &bin };
        VkPipelineBinaryCreateInfoKHR bc = { VK_STRUCTURE_TYPE_PIPELINE_BINARY_CREATE_INFO_KHR, NULL, &kd, VK_NULL_HANDLE, NULL };
        VkPipelineBinaryInfoKHR pbi = { VK_STRUCTURE_TYPE_PIPELINE_BINARY_INFO_KHR, NULL, 1, &bin };
        VkComputePipelineCreateInfo cpci = { VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO, &pbi, 0,
            { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_COMPUTE_BIT, VK_NULL_HANDLE, "main", NULL },
            pl, VK_NULL_HANDLE, -1 };
        if (getenv("NVG_PB_KEYTEST") && atoi(getenv("NVG_PB_KEYTEST"))) {
            /* P10 (pb9/pb10): which key the driver takes for this binary. The key vkGetPipelineKeyKHR gives for inj.comp's
             * create info (its SPIR-V module: pb9 asked with no module, which is invalid usage and crashed in the
             * driver's null-module path), then the file's key with one byte changed at a time: each is a binary and a
             * pipeline created and destroyed, never dispatched */
            VkShaderModuleCreateInfo ksm = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, NULL, 0, sizeof inj_spv, inj_spv };
            VkShaderModule km = VK_NULL_HANDLE;
            if (CreateShaderModule(dev, &ksm, NULL, &km)) FAIL("P10 shader module");
            VkComputePipelineCreateInfo bare = cpci; bare.pNext = NULL; bare.stage.module = km;
            VkPipelineCreateInfoKHR pci = { VK_STRUCTURE_TYPE_PIPELINE_CREATE_INFO_KHR, &bare };
            VkPipelineBinaryKeyKHR ck = { VK_STRUCTURE_TYPE_PIPELINE_BINARY_KEY_KHR };
            r = pb->key ? pb->key(dev, &pci, &ck) : VK_ERROR_EXTENSION_NOT_PRESENT;
            printf("P10 create-info key (inj.comp) rc=%d ", r); hex("key", ck.key, ck.keySize);
            VkPipelineBinaryKeyKHR cand[8]; const char *what[8]; int nc = 0;
            if (!r) { cand[nc] = ck; what[nc++] = "create-info"; }
            static const int flip[] = { 0, 7, 8, 15, 16, 19 };
            for (size_t f = 0; f < sizeof flip / sizeof flip[0] && nc < 8; f++)
                if ((uint32_t)flip[f] < k.keySize) { cand[nc] = k; cand[nc].key[flip[f]] ^= 0x01; what[nc++] = "flip"; }
            for (int i = 0; i < nc; i++) {
                VkPipelineBinaryDataKHR d2 = { dn, db };
                VkPipelineBinaryKeysAndDataKHR kd2 = { 1, &cand[i], &d2 };
                VkPipelineBinaryKHR b2 = VK_NULL_HANDLE;
                VkPipelineBinaryHandlesInfoKHR h2 = { VK_STRUCTURE_TYPE_PIPELINE_BINARY_HANDLES_INFO_KHR, NULL, 1, &b2 };
                VkPipelineBinaryCreateInfoKHR bc2 = { VK_STRUCTURE_TYPE_PIPELINE_BINARY_CREATE_INFO_KHR, NULL, &kd2, VK_NULL_HANDLE, NULL };
                VkResult rb = pb->create(dev, &bc2, NULL, &h2), rp = VK_ERROR_UNKNOWN;
                if (!rb) {
                    VkPipelineBinaryInfoKHR pbi2 = { VK_STRUCTURE_TYPE_PIPELINE_BINARY_INFO_KHR, NULL, 1, &b2 };
                    VkComputePipelineCreateInfo c2 = cpci; c2.pNext = &pbi2;
                    VkPipeline p2 = VK_NULL_HANDLE;
                    rp = CreateComputePipelines(dev, VK_NULL_HANDLE, 1, &c2, NULL, &p2);
                    if (!rp) DestroyPipeline(dev, p2, NULL);
                    pb->destroy(dev, b2, NULL);
                }
                printf("P10 key %d (%s) binary rc=%d pipeline rc=%d ", i, what[i], rb, rp);
                hex("key", cand[i].key, cand[i].keySize);
            }
            fflush(stdout);
            (void)km;   /* destroyed with the device */
        }
        if ((r = pb->create(dev, &bc, NULL, &h))) { printf("P8 binary from %s rc=%d\n", in, r); return 1; }
        t0 = now_ms();
        r = CreateComputePipelines(dev, VK_NULL_HANDLE, 1, &cpci, NULL, &pipe);
        printf("P8 pipeline from %s (no SPIR-V module) rc=%d in %.3f ms\n", in, r, now_ms() - t0);
        if (r) return 1;
    }
    VkCommandBufferAllocateInfo cai = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, NULL, c->pool, 0, 1 };
    VkCommandBuffer cmd; if (c->AllocateCommandBuffers(dev, &cai, &cmd)) FAIL("%s command buffer", ph);
    VkCommandBufferBeginInfo cbi = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, NULL, 1, NULL };
    c->BeginCommandBuffer(cmd, &cbi);
    c->CmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pipe);
    c->CmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pl, 0, 1, &set, 0, NULL);
    uint32_t region[12] = { N, 1, 1, 0, 0, 0, 0, 0, 0, N / 64, 1, 1 };   /* threads and groups per grid; zero bases */
    c->CmdPushConstants(cmd, pl, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof region, region);
    c->CmdDispatch(cmd, N / 64, 1, 1);
    VkMemoryBarrier mb = { VK_STRUCTURE_TYPE_MEMORY_BARRIER, NULL, VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_HOST_READ_BIT };
    c->CmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &mb, 0, NULL, 0, NULL);
    c->EndCommandBuffer(cmd);
    VkFenceCreateInfo fci = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
    VkFence fence; if (c->CreateFence(dev, &fci, NULL, &fence)) FAIL("%s fence", ph);
    VkSubmitInfo si = { VK_STRUCTURE_TYPE_SUBMIT_INFO, NULL, 0, NULL, NULL, 1, &cmd, 0, NULL };
    if ((r = c->QueueSubmit(c->q, 1, &si, fence))) UNCERTAIN("%s submit %d", ph, r);
    if ((r = c->WaitForFences(dev, 1, &fence, VK_TRUE, 5000000000ull))) UNCERTAIN("%s fence %d", ph, r);
    c->DestroyFence(dev, fence, NULL); c->FreeCommandBuffers(dev, c->pool, 1, &cmd);
    uint32_t ok = 0, first_bad = UINT32_MAX;
    for (uint32_t i = 0; i < N; i++) { if (ptr[i] == k->want(i) + bias) ok++; else if (first_bad == UINT32_MAX) first_bad = i; }
    printf("%s %s dispatch (expected %s + %u): %u/%u words", ph, k->name, k == &k_inj ? "g*3 + 1" : "its own word", bias, ok, N);
    if (first_bad != UINT32_MAX) printf(" (first wrong word %u = %u)", first_bad, ptr[first_bad]);
    printf("\n");
    if (!in && pb) {   /* export what ran */
        VkPipelineBinaryHandlesInfoKHR hi = { VK_STRUCTURE_TYPE_PIPELINE_BINARY_HANDLES_INFO_KHR, NULL, 1, &bin };
        VkPipelineBinaryCreateInfoKHR bci = { VK_STRUCTURE_TYPE_PIPELINE_BINARY_CREATE_INFO_KHR, NULL, NULL, pipe, NULL };
        uint32_t nb = 0;
        hi.pPipelineBinaries = NULL;
        if ((r = pb->create(dev, &bci, NULL, &hi)) || (nb = hi.pipelineBinaryCount) != 1) FAIL("%s binaries rc=%d count %u", ph, r, nb);
        hi.pPipelineBinaries = &bin;
        if ((r = pb->create(dev, &bci, NULL, &hi))) FAIL("%s create binary %d", ph, r);
        VkPipelineBinaryDataInfoKHR di = { VK_STRUCTURE_TYPE_PIPELINE_BINARY_DATA_INFO_KHR, NULL, bin };
        VkPipelineBinaryKeyKHR key = { VK_STRUCTURE_TYPE_PIPELINE_BINARY_KEY_KHR };
        size_t sz = 0; void *data = NULL;
        if ((r = pb->data(dev, &di, &key, &sz, NULL)) || !(data = malloc(sz)) || (r = pb->data(dev, &di, &key, &sz, data)))
            FAIL("%s binary data %d", ph, r);
        char kn[64], bn[64];
        snprintf(kn, sizeof kn, "%s-0.key", k->name); snprintf(bn, sizeof bn, "%s-0.bin", k->name);
        printf("%s %s ", ph, k->name); hex("binary key", key.key, key.keySize);
        scan(ph, data, sz);
        if (save(kn, key.key, key.keySize) || save(bn, data, sz)) FAIL("write %s", bn);
        free(data);
        VkReleaseCapturedPipelineDataInfoKHR rel = { VK_STRUCTURE_TYPE_RELEASE_CAPTURED_PIPELINE_DATA_INFO_KHR, NULL, pipe };
        pb->release(dev, &rel, NULL);
    }
    if (bin) pb->destroy(dev, bin, NULL);
    DestroyPipeline(dev, pipe, NULL);
    free(kb); free(db);
    return ok == N ? 0 : 1;
}

/* P19 (pb40, NVG_PB_NVGL=1 | 2): NVGMetal's compute pipeline layout exactly as metal/core/nvg_device.c makes it (claude/
 * nvgmetal-m3 790f0fc): set 0 = { binding 640, UNIFORM_BUFFER_DYNAMIC, count 1, COMPUTE }, one push range { COMPUTE, 0,
 * 48 }; the device with timelineSemaphore, synchronization2, bufferDeviceAddress, shaderInt64 and pipelineBinaries. The
 * table lives in a host-visible upload buffer, range 256, at a dynamic offset of max(256, minUniformBufferOffsetAlignment);
 * entries 0, 1, 2 are the device addresses of i (i[g] = 7g + 3), o and {mul, add} = {3, 11}; the push words are the
 * dispatch region (threads per grid 4096,1,1; bases 0; threadgroups per grid 64,1,1). Each pipeline is dispatched once
 * and every word of o checked.
 *   1: nvgl.comp and nvgls.comp from SPIR-V (the oracle: under the air2nvvm hook with NVG_AIR2NVVM_LOWERDUMP=1 the round
 *      captures the driver's GLVC and Lower's layout entries of this layout, for tools/derive_resolved.py)
 *   3: 1 with each pipeline exported (pb40c, p19_export), and the compute donor on this layout
 *   2: (NVG_PB_SHADER build) the kernels NVG_PB_ENTRIES of NVG_PB_AIR through nvg_shader_compute_pipeline, with the
 *      resolved record words from NVG_PB_LR_RULES and NVG_PB_LR_LAYOUT (nvg_shader_set_compute_layout), twice (the second
 *      must reuse the cached key); entry names ending in "Shared" are checked as nvgls.comp, the others as nvgl.comp */
struct nvgl { VkPipelineLayout pl; VkDescriptorSet set; uint32_t dyn; uint32_t *io; };
static int nvgl_run(struct ctx *c, const struct nvgl *v, const char *ph, VkPipeline pipe, int shared) {
    VkResult r;
    uint32_t *in = v->io, *o = v->io + N;
    for (uint32_t i = 0; i < N; i++) { in[i] = 7 * i + 3; o[i] = 0x5a5a5a5au; }
    VkCommandBufferAllocateInfo cai = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, NULL, c->pool, 0, 1 };
    VkCommandBuffer cmd; if (c->AllocateCommandBuffers(c->dev, &cai, &cmd)) FAIL("%s command buffer", ph);
    VkCommandBufferBeginInfo cbi = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, NULL, 1, NULL };
    c->BeginCommandBuffer(cmd, &cbi);
    c->CmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pipe);
    c->CmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, v->pl, 0, 1, &v->set, 1, &v->dyn);
    uint32_t pc[12] = { N, 1, 1, 0, 0, 0, 0, 0, 0, N / 64, 1, 1 };
    c->CmdPushConstants(cmd, v->pl, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof pc, pc);
    c->CmdDispatch(cmd, N / 64, 1, 1);
    VkMemoryBarrier mb = { VK_STRUCTURE_TYPE_MEMORY_BARRIER, NULL, VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_HOST_READ_BIT };
    c->CmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &mb, 0, NULL, 0, NULL);
    c->EndCommandBuffer(cmd);
    VkFenceCreateInfo fci = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
    VkFence fence; if (c->CreateFence(c->dev, &fci, NULL, &fence)) FAIL("%s fence", ph);
    VkSubmitInfo si = { VK_STRUCTURE_TYPE_SUBMIT_INFO, NULL, 0, NULL, NULL, 1, &cmd, 0, NULL };
    if ((r = c->QueueSubmit(c->q, 1, &si, fence))) UNCERTAIN("%s submit %d", ph, r);
    if ((r = c->WaitForFences(c->dev, 1, &fence, VK_TRUE, 5000000000ull))) UNCERTAIN("%s fence %d", ph, r);
    c->DestroyFence(c->dev, fence, NULL); c->FreeCommandBuffers(c->dev, c->pool, 1, &cmd);
    uint32_t ok = 0, first_bad = UINT32_MAX;
    for (uint32_t g = 0; g < N; g++) {
        uint32_t src = shared ? (g & ~63u) + 63 - (g & 63) : g;
        if (o[g] == in[src] * 3 + 11) ok++; else if (first_bad == UINT32_MAX) first_bad = g;
    }
    printf("%s dispatch (%s): %u/%u words", ph, shared ? "i[reversed in the group]*3 + 11" : "i[g]*3 + 11", ok, N);
    if (first_bad != UINT32_MAX) printf(" (first wrong word %u = 0x%08x)", first_bad, o[first_bad]);
    printf("\n");
    return ok == N ? 0 : 1;
}
/* P19 mode 3 (pb40c): mode 1 with CAPTURE_DATA, each pipeline exported as <name>-0.{key,bin} after its dispatch, plus
 * nvg_s3_keys' compute donor on the same layout (created and exported, never dispatched): the driver's own state block
 * for a pipeline that reads the dynamic uniform buffer's bank, which nvg_s3_state_compute (pb2-pb8: storage buffers
 * only) may not reproduce. pb40b's nvglTable from AIR faulted (Xid 13, MMU) with that state block. */
static int p19_export(VkDevice dev, const struct pbfns *pb, const char *name, VkPipeline pipe) {
    VkResult r; VkPipelineBinaryKHR bin = VK_NULL_HANDLE;
    VkPipelineBinaryHandlesInfoKHR hi = { VK_STRUCTURE_TYPE_PIPELINE_BINARY_HANDLES_INFO_KHR, NULL, 1, NULL };
    VkPipelineBinaryCreateInfoKHR bci = { VK_STRUCTURE_TYPE_PIPELINE_BINARY_CREATE_INFO_KHR, NULL, NULL, pipe, NULL };
    if ((r = pb->create(dev, &bci, NULL, &hi)) || hi.pipelineBinaryCount != 1) FAIL("P19 %s binaries rc=%d count %u", name, r, hi.pipelineBinaryCount);
    hi.pPipelineBinaries = &bin;
    if ((r = pb->create(dev, &bci, NULL, &hi))) FAIL("P19 %s create binary %d", name, r);
    VkPipelineBinaryDataInfoKHR di = { VK_STRUCTURE_TYPE_PIPELINE_BINARY_DATA_INFO_KHR, NULL, bin };
    VkPipelineBinaryKeyKHR key = { VK_STRUCTURE_TYPE_PIPELINE_BINARY_KEY_KHR };
    size_t sz = 0; void *data = NULL;
    if ((r = pb->data(dev, &di, &key, &sz, NULL)) || !(data = malloc(sz)) || (r = pb->data(dev, &di, &key, &sz, data)))
        FAIL("P19 %s binary data %d", name, r);
    char kn[64], bn[64]; snprintf(kn, sizeof kn, "%s-0.key", name); snprintf(bn, sizeof bn, "%s-0.bin", name);
    printf("P19 %s exported %zu bytes ", name, sz); hex("key", key.key, key.keySize);
    if (save(kn, key.key, key.keySize) || save(bn, data, sz)) FAIL("P19 write %s", bn);
    free(data);
    VkReleaseCapturedPipelineDataInfoKHR rel = { VK_STRUCTURE_TYPE_RELEASE_CAPTURED_PIPELINE_DATA_INFO_KHR, NULL, pipe };
    pb->release(dev, &rel, NULL);
    pb->destroy(dev, bin, NULL);
    return 0;
}
static int p19(struct ctx *c, PFN_vkGetDeviceProcAddr gdpa, const VkPhysicalDeviceMemoryProperties *mp, const struct pbfns *pb, int mode) {
    VkDevice dev = c->dev; VkResult r;
#define E(n) PFN_vk##n n = (PFN_vk##n)gdpa(dev, "vk" #n); if (!n) FAIL("missing vk" #n);
    E(CreateBuffer) E(GetBufferMemoryRequirements) E(AllocateMemory) E(BindBufferMemory) E(MapMemory) E(GetBufferDeviceAddress)
    E(CreateDescriptorSetLayout) E(CreatePipelineLayout) E(CreateDescriptorPool) E(AllocateDescriptorSets) E(UpdateDescriptorSets)
    E(CreateShaderModule) E(CreateComputePipelines) E(DestroyPipeline)
#undef E
    /* i, o and {mul, add}: one buffer by device address (SHADER_DEVICE_ADDRESS, memory DEVICE_ADDRESS, as NVGMetal) */
    VkBufferCreateInfo bi = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, NULL, 0, 2 * N * 4 + 256,
        VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT, 0, 0, NULL };
    VkBuffer buf; if (CreateBuffer(dev, &bi, NULL, &buf)) FAIL("P19 buffer");
    VkMemoryRequirements req; GetBufferMemoryRequirements(dev, buf, &req);
    uint32_t mt = UINT32_MAX;
    for (uint32_t i = 0; i < mp->memoryTypeCount; i++)
        if ((req.memoryTypeBits & (1u << i)) && (mp->memoryTypes[i].propertyFlags & 6) == 6) { mt = i; break; }
    VkMemoryAllocateFlagsInfo maf = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO, NULL, VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT, 0 };
    VkMemoryAllocateInfo mai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, &maf, req.size, mt };
    VkDeviceMemory mem; uint32_t *io;
    if (mt == UINT32_MAX || AllocateMemory(dev, &mai, NULL, &mem) || BindBufferMemory(dev, buf, mem, 0) ||
        MapMemory(dev, mem, 0, bi.size, 0, (void **)&io)) FAIL("P19 buffer memory");
    VkBufferDeviceAddressInfo bda = { VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO, NULL, buf };
    VkDeviceAddress base = GetBufferDeviceAddress(dev, &bda);
    io[2 * N] = 3; io[2 * N + 1] = 11;
    /* the upload buffer: the table at the dynamic offset, range 256 */
    uint32_t dyn = (uint32_t)api_props.limits.minUniformBufferOffsetAlignment;
    if (dyn < 256) dyn = 256;
    VkBufferCreateInfo ui = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, NULL, 0, (VkDeviceSize)dyn + 256, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, 0, 0, NULL };
    VkBuffer ub; if (CreateBuffer(dev, &ui, NULL, &ub)) FAIL("P19 upload buffer");
    GetBufferMemoryRequirements(dev, ub, &req);
    uint32_t ut = UINT32_MAX;
    for (uint32_t i = 0; i < mp->memoryTypeCount; i++)
        if ((req.memoryTypeBits & (1u << i)) && (mp->memoryTypes[i].propertyFlags & 6) == 6) { ut = i; break; }
    VkMemoryAllocateInfo uai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, NULL, req.size, ut };
    VkDeviceMemory umem; uint8_t *up;
    if (ut == UINT32_MAX || AllocateMemory(dev, &uai, NULL, &umem) || BindBufferMemory(dev, ub, umem, 0) ||
        MapMemory(dev, umem, 0, ui.size, 0, (void **)&up)) FAIL("P19 upload memory");
    memset(up, 0, ui.size);
    uint64_t table[31] = { base, base + N * 4, base + 2 * N * 4 };
    memcpy(up + dyn, table, sizeof table);
    printf("P19 table at dynamic offset %u: i 0x%llx o 0x%llx p 0x%llx\n", dyn, (unsigned long long)table[0],
           (unsigned long long)table[1], (unsigned long long)table[2]);
    VkDescriptorSetLayoutBinding b = { 640, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1, VK_SHADER_STAGE_COMPUTE_BIT, NULL };
    VkDescriptorSetLayoutCreateInfo dlci = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, NULL, 0, 1, &b };
    VkDescriptorSetLayout dsl; if (CreateDescriptorSetLayout(dev, &dlci, NULL, &dsl)) FAIL("P19 set layout");
    VkPushConstantRange pcr = { VK_SHADER_STAGE_COMPUTE_BIT, 0, 48 };
    VkPipelineLayoutCreateInfo plci = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, NULL, 0, 1, &dsl, 1, &pcr };
    struct nvgl v = { VK_NULL_HANDLE, VK_NULL_HANDLE, dyn, io };
    if (CreatePipelineLayout(dev, &plci, NULL, &v.pl)) FAIL("P19 pipeline layout");
    VkDescriptorPoolSize ps = { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1 };
    VkDescriptorPoolCreateInfo dpci = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, NULL, 0, 1, 1, &ps };
    VkDescriptorPool dpool; if (CreateDescriptorPool(dev, &dpci, NULL, &dpool)) FAIL("P19 descriptor pool");
    VkDescriptorSetAllocateInfo dsai = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, NULL, dpool, 1, &dsl };
    if (AllocateDescriptorSets(dev, &dsai, &v.set)) FAIL("P19 descriptor set");
    VkDescriptorBufferInfo dbi = { ub, 0, 256 };
    VkWriteDescriptorSet w = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, v.set, 640, 0, 1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, NULL, &dbi, NULL };
    UpdateDescriptorSets(dev, 1, &w, 0, NULL);
    int bad = 0; double t0;
    if (mode == 3 && (!pb->create || !pb->data || !pb->release || !pb->destroy))
        FAIL("P19 mode 3 needs VK_KHR_pipeline_binary");
    if (mode == 1 || mode == 3) {
        static const struct { const char *name; const uint32_t *spv; size_t size; int shared; } k[3] = {
            { "nvgl", nvgl_spv, sizeof nvgl_spv, 0 }, { "nvgls", nvgls_spv, sizeof nvgls_spv, 1 },
            { "donor", nvg_s3_donor_c, sizeof nvg_s3_donor_c, -1 } };
        VkPipelineCreateFlags2CreateInfoKHR fl = { VK_STRUCTURE_TYPE_PIPELINE_CREATE_FLAGS_2_CREATE_INFO_KHR, NULL,
                                                   VK_PIPELINE_CREATE_2_CAPTURE_DATA_BIT_KHR };
        for (int i = 0; i < (mode == 3 ? 3 : 2); i++) {
            VkShaderModuleCreateInfo smci = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, NULL, 0, k[i].size, k[i].spv };
            VkShaderModule sm; if (CreateShaderModule(dev, &smci, NULL, &sm)) FAIL("P19 shader module");
            VkComputePipelineCreateInfo cpci = { VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO, mode == 3 ? &fl : NULL, 0,
                { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_COMPUTE_BIT, sm, "main", NULL }, v.pl, VK_NULL_HANDLE, -1 };
            VkPipeline pipe; t0 = now_ms();
            if ((r = CreateComputePipelines(dev, VK_NULL_HANDLE, 1, &cpci, NULL, &pipe))) FAIL("P19 %s pipeline %d", k[i].name, r);
            char ph[32]; snprintf(ph, sizeof ph, "P19 %s", k[i].name);
            printf("%s pipeline from SPIR-V created in %.3f ms\n", ph, now_ms() - t0);
            if (k[i].shared >= 0) bad |= nvgl_run(c, &v, ph, pipe, k[i].shared);
            if (mode == 3 && p19_export(dev, pb, k[i].name, pipe)) bad = 1;
            DestroyPipeline(dev, pipe, NULL);
        }
        return bad;
    }
#ifdef NVG_PB_SHADER
    const char *ap = getenv("NVG_PB_AIR"), *ents = getenv("NVG_PB_ENTRIES");
    size_t an = 0; uint8_t *air = ap ? load(ap, &an) : NULL;
    if (!air || !ents || !*ents) FAIL("P19 NVG_PB_AIR / NVG_PB_ENTRIES");
    struct nvg_s3_compiler *cc = inproc_cc();
    struct nvg_shader *sh = cc ? nvg_shader_create(cc, getenv("NVG_PB_TEMPLATES"), getenv("NVG_PB_DP_TEMPLATES"), 2) : NULL;
    if (!sh) FAIL("P19 nvg_shader_create (NVG_PB_TEMPLATES, NVG_PB_DP_TEMPLATES)");
    if (nvg_shader_set_compute_layout(sh, getenv("NVG_PB_LR_RULES"), getenv("NVG_PB_LR_LAYOUT")))
        FAIL("P19 nvg_shader_set_compute_layout (NVG_PB_LR_RULES, NVG_PB_LR_LAYOUT)");
    printf("P19 compute layout rules=%s entries=%s\n", getenv("NVG_PB_LR_RULES") ? getenv("NVG_PB_LR_RULES") : "none",
           getenv("NVG_PB_LR_LAYOUT") ? getenv("NVG_PB_LR_LAYOUT") : "none");
    if (!api_create(dev, gdpa)) FAIL("P15 context");
    const VkDescriptorSetLayoutCreateInfo *sets[1] = { &dlci };
    struct nvg_s3_id lid; nvg_s3_layout_id(1, sets, 1, &pcr, &lid);
    VkComputePipelineCreateInfo cpci = { VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO, NULL, 0,
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_COMPUTE_BIT, VK_NULL_HANDLE, "main", NULL }, v.pl,
        VK_NULL_HANDLE, -1 };
    char list[512]; snprintf(list, sizeof list, "%s", ents);
    for (char *save_p = NULL, *e = strtok_r(list, ",", &save_p); e; e = strtok_r(NULL, ",", &save_p)) {
        size_t el = strlen(e); int shared = el > 6 && !strcmp(e + el - 6, "Shared");
        struct nvg_shader_fn kf = { air, an, e, { 64, 1, 1 }, 0, NULL };
        for (int round = 0; round < 2; round++) {
            VkPipeline pipe; char *err = NULL; t0 = now_ms();
            r = nvg_shader_compute_pipeline(sh, api_ctx, &cpci, &lid, &kf, &pipe, &err);
            printf("P19 %s from AIR round %d rc=%d in %.3f ms%s%s\n", e, round, r, now_ms() - t0, err ? ": " : "", err ? err : "");
            free(err);
            api_report("shader compute pipeline", round, r, now_ms() - t0);
            if (r) { bad = 1; break; }
            char ph[160]; snprintf(ph, sizeof ph, "P19 %s round %d", e, round);
            bad |= nvgl_run(c, &v, ph, pipe, shared);
            DestroyPipeline(dev, pipe, NULL);
        }
    }
    nvg_shader_destroy(sh); free(air);
    return bad;
#else
    FAIL("P19 mode 2 needs a build with NVG_PB_SHADER (libair2nvvm)");
#endif
}

int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IONBF, 0);   /* phase lines and the hook's stderr lines interleave in the order they happen */
    const char *lib = argc > 1 ? argv[1] : "build/libnvg_vulkan.dylib";
    int nospirv = getenv("NVG_PB_NOSPIRV") && atoi(getenv("NVG_PB_NOSPIRV"));
    const char *in = getenv("NVG_PB_IN"), *injin = getenv("NVG_PB_INJ_IN");
    uint32_t injbias = getenv("NVG_PB_INJ_BIAS") ? (uint32_t)strtoul(getenv("NVG_PB_INJ_BIAS"), NULL, 0) : 0;
    /* NVG_PB_BIAS=n: pb.comp's pipelines are expected to write g*mul + add + n (P1..P5): set when the air2nvvm hook
     * substitutes a GLVC that adds n, or P5's binary carries such code (pb-inject-run.sh), so the check says whose
     * code ran (the push constants stay the same) */
    uint32_t bias = getenv("NVG_PB_BIAS") ? (uint32_t)strtoul(getenv("NVG_PB_BIAS"), NULL, 0) : 0;
    void *h = dlopen(lib, RTLD_NOW | RTLD_LOCAL);
    if (!h) FAIL("dlopen %s", dlerror());
    g_icd = h;
    VkResult (*neg)(uint32_t *) = (VkResult (*)(uint32_t *))dlsym(h, "vk_icdNegotiateLoaderICDInterfaceVersion");
    PFN_icd_gipa gipa = (PFN_icd_gipa)dlsym(h, "vk_icdGetInstanceProcAddr");
    if (!neg || !gipa) FAIL("exports");
    uint32_t v = 5; VkResult r = neg(&v);
    if (r) FAIL("negotiate %d", r);
    VkInstance inst = VK_NULL_HANDLE;
    PFN_vkCreateInstance CreateInstance = (PFN_vkCreateInstance)gipa(NULL, "vkCreateInstance");
    VkApplicationInfo ai = { VK_STRUCTURE_TYPE_APPLICATION_INFO, NULL, "xnu-nvg-pb", 1, "xnu-nvg", 1, VK_API_VERSION_1_3 };
    VkInstanceCreateInfo ici = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, NULL, 0, &ai, 0, NULL, 0, NULL };
    if (!CreateInstance || (r = CreateInstance(&ici, NULL, &inst)) || !inst) FAIL("vkCreateInstance %d", r);
#define I(n) PFN_vk##n n = (PFN_vk##n)gipa(inst, "vk" #n); if (!n) FAIL("missing vk" #n);
    I(EnumeratePhysicalDevices) I(GetPhysicalDeviceProperties2) I(GetPhysicalDeviceFeatures2) I(GetPhysicalDeviceQueueFamilyProperties)
    I(GetPhysicalDeviceMemoryProperties) I(CreateDevice) I(GetDeviceProcAddr)
    uint32_t n = 0; EnumeratePhysicalDevices(inst, &n, NULL);
    VkPhysicalDevice pd; if (n != 1) FAIL("physical count %u", n);
    EnumeratePhysicalDevices(inst, &n, &pd);

    /* P0 */
    VkPhysicalDeviceShaderObjectPropertiesEXT sop = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_OBJECT_PROPERTIES_EXT };
    VkPhysicalDevicePipelineBinaryPropertiesKHR pbp = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PIPELINE_BINARY_PROPERTIES_KHR, &sop };
    VkPhysicalDeviceDriverProperties drv = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES, &pbp };
    VkPhysicalDeviceProperties2 p2 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &drv };
    GetPhysicalDeviceProperties2(pd, &p2);
    api_props = p2.properties;
    printf("P0 device=%s vendor=0x%x id=0x%x driver=%s (%s) driverID=%d\n", p2.properties.deviceName, p2.properties.vendorID,
           p2.properties.deviceID, drv.driverName, drv.driverInfo, drv.driverID);
    /* NVG_PB_ANY_DEVICE=1 only for the CPU self-test of this probe against another ICD (lavapipe in the cloud) */
    if ((p2.properties.vendorID != 0x10de || p2.properties.deviceID != 0x2d83 || drv.driverID != VK_DRIVER_ID_NVIDIA_PROPRIETARY) &&
        !(getenv("NVG_PB_ANY_DEVICE") && atoi(getenv("NVG_PB_ANY_DEVICE"))))
        FAIL("not the proprietary NVIDIA driver on the RTX 5050");
    hex("P0 pipelineCacheUUID", p2.properties.pipelineCacheUUID, 16);
    hex("P0 shaderBinaryUUID", sop.shaderBinaryUUID, 16);
    printf("P0 shaderBinaryVersion=%u pipelineBinaryInternalCache=%u InternalCacheControl=%u PrefersInternalCache=%u "
           "PrecompiledInternalCache=%u CompressedData=%u\n", sop.shaderBinaryVersion, pbp.pipelineBinaryInternalCache,
           pbp.pipelineBinaryInternalCacheControl, pbp.pipelineBinaryPrefersInternalCache,
           pbp.pipelineBinaryPrecompiledInternalCache, pbp.pipelineBinaryCompressedData);
    VkPhysicalDeviceShaderObjectFeaturesEXT sof = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_OBJECT_FEATURES_EXT };
    VkPhysicalDevicePipelineBinaryFeaturesKHR pbf = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PIPELINE_BINARY_FEATURES_KHR, &sof };
    VkPhysicalDeviceMaintenance5FeaturesKHR m5 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MAINTENANCE_5_FEATURES_KHR, &pbf };
    VkPhysicalDeviceFeatures2 f2 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &m5 };
    GetPhysicalDeviceFeatures2(pd, &f2);
    printf("P0 features maintenance5=%u pipelineBinaries=%u shaderObject=%u\n", m5.maintenance5, pbf.pipelineBinaries, sof.shaderObject);
    int any = getenv("NVG_PB_ANY_DEVICE") && atoi(getenv("NVG_PB_ANY_DEVICE"));
    int pbok = m5.maintenance5 && pbf.pipelineBinaries;
    if (!pbok && !any) FAIL("pipelineBinaries or maintenance5 not supported");
    if (!pbok) printf("P0 self-test without pipeline binaries: P1 dispatch and P4 only\n");

    VkPhysicalDeviceMemoryProperties mp; GetPhysicalDeviceMemoryProperties(pd, &mp);
    uint32_t qn = 8; VkQueueFamilyProperties qf[8]; GetPhysicalDeviceQueueFamilyProperties(pd, &qn, qf);
    uint32_t fam = UINT32_MAX; for (uint32_t i = 0; i < qn; i++) if (qf[i].queueFlags & VK_QUEUE_COMPUTE_BIT) { fam = i; break; }
    if (fam == UINT32_MAX) FAIL("no compute family");
    /* only the features this probe uses: maintenance5, pipelineBinaries, shaderObject when supported */
    VkPhysicalDeviceShaderObjectFeaturesEXT sof_on = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_OBJECT_FEATURES_EXT, NULL, VK_TRUE };
    VkPhysicalDevicePipelineBinaryFeaturesKHR pbf_on = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PIPELINE_BINARY_FEATURES_KHR,
                                                          sof.shaderObject ? &sof_on : NULL, VK_TRUE };
    VkPhysicalDeviceMaintenance5FeaturesKHR m5_on = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MAINTENANCE_5_FEATURES_KHR,
                                                      pbok ? (void *)&pbf_on : sof.shaderObject ? (void *)&sof_on : NULL, VK_TRUE };
    const char *exts[4]; uint32_t nexts = 0;
    if (m5.maintenance5) exts[nexts++] = "VK_KHR_maintenance5";
    if (pbok) exts[nexts++] = "VK_KHR_pipeline_binary";
    if (sof.shaderObject) exts[nexts++] = "VK_EXT_shader_object";
    float prio = 1; VkDeviceQueueCreateInfo qci = { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, NULL, 0, fam, 1, &prio };
    VkDeviceCreateInfo dci = { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, m5.maintenance5 ? (void *)&m5_on : NULL, 0, 1, &qci, 0, NULL,
                               nexts, exts, NULL };
    /* P16 (NVG_PB_GFX=6, 7) and P15 mesh (=9) only: VK_EXT_mesh_shader with meshShader, nothing else changes for the other phases */
    VkPhysicalDeviceMeshShaderFeaturesEXT msf_on = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MESH_SHADER_FEATURES_EXT, NULL, VK_FALSE, VK_TRUE };
    if (getenv("NVG_PB_GFX") && (atoi(getenv("NVG_PB_GFX")) == 6 || atoi(getenv("NVG_PB_GFX")) == 7 || atoi(getenv("NVG_PB_GFX")) == 9 ||
                                 (atoi(getenv("NVG_PB_GFX")) == 10 && getenv("NVG_PB_MESH_SET") && *getenv("NVG_PB_MESH_SET")))) {
        msf_on.pNext = (void *)dci.pNext; dci.pNext = &msf_on;
        exts[nexts++] = "VK_EXT_mesh_shader"; dci.enabledExtensionCount = nexts;
    }
    /* pb35 (NVG_PB_MESH_SET=task|clip|prim): the task stage, and the core features gmc.mesh (ClipDistance) and gp.frag
     * (a fragment reading gl_PrimitiveID: Geometry) declare */
    VkPhysicalDeviceFeatures mf_on = { 0 };
    if (getenv("NVG_PB_MESH_SET") && *getenv("NVG_PB_MESH_SET")) {
        msf_on.taskShader = !strcmp(getenv("NVG_PB_MESH_SET"), "task");
        mf_on.shaderClipDistance = mf_on.geometryShader = VK_TRUE; dci.pEnabledFeatures = &mf_on;
    }
    /* P17 (NVG_PB_GFX=8) only: dynamic rendering, and the core features its configurations use */
    VkPhysicalDeviceDynamicRenderingFeatures drf_on = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DYNAMIC_RENDERING_FEATURES, NULL, VK_TRUE };
    VkPhysicalDeviceFeatures cf_on = { 0 };
    if (getenv("NVG_PB_GFX") && atoi(getenv("NVG_PB_GFX")) == 8) {
        drf_on.pNext = (void *)dci.pNext; dci.pNext = &drf_on;
        cf_on.independentBlend = cf_on.logicOp = cf_on.sampleRateShading = VK_TRUE; dci.pEnabledFeatures = &cf_on;
    }
    /* P19 (NVG_PB_NVGL, pb40) only: the features NVGMetal's device enables (metal/core/nvg_device.c) */
    VkPhysicalDeviceVulkan13Features v13_on = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES };
    VkPhysicalDeviceVulkan12Features v12_on = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, &v13_on };
    VkPhysicalDeviceFeatures nf_on = { 0 };
    if (getenv("NVG_PB_NVGL") && atoi(getenv("NVG_PB_NVGL"))) {
        v12_on.timelineSemaphore = v12_on.bufferDeviceAddress = VK_TRUE; v13_on.synchronization2 = VK_TRUE;
        v13_on.pNext = (void *)dci.pNext; dci.pNext = &v12_on;
        nf_on.shaderInt64 = VK_TRUE; dci.pEnabledFeatures = &nf_on;
    }
    struct ctx c = {0};
    if ((r = CreateDevice(pd, &dci, NULL, &c.dev)) || !c.dev) FAIL("vkCreateDevice %d", r);
    VkDevice dev = c.dev;
#define D(n) PFN_vk##n n = (PFN_vk##n)GetDeviceProcAddr(dev, "vk" #n); if (!n) FAIL("missing vk" #n);
    D(GetDeviceQueue) D(CreateBuffer) D(GetBufferMemoryRequirements) D(AllocateMemory) D(BindBufferMemory) D(MapMemory)
    D(CreateCommandPool) D(AllocateCommandBuffers) D(BeginCommandBuffer) D(EndCommandBuffer) D(CmdBindPipeline)
    D(CmdBindDescriptorSets) D(CmdPushConstants) D(CmdDispatch) D(CmdPipelineBarrier) D(CreateFence) D(QueueSubmit)
    D(WaitForFences) D(DestroyFence) D(FreeCommandBuffers) D(CreateShaderModule) D(CreateDescriptorSetLayout)
    D(CreatePipelineLayout) D(CreateDescriptorPool) D(AllocateDescriptorSets) D(UpdateDescriptorSets)
    D(CreateComputePipelines) D(DestroyPipeline) D(DestroyDevice)
#define O(n) PFN_vk##n n = (PFN_vk##n)GetDeviceProcAddr(dev, "vk" #n); if (pbok && !n) FAIL("missing vk" #n);
    O(CreatePipelineBinariesKHR) O(GetPipelineKeyKHR) O(GetPipelineBinaryDataKHR) O(ReleaseCapturedPipelineDataKHR)
    O(DestroyPipelineBinaryKHR)
    c.AllocateCommandBuffers = AllocateCommandBuffers; c.BeginCommandBuffer = BeginCommandBuffer; c.EndCommandBuffer = EndCommandBuffer;
    c.CmdBindPipeline = CmdBindPipeline; c.CmdBindDescriptorSets = CmdBindDescriptorSets; c.CmdPushConstants = CmdPushConstants;
    c.CmdDispatch = CmdDispatch; c.CmdPipelineBarrier = CmdPipelineBarrier; c.CreateFence = CreateFence; c.QueueSubmit = QueueSubmit;
    c.WaitForFences = WaitForFences; c.DestroyFence = DestroyFence; c.FreeCommandBuffers = FreeCommandBuffers;
    GetDeviceQueue(dev, fam, 0, &c.q);

    VkBufferCreateInfo bi = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, NULL, 0, N * 4, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, 0, 0, NULL };
    if (CreateBuffer(dev, &bi, NULL, &c.buf)) FAIL("buffer");
    VkMemoryRequirements req; GetBufferMemoryRequirements(dev, c.buf, &req);
    uint32_t mt = UINT32_MAX;
    for (uint32_t i = 0; i < mp.memoryTypeCount; i++)
        if ((req.memoryTypeBits & (1u << i)) && (mp.memoryTypes[i].propertyFlags & 6) == 6) { mt = i; break; }
    VkMemoryAllocateInfo mai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, NULL, req.size, mt };
    if (mt == UINT32_MAX || AllocateMemory(dev, &mai, NULL, &c.mem) || BindBufferMemory(dev, c.buf, c.mem, 0)) FAIL("memory");
    if (MapMemory(dev, c.mem, 0, N * 4, 0, (void **)&c.ptr)) FAIL("map");
    VkCommandPoolCreateInfo pci = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, NULL, 0, fam };
    if (CreateCommandPool(dev, &pci, NULL, &c.pool)) FAIL("command pool");
    VkDescriptorSetLayoutBinding b0 = { 0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, NULL };
    VkDescriptorSetLayoutCreateInfo dlci = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, NULL, 0, 1, &b0 };
    if (CreateDescriptorSetLayout(dev, &dlci, NULL, &c.dsl)) FAIL("set layout");
    VkPushConstantRange pcr = { VK_SHADER_STAGE_COMPUTE_BIT, 0, 8 };
    VkPipelineLayoutCreateInfo plci = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, NULL, 0, 1, &c.dsl, 1, &pcr };
    if (CreatePipelineLayout(dev, &plci, NULL, &c.pl)) FAIL("pipeline layout");
    VkDescriptorPoolSize ps = { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1 };
    VkDescriptorPoolCreateInfo dpci = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, NULL, 0, 1, 1, &ps };
    VkDescriptorPool dpool; if (CreateDescriptorPool(dev, &dpci, NULL, &dpool)) FAIL("descriptor pool");
    VkDescriptorSetAllocateInfo dsai = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, NULL, dpool, 1, &c.dsl };
    if (AllocateDescriptorSets(dev, &dsai, &c.set)) FAIL("descriptor set");
    VkDescriptorBufferInfo dbi = { c.buf, 0, VK_WHOLE_SIZE };
    VkWriteDescriptorSet wds = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, c.set, 0, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, NULL, &dbi, NULL };
    UpdateDescriptorSets(dev, 1, &wds, 0, NULL);
    VkShaderModuleCreateInfo smci = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, NULL, 0, sizeof pb_spv, pb_spv };
    VkShaderModule sm; if (CreateShaderModule(dev, &smci, NULL, &sm)) FAIL("shader module");
    int bad = 0;
    double t0;

    /* global key: changes with anything the driver folds into every binary */
    if (pbok) {
        VkPipelineBinaryKeyKHR gkey = { VK_STRUCTURE_TYPE_PIPELINE_BINARY_KEY_KHR };
        r = GetPipelineKeyKHR(dev, NULL, &gkey);
        printf("P1 global key rc=%d size=%u\n", r, gkey.keySize);
        if (!r) hex("P1 global key", gkey.key, gkey.keySize);
    } else if (in || injin) FAIL("NVG_PB_IN and NVG_PB_INJ_IN need pipeline binaries");
    struct pbfns pbfn = { CreatePipelineBinariesKHR, GetPipelineBinaryDataKHR, ReleaseCapturedPipelineDataKHR, DestroyPipelineBinaryKHR,
                          GetPipelineKeyKHR };
    if (getenv("NVG_PB_DONOR_SLOTS")) donor_slots = (unsigned)strtoul(getenv("NVG_PB_DONOR_SLOTS"), NULL, 0);
    if (getenv("NVG_PB_DONOR") && atoi(getenv("NVG_PB_DONOR"))) {
        /* P13 (pb19): 1 = donate the keys in this process (nvg_s3_keys_donate) and write donor.keys and donor-<slot>.key;
         * 2 = read donor.keys of an earlier process (or boot) and check it against this driver's global key. Then the
         * other branches below run with those keys in place of their files' keys */
        int mode = atoi(getenv("NVG_PB_DONOR")); VkResult vr = VK_SUCCESS; int st;
        if (!pbok) FAIL("P13 needs pipeline binaries");
        t0 = now_ms();
        donor_mode = mode;
        if (mode == 1 || mode == 3) {
            st = nvg_s3_keys_donate(dev, GetDeviceProcAddr, &donor_keys, &vr);
            printf("P13 donate rc=%d vk=%d in %.3f ms\n", st, vr, now_ms() - t0);
            if (st) FAIL("P13 donate %d", st);
            uint8_t file[128]; size_t fn = nvg_s3_keys_serialize(&donor_keys, file, sizeof file);
            if (fn > sizeof file || save("donor.keys", file, fn)) FAIL("P13 write donor.keys");
            for (int i = 0; i < NVG_S3_KEY_COUNT; i++) {
                if (!nvg_s3_keys_has(&donor_keys, i)) continue;   /* the mesh key: only from a mesh template */
                char kn[32]; snprintf(kn, sizeof kn, "donor-%u.key", (unsigned)donor_keys.key[i][16]);
                if (save(kn, donor_keys.key[i], NVG_S3_KEY_SIZE)) FAIL("P13 write %s", kn);
            }
        } else {
            struct nvg_s3_keys now; size_t fn = 0; uint8_t *file = load("donor.keys", &fn);
            if (!file) FAIL("P13 read donor.keys");
            if ((st = nvg_s3_keys_global(dev, GetDeviceProcAddr, &now, &vr))) FAIL("P13 global key %d vk=%d", st, vr);
            st = nvg_s3_keys_parse(file, fn, &now, &donor_keys); free(file);
            printf("P13 donor.keys parse rc=%d (4 = stale: another global key)\n", st);
            if (st) FAIL("P13 donor.keys %d", st);
        }
        hex("P13 global", donor_keys.global, donor_keys.global_size);
        for (int i = 0; i < NVG_S3_KEY_COUNT; i++) { char l[32]; snprintf(l, sizeof l, "P13 key %d", i); hex(l, donor_keys.key[i], NVG_S3_KEY_SIZE); }
        have_donor = 1;
    }
    if (getenv("NVG_PB_NVGL") && atoi(getenv("NVG_PB_NVGL"))) {   /* pb40: NVGMetal's compute layout only */
        bad = p19(&c, GetDeviceProcAddr, &mp, &pbfn, atoi(getenv("NVG_PB_NVGL")));
        DestroyDevice(dev, NULL);
        printf("PB %s\n", bad ? "FAIL" : "PASS");
        return bad ? 1 : 0;
    }
    if (getenv("NVG_PB_GFX") && atoi(getenv("NVG_PB_GFX"))) {   /* pb12: graphics pipeline binaries only */
        bad = atoi(getenv("NVG_PB_GFX")) == 8 ? p17(&c, GetDeviceProcAddr) : p11(&c, GetDeviceProcAddr, &mp, &pbfn, atoi(getenv("NVG_PB_GFX")));
        DestroyDevice(dev, NULL);
        printf("PB %s\n", bad ? "FAIL" : "PASS");
        return bad ? 1 : 0;
    }
    if (getenv("NVG_PB_P9") && atoi(getenv("NVG_PB_P9"))) {   /* pb8: export only the P9 kernels */
        for (size_t i = 0; i < sizeof k_p9 / sizeof k_p9[0]; i++) bad |= p7(&c, GetDeviceProcAddr, &mp, &pbfn, NULL, 0, &k_p9[i]);
        DestroyDevice(dev, NULL);
        printf("PB %s\n", bad ? "FAIL" : "PASS");
        return bad ? 1 : 0;
    }
    if (injin) {
        /* NVG_PB_INJ_IN, NVG_PB_INJ_BIAS and NVG_PB_INJ_KERN may be comma lists (pb13): one P8 after the other in this
         * process, e.g. two blobs with the same key, to see whether the driver keeps a binary by its key */
        char ins[512], biases[256], kerns[256];
        snprintf(ins, sizeof ins, "%s", injin);
        snprintf(biases, sizeof biases, "%s", getenv("NVG_PB_INJ_BIAS") ? getenv("NVG_PB_INJ_BIAS") : "0");
        snprintf(kerns, sizeof kerns, "%s", getenv("NVG_PB_INJ_KERN") ? getenv("NVG_PB_INJ_KERN") : "inj");
        char *s1 = NULL, *s2 = NULL, *s3 = NULL;
        char *bi = strtok_r(biases, ",", &s2), *kn = strtok_r(kerns, ",", &s3);
        for (char *one = strtok_r(ins, ",", &s1); one; one = strtok_r(NULL, ",", &s1)) {
            const struct kern *kk = &k_inj;   /* NVG_PB_INJ_KERN=s1..s4: the expected words of that P9 kernel */
            for (size_t i = 0; kn && i < sizeof k_p9 / sizeof k_p9[0]; i++)
                if (!strcmp(kn, k_p9[i].name)) kk = &k_p9[i];
            injbias = bi ? (uint32_t)strtoul(bi, NULL, 0) : 0;
            printf("P8 input %s bias %u kernel %s\n", one, injbias, kk->name);
            bad |= p7(&c, GetDeviceProcAddr, &mp, &pbfn, one, injbias, kk);
            char *nb = strtok_r(NULL, ",", &s2), *nk = strtok_r(NULL, ",", &s3);
            if (nb) bi = nb;
            if (nk) kn = nk;
        }
        DestroyDevice(dev, NULL);
        printf("PB %s\n", bad ? "FAIL" : "PASS");
        return bad ? 1 : 0;
    }

    if (!in) {
        /* P1 */
        VkPipelineCreateFlags2CreateInfoKHR fl = { VK_STRUCTURE_TYPE_PIPELINE_CREATE_FLAGS_2_CREATE_INFO_KHR, NULL,
                                                   VK_PIPELINE_CREATE_2_CAPTURE_DATA_BIT_KHR };
        VkComputePipelineCreateInfo cpci = { VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO, pbok ? &fl : NULL, 0,
            { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_COMPUTE_BIT, sm, "main", NULL },
            c.pl, VK_NULL_HANDLE, -1 };
        VkPipelineCreateInfoKHR pinfo = { VK_STRUCTURE_TYPE_PIPELINE_CREATE_INFO_KHR, &cpci };
        VkPipelineBinaryKeyKHR pkey = { VK_STRUCTURE_TYPE_PIPELINE_BINARY_KEY_KHR };
        if (pbok) {
            r = GetPipelineKeyKHR(dev, &pinfo, &pkey);
            printf("P1 pipeline key rc=%d size=%u\n", r, pkey.keySize);
            if (!r) hex("P1 pipeline key", pkey.key, pkey.keySize);
        }
        VkPipeline pipe; t0 = now_ms();
        if ((r = CreateComputePipelines(dev, VK_NULL_HANDLE, 1, &cpci, NULL, &pipe))) FAIL("P1 pipeline from SPIR-V %d", r);
        printf("P1 pipeline from SPIR-V created in %.3f ms\n", now_ms() - t0);
        bad |= run(&c, "P1", pipe, VK_NULL_HANDLE, 3, 1, bias);
        if (!pbok) { DestroyPipeline(dev, pipe, NULL); goto p4; }
        VkPipelineBinaryHandlesInfoKHR hi = { VK_STRUCTURE_TYPE_PIPELINE_BINARY_HANDLES_INFO_KHR };
        VkPipelineBinaryCreateInfoKHR bci = { VK_STRUCTURE_TYPE_PIPELINE_BINARY_CREATE_INFO_KHR, NULL, NULL, pipe, NULL };
        if ((r = CreatePipelineBinariesKHR(dev, &bci, NULL, &hi))) FAIL("P1 count binaries %d", r);
        printf("P1 binaries=%u\n", hi.pipelineBinaryCount);
        if (!hi.pipelineBinaryCount || hi.pipelineBinaryCount > 8) FAIL("P1 unexpected binary count %u", hi.pipelineBinaryCount);
        VkPipelineBinaryKHR bins[8]; hi.pPipelineBinaries = bins;
        if ((r = CreatePipelineBinariesKHR(dev, &bci, NULL, &hi))) FAIL("P1 create binaries %d", r);
        VkPipelineBinaryKeyKHR keys[8]; void *data[8]; size_t sizes[8];
        for (uint32_t i = 0; i < hi.pipelineBinaryCount; i++) {
            VkPipelineBinaryDataInfoKHR di = { VK_STRUCTURE_TYPE_PIPELINE_BINARY_DATA_INFO_KHR, NULL, bins[i] };
            keys[i] = (VkPipelineBinaryKeyKHR){ VK_STRUCTURE_TYPE_PIPELINE_BINARY_KEY_KHR };
            sizes[i] = 0;
            if ((r = GetPipelineBinaryDataKHR(dev, &di, &keys[i], &sizes[i], NULL))) FAIL("P1 binary %u size %d", i, r);
            data[i] = malloc(sizes[i]);
            if (!data[i] || (r = GetPipelineBinaryDataKHR(dev, &di, &keys[i], &sizes[i], data[i]))) FAIL("P1 binary %u data %d", i, r);
            char path[64], label[32];
            snprintf(label, sizeof label, "P1 binary %u", i);
            hex(label, keys[i].key, keys[i].keySize);
            scan(label, data[i], sizes[i]);
            snprintf(path, sizeof path, "pb-%u.key", i);
            if (save(path, keys[i].key, keys[i].keySize)) FAIL("write %s", path);
            snprintf(path, sizeof path, "pb-%u.bin", i);
            if (save(path, data[i], sizes[i])) FAIL("write %s", path);
            DestroyPipelineBinaryKHR(dev, bins[i], NULL);
        }
        VkReleaseCapturedPipelineDataInfoKHR rel = { VK_STRUCTURE_TYPE_RELEASE_CAPTURED_PIPELINE_DATA_INFO_KHR, NULL, pipe };
        ReleaseCapturedPipelineDataKHR(dev, &rel, NULL);
        DestroyPipeline(dev, pipe, NULL);

        /* P2 and P3: binaries re-created from the files just written, with and without the SPIR-V stage */
        uint32_t nb = hi.pipelineBinaryCount;
        for (int phase = 2; phase <= (nospirv ? 3 : 2); phase++) {
            VkPipelineBinaryKeyKHR k2[8]; VkPipelineBinaryDataKHR d2[8]; void *buf2[8];
            for (uint32_t i = 0; i < nb; i++) {
                char path[64]; size_t kn = 0, dn = 0;
                snprintf(path, sizeof path, "pb-%u.key", i);
                void *kb = load(path, &kn);
                snprintf(path, sizeof path, "pb-%u.bin", i);
                buf2[i] = load(path, &dn);
                if (!kb || !buf2[i] || kn > VK_MAX_PIPELINE_BINARY_KEY_SIZE_KHR) FAIL("P%d read pb-%u", phase, i);
                k2[i] = (VkPipelineBinaryKeyKHR){ VK_STRUCTURE_TYPE_PIPELINE_BINARY_KEY_KHR, NULL, (uint32_t)kn };
                memcpy(k2[i].key, kb, kn); free(kb);
                d2[i] = (VkPipelineBinaryDataKHR){ dn, buf2[i] };
            }
            VkPipelineBinaryKeysAndDataKHR kd = { nb, k2, d2 };
            VkPipelineBinaryKHR b2[8];
            VkPipelineBinaryHandlesInfoKHR h2 = { VK_STRUCTURE_TYPE_PIPELINE_BINARY_HANDLES_INFO_KHR, NULL, nb, b2 };
            VkPipelineBinaryCreateInfoKHR bc2 = { VK_STRUCTURE_TYPE_PIPELINE_BINARY_CREATE_INFO_KHR, NULL, &kd, VK_NULL_HANDLE, NULL };
            t0 = now_ms();
            if ((r = CreatePipelineBinariesKHR(dev, &bc2, NULL, &h2))) { printf("P%d binaries from data rc=%d\n", phase, r); bad = 1; continue; }
            printf("P%d binaries from data created in %.3f ms\n", phase, now_ms() - t0);
            VkPipelineBinaryInfoKHR pbi = { VK_STRUCTURE_TYPE_PIPELINE_BINARY_INFO_KHR, NULL, nb, b2 };
            VkComputePipelineCreateInfo c2 = { VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO, &pbi, 0,
                { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_COMPUTE_BIT,
                  phase == 3 ? VK_NULL_HANDLE : sm, "main", NULL }, c.pl, VK_NULL_HANDLE, -1 };
            VkPipeline p2pipe; t0 = now_ms();
            r = CreateComputePipelines(dev, VK_NULL_HANDLE, 1, &c2, NULL, &p2pipe);
            printf("P%d pipeline from binaries%s rc=%d in %.3f ms\n", phase, phase == 3 ? " (no SPIR-V module)" : "", r, now_ms() - t0);
            if (r) { bad = 1; continue; }
            bad |= run(&c, phase == 2 ? "P2" : "P3", p2pipe, VK_NULL_HANDLE, 7, 5, bias);
            DestroyPipeline(dev, p2pipe, NULL);
            for (uint32_t i = 0; i < nb; i++) { DestroyPipelineBinaryKHR(dev, b2[i], NULL); free(buf2[i]); }
        }
        for (uint32_t i = 0; i < nb; i++) free(data[i]);

        /* P4 */
    p4:
        if (sof.shaderObject) {
            D(CreateShadersEXT) D(GetShaderBinaryDataEXT) D(DestroyShaderEXT) D(CmdBindShadersEXT)
            c.CmdBindShadersEXT = CmdBindShadersEXT;
            VkShaderCreateInfoEXT sci = { VK_STRUCTURE_TYPE_SHADER_CREATE_INFO_EXT, NULL, 0, VK_SHADER_STAGE_COMPUTE_BIT, 0,
                VK_SHADER_CODE_TYPE_SPIRV_EXT, sizeof pb_spv, pb_spv, "main", 1, &c.dsl, 1, &pcr, NULL };
            VkShaderEXT so; t0 = now_ms();
            if ((r = CreateShadersEXT(dev, 1, &sci, NULL, &so))) { printf("P4 shader from SPIR-V rc=%d\n", r); bad = 1; }
            else {
                printf("P4 shader from SPIR-V created in %.3f ms\n", now_ms() - t0);
                bad |= run(&c, "P4 spirv", VK_NULL_HANDLE, so, 3, 1, bias);
                size_t sn = 0; void *sb = NULL;
                if ((r = GetShaderBinaryDataEXT(dev, so, &sn, NULL)) || !(sb = malloc(sn)) || (r = GetShaderBinaryDataEXT(dev, so, &sn, sb)))
                    FAIL("P4 shader binary %d", r);
                scan("P4 shader binary", sb, sn);
                if (save("so-0.bin", sb, sn)) FAIL("write so-0.bin");
                VkShaderCreateInfoEXT sci2 = sci; sci2.codeType = VK_SHADER_CODE_TYPE_BINARY_EXT; sci2.codeSize = sn; sci2.pCode = sb;
                VkShaderEXT so2; t0 = now_ms();
                r = CreateShadersEXT(dev, 1, &sci2, NULL, &so2);
                printf("P4 shader from its binary rc=%d in %.3f ms\n", r, now_ms() - t0);
                if (r) bad = 1;
                else { bad |= run(&c, "P4 binary", VK_NULL_HANDLE, so2, 7, 5, bias); DestroyShaderEXT(dev, so2, NULL); }
                DestroyShaderEXT(dev, so, NULL); free(sb);
            }
        } else printf("P4 skipped: shaderObject not supported\n");
        bad |= p6(&c, GetDeviceProcAddr, &mp);
        bad |= p7(&c, GetDeviceProcAddr, &mp, pbok ? &pbfn : NULL, NULL, injbias, &k_inj);
    } else {
        /* P5: a binary from files, which this process did not export */
        char path[512]; size_t kn = 0, dn = 0;
        snprintf(path, sizeof path, "%s.key", in); void *kb = load(path, &kn);
        snprintf(path, sizeof path, "%s.bin", in); void *db = load(path, &dn);
        if (!kb || !db || kn > VK_MAX_PIPELINE_BINARY_KEY_SIZE_KHR) FAIL("P5 read %s.{key,bin}", in);
        VkPipelineBinaryKeyKHR k5 = { VK_STRUCTURE_TYPE_PIPELINE_BINARY_KEY_KHR, NULL, (uint32_t)kn };
        memcpy(k5.key, kb, kn);
        scan("P5 input", db, dn);
        VkPipelineBinaryDataKHR d5 = { dn, db };
        VkPipelineBinaryKeysAndDataKHR kd = { 1, &k5, &d5 };
        VkPipelineBinaryKHR b5;
        VkPipelineBinaryHandlesInfoKHR h5 = { VK_STRUCTURE_TYPE_PIPELINE_BINARY_HANDLES_INFO_KHR, NULL, 1, &b5 };
        VkPipelineBinaryCreateInfoKHR bc5 = { VK_STRUCTURE_TYPE_PIPELINE_BINARY_CREATE_INFO_KHR, NULL, &kd, VK_NULL_HANDLE, NULL };
        r = CreatePipelineBinariesKHR(dev, &bc5, NULL, &h5);
        printf("P5 binary from %s rc=%d\n", in, r);
        if (r) bad = 1;
        else {
            VkPipelineBinaryInfoKHR pbi = { VK_STRUCTURE_TYPE_PIPELINE_BINARY_INFO_KHR, NULL, 1, &b5 };
            VkComputePipelineCreateInfo c5 = { VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO, &pbi, 0,
                { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_COMPUTE_BIT,
                  nospirv ? VK_NULL_HANDLE : sm, "main", NULL }, c.pl, VK_NULL_HANDLE, -1 };
            VkPipeline p5; t0 = now_ms();
            r = CreateComputePipelines(dev, VK_NULL_HANDLE, 1, &c5, NULL, &p5);
            printf("P5 pipeline rc=%d in %.3f ms\n", r, now_ms() - t0);
            if (r) bad = 1;
            else { bad |= run(&c, "P5", p5, VK_NULL_HANDLE, 3, 1, bias); DestroyPipeline(dev, p5, NULL); }
            DestroyPipelineBinaryKHR(dev, b5, NULL);
        }
        free(kb); free(db);
    }
    DestroyDevice(dev, NULL);
    printf("PB %s\n", bad ? "FAIL" : "PASS");
    return bad ? 1 : 0;
}
