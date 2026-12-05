/* pb41: the oracle of NVGMetal's fixed pipeline layouts (metal/core/nvg_device.h), for the AIR -> NVVM thread.
 *
 * The layouts are the device's own: nvg_device_create with the ICD's vkGetInstanceProcAddr, then
 * nvg_device_compute_layout and nvg_device_graphics_layout (nothing rebuilt here, so what is measured is exactly what
 * NVGMetal binds). Against each, pipelines of the driver's own SPIR-V (the oracle directory's shaders and pb40's
 * nvgl/nvgls) are created with CAPTURE_DATA and every stage's binary exported (<name>-<stage>.{key,bin}); nothing is
 * dispatched or drawn. Run under the air2nvvm hook in capture mode (NVG_AIR2NVVM_MAP empty, NVG_AIR2NVVM_LOWERDUMP=1),
 * each compile leaves the driver's GLVC and Lower's layout entries: derive_resolved.py --no-lower --c-rules gives the
 * resolved-word rules per execution model and one lower.txt per layout becomes its layout.txt (lr_fp). The exports
 * give each layout's S3 state block (nvg_s3_state_compute_table's words for the table layout came from pb40c).
 *
 *   compute layout:  nvgl (table, push), nvgls (+ threadgroup memory), otex (sampled texture 32+n, sampler 160+n),
 *                    oimg (storage texture 480+n), oheap (set 2: bindings 0-4), donor (nvg_s3_keys' compute donor:
 *                    nothing read)
 *   graphics layout: otab (vertex: set 0 table, texture, sampler, heap; fragment: set 1 table, texture, sampler,
 *                    heap with texel buffers), ostor (otab's vertex; fragment: storage texture 480+n of set 1, when
 *                    the device has fragmentStoresAndAtomics), gdonor (nvg_s3_keys' vertex + fragment donors)
 *
 * Each pipeline is announced with "ORACLE <layout> <name> <stages>" before it is created and the layout ids
 * (nvg_s3_layout_id(3, sets, 1, push)) are printed; the hook's state.txt files carry each module's FNV-1a.
 * pb42 (second argument "sweep"): instead, oracle/sweep's variants (gen_sweep.py: one resource factor at a time,
 * compute on the compute layout, gv.vert + a fragment variant on the graphics layout), created and exported only, so
 * the state words that follow a kernel's resources can be fitted (tools/s3_states.py).
 * pb43 (second argument "render"): graphics pipelines with nvg_render's own create info (metal/core/nvg_render.c
 * build_variant: dynamic rendering, its 17 dynamic states, depth/stencil state with a depth attachment), exported only:
 * r_plain (RGBA8, 1 sample), r_d32 (+ D32_SFLOAT), r_d32s8 (+ D32_SFLOAT_S8_UINT), r_ms4 (4 samples), r_ms4d32 (4
 * samples + D32), for the S3 state words that follow the depth attachment and the sample count (14th K1: cube-depth
 * and MSAA wrong on the GPU); and v_inst / v_const / v_quad (gl_InstanceIndex, a constant array by vertex index, both
 * as caps_quad_vertex), for the vertex NVuc's section kind 23 (14th K1: caps quads refused).
 * pb44 (second argument "ca"): the same create info with Core Animation's color formats (RGBA8, BGRA8, BGRA8 sRGB, RGBA16F,
 * BGR10A2 as Vulkan's A2B10G10R10), premultiplied source-over blending and write masks (RGB, A, none), gv.vert + fnone.frag,
 * for the S3 state words and fragment keys that follow the color attachment (escritorio acelerado: WindowServer's pipelines).
 * pb45 (second argument "local"): a dynamically indexed private array in local memory (NVuc section 0x15, 14th K1:
 * WindowServer's blurs and window shadows refused): l_frag (1056 bytes), l_frag8 (160 bytes), l_vert (vertex) with
 * nvg_render's create info, and l_comp (compute), for the S3 state words that follow the local memory size.
 * pb46 (second argument "switch"): a switch over 11 cases, which NVIDIA's compiler makes a BRX jump table (NVuc sections
 * 0x10 and 4624, the table read from c[0x1]; QuartzCore's fixed_frag with fc_generic refused): s_frag, s_vert and s_comp.
 * usage: layout_oracle <ICD library> [sweep|render|ca|local|switch]    (LAYOUT_ORACLE_ANY_DEVICE=1: any vendor, for the CPU self-test on lavapipe;
 * without pipeline binaries the pipelines are created and nothing is exported) */
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vulkan/vulkan.h>
#include "nvg_device.h"
#include "nvg_s3_keycache.h"
#include "nvg_s3_donor_spv.h"
#include "oracle/oracle_spv.h"
#include "oracle/sweep/sweep_spv.h"
#include "oracle/render/render_spv.h"
#include "oracle/local/local_spv.h"
#include "oracle/switch/switch_spv.h"

typedef PFN_vkVoidFunction (*PFN_icd_gipa)(VkInstance, const char *);
#define FAIL(...) do { printf("ORACLE FAIL "); printf(__VA_ARGS__); printf("\n"); return 1; } while (0)

static VkDevice dev;
static PFN_vkCreateShaderModule CreateShaderModule; static PFN_vkDestroyShaderModule DestroyShaderModule;
static PFN_vkCreateComputePipelines CreateComputePipelines; static PFN_vkCreateGraphicsPipelines CreateGraphicsPipelines;
static PFN_vkDestroyPipeline DestroyPipeline;
static PFN_vkCreatePipelineBinariesKHR CreatePipelineBinaries; static PFN_vkGetPipelineBinaryDataKHR GetPipelineBinaryData;
static PFN_vkReleaseCapturedPipelineDataKHR ReleaseCapturedPipelineData; static PFN_vkDestroyPipelineBinaryKHR DestroyPipelineBinary;
static int capture;

static int save(const char *path, const void *p, size_t n) {
    FILE *f = fopen(path, "wb"); if (!f) return -1;
    size_t w = fwrite(p, 1, n, f); return fclose(f) || w != n ? -1 : 0;
}

static void hex(const char *what, const uint8_t *b, size_t n) {
    printf("%s ", what);
    for (size_t i = 0; i < n; i++) printf("%02x", b[i]);
    printf("\n");
}

/* every binary of the pipeline as <name>-<i>.{key,bin}, in the driver's order (graphics: vertex, then fragment) */
static int export_all(const char *name, VkPipeline pipe) {
    if (!capture) { printf("ORACLE %s not exported (no pipeline binaries)\n", name); return 0; }
    VkPipelineBinaryHandlesInfoKHR hi = { VK_STRUCTURE_TYPE_PIPELINE_BINARY_HANDLES_INFO_KHR, NULL, 0, NULL };
    VkPipelineBinaryCreateInfoKHR bci = { VK_STRUCTURE_TYPE_PIPELINE_BINARY_CREATE_INFO_KHR, NULL, NULL, pipe, NULL };
    VkResult r = CreatePipelineBinaries(dev, &bci, NULL, &hi);
    if (r || !hi.pipelineBinaryCount || hi.pipelineBinaryCount > 3) FAIL("%s binaries rc=%d count %u", name, r, hi.pipelineBinaryCount);
    VkPipelineBinaryKHR bin[3] = { 0 };
    hi.pPipelineBinaries = bin;
    if ((r = CreatePipelineBinaries(dev, &bci, NULL, &hi))) FAIL("%s create binaries %d", name, r);
    for (uint32_t i = 0; i < hi.pipelineBinaryCount; i++) {
        VkPipelineBinaryDataInfoKHR di = { VK_STRUCTURE_TYPE_PIPELINE_BINARY_DATA_INFO_KHR, NULL, bin[i] };
        VkPipelineBinaryKeyKHR key = { VK_STRUCTURE_TYPE_PIPELINE_BINARY_KEY_KHR };
        size_t sz = 0; void *data = NULL;
        if ((r = GetPipelineBinaryData(dev, &di, &key, &sz, NULL)) || !(data = malloc(sz)) || (r = GetPipelineBinaryData(dev, &di, &key, &sz, data)))
            FAIL("%s binary %u data %d", name, i, r);
        char kn[96], bn[96], what[96];
        snprintf(kn, sizeof kn, "%s-%u.key", name, i); snprintf(bn, sizeof bn, "%s-%u.bin", name, i);
        snprintf(what, sizeof what, "ORACLE %s-%u exported %zu bytes key", name, i, sz);
        hex(what, key.key, key.keySize);
        if (save(kn, key.key, key.keySize) || save(bn, data, sz)) FAIL("write %s", bn);
        free(data);
        DestroyPipelineBinary(dev, bin[i], NULL);
    }
    VkReleaseCapturedPipelineDataInfoKHR rel = { VK_STRUCTURE_TYPE_RELEASE_CAPTURED_PIPELINE_DATA_INFO_KHR, NULL, pipe };
    ReleaseCapturedPipelineData(dev, &rel, NULL);
    return 0;
}

static VkShaderModule module(const uint32_t *spv, size_t bytes) {
    VkShaderModuleCreateInfo ci = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, NULL, 0, bytes, spv };
    VkShaderModule m = VK_NULL_HANDLE;
    return CreateShaderModule(dev, &ci, NULL, &m) ? VK_NULL_HANDLE : m;
}

static int compute(VkPipelineLayout pl, const char *name, const uint32_t *spv, size_t bytes) {
    printf("ORACLE compute %s compute\n", name);
    VkShaderModule m = module(spv, bytes);
    if (!m) FAIL("%s shader module", name);
    VkPipelineCreateFlags2CreateInfoKHR fl = { VK_STRUCTURE_TYPE_PIPELINE_CREATE_FLAGS_2_CREATE_INFO_KHR, NULL,
                                               capture ? VK_PIPELINE_CREATE_2_CAPTURE_DATA_BIT_KHR : 0 };
    VkComputePipelineCreateInfo ci = { VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO, &fl, 0,
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_COMPUTE_BIT, m, "main", NULL }, pl, VK_NULL_HANDLE, -1 };
    VkPipeline p = VK_NULL_HANDLE;
    VkResult r = CreateComputePipelines(dev, VK_NULL_HANDLE, 1, &ci, NULL, &p);
    DestroyShaderModule(dev, m, NULL);
    if (r) FAIL("%s compute pipeline %d", name, r);
    printf("ORACLE %s created\n", name);
    int bad = export_all(name, p);
    DestroyPipeline(dev, p, NULL);
    return bad;
}

static int graphics(VkPipelineLayout pl, const char *name, const uint32_t *vs, size_t vbytes, const uint32_t *fs, size_t fbytes) {
    printf("ORACLE graphics %s vertex+fragment\n", name);
    VkShaderModule v = module(vs, vbytes), f = module(fs, fbytes);
    if (!v || !f) FAIL("%s shader modules", name);
    VkPipelineShaderStageCreateInfo st[2] = {
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_VERTEX_BIT, v, "main", NULL },
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_FRAGMENT_BIT, f, "main", NULL } };
    VkPipelineVertexInputStateCreateInfo vi = { VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
    VkPipelineInputAssemblyStateCreateInfo ia = { VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, NULL, 0,
                                                  VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, VK_FALSE };
    VkPipelineViewportStateCreateInfo vp = { VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, NULL, 0, 1, NULL, 1, NULL };
    VkPipelineRasterizationStateCreateInfo rs = { VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO };
    rs.polygonMode = VK_POLYGON_MODE_FILL; rs.cullMode = VK_CULL_MODE_NONE; rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE; rs.lineWidth = 1.0f;
    VkPipelineMultisampleStateCreateInfo ms = { VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO };
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineColorBlendAttachmentState cba = { 0 };
    cba.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    VkPipelineColorBlendStateCreateInfo cb = { VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO };
    cb.attachmentCount = 1; cb.pAttachments = &cba;
    VkDynamicState dyn[2] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
    VkPipelineDynamicStateCreateInfo ds = { VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO, NULL, 0, 2, dyn };
    VkFormat color = VK_FORMAT_R8G8B8A8_UNORM;
    VkPipelineRenderingCreateInfo ren = { VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO, NULL, 0, 1, &color,
                                          VK_FORMAT_UNDEFINED, VK_FORMAT_UNDEFINED };
    VkPipelineCreateFlags2CreateInfoKHR fl = { VK_STRUCTURE_TYPE_PIPELINE_CREATE_FLAGS_2_CREATE_INFO_KHR, &ren,
                                               capture ? VK_PIPELINE_CREATE_2_CAPTURE_DATA_BIT_KHR : 0 };
    VkGraphicsPipelineCreateInfo ci = { VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, &fl, 0, 2, st, &vi, &ia, NULL, &vp, &rs, &ms,
                                        NULL, &cb, &ds, pl, VK_NULL_HANDLE, 0, VK_NULL_HANDLE, -1 };
    VkPipeline p = VK_NULL_HANDLE;
    VkResult r = CreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &ci, NULL, &p);
    DestroyShaderModule(dev, v, NULL); DestroyShaderModule(dev, f, NULL);
    if (r) FAIL("%s graphics pipeline %d", name, r);
    printf("ORACLE %s created\n", name);
    int bad = export_all(name, p);
    DestroyPipeline(dev, p, NULL);
    return bad;
}

#define ALL (VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT)

/* pb43: a pipeline with nvg_render.c build_variant's create info (key 1: triangles, fill, no clamp) */
static int render_variant(VkPipelineLayout pl, const char *name, const uint32_t *vs, size_t vbytes, const uint32_t *fs,
                          size_t fbytes, VkFormat depth, VkFormat stencil, VkSampleCountFlagBits samples, VkFormat color,
                          int premul, VkColorComponentFlags mask) {
    printf("ORACLE render %s depth %d stencil %d samples %d color %d premul %d mask 0x%x\n", name, (int)depth, (int)stencil,
           (int)samples, (int)color, premul, (unsigned)mask);
    VkShaderModule v = module(vs, vbytes), f = module(fs, fbytes);
    if (!v || !f) FAIL("%s shader modules", name);
    VkPipelineShaderStageCreateInfo st[2] = {
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_VERTEX_BIT, v, "main", NULL },
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_FRAGMENT_BIT, f, "main", NULL } };
    VkPipelineVertexInputStateCreateInfo vi = { VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
    VkPipelineInputAssemblyStateCreateInfo ia = { VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, NULL, 0,
                                                  VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, VK_FALSE };
    VkPipelineViewportStateCreateInfo vp = { VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, NULL, 0, 1, NULL, 1, NULL };
    VkPipelineRasterizationStateCreateInfo rz = { VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO, NULL, 0,
        VK_FALSE, VK_FALSE, VK_POLYGON_MODE_FILL, VK_CULL_MODE_NONE, VK_FRONT_FACE_CLOCKWISE, VK_FALSE, 0, 0, 0, 1.0f };
    VkPipelineMultisampleStateCreateInfo ms = { VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO, NULL, 0, samples, VK_FALSE, 0,
                                                NULL, VK_FALSE, VK_FALSE };
    VkPipelineDepthStencilStateCreateInfo dss = { .sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO };
    dss.minDepthBounds = 0; dss.maxDepthBounds = 1;
    /* nvg_render.c build_variant: a disabled blend keeps only its write mask; Core Animation's premultiplied source-over is
     * one / one minus source alpha on both color and alpha */
    VkPipelineColorBlendAttachmentState cba = { 0 };
    if (premul)
        cba = (VkPipelineColorBlendAttachmentState){ VK_TRUE, VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA, VK_BLEND_OP_ADD,
                                                     VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA, VK_BLEND_OP_ADD, 0 };
    cba.colorWriteMask = mask;
    VkPipelineColorBlendStateCreateInfo cb = { VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO, NULL, 0, VK_FALSE,
                                               VK_LOGIC_OP_COPY, 1, &cba, { 0, 0, 0, 0 } };
    static const VkDynamicState dyn[] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR, VK_DYNAMIC_STATE_CULL_MODE,
        VK_DYNAMIC_STATE_FRONT_FACE, VK_DYNAMIC_STATE_DEPTH_BIAS, VK_DYNAMIC_STATE_DEPTH_BIAS_ENABLE, VK_DYNAMIC_STATE_BLEND_CONSTANTS,
        VK_DYNAMIC_STATE_STENCIL_REFERENCE, VK_DYNAMIC_STATE_STENCIL_COMPARE_MASK, VK_DYNAMIC_STATE_STENCIL_WRITE_MASK,
        VK_DYNAMIC_STATE_DEPTH_TEST_ENABLE, VK_DYNAMIC_STATE_DEPTH_WRITE_ENABLE, VK_DYNAMIC_STATE_DEPTH_COMPARE_OP,
        VK_DYNAMIC_STATE_STENCIL_TEST_ENABLE, VK_DYNAMIC_STATE_STENCIL_OP, VK_DYNAMIC_STATE_PRIMITIVE_TOPOLOGY,
        VK_DYNAMIC_STATE_PRIMITIVE_RESTART_ENABLE };   /* nvg_render.c build_variant's, in its order */
    VkPipelineDynamicStateCreateInfo dy = { VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO, NULL, 0, sizeof dyn / sizeof *dyn, dyn };
    VkPipelineRenderingCreateInfo ren = { VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO, NULL, 0, 1, &color, depth, stencil };
    VkPipelineCreateFlags2CreateInfoKHR fl = { VK_STRUCTURE_TYPE_PIPELINE_CREATE_FLAGS_2_CREATE_INFO_KHR, &ren,
                                               capture ? VK_PIPELINE_CREATE_2_CAPTURE_DATA_BIT_KHR : 0 };
    VkGraphicsPipelineCreateInfo ci = { VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, &fl, 0, 2, st, &vi, &ia, NULL, &vp, &rz, &ms,
                                        (depth || stencil) ? &dss : NULL, &cb, &dy, pl, VK_NULL_HANDLE, 0, VK_NULL_HANDLE, -1 };
    VkPipeline p = VK_NULL_HANDLE;
    VkResult r = CreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &ci, NULL, &p);
    DestroyShaderModule(dev, v, NULL); DestroyShaderModule(dev, f, NULL);
    if (r) FAIL("%s render pipeline %d", name, r);
    printf("ORACLE %s created\n", name);
    int bad = export_all(name, p);
    DestroyPipeline(dev, p, NULL);
    return bad;
}

int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IONBF, 0);   /* the hook's stderr lines interleave in the order they happen */
    if (argc < 2) FAIL("usage: layout_oracle <ICD library>");
    void *h = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
    if (!h) FAIL("dlopen %s", dlerror());
    VkResult (*neg)(uint32_t *) = (VkResult (*)(uint32_t *))dlsym(h, "vk_icdNegotiateLoaderICDInterfaceVersion");
    PFN_icd_gipa gipa = (PFN_icd_gipa)dlsym(h, "vk_icdGetInstanceProcAddr");
    if (!neg || !gipa) FAIL("ICD exports");
    uint32_t ver = 5;
    if (neg(&ver)) FAIL("negotiate");
    int any = getenv("LAYOUT_ORACLE_ANY_DEVICE") && atoi(getenv("LAYOUT_ORACLE_ANY_DEVICE"));
    struct nvg_device_info info = { (PFN_vkGetInstanceProcAddr)gipa, any ? 0 : 0x10de, 0, "xnu-nvg-layout-oracle" };
    char why[256];
    struct nvg_device *d = nvg_device_create(&info, why, sizeof why);
    if (!d) FAIL("nvg_device_create: %s", why);
    const struct nvg_device_caps *caps = nvg_device_caps(d);
    printf("ORACLE device %s vendor 0x%x id 0x%x pipeline_binary %u\n", caps->props.deviceName, caps->props.vendorID,
           caps->props.deviceID, caps->pipeline_binary);
    dev = nvg_device_vk(d);
    PFN_vkGetDeviceProcAddr gdpa = nvg_device_gdpa(d);
#define D(n) n = (PFN_vk##n)gdpa(dev, "vk" #n); if (!n) FAIL("missing vk" #n);
    D(CreateShaderModule) D(DestroyShaderModule) D(CreateComputePipelines) D(CreateGraphicsPipelines) D(DestroyPipeline)
#undef D
    capture = caps->pipeline_binary != 0;
    if (capture) {
        CreatePipelineBinaries = (PFN_vkCreatePipelineBinariesKHR)gdpa(dev, "vkCreatePipelineBinariesKHR");
        GetPipelineBinaryData = (PFN_vkGetPipelineBinaryDataKHR)gdpa(dev, "vkGetPipelineBinaryDataKHR");
        ReleaseCapturedPipelineData = (PFN_vkReleaseCapturedPipelineDataKHR)gdpa(dev, "vkReleaseCapturedPipelineDataKHR");
        DestroyPipelineBinary = (PFN_vkDestroyPipelineBinaryKHR)gdpa(dev, "vkDestroyPipelineBinaryKHR");
        if (!CreatePipelineBinaries || !GetPipelineBinaryData || !ReleaseCapturedPipelineData || !DestroyPipelineBinary)
            FAIL("pipeline binary entry points");
    } else if (!any) FAIL("no pipeline binaries on this device");

    const VkDescriptorSetLayoutCreateInfo *cs[NVG_PIPELINE_SETS], *gs[NVG_PIPELINE_SETS];
    const VkPushConstantRange *cp = NULL, *gp = NULL;
    VkPipelineLayout cl = nvg_device_compute_layout(d, cs, &cp), gl = nvg_device_graphics_layout(d, gs, &gp);
    if (!cl || !gl || !cp || !gp) FAIL("device layouts");
    struct nvg_s3_id cid, gid;
    nvg_s3_layout_id(NVG_PIPELINE_SETS, cs, 1, cp, &cid);
    nvg_s3_layout_id(NVG_PIPELINE_SETS, gs, 1, gp, &gid);
    hex("ORACLE layout compute id", cid.b, sizeof cid.b);
    hex("ORACLE layout graphics id", gid.b, sizeof gid.b);
    for (uint32_t s = 0; s < NVG_PIPELINE_SETS; s++)
        printf("ORACLE sets compute %u: %u bindings, graphics %u: %u bindings\n", s, cs[s] ? cs[s]->bindingCount : 0, s,
               gs[s] ? gs[s]->bindingCount : 0);

    int bad = 0;
    if (argc > 2 && !strcmp(argv[2], "render")) {
#define R(n, vs, fs, d, s, m) bad |= render_variant(gl, n, vs, sizeof vs, fs, sizeof fs, d, s, m, VK_FORMAT_R8G8B8A8_UNORM, 0, ALL)
        R("r_plain", rd_gv_vert, rd_fnone_frag, VK_FORMAT_UNDEFINED, VK_FORMAT_UNDEFINED, VK_SAMPLE_COUNT_1_BIT);
        R("r_d32", rd_gv_vert, rd_fnone_frag, VK_FORMAT_D32_SFLOAT, VK_FORMAT_UNDEFINED, VK_SAMPLE_COUNT_1_BIT);
        R("r_d32s8", rd_gv_vert, rd_fnone_frag, VK_FORMAT_D32_SFLOAT_S8_UINT, VK_FORMAT_D32_SFLOAT_S8_UINT, VK_SAMPLE_COUNT_1_BIT);
        R("r_ms4", rd_gv_vert, rd_fnone_frag, VK_FORMAT_UNDEFINED, VK_FORMAT_UNDEFINED, VK_SAMPLE_COUNT_4_BIT);
        R("r_ms4d32", rd_gv_vert, rd_fnone_frag, VK_FORMAT_D32_SFLOAT, VK_FORMAT_UNDEFINED, VK_SAMPLE_COUNT_4_BIT);
        R("v_inst", rd_vinst_vert, rd_fnone_frag, VK_FORMAT_UNDEFINED, VK_FORMAT_UNDEFINED, VK_SAMPLE_COUNT_1_BIT);
        R("v_const", rd_vconst_vert, rd_fnone_frag, VK_FORMAT_UNDEFINED, VK_FORMAT_UNDEFINED, VK_SAMPLE_COUNT_1_BIT);
        R("v_quad", rd_vquad_vert, rd_fflat_frag, VK_FORMAT_UNDEFINED, VK_FORMAT_UNDEFINED, VK_SAMPLE_COUNT_1_BIT);
#undef R
        nvg_device_destroy(d);
        printf(bad ? "ORACLE FAIL\n" : "ORACLE PASS\n");
        return bad ? 3 : 0;
    }
    if (argc > 2 && !strcmp(argv[2], "local")) {
#define L(n, vs, fs) bad |= render_variant(gl, n, vs, sizeof vs, fs, sizeof fs, VK_FORMAT_UNDEFINED, VK_FORMAT_UNDEFINED, \
                                           VK_SAMPLE_COUNT_1_BIT, VK_FORMAT_R8G8B8A8_UNORM, 0, ALL)
        L("l_frag", rd_gv_vert, lc_lfrag_frag);
        L("l_frag8", rd_gv_vert, lc_lfrag8_frag);
        L("l_vert", lc_lvert_vert, rd_fnone_frag);
#undef L
        bad |= compute(cl, "l_comp", lc_lcomp_comp, sizeof lc_lcomp_comp);
        nvg_device_destroy(d);
        printf(bad ? "ORACLE FAIL\n" : "ORACLE PASS\n");
        return bad ? 3 : 0;
    }
    if (argc > 2 && !strcmp(argv[2], "switch")) {
#define S(n, vs, fs) bad |= render_variant(gl, n, vs, sizeof vs, fs, sizeof fs, VK_FORMAT_UNDEFINED, VK_FORMAT_UNDEFINED, \
                                           VK_SAMPLE_COUNT_1_BIT, VK_FORMAT_R8G8B8A8_UNORM, 0, ALL)
        S("s_frag", rd_gv_vert, sw_sfrag_frag);
        S("s_vert", sw_svert_vert, rd_fnone_frag);
#undef S
        bad |= compute(cl, "s_comp", sw_scomp_comp, sizeof sw_scomp_comp);
        nvg_device_destroy(d);
        printf(bad ? "ORACLE FAIL\n" : "ORACLE PASS\n");
        return bad ? 3 : 0;
    }
    if (argc > 2 && !strcmp(argv[2], "ca")) {
#define C(n, f, p, m) bad |= render_variant(gl, n, rd_gv_vert, sizeof rd_gv_vert, rd_fnone_frag, sizeof rd_fnone_frag, \
                                            VK_FORMAT_UNDEFINED, VK_FORMAT_UNDEFINED, VK_SAMPLE_COUNT_1_BIT, f, p, m)
        C("c_rgba8", VK_FORMAT_R8G8B8A8_UNORM, 0, ALL);
        C("c_bgra8", VK_FORMAT_B8G8R8A8_UNORM, 0, ALL);
        C("c_bgra8s", VK_FORMAT_B8G8R8A8_SRGB, 0, ALL);
        C("c_rgba16f", VK_FORMAT_R16G16B16A16_SFLOAT, 0, ALL);
        C("c_bgr10a2", VK_FORMAT_A2B10G10R10_UNORM_PACK32, 0, ALL);
        C("b_bgra8", VK_FORMAT_B8G8R8A8_UNORM, 1, ALL);
        C("b_rgba16f", VK_FORMAT_R16G16B16A16_SFLOAT, 1, ALL);
        C("b_bgr10a2", VK_FORMAT_A2B10G10R10_UNORM_PACK32, 1, ALL);
        C("m_rgb", VK_FORMAT_B8G8R8A8_UNORM, 0, VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT);
        C("m_a", VK_FORMAT_B8G8R8A8_UNORM, 0, VK_COLOR_COMPONENT_A_BIT);
        C("m_none", VK_FORMAT_B8G8R8A8_UNORM, 0, 0);
        C("bm_rgb", VK_FORMAT_B8G8R8A8_UNORM, 1, VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT);
#undef C
        nvg_device_destroy(d);
        printf(bad ? "ORACLE FAIL\n" : "ORACLE PASS\n");
        return bad ? 3 : 0;
    }
    if (argc > 2 && !strcmp(argv[2], "sweep")) {
        for (size_t i = 0; i < sizeof sweep_variants / sizeof sweep_variants[0]; i++) {
            const struct sweep_variant *v = &sweep_variants[i];
            bad |= v->graphics ? graphics(gl, v->name, sw_gv_vert, sizeof sw_gv_vert, v->spv, v->size)
                               : compute(cl, v->name, v->spv, v->size);
        }
        nvg_device_destroy(d);
        printf(bad ? "ORACLE FAIL\n" : "ORACLE PASS\n");
        return bad ? 3 : 0;
    }
#define C(name, a) bad |= compute(cl, name, a, sizeof a)
    C("nvgl", or_nvgl_comp); C("nvgls", or_nvgls_comp); C("otex", or_otex_comp); C("oimg", or_oimg_comp);
    C("oheap", or_oheap_comp); C("donor", nvg_s3_donor_c);
#undef C
    bad |= graphics(gl, "otab", or_otab_vert, sizeof or_otab_vert, or_otab_frag, sizeof or_otab_frag);
    if (caps->fragment_stores)   /* a written texture in a fragment function (fragmentStoresAndAtomics) */
        bad |= graphics(gl, "ostor", or_otab_vert, sizeof or_otab_vert, or_ostor_frag, sizeof or_ostor_frag);
    else printf("ORACLE ostor skipped: no fragmentStoresAndAtomics\n");
    bad |= graphics(gl, "gdonor", nvg_s3_donor_v, sizeof nvg_s3_donor_v, nvg_s3_donor_f, sizeof nvg_s3_donor_f);
    nvg_device_destroy(d);
    printf(bad ? "ORACLE FAIL\n" : "ORACLE PASS\n");
    return bad ? 3 : 0;
}
