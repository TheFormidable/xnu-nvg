/* SPDX-License-Identifier: GPL-3.0-only */
/* nvg_render.c, part: render pipelines. Included by nvg_render.c only, in this place: it shares that file's static helpers. */
/* ---- render pipelines ------------------------------------------------------------------------------------------------ */
struct rvariant { uint64_t key; VkPipeline pipe; };
/* a pass's attachment formats (MTLPixelFormat) a variant renders to, when they are not the pipeline's own (C-081, C-099) */
struct rfmt { uint32_t color[8], depth, stencil; uint8_t mapped, map[8]; };   /* (zeroed whole: compared with memcmp) */
struct nvg_render_pipeline {
    struct nvg_device *d;
    nvg_render_build_fn build;
    nvg_render_mesh_build_fn mbuild;   /* mesh pipelines */
    uint32_t (*ml)[NVG_MESH_KEY_WORDS]; unsigned nml, mlcap;   /* the threadsPerMesh/ObjectThreadgroup and object threadgroup memory each mesh variant is built for (key >> 4, from 1) */
    void *ctx;
    struct nvg_render_pipeline_desc desc;
    struct nvg_render_state rs;
    uint32_t ncolor;
    VkFormat color_vk[8], depth_vk, stencil_vk;
    VkSampleCountFlagBits samples;
    uint32_t view_mask;                /* vertex amplification (multiview), 0: none */
    VkVertexInputBindingDescription vb[NVG_RENDER_VERTEX_BUFFERS]; uint32_t nvb;
    VkVertexInputBindingDivisorDescriptionEXT div[NVG_RENDER_VERTEX_BUFFERS]; uint32_t ndiv;
    VkVertexInputAttributeDescription va[31]; uint32_t nva;
    uint32_t vb_mask;                  /* the [[buffer(n)]] the vertex descriptor reads */
    VkPipelineColorBlendAttachmentState blend[8];
    pthread_mutex_t mu;
    struct rvariant *v; unsigned n, cap;   /* grow: no cap of our own on a pipeline's variants */
    unsigned gen;                          /* bumped when the variants end (B5): an encoder's remembered variant is stale */
    struct rfmt *fs; unsigned nfs, fscap;  /* other passes' formats the pipeline drew in (key >> 32, from 1) */
    struct nvg_render_pipeline *pnext, *pprev;   /* the device's pipelines (rdev.pipes, B5) */
};

static VkBlendFactor blend_factor(uint32_t f)
{
    static const uint8_t m[19] = { VK_BLEND_FACTOR_ZERO, VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_SRC_COLOR, VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR,
        VK_BLEND_FACTOR_SRC_ALPHA, VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA, VK_BLEND_FACTOR_DST_COLOR, VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR,
        VK_BLEND_FACTOR_DST_ALPHA, VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA, VK_BLEND_FACTOR_SRC_ALPHA_SATURATE,
        VK_BLEND_FACTOR_CONSTANT_COLOR, VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_COLOR, VK_BLEND_FACTOR_CONSTANT_ALPHA,
        VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_ALPHA, VK_BLEND_FACTOR_SRC1_COLOR, VK_BLEND_FACTOR_ONE_MINUS_SRC1_COLOR,
        VK_BLEND_FACTOR_SRC1_ALPHA, VK_BLEND_FACTOR_ONE_MINUS_SRC1_ALPHA };
    return (VkBlendFactor)m[f < 19 ? f : 0];
}
static VkColorComponentFlags write_mask(uint32_t m)   /* MTLColorWriteMask: red 8, green 4, blue 2, alpha 1 */
{
    return (m & 8 ? VK_COLOR_COMPONENT_R_BIT : 0) | (m & 4 ? VK_COLOR_COMPONENT_G_BIT : 0) |
           (m & 2 ? VK_COLOR_COMPONENT_B_BIT : 0) | (m & 1 ? VK_COLOR_COMPONENT_A_BIT : 0);
}
static int samples_ok(uint32_t n, VkSampleCountFlags have) { return n && !(n & (n - 1)) && n <= 64 && (have & n); }

#define REFUSE(...) do { nvg_say(why, why_len, __VA_ARGS__); return -1; } while (0)

static int pipeline_check(struct nvg_device *d, struct nvg_render_pipeline *p, char *why, size_t why_len)
{
    const struct nvg_render_pipeline_desc *ds = &p->desc;
    const VkPhysicalDeviceLimits *lim = &d->caps.props.limits;
    uint32_t samples = ds->samples ? ds->samples : 1;
    const struct nvg_device_caps *cp = &d->caps;
    if (ds->alpha_to_one && !cp->alpha_to_one) REFUSE("alphaToOneEnabled: the device has no alphaToOne feature");
    /* vertex amplification (M10) as a multiview pass: view i draws into slice i, the view index the shader reads is
     * the driver's (constant bank 0, offset 4: air2nvvm --amplification); one pipeline serves one count */
    if (ds->max_vertex_amplification > 1) {
        if (!cp->multiview) REFUSE("vertex amplification %u: the device has no multiview", ds->max_vertex_amplification);
        if (ds->max_vertex_amplification > cp->multiview) REFUSE("vertex amplification %u: past the device's %u views", ds->max_vertex_amplification, cp->multiview);
        if (ds->mesh || ds->tess.control_points) REFUSE("vertex amplification %u in a mesh or tessellation pipeline: not supported", ds->max_vertex_amplification);
        p->view_mask = ds->max_vertex_amplification == 32 ? 0xffffffffu : (1u << ds->max_vertex_amplification) - 1u;
    }
    if (ds->topology_class > NVG_TOPO_TRIANGLE) REFUSE("inputPrimitiveTopology %u is not a Metal topology class", ds->topology_class);
    if (!samples_ok(samples, lim->framebufferColorSampleCounts)) REFUSE("rasterSampleCount %u: the device does not render it", samples);
    p->samples = (VkSampleCountFlagBits)samples;
    /* color attachments */
    int first = -1;
    for (uint32_t i = 0; i < 8; i++) {
        const struct nvg_render_color_desc *a = &ds->color[i];
        if (!a->pixel_format) { p->color_vk[i] = VK_FORMAT_UNDEFINED; continue; }
        struct nvg_render_format f;
        if (nvg_render_pixel_format(a->pixel_format, &f) || !f.vk) REFUSE("color attachment %u: pixel format %u has no format on this device", i, a->pixel_format);
        if (f.depth || f.stencil) REFUSE("color attachment %u: %s is a depth or stencil format", i, f.name);
        if (!(f.features & VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT)) REFUSE("color attachment %u: %s is not renderable on this device", i, f.name);
        if (a->blending) {
            if (f.integer || !(f.features & VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT)) REFUSE("color attachment %u: %s cannot be blended", i, f.name);
            if (a->rgb_op > 4 || a->alpha_op > 4 || a->src_rgb > 18 || a->dst_rgb > 18 || a->src_alpha > 18 || a->dst_alpha > 18)
                REFUSE("color attachment %u: a blend factor or operation Metal does not have", i);
            if (a->src_rgb >= 15 || a->dst_rgb >= 15 || a->src_alpha >= 15 || a->dst_alpha >= 15) {
                if (!cp->dual_src_blend) REFUSE("color attachment %u: dual-source blending: the device has no dualSrcBlend feature", i);
                if (i >= lim->maxFragmentDualSrcAttachments) REFUSE("color attachment %u: dual-source blending past the device's %u attachments", i, lim->maxFragmentDualSrcAttachments);
            }
        }
        p->color_vk[i] = (VkFormat)f.vk;
        p->ncolor = i + 1;
        p->blend[i] = (VkPipelineColorBlendAttachmentState){ a->blending ? VK_TRUE : VK_FALSE, blend_factor(a->src_rgb), blend_factor(a->dst_rgb),
            (VkBlendOp)a->rgb_op, blend_factor(a->src_alpha), blend_factor(a->dst_alpha), (VkBlendOp)a->alpha_op, write_mask(a->write_mask) };
        if (!a->blending) {   /* factors and operations of a disabled blend are not compared below */
            VkColorComponentFlags m = p->blend[i].colorWriteMask;
            p->blend[i] = (VkPipelineColorBlendAttachmentState){ 0 };
            p->blend[i].colorWriteMask = m;
        }
        if (first < 0) first = (int)i;
    }
    /* without the independentBlend feature every attachment's state must be the same (unused ones take the first's) */
    for (uint32_t i = 0; i < p->ncolor; i++) {
        if (!ds->color[i].pixel_format) { p->blend[i] = p->blend[first]; continue; }
        if (!cp->independent_blend && memcmp(&p->blend[i], &p->blend[first], sizeof p->blend[i]))
            REFUSE("color attachments %d and %u blend or mask differently: the device has no independentBlend feature", first, i);
    }
    /* depth and stencil */
    p->depth_vk = p->stencil_vk = VK_FORMAT_UNDEFINED;
    if (ds->depth_format) {
        struct nvg_render_format f;
        if (nvg_render_pixel_format(ds->depth_format, &f) || !f.vk || !f.depth) REFUSE("depthAttachmentPixelFormat %u is not a depth format", ds->depth_format);
        if (!(f.features & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT)) REFUSE("depth format %s is not renderable on this device", f.name);
        p->depth_vk = (VkFormat)f.vk;
    }
    if (ds->stencil_format) {
        struct nvg_render_format f;
        if (nvg_render_pixel_format(ds->stencil_format, &f) || !f.vk || !f.stencil) REFUSE("stencilAttachmentPixelFormat %u is not a stencil format", ds->stencil_format);
        if (!(f.features & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT)) REFUSE("stencil format %s is not renderable on this device", f.name);
        p->stencil_vk = (VkFormat)f.vk;
    }
    /* Depth32Float with Stencil8 in two textures: the pass draws both through one Depth32Float_Stencil8 stand-in
     * (nvg_render_begin), which is the format the pipeline renders to */
    if (p->depth_vk && p->stencil_vk && p->depth_vk != p->stencil_vk) {
        struct nvg_render_format f;
        if (ds->depth_format != 252 || ds->stencil_format != 253)
            REFUSE("separate depth and stencil formats other than Depth32Float with Stencil8: Vulkan renders depth and stencil from one image");
        if (nvg_render_pixel_format(260, &f) || !f.vk || !(f.features & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT))
            REFUSE("Depth32Float with Stencil8: the device cannot render Depth32Float_Stencil8, which draws them as one image");
        p->depth_vk = p->stencil_vk = (VkFormat)f.vk;
    }
    if (ds->mesh) {
        if (!cp->mesh_layout) REFUSE("mesh pipeline: the device was made without the mesh stage (NVG_MESH=1 and VK_EXT_mesh_shader)");
        if (ds->tess.control_points) REFUSE("mesh pipeline: tessellation");
        if (ds->has_vertex_descriptor) REFUSE("mesh pipeline: a vertex descriptor");
    }
    /* tessellation */
    const int tess = ds->tess.control_points != 0;
    if (tess) {
        const struct nvg_tess_desc *t = &ds->tess;
        if (!cp->tessellation || !cp->tess_layout) REFUSE("tessellation: the device was made without the tessellation stages (NVG_TESSELLATION=1 and tessellationShader)");
        if (t->control_points > 32 || t->control_points > lim->maxTessellationPatchSize) REFUSE("tessellation: %u control points past the device's %u", t->control_points, lim->maxTessellationPatchSize);
        if (t->domain != NVG_TESS_DOMAIN_TRIANGLE && t->domain != NVG_TESS_DOMAIN_QUAD) REFUSE("tessellation: patch kind %u (Metal has triangle and quad patches)", t->domain);
        if (t->partition > NVG_TESS_PARTITION_FRACTIONAL_EVEN) REFUSE("tessellation: partition mode %u", t->partition);
        if (t->factor_step != NVG_TESS_FACTOR_CONSTANT && t->factor_step != NVG_TESS_FACTOR_PER_PATCH)
            REFUSE("tessellation: factor step function %u (per-instance factors: not supported)", t->factor_step);
        if (t->factor_format != NVG_TESS_FACTOR_HALF) REFUSE("tessellation: factor format %u (only half)", t->factor_format);
        if (t->winding > NVG_WINDING_COUNTER_CLOCKWISE) REFUSE("tessellation: output winding %u", t->winding);
        if (t->cp_index_type > NVG_TESS_CP_INDEX_UINT32) REFUSE("tessellation: control point index type %u", t->cp_index_type);
        if (t->max_factor > 64 || t->max_factor > lim->maxTessellationGenerationLevel) REFUSE("tessellation: maximum factor %u past the device's %u", t->max_factor, lim->maxTessellationGenerationLevel);
        if (!ds->has_vertex_descriptor) REFUSE("tessellation: no vertex descriptor (the control points come from it)");
    }
    /* vertex descriptor */
    if (ds->has_vertex_descriptor) {
        for (uint32_t i = 0; i < 31; i++) {
            const struct nvg_vertex_attribute_desc *a = &ds->attr[i];
            if (!a->format) continue;
            uint32_t bytes;
            VkFormat vf = nvg_vertex_format(a->format, &bytes);
            if (!vf) REFUSE("vertex attribute %u: format %u is not a Metal vertex format", i, a->format);
            if (i >= lim->maxVertexInputAttributes || !vertex_format_supported(d, vf))
                REFUSE("vertex attribute %u: format %u lacks a Vulkan vertex-buffer feature or exceeds attribute limits", i, a->format);
            if (a->buffer_index >= NVG_RENDER_VERTEX_BUFFERS || a->buffer_index >= lim->maxVertexInputBindings)
                REFUSE("vertex attribute %u reads buffer %u, past the device's %u vertex buffers", i, a->buffer_index, lim->maxVertexInputBindings);
            if (a->offset > lim->maxVertexInputAttributeOffset) REFUSE("vertex attribute %u: offset %u past the device's limit", i, a->offset);
            const struct nvg_vertex_layout_desc *l = &ds->layout[a->buffer_index];
            if (l->stride && (a->offset > l->stride || bytes > l->stride - a->offset)) REFUSE("vertex attribute %u (offset %u, %u bytes) is outside its buffer's stride %u", i, a->offset, bytes, l->stride);
            p->va[p->nva++] = (VkVertexInputAttributeDescription){ i, a->buffer_index, vf, a->offset };
            p->vb_mask |= 1u << a->buffer_index;
        }
        for (uint32_t b = 0; b < NVG_RENDER_VERTEX_BUFFERS; b++) {
            if (!(p->vb_mask >> b & 1)) continue;
            const struct nvg_vertex_layout_desc *l = &ds->layout[b];
            VkVertexInputRate rate = VK_VERTEX_INPUT_RATE_VERTEX;
            uint32_t stride = l->stride;
            switch (l->step_function) {
            case NVG_STEP_PER_VERTEX:
                if (tess) REFUSE("vertex buffer %u: per-vertex step function in a tessellated pipeline (Metal wants perPatchControlPoint)", b);
                if (l->step_rate > 1) REFUSE("vertex buffer %u: per-vertex step rate %u", b, l->step_rate);
                break;
            case NVG_STEP_PER_PATCH_CONTROL_POINT:   /* the pass-through vertex stage runs once per control point of a patch list: a per-vertex rate */
                if (!tess) REFUSE("vertex buffer %u: step function perPatchControlPoint in a pipeline that is not tessellated", b);
                if (l->step_rate > 1) REFUSE("vertex buffer %u: perPatchControlPoint step rate %u", b, l->step_rate);
                break;
            case NVG_STEP_CONSTANT: stride = 0; break;   /* every vertex and instance reads the same element */
            case NVG_STEP_PER_INSTANCE:
                rate = VK_VERTEX_INPUT_RATE_INSTANCE;
                if (l->step_rate == 1) break;
                if (!cp->vertex_divisor) REFUSE("vertex buffer %u: instance step rate %u: the device has no vertex attribute divisor", b, l->step_rate);
                if (l->step_rate == 0 && !cp->vertex_divisor_zero) REFUSE("vertex buffer %u: instance step rate 0: the device has no zero divisor", b);
                if (l->step_rate > rdev(d)->max_divisor) REFUSE("vertex buffer %u: instance step rate %u past the device's %u", b, l->step_rate, rdev(d)->max_divisor);
                p->div[p->ndiv++] = (VkVertexInputBindingDivisorDescriptionEXT){ b, l->step_rate };
                break;
            default: REFUSE("vertex buffer %u: step function %u (perPatch, tessellation): not supported", b, l->step_function);
            }
            if (stride > lim->maxVertexInputBindingStride) REFUSE("vertex buffer %u: stride %u past the device's limit", b, stride);
            if (stride % 4) REFUSE("vertex buffer %u: stride %u is not a multiple of 4", b, stride);
            p->vb[p->nvb++] = (VkVertexInputBindingDescription){ b, stride, rate };
        }
    }
    /* the GLVC's pipeline-state keys (nvg_glvc_state.h); depth and stencil writes are encoder state in Metal, so a
     * depth or stencil format counts as writing (the keys' conservative side) */
    struct nvg_render_state *rs = &p->rs;
    memset(rs, 0, sizeof *rs);
    rs->color_count = p->ncolor;
    for (uint32_t i = 0; i < p->ncolor; i++) {
        const struct nvg_render_color_desc *a = &ds->color[i];
        rs->color[i] = (struct nvg_color_attachment_state){ a->pixel_format, a->write_mask, a->blending, a->rgb_op, a->alpha_op,
                                                            a->src_rgb, a->dst_rgb, a->src_alpha, a->dst_alpha };
    }
    rs->depth_write = ds->depth_format != 0;
    rs->stencil_write = ds->stencil_format != 0;
    rs->samples = samples;
    rs->amplification = ds->max_vertex_amplification > 1 ? ds->max_vertex_amplification : 0;
    rs->alpha_to_coverage = ds->alpha_to_coverage;
    rs->per_sample = ds->per_sample;
    rs->rasterization = ds->rasterization;
    rs->object_stage = ds->mesh && ds->object;   /* meshUsesTaskShader */
    if (tess) {
        rs->tess_control_points = ds->tess.control_points;
        rs->tess_domain = ds->tess.domain;
        /* pow2: integer partitioning of the factors rounded up to a power of two (the control stage rounds them, as the
         * reference driver does: exp2(ceil(log2(f)))) */
        rs->tess_spacing = ds->tess.partition == NVG_TESS_PARTITION_INTEGER || ds->tess.partition == NVG_TESS_PARTITION_POW2 ? 0
                         : ds->tess.partition == NVG_TESS_PARTITION_FRACTIONAL_ODD ? 1 : 2;
        rs->tess_pow2 = ds->tess.partition == NVG_TESS_PARTITION_POW2;
        rs->tess_ccw = ds->tess.winding == NVG_WINDING_COUNTER_CLOCKWISE;
        rs->tess_factor_step = ds->tess.factor_step == NVG_TESS_FACTOR_PER_PATCH;
        rs->tess_max_factor = ds->tess.max_factor ? ds->tess.max_factor : 16;
    }
    return 0;
}

static uint32_t pipeline_viewports(const struct nvg_render_pipeline *p)
{
    if (!p->desc.viewport_index || !p->d->caps.multi_viewport) return 1;
    uint32_t m = p->d->caps.props.limits.maxViewports;
    return m > NVG_RENDER_VIEWPORTS ? NVG_RENDER_VIEWPORTS : m ? m : 1;
}

/* key: topology class (1-3) | fill << 2 | clamp << 3 | mesh variant << 4 | NVG_KEY_SLOC (the pass's programmable sample positions) */
#define NVG_KEY_SLOC 0x80000000u
/* Vulkan's formats for a pass's MTLPixelFormats (pipeline_check's rules: Depth32Float with Stencil8 is one stand-in) */
static int pass_vk(const struct rfmt *f, VkFormat color[8], uint32_t *ncolor, VkFormat *depth, VkFormat *stencil)
{
    struct nvg_render_format rf;
    *ncolor = 0;
    for (uint32_t i = 0; i < 8; i++) {
        color[i] = VK_FORMAT_UNDEFINED;
        if (!f->color[i]) continue;
        if (nvg_render_pixel_format(f->color[i], &rf) || !rf.vk) return -1;
        color[i] = (VkFormat)rf.vk; *ncolor = i + 1;
    }
    *depth = *stencil = VK_FORMAT_UNDEFINED;
    if (f->depth) { if (nvg_render_pixel_format(f->depth, &rf) || !rf.vk) return -1; *depth = (VkFormat)rf.vk; }
    if (f->stencil) { if (nvg_render_pixel_format(f->stencil, &rf) || !rf.vk) return -1; *stencil = (VkFormat)rf.vk; }
    if (*depth && *stencil && *depth != *stencil) {
        if (nvg_render_pixel_format(260, &rf) || !rf.vk) return -1;
        *depth = *stencil = (VkFormat)rf.vk;
    }
    return 0;
}

static VkResult build_variant(struct nvg_render_pipeline *p, uint64_t key64, VkPipeline *out, char *why, size_t why_len)
{
    const uint32_t key = (uint32_t)key64;
    static const VkPrimitiveTopology topo[4] = { VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, VK_PRIMITIVE_TOPOLOGY_POINT_LIST,
                                                 VK_PRIMITIVE_TOPOLOGY_LINE_LIST, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST };
    struct rdev *r = rdev(p->d);
    if (!r) { nvg_say(why, why_len, "the graphics layout could not be made"); return VK_ERROR_INITIALIZATION_FAILED; }
    VkPipelineVertexInputDivisorStateCreateInfoEXT dv = { VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_DIVISOR_STATE_CREATE_INFO_EXT, NULL, p->ndiv, p->div };
    VkPipelineVertexInputStateCreateInfo vi = { VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO, p->ndiv ? &dv : NULL, 0, p->nvb, p->vb, p->nva, p->va };
    const int tess = p->desc.tess.control_points != 0;
    VkPipelineInputAssemblyStateCreateInfo ia = { VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, NULL, 0,
                                                  tess ? VK_PRIMITIVE_TOPOLOGY_PATCH_LIST : topo[key & 3], VK_FALSE };
    VkPipelineTessellationStateCreateInfo ts = { VK_STRUCTURE_TYPE_PIPELINE_TESSELLATION_STATE_CREATE_INFO, NULL, 0, p->desc.tess.control_points };
    /* a vertex (or mesh) function that writes [[viewport_array_index]] picks one of setViewports' viewports: its pipeline has as
     * many as the device takes (Metal's 16 at most, multiViewport); the others have one, the state they were validated with */
    const uint32_t nvp = pipeline_viewports(p);
    VkPipelineViewportStateCreateInfo vp = { VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, NULL, 0, nvp, NULL, nvp, NULL };
    VkPipelineRasterizationStateCreateInfo rz = { VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO, NULL, 0,
        key >> 3 & 1 ? VK_TRUE : VK_FALSE, p->desc.rasterization ? VK_FALSE : VK_TRUE, key >> 2 & 1 ? VK_POLYGON_MODE_LINE : VK_POLYGON_MODE_FILL,
        VK_CULL_MODE_NONE, VK_FRONT_FACE_CLOCKWISE, VK_FALSE, 0, 0, 0, 1.0f };
    VkPipelineMultisampleStateCreateInfo ms = { VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO, NULL, 0, p->samples, VK_FALSE, 0, NULL,
                                                p->desc.alpha_to_coverage ? VK_TRUE : VK_FALSE, p->desc.alpha_to_one ? VK_TRUE : VK_FALSE };
    /* VkPipelineSampleLocationsStateCreateInfoEXT (its locations are dynamic: the pass's, at the draw) */
    struct { VkStructureType sType; const void *pNext; VkBool32 on; struct { VkStructureType sType; const void *pNext; VkSampleCountFlagBits per;
             VkExtent2D grid; uint32_t n; const void *loc; } info; } msl = { (VkStructureType)1000143002, NULL, VK_TRUE,
             { (VkStructureType)1000143000, NULL, p->samples, { 1, 1 }, 0, NULL } };
    if (key & NVG_KEY_SLOC) ms.pNext = &msl;
    VkPipelineDepthStencilStateCreateInfo dss = { .sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO };
    dss.minDepthBounds = 0; dss.maxDepthBounds = 1;
    /* the pass's formats when they are not the pipeline's: the same functions write the pass's attachments, as Apple's
     * GPUs draw them (an attachment the pipeline has no format for is not written) */
    uint32_t ncolor = p->ncolor;
    VkFormat color_vk[8], depth_vk = p->depth_vk, stencil_vk = p->stencil_vk;
    VkPipelineColorBlendAttachmentState blend[8];
    struct nvg_render_state rs = p->rs;
    memcpy(color_vk, p->color_vk, sizeof color_vk);
    memcpy(blend, p->blend, sizeof blend);
    if (key64 >> 32) {
        const struct rfmt *f = &p->fs[(key64 >> 32) - 1];
        if (pass_vk(f, color_vk, &ncolor, &depth_vk, &stencil_vk)) { nvg_say(why, why_len, "the pass's formats have no Vulkan format"); return VK_ERROR_FORMAT_NOT_SUPPORTED; }
        int first = -1;
        for (uint32_t i = 0; i < 8 && first < 0; i++) if (i < p->ncolor && p->desc.color[i].pixel_format) first = (int)i;
        for (uint32_t i = 0; i < ncolor && !f->mapped; i++) {
            if (i < p->ncolor && p->desc.color[i].pixel_format) {
                struct nvg_render_format rf;
                if (blend[i].blendEnable && (nvg_render_pixel_format(f->color[i], &rf) || !(rf.features & VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT))) {
                    nvg_say(why, why_len, "color attachment %u: the pipeline blends and the pass's format %u cannot be blended", i, f->color[i]);
                    return VK_ERROR_FORMAT_NOT_SUPPORTED;
                }
                continue;
            }
            blend[i] = (VkPipelineColorBlendAttachmentState){ 0 };
            if (!p->d->caps.independent_blend && first >= 0) blend[i] = p->blend[first];   /* all the same without independentBlend */
            else rs.color[i] = (struct nvg_color_attachment_state){ 0 };
        }
        rs.color_count = ncolor;
        if (f->mapped) {
            /* setColorAttachmentMap: the pipeline's attachment n (format, blending, write mask) and the function's output n
             * go to the pass's attachment map[n]; attachments nothing maps to are not written */
            if (!p->d->caps.independent_blend) { nvg_say(why, why_len, "a color attachment map needs independentBlend"); return VK_ERROR_FEATURE_NOT_PRESENT; }
            memset(blend, 0, sizeof blend);
            memset(rs.color, 0, sizeof rs.color);
            rs.mapped = 1;
            uint32_t taken = 0;
            for (uint32_t l = 0; l < 8; l++) {
                rs.color_map[l] = 8;
                if (l >= p->ncolor || !p->desc.color[l].pixel_format) continue;
                const uint32_t at = f->map[l];
                if (taken >> at & 1) { nvg_say(why, why_len, "the color attachment map sends two of the pipeline's attachments to %u", at); return VK_ERROR_FORMAT_NOT_SUPPORTED; }
                taken |= 1u << at;
                rs.color_map[l] = (uint8_t)at;
                if (at >= ncolor) continue;
                struct nvg_render_format rf;
                if (p->blend[l].blendEnable && (nvg_render_pixel_format(f->color[at], &rf) || !(rf.features & VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT))) {
                    nvg_say(why, why_len, "color attachment %u: the pipeline blends and the pass's format %u cannot be blended", at, f->color[at]);
                    return VK_ERROR_FORMAT_NOT_SUPPORTED;
                }
                blend[at] = p->blend[l];
                rs.color[at] = p->rs.color[l];
            }
        }
        for (uint32_t i = 0; i < 8; i++) rs.color[i].pixel_format = i < ncolor ? f->color[i] : 0;
        rs.depth_write = f->depth != 0;
        rs.stencil_write = f->stencil != 0;
    }
    VkPipelineColorBlendStateCreateInfo cb = { VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO, NULL, 0, VK_FALSE, VK_LOGIC_OP_COPY,
                                               ncolor, blend, { 0, 0, 0, 0 } };
    static const VkDynamicState dyn[] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR, VK_DYNAMIC_STATE_CULL_MODE,
        VK_DYNAMIC_STATE_FRONT_FACE, VK_DYNAMIC_STATE_DEPTH_BIAS, VK_DYNAMIC_STATE_DEPTH_BIAS_ENABLE, VK_DYNAMIC_STATE_BLEND_CONSTANTS,
        VK_DYNAMIC_STATE_STENCIL_REFERENCE, VK_DYNAMIC_STATE_STENCIL_COMPARE_MASK, VK_DYNAMIC_STATE_STENCIL_WRITE_MASK,
        VK_DYNAMIC_STATE_DEPTH_TEST_ENABLE, VK_DYNAMIC_STATE_DEPTH_WRITE_ENABLE, VK_DYNAMIC_STATE_DEPTH_COMPARE_OP,
        VK_DYNAMIC_STATE_STENCIL_TEST_ENABLE, VK_DYNAMIC_STATE_STENCIL_OP, VK_DYNAMIC_STATE_PRIMITIVE_TOPOLOGY,
        VK_DYNAMIC_STATE_PRIMITIVE_RESTART_ENABLE };
    /* a patch list has its own topology class: the last two states (topology, restart) are not dynamic then */
    /* a pipeline that reads attachments takes the feedback loop as dynamic state (fetch without copies): the encoder turns it on
     * for its draws; the others keep the state list they were validated with */
    VkDynamicState dynf[sizeof dyn / sizeof *dyn + 5];
    const int mesh = p->desc.mesh;
    uint32_t ndyn = (uint32_t)(sizeof dyn / sizeof *dyn) - (tess || mesh ? 2u : 0u);   /* a mesh pipeline has no input assembly either */
    memcpy(dynf, dyn, ndyn * sizeof *dyn);
    if (p->d->caps.depth_bounds) { dynf[ndyn++] = VK_DYNAMIC_STATE_DEPTH_BOUNDS; dynf[ndyn++] = VK_DYNAMIC_STATE_DEPTH_BOUNDS_TEST_ENABLE; }
    if (p->desc.fetch_mask && p->d->caps.fetch_local) dynf[ndyn++] = (VkDynamicState)1000524000;   /* VK_DYNAMIC_STATE_ATTACHMENT_FEEDBACK_LOOP_ENABLE_EXT */
    if (p->desc.dynamic_stride_mask && !mesh) dynf[ndyn++] = VK_DYNAMIC_STATE_VERTEX_INPUT_BINDING_STRIDE;   /* Vulkan 1.3 */
    if (p->d->caps.dyn_fill_clamp) { dynf[ndyn++] = VK_DYNAMIC_STATE_POLYGON_MODE_EXT; dynf[ndyn++] = VK_DYNAMIC_STATE_DEPTH_CLAMP_ENABLE_EXT; }
    if (key & NVG_KEY_SLOC) dynf[ndyn++] = (VkDynamicState)1000143000;   /* VK_DYNAMIC_STATE_SAMPLE_LOCATIONS_EXT */
    VkPipelineDynamicStateCreateInfo dy = { VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO, NULL, 0, ndyn, dynf };
    VkPipelineRenderingCreateInfo ri = { VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO, NULL, p->view_mask, ncolor, color_vk,
                                         depth_vk, stencil_vk };
    VkGraphicsPipelineCreateInfo ci = { VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, &ri, 0, 0, NULL, mesh ? NULL : &vi, mesh ? NULL : &ia,
                                        tess ? &ts : NULL, &vp, &rz, &ms,
                                        (depth_vk || stencil_vk) ? &dss : NULL, &cb, &dy, p->desc.object ? r->olayout : r->layout, VK_NULL_HANDLE, 0,
                                        VK_NULL_HANDLE, -1 };
    nvg_say(why, why_len, "ok");
    if (mesh) {
        const uint32_t i = (key & ~NVG_KEY_SLOC) >> 4;
        if (!i || i > p->nml) { nvg_say(why, why_len, "mesh variant %u has no threadgroup size", i); return VK_ERROR_INITIALIZATION_FAILED; }
        return p->mbuild(p->ctx, &ci, &rs, p->ml[i - 1], out, why, why_len);
    }
    return p->build(p->ctx, &ci, &rs, out, why, why_len);
}

static VkResult variant(struct nvg_render_pipeline *p, uint64_t key, VkPipeline *out, char *why, size_t why_len)
{
    pthread_mutex_lock(&p->mu);
    for (unsigned i = 0; i < p->n; i++)
        if (p->v[i].key == key) { *out = p->v[i].pipe; pthread_mutex_unlock(&p->mu); return VK_SUCCESS; }
    VkResult r = VK_ERROR_OUT_OF_HOST_MEMORY;
    if (p->n == p->cap) {
        unsigned cap = p->cap ? p->cap * 2 : 8;
        struct rvariant *v = realloc(p->v, cap * sizeof *v);
        if (v) { p->v = v; p->cap = cap; }
    }
    if (p->n < p->cap && !(r = build_variant(p, key, out, why, why_len))) p->v[p->n++] = (struct rvariant){ key, *out };
    pthread_mutex_unlock(&p->mu);
    return r;
}

static void pipe_list(struct nvg_device *d, struct nvg_render_pipeline *p)
{
    struct rdev *r = nvg_dev_ext(d, NVG_EXT_RENDER, NULL, NULL);
    if (!r) return;
    pthread_mutex_lock(&r->mu);
    p->pprev = NULL; p->pnext = r->pipes;
    if (r->pipes) r->pipes->pprev = p;
    r->pipes = p;
    pthread_mutex_unlock(&r->mu);
}
static void pipe_unlist(struct nvg_device *d, struct nvg_render_pipeline *p)
{
    struct rdev *r = nvg_dev_ext(d, NVG_EXT_RENDER, NULL, NULL);
    if (!r) return;
    pthread_mutex_lock(&r->mu);
    if (p->pprev) p->pprev->pnext = p->pnext; else if (r->pipes == p) r->pipes = p->pnext;
    if (p->pnext) p->pnext->pprev = p->pprev;
    p->pnext = p->pprev = NULL;
    pthread_mutex_unlock(&r->mu);
}

int nvg_render_pipeline_create(struct nvg_device *d, const struct nvg_render_pipeline_desc *desc, nvg_render_build_fn build,
                               void *ctx, struct nvg_render_pipeline **out, char *why, size_t why_len)
{
    *out = NULL;
    nvg_say(why, why_len, "ok");
    if (!desc || !build) REFUSE("no descriptor or build callback");
    if (!rdev(d)) REFUSE("the graphics layout could not be made (a Vulkan 1.3 entry point is missing, or no memory)");
    struct nvg_render_pipeline *p = calloc(1, sizeof *p);
    if (!p) REFUSE("out of memory");
    p->d = d; p->build = build; p->ctx = ctx; p->desc = *desc;
    pthread_mutex_init(&p->mu, NULL);
    if (pipeline_check(d, p, why, why_len)) { pthread_mutex_destroy(&p->mu); free(p); return -1; }
    uint32_t cls = desc->topology_class ? desc->topology_class : NVG_TOPO_TRIANGLE;
    VkPipeline v;
    VkResult r = variant(p, cls, &v, why, why_len);
    if (r) { pthread_mutex_destroy(&p->mu); free(p); return r; }
    pipe_list(d, p);
    *out = p;
    return 0;
}

int nvg_render_mesh_pipeline_create(struct nvg_device *d, const struct nvg_render_pipeline_desc *desc, nvg_render_mesh_build_fn build,
                                    void *ctx, struct nvg_render_pipeline **out, char *why, size_t why_len)
{
    *out = NULL;
    nvg_say(why, why_len, "ok");
    if (!desc || !build || !desc->mesh) REFUSE("no mesh descriptor or build callback");
    if (!rdev(d)) REFUSE("the graphics layout could not be made (a Vulkan 1.3 entry point is missing, or no memory)");
    if (desc->object && !rdev(d)->olayout) REFUSE("an object function needs the device's task stage (NVG_MESH=1 and taskShader)");
    struct nvg_render_pipeline *p = calloc(1, sizeof *p);
    if (!p) REFUSE("out of memory");
    p->d = d; p->mbuild = build; p->ctx = ctx; p->desc = *desc;
    pthread_mutex_init(&p->mu, NULL);
    if (pipeline_check(d, p, why, why_len)) { pthread_mutex_destroy(&p->mu); free(p); return -1; }
    pipe_list(d, p);
    *out = p;
    return 0;
}

/* the variant key of a mesh draw's threadgroup size: its index in p->ml, from 1, in bits 4 and up (0: no room) */
/* the variant key's high word for a pass's formats: 0 when they are the pipeline's own, else the set's place (from 1);
 * UINT64_MAX on no memory */
static uint64_t fmt_key(struct nvg_render_pipeline *p, const struct rfmt *f)
{
    int own = !f->mapped && f->depth == p->desc.depth_format && f->stencil == p->desc.stencil_format;
    for (uint32_t i = 0; i < 8 && own; i++) own = f->color[i] == p->desc.color[i].pixel_format;
    if (own) return 0;
    pthread_mutex_lock(&p->mu);
    unsigned i = 0;
    while (i < p->nfs && memcmp(&p->fs[i], f, sizeof *f)) i++;
    if (i == p->nfs && p->nfs == p->fscap) {
        unsigned cap = p->fscap ? p->fscap * 2 : 4;
        struct rfmt *fs = realloc(p->fs, cap * sizeof *fs);
        if (fs) { p->fs = fs; p->fscap = cap; }
    }
    if (i == p->nfs && p->nfs < p->fscap) p->fs[p->nfs++] = *f;
    uint64_t k = i < p->nfs ? (uint64_t)(i + 1) << 32 : UINT64_MAX;
    pthread_mutex_unlock(&p->mu);
    return k;
}
static uint32_t mesh_key(struct nvg_render_pipeline *p, const uint32_t l[NVG_MESH_KEY_WORDS])
{
    pthread_mutex_lock(&p->mu);
    unsigned i = 0;
    while (i < p->nml && memcmp(p->ml[i], l, sizeof p->ml[i])) i++;
    if (i == p->nml && p->nml == p->mlcap && p->nml < (1u << 27)) {
        unsigned cap = p->mlcap ? p->mlcap * 2 : 8;
        uint32_t (*ml)[NVG_MESH_KEY_WORDS] = realloc(p->ml, cap * sizeof *ml);
        if (ml) { p->ml = ml; p->mlcap = cap; }
    }
    if (i == p->nml && p->nml < p->mlcap) memcpy(p->ml[p->nml++], l, sizeof p->ml[i]);
    uint32_t k = i < p->nml ? (i + 1) << 4 : 0;
    pthread_mutex_unlock(&p->mu);
    return k;
}

struct pipes { size_t n; VkPipeline v[]; };
static void destroy_pipes(struct nvg_device *d, void *arg)
{
    struct pipes *x = arg;
    for (size_t i = 0; i < x->n; i++) d->vk.DestroyPipeline(d->dev, x->v[i], NULL);
    free(x);
}
void nvg_render_pipeline_destroy(struct nvg_device *d, struct nvg_render_pipeline *p)
{
    if (!p) return;
    NVG_GATE(d);
    pipe_unlist(d, p);
    struct pipes *x = calloc(1, sizeof *x + (size_t)p->n * sizeof(VkPipeline));
    if (x) {
        for (unsigned i = 0; i < p->n; i++) x->v[x->n++] = p->v[i].pipe;
        if (nvg_dev_defer_fn(d, destroy_pipes, x)) x = NULL;
    }
    if (!x) {   /* no memory to park them: once the GPU is idle */
        d->vk.DeviceWaitIdle(d->dev);
        for (unsigned i = 0; i < p->n; i++) d->vk.DestroyPipeline(d->dev, p->v[i].pipe, NULL);
    }
    pthread_mutex_destroy(&p->mu);
    free(p->v); free(p->ml); free(p->fs);
    free(p);
}
const struct nvg_render_state *nvg_render_pipeline_state(const struct nvg_render_pipeline *p) { return &p->rs; }
unsigned nvg_render_pipeline_variant_count(const struct nvg_render_pipeline *p) { return p->n; }

void nvg_depth_stencil_default(struct nvg_depth_stencil_desc *ds)
{
    memset(ds, 0, sizeof *ds);
    ds->depth_compare = 7;   /* Always */
    ds->front = ds->back = (struct nvg_stencil_desc){ 7, 0, 0, 0, 0xff, 0xff };
}
