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
 * pb47 (second argument "texel"): the layouts NVGMetal does not have yet for a texture_buffer ([[texture(n)]] of a buffer
 * view): set 0 (and set 1 of graphics) with two new bands, UNIFORM_TEXEL_BUFFER at 256+n and STORAGE_TEXEL_BUFFER at 320+n
 * (n < 64; layout "band": tb_c compute, tb_g vertex + fragment), or with bindings 32+n and 480+n made
 * VK_EXT_mutable_descriptor_type {SAMPLED_IMAGE, UNIFORM_TEXEL_BUFFER} / {STORAGE_IMAGE, STORAGE_TEXEL_BUFFER} (layout
 * "mutable": tm_c compute with texel buffers, tm_x compute with ordinary textures on the same layout, tm_g graphics; the
 * reference driver's way). Run with the hook (pb-oracle-run.sh --texel): derive_resolved.py and the layout dumps then give the
 * words of each new layout, and tm_x says whether an ordinary texture's words change with the mutable binding.
 * pb48 (second argument "tess"): tessellated draws, vertex + tessellation control + tessellation evaluation + fragment,
 * on the graphics layout with the tessellation stages added to set 0's and the push range's stage flags: tq_* (a quad
 * patch, 4 control points, factors from a buffer by the address table), tt_* (a triangle patch) and ti_* (isolines), with
 * variants that change one thing at a time (spacing, winding, point mode, per-patch and extra per-control-point outputs,
 * control points out; the table is generated by oracle/tess/gen_tess_spv.sh), for the NVuc and
 * state of each tessellation stage (every stage's binary is exported: <name>-<i>.bin) and the layout words of models 1 and 2.
 * pb49 (second argument "atomics"): 52 compute shaders, ONE atomic operation each (add, min/max signed and unsigned, and, or, xor,
 * exchange, compare-swap) on a buffer word or a shared word, result used or ignored (oracle/atomics): the driver's own lowering
 * (the bitcode in each hook dump's icd.glvc) shows the op word that nv.glv.atomic_p3_i needs (tools/atomic_ops.py).
 * pb53 + pb54 (second argument "icb", ICB encoded by the GPU: metal/core/README-icb.md "Phase 2"): pb53 = ip_v/ip_vf/ip_c, vertex,
 * fragment and kernel functions that find their buffer table by PUSH CONSTANT (a u64 in push words 2-3 / 4-5) instead of set 0
 * binding 640, on the device's own layouts, with the hook: how the driver lowers a push-constant read and which S3 word it takes.
 * pb54 = when the device has VK_EXT_device_generated_commands: ip_vf and ip_c again with INDIRECT_BINDABLE (ib_g, ib_c; the
 * exported keys say whether the flag changes them), an indirect execution set of each, and indirect commands layouts
 * [EXECUTION_SET, PUSH_CONSTANT 8 bytes at word 2, DRAW | DISPATCH] with their preprocess memory size ("ORACLE dgc ..." lines).
 * pb52 (second argument "shared"): compute shaders with 16, 32, 40, 48, 64 and 96 KiB of shared memory (oracle/shared, pb49's
 * a_sh_add_u with a longer shared array): the NVuc sections and state words the driver gives each size (CoreImage's
 * lanczosDown kernels: 40 KiB, NVuc section 60).
 * usage: layout_oracle <ICD library> [sweep|render|ca|local|switch|texel|tess|atomics|shared|icb|rq]    (LAYOUT_ORACLE_ANY_DEVICE=1: any vendor, for the CPU self-test on lavapipe;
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
#include "oracle/texel/texel_spv.h"
#include "oracle/tess/tess_spv.h"
#include "oracle/atomics/atomics_spv.h"
#include "oracle/shared/shared_spv.h"
#include "oracle/icb/icb_spv.h"
#include "oracle/rq/rq_spv.h"

typedef PFN_vkVoidFunction (*PFN_icd_gipa)(VkInstance, const char *);
#define FAIL(...) do { printf("ORACLE FAIL "); printf(__VA_ARGS__); printf("\n"); return 1; } while (0)

static VkDevice dev;
static PFN_vkCreateShaderModule CreateShaderModule; static PFN_vkDestroyShaderModule DestroyShaderModule;
static PFN_vkCreateComputePipelines CreateComputePipelines; static PFN_vkCreateGraphicsPipelines CreateGraphicsPipelines;
static PFN_vkDestroyPipeline DestroyPipeline;
static PFN_vkCreatePipelineBinariesKHR CreatePipelineBinaries; static PFN_vkGetPipelineBinaryDataKHR GetPipelineBinaryData;
static PFN_vkReleaseCapturedPipelineDataKHR ReleaseCapturedPipelineData; static PFN_vkDestroyPipelineBinaryKHR DestroyPipelineBinary;
static int capture;
static VkPipelineCreateFlags2KHR xflags;   /* pb54: added to every pipeline's flags2 (INDIRECT_BINDABLE) */
static VkPipeline *keep;                  /* pb54: the created pipeline is handed back instead of destroyed */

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
    if (r || !hi.pipelineBinaryCount || hi.pipelineBinaryCount > 5) FAIL("%s binaries rc=%d count %u", name, r, hi.pipelineBinaryCount);
    VkPipelineBinaryKHR bin[5] = { 0 };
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
                                               (capture ? VK_PIPELINE_CREATE_2_CAPTURE_DATA_BIT_KHR : 0) | xflags };
    VkComputePipelineCreateInfo ci = { VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO, &fl, 0,
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_COMPUTE_BIT, m, "main", NULL }, pl, VK_NULL_HANDLE, -1 };
    VkPipeline p = VK_NULL_HANDLE;
    VkResult r = CreateComputePipelines(dev, VK_NULL_HANDLE, 1, &ci, NULL, &p);
    DestroyShaderModule(dev, m, NULL);
    if (r) FAIL("%s compute pipeline %d", name, r);
    printf("ORACLE %s created\n", name);
    int bad = export_all(name, p);
    if (keep) *keep = p; else DestroyPipeline(dev, p, NULL);
    return bad;
}

static uint32_t view_mask;   /* M10: the multiview pass of the next graphics() (0: none) */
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
    VkPipelineRenderingCreateInfo ren = { VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO, NULL, view_mask, 1, &color,
                                          VK_FORMAT_UNDEFINED, VK_FORMAT_UNDEFINED };
    VkPipelineCreateFlags2CreateInfoKHR fl = { VK_STRUCTURE_TYPE_PIPELINE_CREATE_FLAGS_2_CREATE_INFO_KHR, &ren,
                                               (capture ? VK_PIPELINE_CREATE_2_CAPTURE_DATA_BIT_KHR : 0) | xflags };
    VkGraphicsPipelineCreateInfo ci = { VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, &fl, 0, 2, st, &vi, &ia, NULL, &vp, &rs, &ms,
                                        NULL, &cb, &ds, pl, VK_NULL_HANDLE, 0, VK_NULL_HANDLE, -1 };
    VkPipeline p = VK_NULL_HANDLE;
    VkResult r = CreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &ci, NULL, &p);
    DestroyShaderModule(dev, v, NULL); DestroyShaderModule(dev, f, NULL);
    if (r) FAIL("%s graphics pipeline %d", name, r);
    printf("ORACLE %s created\n", name);
    int bad = export_all(name, p);
    if (keep) *keep = p; else DestroyPipeline(dev, p, NULL);
    return bad;
}

/* pb41m: a mesh + fragment pipeline (no vertex input or assembly state), on the graphics layout with the mesh stage */
/* graphics_task: the same with an object (task) stage first, under the object layout (M11) */
static int graphics_task(VkPipelineLayout pl, const char *name, const uint32_t *ts, size_t tbytes, const uint32_t *ms_, size_t mbytes,
                         const uint32_t *fs, size_t fbytes);
static int graphics_mesh(VkPipelineLayout pl, const char *name, const uint32_t *ms_, size_t mbytes, const uint32_t *fs, size_t fbytes) {
    return graphics_task(pl, name, NULL, 0, ms_, mbytes, fs, fbytes);
}
static int graphics_task(VkPipelineLayout pl, const char *name, const uint32_t *ts, size_t tbytes, const uint32_t *ms_, size_t mbytes,
                         const uint32_t *fs, size_t fbytes) {
    printf("ORACLE graphics %s %smesh+fragment\n", name, ts ? "task+" : "");
    VkShaderModule m = module(ms_, mbytes), f = module(fs, fbytes), t = ts ? module(ts, tbytes) : VK_NULL_HANDLE;
    if (!m || !f || (ts && !t)) FAIL("%s shader modules", name);
    VkPipelineShaderStageCreateInfo st[3] = {
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_TASK_BIT_EXT, t, "main", NULL },
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_MESH_BIT_EXT, m, "main", NULL },
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_FRAGMENT_BIT, f, "main", NULL } };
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
                                               (capture ? VK_PIPELINE_CREATE_2_CAPTURE_DATA_BIT_KHR : 0) | xflags };
    VkGraphicsPipelineCreateInfo ci = { VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, &fl, 0, ts ? 3 : 2, ts ? st : st + 1, NULL, NULL, NULL, &vp, &rs, &ms,
                                        NULL, &cb, &ds, pl, VK_NULL_HANDLE, 0, VK_NULL_HANDLE, -1 };
    VkPipeline p = VK_NULL_HANDLE;
    VkResult r = CreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &ci, NULL, &p);
    DestroyShaderModule(dev, m, NULL); DestroyShaderModule(dev, f, NULL); if (t) DestroyShaderModule(dev, t, NULL);
    if (r) FAIL("%s mesh pipeline %d", name, r);
    printf("ORACLE %s created\n", name);
    int bad = export_all(name, p);
    if (keep) *keep = p; else DestroyPipeline(dev, p, NULL);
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
                                               (capture ? VK_PIPELINE_CREATE_2_CAPTURE_DATA_BIT_KHR : 0) | xflags };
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

/* ---- pb47 / pb48: layouts the device does not have ------------------------------------------------------------------- */
static PFN_vkCreateDescriptorSetLayout CreateDescriptorSetLayout; static PFN_vkCreatePipelineLayout CreatePipelineLayout;

/* a copy of one of the device's argument-set layouts, with new bands or mutable bindings */
struct vset {
    VkDescriptorSetLayoutCreateInfo ci;
    VkDescriptorSetLayoutBinding *b;
    VkMutableDescriptorTypeListEXT *lists;
    VkMutableDescriptorTypeCreateInfoEXT mci;
};
static const VkDescriptorType mut_sampled[2] = { VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER };
static const VkDescriptorType mut_storage[2] = { VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER };
/* mut: bindings 32+n and 480+n become mutable; otherwise two bands of 64 texel buffers are added. widen: stage bits added
 * to every binding (tessellation stages for the vertex set). 0, or -1 */
static int vset_make(struct vset *v, const VkDescriptorSetLayoutCreateInfo *base, int mut, VkShaderStageFlags widen) {
    memset(v, 0, sizeof *v);
    uint32_t n = base->bindingCount, extra = mut ? 0 : 128;
    v->b = calloc(n + extra, sizeof *v->b);
    if (!v->b) return -1;
    memcpy(v->b, base->pBindings, n * sizeof *v->b);
    VkShaderStageFlags st = 0;
    for (uint32_t i = 0; i < n; i++) if (v->b[i].binding == 640) st = v->b[i].stageFlags;
    for (uint32_t i = 0; i < n; i++) v->b[i].stageFlags |= widen;
    st |= widen;
    if (mut) {
        v->lists = calloc(n ? n : 1, sizeof *v->lists);
        if (!v->lists) return -1;
        for (uint32_t i = 0; i < n; i++) {
            uint32_t bi = v->b[i].binding;
            if (bi >= 32 && bi < 160 && v->b[i].descriptorType == VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE) {
                v->b[i].descriptorType = VK_DESCRIPTOR_TYPE_MUTABLE_EXT; v->lists[i] = (VkMutableDescriptorTypeListEXT){ 2, mut_sampled };
            } else if (bi >= 480 && bi < 608 && v->b[i].descriptorType == VK_DESCRIPTOR_TYPE_STORAGE_IMAGE) {
                v->b[i].descriptorType = VK_DESCRIPTOR_TYPE_MUTABLE_EXT; v->lists[i] = (VkMutableDescriptorTypeListEXT){ 2, mut_storage };
            }
        }
        v->mci = (VkMutableDescriptorTypeCreateInfoEXT){ VK_STRUCTURE_TYPE_MUTABLE_DESCRIPTOR_TYPE_CREATE_INFO_EXT, base->pNext, n, v->lists };
    } else {
        for (uint32_t i = 0; i < 64; i++) {
            v->b[n + i] = (VkDescriptorSetLayoutBinding){ 256 + i, VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER, 1, st, NULL };
            v->b[n + 64 + i] = (VkDescriptorSetLayoutBinding){ 320 + i, VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER, 1, st, NULL };
        }
    }
    v->ci = *base;
    v->ci.bindingCount = n + extra; v->ci.pBindings = v->b;
    v->ci.pNext = mut ? (const void *)&v->mci : base->pNext;
    return 0;
}
static void vset_free(struct vset *v) { free(v->b); free(v->lists); memset(v, 0, sizeof *v); }

/* a pipeline layout from three set create infos (fresh set layouts) and one push range; the layout id is printed */
static VkPipelineLayout mk_layout(const char *what, const VkDescriptorSetLayoutCreateInfo *const sets[NVG_PIPELINE_SETS],
                                  const VkPushConstantRange *push) {
    VkDescriptorSetLayout dl[NVG_PIPELINE_SETS];
    for (uint32_t s = 0; s < NVG_PIPELINE_SETS; s++) {
        VkResult r = CreateDescriptorSetLayout(dev, sets[s], NULL, &dl[s]);
        if (r) { printf("ORACLE %s set %u layout: %d\n", what, s, r); return VK_NULL_HANDLE; }
    }
    VkPipelineLayoutCreateInfo pli = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, NULL, 0, NVG_PIPELINE_SETS, dl, 1, push };
    VkPipelineLayout pl = VK_NULL_HANDLE;
    VkResult r = CreatePipelineLayout(dev, &pli, NULL, &pl);
    if (r) { printf("ORACLE %s pipeline layout: %d\n", what, r); return VK_NULL_HANDLE; }
    struct nvg_s3_id id;
    nvg_s3_layout_id(NVG_PIPELINE_SETS, sets, 1, push, &id);
    char w[96]; snprintf(w, sizeof w, "ORACLE layout %s id", what);
    hex(w, id.b, sizeof id.b);
    return pl;
}

/* tessellated draw: vertex + control + evaluation + fragment on a layout, dynamic rendering, patch list */
static int tess_pipeline(VkPipelineLayout pl, const char *name, const uint32_t *vs, size_t vb, const uint32_t *tc, size_t tcb,
                         const uint32_t *te, size_t teb, const uint32_t *fs, size_t fb, uint32_t patch_points) {
    printf("ORACLE tess %s vertex+control+evaluation+fragment, %u control points\n", name, patch_points);
    VkShaderModule m[4] = { module(vs, vb), module(tc, tcb), module(te, teb), module(fs, fb) };
    for (int i = 0; i < 4; i++) if (!m[i]) FAIL("%s shader module %d", name, i);
    static const VkShaderStageFlagBits sb[4] = { VK_SHADER_STAGE_VERTEX_BIT, VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT,
                                                 VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT, VK_SHADER_STAGE_FRAGMENT_BIT };
    VkPipelineShaderStageCreateInfo st[4];
    for (int i = 0; i < 4; i++) st[i] = (VkPipelineShaderStageCreateInfo){ VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, sb[i], m[i], "main", NULL };
    VkPipelineVertexInputStateCreateInfo vi = { VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
    VkPipelineInputAssemblyStateCreateInfo ia = { VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, NULL, 0,
                                                  VK_PRIMITIVE_TOPOLOGY_PATCH_LIST, VK_FALSE };
    VkPipelineTessellationStateCreateInfo ts = { VK_STRUCTURE_TYPE_PIPELINE_TESSELLATION_STATE_CREATE_INFO, NULL, 0, patch_points };
    VkPipelineViewportStateCreateInfo vp = { VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, NULL, 0, 1, NULL, 1, NULL };
    VkPipelineRasterizationStateCreateInfo rz = { VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO, NULL, 0,
        VK_FALSE, VK_FALSE, VK_POLYGON_MODE_FILL, VK_CULL_MODE_NONE, VK_FRONT_FACE_CLOCKWISE, VK_FALSE, 0, 0, 0, 1.0f };
    VkPipelineMultisampleStateCreateInfo ms = { VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO, NULL, 0, VK_SAMPLE_COUNT_1_BIT,
                                                VK_FALSE, 0, NULL, VK_FALSE, VK_FALSE };
    VkPipelineColorBlendAttachmentState cba = { 0 }; cba.colorWriteMask = ALL;
    VkPipelineColorBlendStateCreateInfo cb = { VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO, NULL, 0, VK_FALSE,
                                               VK_LOGIC_OP_COPY, 1, &cba, { 0, 0, 0, 0 } };
    VkDynamicState dyn[2] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
    VkPipelineDynamicStateCreateInfo dy = { VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO, NULL, 0, 2, dyn };
    VkFormat color = VK_FORMAT_R8G8B8A8_UNORM;
    VkPipelineRenderingCreateInfo ren = { VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO, NULL, 0, 1, &color, VK_FORMAT_UNDEFINED, VK_FORMAT_UNDEFINED };
    VkPipelineCreateFlags2CreateInfoKHR fl = { VK_STRUCTURE_TYPE_PIPELINE_CREATE_FLAGS_2_CREATE_INFO_KHR, &ren,
                                               (capture ? VK_PIPELINE_CREATE_2_CAPTURE_DATA_BIT_KHR : 0) | xflags };
    VkGraphicsPipelineCreateInfo ci = { VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, &fl, 0, 4, st, &vi, &ia, &ts, &vp, &rz, &ms,
                                        NULL, &cb, &dy, pl, VK_NULL_HANDLE, 0, VK_NULL_HANDLE, -1 };
    VkPipeline p = VK_NULL_HANDLE;
    VkResult r = CreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &ci, NULL, &p);
    for (int i = 0; i < 4; i++) DestroyShaderModule(dev, m[i], NULL);
    if (r) FAIL("%s tessellation pipeline %d", name, r);
    printf("ORACLE %s created\n", name);
    int bad = export_all(name, p);
    DestroyPipeline(dev, p, NULL);
    return bad;
}

/* pb54: VK_EXT_device_generated_commands with pipelines made the way NVGMetal makes them (README-icb.md "Phase 2") */
static int dgc_probe(PFN_vkGetDeviceProcAddr gdpa, VkPipelineLayout gl, VkPipelineLayout cl, const VkPushConstantRange *gp,
                     const VkPushConstantRange *cp, uint32_t on) {
#ifdef VK_EXT_device_generated_commands
    if (!on) { printf("ORACLE dgc skipped: the device has no VK_EXT_device_generated_commands (or maintenance5)\n"); return 0; }
    PFN_vkCreateIndirectExecutionSetEXT CreateSet = (PFN_vkCreateIndirectExecutionSetEXT)gdpa(dev, "vkCreateIndirectExecutionSetEXT");
    PFN_vkDestroyIndirectExecutionSetEXT DestroySet = (PFN_vkDestroyIndirectExecutionSetEXT)gdpa(dev, "vkDestroyIndirectExecutionSetEXT");
    PFN_vkCreateIndirectCommandsLayoutEXT CreateLayout = (PFN_vkCreateIndirectCommandsLayoutEXT)gdpa(dev, "vkCreateIndirectCommandsLayoutEXT");
    PFN_vkDestroyIndirectCommandsLayoutEXT DestroyLayout = (PFN_vkDestroyIndirectCommandsLayoutEXT)gdpa(dev, "vkDestroyIndirectCommandsLayoutEXT");
    PFN_vkGetGeneratedCommandsMemoryRequirementsEXT Req =
        (PFN_vkGetGeneratedCommandsMemoryRequirementsEXT)gdpa(dev, "vkGetGeneratedCommandsMemoryRequirementsEXT");
    if (!CreateSet || !DestroySet || !CreateLayout || !DestroyLayout || !Req) FAIL("dgc entry points");
    int bad = 0;
    for (int g = 1; g >= 0; g--) {
        VkPipeline p = VK_NULL_HANDLE;
        xflags = VK_PIPELINE_CREATE_2_INDIRECT_BINDABLE_BIT_EXT; keep = &p;
        int b = g ? graphics(gl, "ib_g", ib_ipv_vert, sizeof ib_ipv_vert, ib_ipf_frag, sizeof ib_ipf_frag)
                  : compute(cl, "ib_c", ib_ipc_comp, sizeof ib_ipc_comp);
        xflags = 0; keep = NULL;
        const char *what = g ? "graphics" : "compute";
        if (b || !p) { printf("ORACLE dgc %s INDIRECT_BINDABLE pipeline refused\n", what); bad = 1; continue; }
        VkShaderStageFlags st = g ? (VkShaderStageFlags)(VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT) : VK_SHADER_STAGE_COMPUTE_BIT;
        VkIndirectExecutionSetPipelineInfoEXT pi = { VK_STRUCTURE_TYPE_INDIRECT_EXECUTION_SET_PIPELINE_INFO_EXT, NULL, p, 4 };
        VkIndirectExecutionSetCreateInfoEXT si = { VK_STRUCTURE_TYPE_INDIRECT_EXECUTION_SET_CREATE_INFO_EXT, NULL,
                                                   VK_INDIRECT_EXECUTION_SET_INFO_TYPE_PIPELINES_EXT, { .pPipelineInfo = &pi } };
        VkIndirectExecutionSetEXT set = VK_NULL_HANDLE;
        VkResult r = CreateSet(dev, &si, NULL, &set);
        printf("ORACLE dgc %s execution set %d\n", what, r);
        VkIndirectCommandsExecutionSetTokenEXT es = { VK_INDIRECT_EXECUTION_SET_INFO_TYPE_PIPELINES_EXT, st };
        VkIndirectCommandsPushConstantTokenEXT pc = { { (g ? gp : cp)->stageFlags, 8, 8 } };
        VkIndirectCommandsLayoutTokenEXT tok[3] = {
            { VK_STRUCTURE_TYPE_INDIRECT_COMMANDS_LAYOUT_TOKEN_EXT, NULL, VK_INDIRECT_COMMANDS_TOKEN_TYPE_EXECUTION_SET_EXT, { .pExecutionSet = &es }, 0 },
            { VK_STRUCTURE_TYPE_INDIRECT_COMMANDS_LAYOUT_TOKEN_EXT, NULL, VK_INDIRECT_COMMANDS_TOKEN_TYPE_PUSH_CONSTANT_EXT, { .pPushConstant = &pc }, 4 },
            { VK_STRUCTURE_TYPE_INDIRECT_COMMANDS_LAYOUT_TOKEN_EXT, NULL,
              g ? VK_INDIRECT_COMMANDS_TOKEN_TYPE_DRAW_EXT : VK_INDIRECT_COMMANDS_TOKEN_TYPE_DISPATCH_EXT, { .pExecutionSet = NULL }, 12 } };
        const uint32_t stride = 12 + (g ? 16 : 12);
        VkIndirectCommandsLayoutCreateInfoEXT li = { VK_STRUCTURE_TYPE_INDIRECT_COMMANDS_LAYOUT_CREATE_INFO_EXT, NULL, 0, st, stride,
                                                     g ? gl : cl, 3, tok };
        VkIndirectCommandsLayoutEXT lay = VK_NULL_HANDLE;
        VkResult r2 = CreateLayout(dev, &li, NULL, &lay);
        printf("ORACLE dgc %s commands layout stride %u: %d\n", what, stride, r2);
        if (!r && !r2) {
            VkMemoryRequirements2 mr = { VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2 };
            VkGeneratedCommandsMemoryRequirementsInfoEXT ri = { VK_STRUCTURE_TYPE_GENERATED_COMMANDS_MEMORY_REQUIREMENTS_INFO_EXT, NULL,
                                                                set, lay, 16384, 0 };
            Req(dev, &ri, &mr);
            printf("ORACLE dgc %s preprocess for 16384 commands: %llu bytes, align %llu, types 0x%x\n", what,
                   (unsigned long long)mr.memoryRequirements.size, (unsigned long long)mr.memoryRequirements.alignment,
                   mr.memoryRequirements.memoryTypeBits);
        } else bad = 1;
        if (lay) DestroyLayout(dev, lay, NULL);
        if (set) DestroySet(dev, set, NULL);
        DestroyPipeline(dev, p, NULL);
    }
    return bad;
#else
    (void)gdpa; (void)gl; (void)cl; (void)gp; (void)cp;
    printf("ORACLE dgc skipped: built with Vulkan headers older than VK_EXT_device_generated_commands (on %u)\n", on);
    return 0;
#endif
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
    const int probe = argc > 2 && (!strcmp(argv[2], "texel") || !strcmp(argv[2], "tess") || !strcmp(argv[2], "icb"));
    const int rq = argc > 2 && !strcmp(argv[2], "rq");
    struct nvg_device_info info = { (PFN_vkGetInstanceProcAddr)gipa, any ? 0 : 0x10de, (probe ? NVG_DEV_PROBE : 0) | (rq ? NVG_DEV_RAY_TRACING : 0),
                                    "xnu-nvg-layout-oracle", NULL, 0 };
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
    D(CreateDescriptorSetLayout) D(CreatePipelineLayout)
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
    if (argc > 2 && !strcmp(argv[2], "mesh")) {
        /* pb41m (NVG_MESH=1, with the hook): the mesh stage's records and S3 state under the mesh graphics layout, and
         * ovst (a vertex that stores) on the same layout */
        printf("ORACLE mesh: mesh_layout %u vertex_stores %u\n", caps->mesh_layout, caps->vertex_stores);
        if (!caps->mesh_layout) { nvg_device_destroy(d); printf("ORACLE FAIL no mesh layout (NVG_MESH=1?)\n"); return 3; }
        bad |= graphics_mesh(gl, "omesh", or_omesh_mesh, sizeof or_omesh_mesh, or_otab_frag, sizeof or_otab_frag);
        bad |= graphics_mesh(gl, "omesh32", or_omesh32_mesh, sizeof or_omesh32_mesh, or_otab_frag, sizeof or_otab_frag);
        /* 20-dic: mesh stages that store and load no device memory, and a fragment that only reads a storage texture */
        bad |= graphics_mesh(gl, "omso", or_omso_mesh, sizeof or_omso_mesh, or_otab_frag, sizeof or_otab_frag);
        bad |= graphics_mesh(gl, "omsso", or_omsso_mesh, sizeof or_omsso_mesh, or_otab_frag, sizeof or_otab_frag);
        bad |= graphics_mesh(gl, "omfsld", or_omesh_mesh, sizeof or_omesh_mesh, or_ofsld_frag, sizeof or_ofsld_frag);
        if (caps->vertex_stores) bad |= graphics(gl, "ovst_m", or_ovst_vert, sizeof or_ovst_vert, or_otab_frag, sizeof or_otab_frag);
        {   /* M11: an object function under the object layout (set 3) */
            const VkDescriptorSetLayoutCreateInfo *os[4]; const VkPushConstantRange *op = NULL;
            VkPipelineLayout ol = nvg_device_object_layout(d, os, &op);
            if (!ol) { printf("ORACLE otask skipped: no object layout\n"); }
            else {
                struct nvg_s3_id oid;
                nvg_s3_layout_id(4, os, 1, op, &oid);
                hex("ORACLE layout object id", oid.b, sizeof oid.b);
                bad |= graphics_task(ol, "otask", or_otask_task, sizeof or_otask_task, or_otaskm_mesh, sizeof or_otaskm_mesh,
                                     or_otab_frag, sizeof or_otab_frag);
                bad |= graphics_task(ol, "otasksh", or_otasksh_task, sizeof or_otasksh_task, or_otaskm_mesh, sizeof or_otaskm_mesh,
                                     or_otab_frag, sizeof or_otab_frag);   /* threadgroup memory in the object stage (ronda 54) */
                bad |= graphics_task(ol, "otasksh2", or_otasksh2_task, sizeof or_otasksh2_task, or_otaskm_mesh, sizeof or_otaskm_mesh,
                                     or_otab_frag, sizeof or_otab_frag);   /* the same with a 116-byte payload */
                bad |= graphics_task(ol, "otasksh3", or_otasksh3_task, sizeof or_otasksh3_task, or_otaskm_mesh, sizeof or_otaskm_mesh,
                                     or_otab_frag, sizeof or_otab_frag);   /* a 12-byte shared block */
                bad |= graphics_mesh(ol, "omesh_o", or_omesh_mesh, sizeof or_omesh_mesh, or_otab_frag, sizeof or_otab_frag);   /* mesh alone, same layout */
                /* 20-dic: object stages that store to device memory or a storage texture and load no device memory */
                bad |= graphics_task(ol, "otso", or_otso_task, sizeof or_otso_task, or_otaskm_mesh, sizeof or_otaskm_mesh,
                                     or_otab_frag, sizeof or_otab_frag);
                bad |= graphics_task(ol, "otsso", or_otsso_task, sizeof or_otsso_task, or_otaskm_mesh, sizeof or_otaskm_mesh,
                                     or_otab_frag, sizeof or_otab_frag);
            }
        }
        nvg_device_destroy(d);
        printf(bad ? "ORACLE FAIL\n" : "ORACLE PASS\n");
        return bad ? 3 : 0;
    }
    if (argc > 2 && !strcmp(argv[2], "texel")) {
        printf("ORACLE probe features: mutable_descriptors %u tessellation %u\n", caps->mutable_descriptors, caps->tessellation);
        struct vset cb_, g0b, g1b, cm, g0m, g1m;
        const VkDescriptorSetLayoutCreateInfo *ci[NVG_PIPELINE_SETS];
        if (vset_make(&cb_, cs[0], 0, 0) || vset_make(&g0b, gs[0], 0, 0) || vset_make(&g1b, gs[1], 0, 0) ||
            vset_make(&cm, cs[0], 1, 0) || vset_make(&g0m, gs[0], 1, 0) || vset_make(&g1m, gs[1], 1, 0)) FAIL("out of memory");
        /* layout "band": compute, then vertex + fragment */
        ci[0] = &cb_.ci; ci[1] = cs[1]; ci[2] = cs[2];
        VkPipelineLayout lb = mk_layout("texel-band-compute", ci, cp);
        if (lb) bad |= compute(lb, "tb_c", tx_tbc_comp, sizeof tx_tbc_comp); else bad = 1;
        ci[0] = &g0b.ci; ci[1] = &g1b.ci; ci[2] = gs[2];
        VkPipelineLayout gb = mk_layout("texel-band-graphics", ci, gp);
        if (gb && caps->fragment_stores) bad |= graphics(gb, "tb_g", tx_tbv_vert, sizeof tx_tbv_vert, tx_tbf_frag, sizeof tx_tbf_frag);
        else printf("ORACLE tb_g skipped: %s\n", gb ? "no fragmentStoresAndAtomics" : "layout refused");
        /* layout "mutable" (the reference driver's way) */
        if (caps->mutable_descriptors) {
            ci[0] = &cm.ci; ci[1] = cs[1]; ci[2] = cs[2];
            VkPipelineLayout lm = mk_layout("texel-mutable-compute", ci, cp);
            if (lm) { bad |= compute(lm, "tm_c", tx_tmc_comp, sizeof tx_tmc_comp); bad |= compute(lm, "tm_x", tx_tmx_comp, sizeof tx_tmx_comp); }
            else printf("ORACLE tm_c tm_x skipped: layout refused\n");
            ci[0] = &g0m.ci; ci[1] = &g1m.ci; ci[2] = gs[2];
            VkPipelineLayout gm = mk_layout("texel-mutable-graphics", ci, gp);
            if (gm && caps->fragment_stores) bad |= graphics(gm, "tm_g", tx_tmv_vert, sizeof tx_tmv_vert, tx_tmf_frag, sizeof tx_tmf_frag);
            else printf("ORACLE tm_g skipped: %s\n", gm ? "no fragmentStoresAndAtomics" : "layout refused");
        } else printf("ORACLE mutable layouts skipped: the device has no VK_EXT_mutable_descriptor_type\n");
        vset_free(&cb_); vset_free(&g0b); vset_free(&g1b); vset_free(&cm); vset_free(&g0m); vset_free(&g1m);
        nvg_device_destroy(d);
        printf(bad ? "ORACLE FAIL\n" : "ORACLE PASS\n");
        return bad ? 3 : 0;
    }
    if (argc > 2 && !strcmp(argv[2], "tess")) {
        printf("ORACLE probe features: mutable_descriptors %u tessellation %u\n", caps->mutable_descriptors, caps->tessellation);
        if (!caps->tessellation) FAIL("the device has no tessellationShader");
        const VkShaderStageFlags tess = VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT | VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT;
        struct vset g0;
        memset(&g0, 0, sizeof g0);
        {   /* set 0 as the device's, stages widened; no extra bands */
            VkDescriptorSetLayoutBinding *b = malloc(gs[0]->bindingCount * sizeof *b);
            if (!b) FAIL("out of memory");
            memcpy(b, gs[0]->pBindings, gs[0]->bindingCount * sizeof *b);
            for (uint32_t i = 0; i < gs[0]->bindingCount; i++) b[i].stageFlags |= tess;
            g0.ci = *gs[0]; g0.ci.pBindings = b; g0.b = b;
        }
        VkPushConstantRange tp = *gp; tp.stageFlags |= tess;
        const VkDescriptorSetLayoutCreateInfo *ci[NVG_PIPELINE_SETS] = { &g0.ci, gs[1], gs[2] };
        VkPipelineLayout tl = mk_layout("tess-graphics", ci, &tp);
        if (!tl) bad = 1;
        else {
            /* tq_p, tt_p (pb48's first samples) and the variants of the generator's table: domain, spacing, winding, point mode,
             * per-patch and extra per-control-point outputs, control points out. A failing one does not stop the others. */
            for (size_t i = 0; i < sizeof ts_variants / sizeof *ts_variants; i++) {
                const struct ts_variant *tv = &ts_variants[i];
                bad |= tess_pipeline(tl, tv->name, tv->vs, tv->vsb, tv->tc, tv->tcb, tv->te, tv->teb, tv->fs, tv->fsb, tv->points);
            }
        }
        vset_free(&g0);
        nvg_device_destroy(d);
        printf(bad ? "ORACLE FAIL\n" : "ORACLE PASS\n");
        return bad ? 3 : 0;
    }
    if (argc > 2 && !strcmp(argv[2], "icb")) {
        printf("ORACLE probe features: dgc %u\n", caps->dgc);
        bad |= graphics(gl, "ip_v", ib_ipv_vert, sizeof ib_ipv_vert, rd_fnone_frag, sizeof rd_fnone_frag);
        bad |= graphics(gl, "ip_vf", ib_ipv_vert, sizeof ib_ipv_vert, ib_ipf_frag, sizeof ib_ipf_frag);
        bad |= compute(cl, "ip_c", ib_ipc_comp, sizeof ib_ipc_comp);
        bad |= dgc_probe(gdpa, gl, cl, gp, cp, caps->dgc);
        nvg_device_destroy(d);
        printf(bad ? "ORACLE FAIL\n" : "ORACLE PASS\n");
        return bad ? 3 : 0;
    }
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
    if (argc > 2 && !strcmp(argv[2], "graphite")) {
        /* pb55: Brave's Graphite interface (flat uint, noperspective vec4, vec2, float, float; oracle/render/sv2.vert +
         * swi.frag), refused cold from NVGMetal's blobs although their NVuc is the driver's own byte for byte
         * (research/webgl/msl bisect2, pb32d): the driver's export, for its state words; swj (two varyings) is taken */
#define G(n, fs, d, s, m) bad |= render_variant(gl, n, rd_sv2_vert, sizeof rd_sv2_vert, fs, sizeof fs, d, s, m, VK_FORMAT_B8G8R8A8_UNORM, 0, ALL)
        G("g_five", rd_swi_frag, VK_FORMAT_UNDEFINED, VK_FORMAT_UNDEFINED, VK_SAMPLE_COUNT_1_BIT);
        G("g_two", rd_swj_frag, VK_FORMAT_UNDEFINED, VK_FORMAT_UNDEFINED, VK_SAMPLE_COUNT_1_BIT);
        G("g_five_d16", rd_swi_frag, VK_FORMAT_D16_UNORM, VK_FORMAT_UNDEFINED, VK_SAMPLE_COUNT_1_BIT);
#undef G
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
    if (rq) {
        /* pb51: a ray query (oracle/rq/rq.comp) under the compute layout, on a device with VK_KHR_ray_query: the driver's
         * own S3 state for a pipeline that traces (air2nvvm's air.intersect -> nv_rq_* gives the same NVuc words) */
        printf("ORACLE ray query: accel_struct %u ray_query %u\n", caps->accel_struct, caps->ray_query);
        if (!caps->accel_struct || !caps->ray_query) { nvg_device_destroy(d); printf("ORACLE FAIL no ray query\n"); return 3; }
        bad |= compute(cl, "rq_comp", rq_comp, sizeof rq_comp);
        nvg_device_destroy(d);
        printf(bad ? "ORACLE FAIL\n" : "ORACLE PASS\n");
        return bad ? 3 : 0;
    }
    if (argc > 2 && !strcmp(argv[2], "shared")) {
        /* pb52: one compute shader per shared memory size; a size past the device's limit is refused and reported */
        printf("ORACLE shared: maxComputeSharedMemorySize %u\n", caps->props.limits.maxComputeSharedMemorySize);
        for (size_t i = 0; i < sizeof shm_variants / sizeof *shm_variants; i++)
            bad |= compute(cl, shm_variants[i].name, shm_variants[i].spv, shm_variants[i].bytes);
        bad |= compute(cl, "sh_base", at_a_sh_add_u, sizeof at_a_sh_add_u);
        nvg_device_destroy(d);
        printf(bad ? "ORACLE FAIL\n" : "ORACLE PASS\n");
        return bad ? 3 : 0;
    }
    if (argc > 2 && !strcmp(argv[2], "atomics")) {
        /* pb49: one atomic per compute shader, on a buffer word and on a shared word, result used and ignored: the driver's own
         * lowering (icd.glvc of each dump, tools/atomic_ops.py) gives the op word of each */
        for (size_t i = 0; i < sizeof at_variants / sizeof *at_variants; i++)
            bad |= compute(cl, at_variants[i].name, at_variants[i].spv, at_variants[i].bytes);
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
    if (caps->fragment_stores && caps->fs_interlock)   /* S6: the same inside a pixel-ordered interlock (raster order groups) */
        bad |= graphics(gl, "ofsi", or_otab_vert, sizeof or_otab_vert, or_ofsi_frag, sizeof or_ofsi_frag);
    else printf("ORACLE ofsi skipped: no fragmentStoresAndAtomics or fragmentShaderPixelInterlock\n");
    if (caps->fragment_stores) {   /* S6/rogbuf: a fragment that writes device memory (load and store, store only) */
        bad |= graphics(gl, "ofst", or_otab_vert, sizeof or_otab_vert, or_ofst_frag, sizeof or_ofst_frag);
        bad |= graphics(gl, "ofsts", or_otab_vert, sizeof or_otab_vert, or_ofsts_frag, sizeof or_ofsts_frag);
    } else printf("ORACLE ofst skipped: no fragmentStoresAndAtomics\n");
    if (caps->fragment_stores && caps->fs_interlock)   /* and the read-modify-write of a buffer inside the interlock */
        bad |= graphics(gl, "ofsib", or_otab_vert, sizeof or_otab_vert, or_ofsib_frag, sizeof or_ofsib_frag);
    /* 20-dic: a fragment that only reads a storage texture; vertex stages that store and load no device memory */
    bad |= graphics(gl, "ofsld", or_otab_vert, sizeof or_otab_vert, or_ofsld_frag, sizeof or_ofsld_frag);
    if (caps->vertex_stores) {
        bad |= graphics(gl, "ovso", or_ovso_vert, sizeof or_ovso_vert, or_otab_frag, sizeof or_otab_frag);
        bad |= graphics(gl, "ovsso", or_ovsso_vert, sizeof or_ovsso_vert, or_otab_frag, sizeof or_otab_frag);
    } else printf("ORACLE ovso skipped: no vertexPipelineStoresAndAtomics\n");
    if (caps->multiview) {   /* M10: a vertex that reads its view index in a multiview pass (vertex amplification) */
        view_mask = 3;
        bad |= graphics(gl, "omv", or_omv_vert, sizeof or_omv_vert, or_otab_frag, sizeof or_otab_frag);
        bad |= graphics(gl, "omvf", or_omv_vert, sizeof or_omv_vert, or_omv_frag, sizeof or_omv_frag);   /* the fragment reads it too */
        view_mask = 0;
    } else printf("ORACLE omv skipped: no multiview\n");
    if (caps->vertex_stores)   /* pb41vs: a vertex function that writes (vertexPipelineStoresAndAtomics) */
        bad |= graphics(gl, "ovst", or_ovst_vert, sizeof or_ovst_vert, or_otab_frag, sizeof or_otab_frag);
    else printf("ORACLE ovst skipped: no vertexPipelineStoresAndAtomics\n");
    bad |= graphics(gl, "gdonor", nvg_s3_donor_v, sizeof nvg_s3_donor_v, nvg_s3_donor_f, sizeof nvg_s3_donor_f);
    nvg_device_destroy(d);
    printf(bad ? "ORACLE FAIL\n" : "ORACLE PASS\n");
    return bad ? 3 : 0;
}
