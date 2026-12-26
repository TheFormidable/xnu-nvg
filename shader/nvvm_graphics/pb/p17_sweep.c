/* SPDX-License-Identifier: GPL-3.0-only
 *
 * P17 (pb32, NVG_PB_GFX=8): the pipeline-state sweep. The GLVC keys NVIDIA's ICD derives from the pipeline and not
 * from the shader (dp fragmentOutputMask, numDeadOutputMask/deadOutputMask, blendOpt*, cgopts vertexMode;
 * tools/dp_template.py STATE) decide part of the code, and NVGMetal has to compute them from a Metal pipeline
 * descriptor with no SPIR-V to hand the driver. This creates one graphics pipeline per configuration below (never
 * drawn: the compiles are the data), under the air2nvvm hook in capture mode, so each configuration's vertex and
 * fragment GLVC land in the capture directory next to the line "P17 cfg <n> ..." describing it. Each configuration's
 * modules carry the entry point "cNNN" (the SPIR-V's "main" rewritten, same length), which names its capture files
 * NNN-<model>-cNNN and keeps the driver from reusing an earlier compile. Dynamic rendering: no render pass objects.
 * tools/state_sweep.py joins the two. Included by test_pipeline_binary.c. */

enum { SW_F = 1, SW_U, SW_R, SW_D, SW_K, SW_Z, SW_N, SW_A, SW_B, SW_C, SW_E, SW_G, SW_H, SW_I, SW_J };   /* fragment shader: swf, swu, swr, swd, swk, swz, swn, swa, swb, swc, swe, swg, swh, swi, swj (both behind sv2.vert); 0 none (rasterizer discard) */
struct sw_cfg {
    const char *what;
    int fs;
    uint32_t n; VkFormat fmt[8]; VkColorComponentFlags mask[8];
    int blend;          /* 0 off, 1 alpha (SRC_ALPHA, 1-SRC_ALPHA, ADD), 2 additive (ONE, ONE, ADD), 3 constant color, 4 MAX */
    VkFormat depth; int dwrite, dtest, swrite;
    int topo; int discard;   /* topo: 0 triangle list, 1 points, 2 lines */
    VkSampleCountFlagBits samples; int a2c, sshading, logic;
};
#define F4 0xf
#define RGBA8 VK_FORMAT_R8G8B8A8_UNORM
static const struct sw_cfg sw_cfgs[] = {
    { "1 RGBA8", SW_F, 1, { RGBA8 }, { F4 } },
    { "1 RGBA8 blend alpha", SW_F, 1, { RGBA8 }, { F4 }, 1 },
    { "1 RGBA8 mask RG", SW_F, 1, { RGBA8 }, { 3 } },
    { "1 RGBA8 mask A", SW_F, 1, { RGBA8 }, { 8 } },
    { "1 R8", SW_F, 1, { VK_FORMAT_R8_UNORM }, { F4 } },
    { "1 RG16F", SW_F, 1, { VK_FORMAT_R16G16_SFLOAT }, { F4 } },
    { "1 RGBA16F blend additive", SW_F, 1, { VK_FORMAT_R16G16B16A16_SFLOAT }, { F4 }, 2 },
    { "1 RGBA16F", SW_F, 1, { VK_FORMAT_R16G16B16A16_SFLOAT }, { F4 } },
    { "1 RGBA32F", SW_F, 1, { VK_FORMAT_R32G32B32A32_SFLOAT }, { F4 } },
    { "1 BGRA8 blend alpha", SW_F, 1, { VK_FORMAT_B8G8R8A8_UNORM }, { F4 }, 1 },
    { "1 RGBA8_SRGB blend alpha", SW_F, 1, { VK_FORMAT_R8G8B8A8_SRGB }, { F4 }, 1 },
    { "1 A2B10G10R10 blend alpha", SW_F, 1, { VK_FORMAT_A2B10G10R10_UNORM_PACK32 }, { F4 }, 1 },
    { "1 R5G6B5", SW_F, 1, { VK_FORMAT_R5G6B5_UNORM_PACK16 }, { F4 } },
    { "1 RGBA8 blend additive", SW_F, 1, { RGBA8 }, { F4 }, 2 },
    { "1 RGBA8 blend constant", SW_F, 1, { RGBA8 }, { F4 }, 3 },
    { "1 RGBA8 blend max", SW_F, 1, { RGBA8 }, { F4 }, 4 },
    { "1 R32_UINT (swu)", SW_U, 1, { VK_FORMAT_R32_UINT }, { F4 } },
    { "2 RGBA8_UINT RGBA8 (swu)", SW_U, 2, { VK_FORMAT_R8G8B8A8_UINT, RGBA8 }, { F4, F4 } },
    { "2 RGBA8 RGBA16F", SW_F, 2, { RGBA8, VK_FORMAT_R16G16B16A16_SFLOAT }, { F4, F4 } },
    { "2 RGBA8 RGBA8 blend alpha", SW_F, 2, { RGBA8, RGBA8 }, { F4, F4 }, 1 },
    { "8 RGBA8 masks F,1,2,4,8,3,0,F", SW_F, 8, { RGBA8, RGBA8, RGBA8, RGBA8, RGBA8, RGBA8, RGBA8, RGBA8 }, { F4, 1, 2, 4, 8, 3, 0, F4 } },
    { "2 UNDEFINED RGBA8", SW_F, 2, { VK_FORMAT_UNDEFINED, RGBA8 }, { F4, F4 } },
    { "4 R8 RG8 RGB10A2 RGBA32F", SW_F, 4, { VK_FORMAT_R8_UNORM, VK_FORMAT_R8G8_UNORM, VK_FORMAT_A2B10G10R10_UNORM_PACK32,
                                            VK_FORMAT_R32G32B32A32_SFLOAT }, { F4, F4, F4, F4 } },
    { "1 RGBA8 + D32 write", SW_F, 1, { RGBA8 }, { F4 }, 0, VK_FORMAT_D32_SFLOAT, 1, 1 },
    { "1 RGBA8 + D32 test only", SW_F, 1, { RGBA8 }, { F4 }, 0, VK_FORMAT_D32_SFLOAT, 0, 1 },
    { "1 RGBA8 + D32S8 stencil write", SW_F, 1, { RGBA8 }, { F4 }, 0, VK_FORMAT_D32_SFLOAT_S8_UINT, 0, 1, 1 },
    { "1 RGBA8 + D32 write (swd: depth out)", SW_D, 1, { RGBA8 }, { F4 }, 0, VK_FORMAT_D32_SFLOAT, 1, 1 },
    { "1 RGBA8 (swk: discard)", SW_K, 1, { RGBA8 }, { F4 } },
    { "1 RGBA8 (swr: reads o1, o2.y)", SW_R, 1, { RGBA8 }, { F4 } },
    { "1 RGBA8 points", SW_F, 1, { RGBA8 }, { F4 }, 0, 0, 0, 0, 0, 1 },
    { "1 RGBA8 lines", SW_F, 1, { RGBA8 }, { F4 }, 0, 0, 0, 0, 0, 2 },
    { "rasterizer discard, no fragment", 0, 0, { 0 }, { 0 }, 0, 0, 0, 0, 0, 0, 1 },
    { "1 RGBA8 4x alpha to coverage", SW_F, 1, { RGBA8 }, { F4 }, 0, 0, 0, 0, 0, 0, 0,
      VK_SAMPLE_COUNT_4_BIT, 1 },
    { "1 RGBA8 4x sample shading", SW_F, 1, { RGBA8 }, { F4 }, 0, 0, 0, 0, 0, 0, 0,
      VK_SAMPLE_COUNT_4_BIT, 0, 1 },
    { "1 RGBA8_UINT logic op XOR (swu)", SW_U, 1, { VK_FORMAT_R8G8B8A8_UINT }, { F4 }, 0, 0, 0, 0, 0,
      0, 0, 0, 0, 0, 1 },
    /* pb32b (appended: earlier numbers unchanged): gl_FragCoord.z/w and noperspective with depth (WebGL refusals) */
    { "1 RGBA8 + D16 write (swf)", SW_F, 1, { RGBA8 }, { F4 }, 0, VK_FORMAT_D16_UNORM, 1, 1 },
    { "1 RGBA8 4x + D32S8 write+stencil (swf)", SW_F, 1, { RGBA8 }, { F4 }, 0, VK_FORMAT_D32_SFLOAT_S8_UINT, 1, 1, 1, 0, 0, VK_SAMPLE_COUNT_4_BIT },
    { "1 RGBA8 (swz: FragCoord.zw, o1)", SW_Z, 1, { RGBA8 }, { F4 } },
    { "1 RGBA8 + D16 write (swz)", SW_Z, 1, { RGBA8 }, { F4 }, 0, VK_FORMAT_D16_UNORM, 1, 1 },
    { "1 RGBA8 4x + D32S8 write+stencil (swz)", SW_Z, 1, { RGBA8 }, { F4 }, 0, VK_FORMAT_D32_SFLOAT_S8_UINT, 1, 1, 1, 0, 0, VK_SAMPLE_COUNT_4_BIT },
    { "1 RGBA8 4x (swz)", SW_Z, 1, { RGBA8 }, { F4 }, 0, 0, 0, 0, 0, 0, 0, VK_SAMPLE_COUNT_4_BIT },
    { "1 RGBA8 (swn: FragCoord.xyzw, noperspective o1)", SW_N, 1, { RGBA8 }, { F4 } },
    { "1 RGBA8 + D16 write (swn)", SW_N, 1, { RGBA8 }, { F4 }, 0, VK_FORMAT_D16_UNORM, 1, 1 },
    { "1 RGBA8 + D16 test only (swn)", SW_N, 1, { RGBA8 }, { F4 }, 0, VK_FORMAT_D16_UNORM, 0, 1 },
    { "1 RGBA8 4x + D32S8 write+stencil (swn)", SW_N, 1, { RGBA8 }, { F4 }, 0, VK_FORMAT_D32_SFLOAT_S8_UINT, 1, 1, 1, 0, 0, VK_SAMPLE_COUNT_4_BIT },
    { "1 RGBA8 4x (swn)", SW_N, 1, { RGBA8 }, { F4 }, 0, 0, 0, 0, 0, 0, 0, VK_SAMPLE_COUNT_4_BIT },
    /* pb32c: which gl_FragCoord component adds the property of slot 19 (seen with .zw in pb32b) */
    { "1 RGBA8 (swa: FragCoord.x, o1)", SW_A, 1, { RGBA8 }, { F4 } },
    { "1 RGBA8 (swb: FragCoord.z, o1)", SW_B, 1, { RGBA8 }, { F4 } },
    { "1 RGBA8 (swc: FragCoord.w, o1)", SW_C, 1, { RGBA8 }, { F4 } },
    { "1 RGBA8 (swe: FragCoord.z, o2)", SW_E, 1, { RGBA8 }, { F4 } },
    { "1 RGBA8 (swg: FragCoord.z, flat o0)", SW_G, 1, { RGBA8 }, { F4 } },
    { "1 RGBA8 (swh: FragCoord.z alone)", SW_H, 1, { RGBA8 }, { F4 } },
    /* pb32d: Graphite's interface (flat uint, noperspective vec4, vec2, float, float) behind sv2.vert */
    { "1 RGBA8 (sv2+swi: five varyings, FragCoord.xy)", SW_I, 1, { RGBA8 }, { F4 } },
    { "1 RGBA8 (sv2+swj: k, c, FragCoord.xy)", SW_J, 1, { RGBA8 }, { F4 } },
};

/* a copy of the module with every "main" (OpEntryPoint and OpName: the words 'main', 0) renamed */
static uint32_t *sw_renamed(const uint32_t *spv, size_t bytes, const char name[4]) {
    uint32_t *w = malloc(bytes), nm; if (!w) return NULL;
    memcpy(w, spv, bytes); memcpy(&nm, name, 4);
    for (size_t i = 5; i + 1 < bytes / 4; i++) if (w[i] == 0x6e69616du && w[i + 1] == 0) w[i] = nm;
    return w;
}

static int p17(struct ctx *c, PFN_vkGetDeviceProcAddr gdpa) {
    VkDevice dev = c->dev; VkResult r;
    E(CreatePipelineLayout) E(CreateShaderModule) E(DestroyShaderModule) E(CreateGraphicsPipelines) E(DestroyPipeline)
    VkPipelineLayoutCreateInfo plci = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
    VkPipelineLayout pl; if (CreatePipelineLayout(dev, &plci, NULL, &pl)) FAIL("P17 pipeline layout");
    static const struct { const uint32_t *p; size_t n; } fsrc[] = { { NULL, 0 }, { swf_spv, sizeof swf_spv }, { swu_spv, sizeof swu_spv },
        { swr_spv, sizeof swr_spv }, { swd_spv, sizeof swd_spv }, { swk_spv, sizeof swk_spv },
        { swz_spv, sizeof swz_spv }, { swn_spv, sizeof swn_spv },
        { swa_spv, sizeof swa_spv }, { swb_spv, sizeof swb_spv }, { swc_spv, sizeof swc_spv }, { swe_spv, sizeof swe_spv },
        { swg_spv, sizeof swg_spv }, { swh_spv, sizeof swh_spv },
        { swi_spv, sizeof swi_spv }, { swj_spv, sizeof swj_spv } };
    int bad = 0; unsigned n = sizeof sw_cfgs / sizeof *sw_cfgs;
    for (unsigned k = 0; k < n; k++) {
        const struct sw_cfg *f = &sw_cfgs[k];
        char name[5]; snprintf(name, sizeof name, "c%03u", k);
        printf("P17 cfg %03u %s\n", k, f->what); fflush(stdout);
        const uint32_t *vsrc = f->fs >= SW_I ? sv2_spv : sw_spv; size_t vbytes = f->fs >= SW_I ? sizeof sv2_spv : sizeof sw_spv;
        uint32_t *vw = sw_renamed(vsrc, vbytes, name), *fw = f->fs ? sw_renamed(fsrc[f->fs].p, fsrc[f->fs].n, name) : NULL;
        if (!vw || (f->fs && !fw)) FAIL("P17 memory");
        VkShaderModuleCreateInfo vci = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, NULL, 0, vbytes, vw };
        VkShaderModuleCreateInfo fci = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, NULL, 0, f->fs ? fsrc[f->fs].n : 0, fw };
        VkShaderModule vs = VK_NULL_HANDLE, fs = VK_NULL_HANDLE;
        if (CreateShaderModule(dev, &vci, NULL, &vs) || (f->fs && CreateShaderModule(dev, &fci, NULL, &fs))) FAIL("P17 %03u modules", k);
        VkPipelineShaderStageCreateInfo st[2] = {
            { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_VERTEX_BIT, vs, name, NULL },
            { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_FRAGMENT_BIT, fs, name, NULL } };
        VkPipelineVertexInputStateCreateInfo vi = { VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
        VkPipelineInputAssemblyStateCreateInfo ia = { VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, NULL, 0,
            f->topo == 1 ? VK_PRIMITIVE_TOPOLOGY_POINT_LIST : f->topo == 2 ? VK_PRIMITIVE_TOPOLOGY_LINE_LIST : VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, VK_FALSE };
        VkViewport vp = { 0, 0, 64, 64, 0, 1 }; VkRect2D sc = { { 0, 0 }, { 64, 64 } };
        VkPipelineViewportStateCreateInfo vps = { VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, NULL, 0, 1, &vp, 1, &sc };
        VkPipelineRasterizationStateCreateInfo rs = { VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO, NULL, 0, VK_FALSE,
            f->discard ? VK_TRUE : VK_FALSE, VK_POLYGON_MODE_FILL, VK_CULL_MODE_NONE, VK_FRONT_FACE_COUNTER_CLOCKWISE, VK_FALSE, 0, 0, 0, 1.0f };
        VkPipelineMultisampleStateCreateInfo ms = { VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO, NULL, 0,
            f->samples ? f->samples : VK_SAMPLE_COUNT_1_BIT, f->sshading ? VK_TRUE : VK_FALSE, 1.0f, NULL, f->a2c ? VK_TRUE : VK_FALSE, VK_FALSE };
        VkPipelineColorBlendAttachmentState ba[8];
        for (uint32_t i = 0; i < 8; i++) {
            VkPipelineColorBlendAttachmentState b = { VK_FALSE, VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ZERO, VK_BLEND_OP_ADD,
                VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ZERO, VK_BLEND_OP_ADD, f->mask[i] };
            if (f->blend == 1) { b.blendEnable = VK_TRUE; b.srcColorBlendFactor = b.srcAlphaBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
                                 b.dstColorBlendFactor = b.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA; }
            if (f->blend == 2) { b.blendEnable = VK_TRUE; b.dstColorBlendFactor = b.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE; }
            if (f->blend == 3) { b.blendEnable = VK_TRUE; b.srcColorBlendFactor = VK_BLEND_FACTOR_CONSTANT_COLOR;
                                 b.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_COLOR; }
            if (f->blend == 4) { b.blendEnable = VK_TRUE; b.colorBlendOp = b.alphaBlendOp = VK_BLEND_OP_MAX; }
            ba[i] = b;
        }
        VkPipelineColorBlendStateCreateInfo cb = { VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO, NULL, 0,
            f->logic ? VK_TRUE : VK_FALSE, VK_LOGIC_OP_XOR, f->n, ba, { 0.25f, 0.5f, 0.75f, 1.0f } };
        VkStencilOpState so = { VK_STENCIL_OP_KEEP, f->swrite ? VK_STENCIL_OP_REPLACE : VK_STENCIL_OP_KEEP, VK_STENCIL_OP_KEEP,
            VK_COMPARE_OP_ALWAYS, 0xff, 0xff, 1 };
        VkPipelineDepthStencilStateCreateInfo ds = { VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO, NULL, 0,
            f->dtest ? VK_TRUE : VK_FALSE, f->dwrite ? VK_TRUE : VK_FALSE, VK_COMPARE_OP_LESS, VK_FALSE, f->swrite ? VK_TRUE : VK_FALSE, so, so, 0, 1 };
        int stencil = f->depth == VK_FORMAT_D32_SFLOAT_S8_UINT;
        VkPipelineRenderingCreateInfo ri = { VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO, NULL, 0, f->n, f->fmt, f->depth,
            stencil ? f->depth : VK_FORMAT_UNDEFINED };
        VkGraphicsPipelineCreateInfo gpci = { VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, &ri, 0, f->fs ? 2 : 1, st, &vi, &ia, NULL,
            f->discard ? NULL : &vps, &rs, f->discard ? NULL : &ms, f->depth ? &ds : NULL, f->fs ? &cb : NULL, NULL, pl,
            VK_NULL_HANDLE, 0, VK_NULL_HANDLE, -1 };
        VkPipeline p; double t0 = now_ms();
        r = CreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &gpci, NULL, &p);
        printf("P17 cfg %03u rc=%d in %.3f ms\n", k, r, now_ms() - t0); fflush(stdout);
        if (r) bad = 1; else DestroyPipeline(dev, p, NULL);
        DestroyShaderModule(dev, vs, NULL); if (fs) DestroyShaderModule(dev, fs, NULL);
        free(vw); free(fw);
    }
    printf("P17 %u configurations, %s\n", n, bad ? "some failed" : "all created");
    return bad;
}
