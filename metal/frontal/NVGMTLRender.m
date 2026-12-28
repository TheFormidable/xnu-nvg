/* SPDX-License-Identifier: GPL-3.0-only */
/* NVGMetal frontal, package "render": render pipelines, depth-stencil state, render passes and the render encoder
 * (NVGMTLRender.h). The work is nvg-core's nvg_render (metal/core/nvg_render.h); the shaders are compiled by
 * nvg_shader_render_pipeline (AIR -> NVVM -> S3) against the integrator's graphics layout. What NVGMetal cannot do fails
 * visibly: nil with an NSError for pipelines, the command buffer in error with the reason for encoders. Textures and
 * samplers of the render encoder are the textures package's category (NVGMTLTextures.m). */
#import "NVGMTLRender.h"
#include <math.h>
#include <pthread.h>
#include "nvg_render.h"
#include "nvg_s3_pipeline.h"
#include "nvg_shader.h"
#include "builtin/nvg_no_fragment_air.h"
#import "NVGMTLArguments.h"
#import "NVGMTLGL.h"
#if __has_include("NVGMTLTextures.h")
#import "NVGMTLTextures.h"
#import "NVGMTLPipelineCache.h"
#define NVGMTL_HAVE_TEXTURES 1
#endif

/* ==== capabilities (only what nvg_render does) ======================================================================== */
@implementation NVGMTLDevice (Render)
/* rasterization rate maps: nvg_render has no variable rate shading (supportsRasterizationRateMapWithLayerCount: is NO,
 * NVGMTLCaps.m), so no map is made and no MTLRasterizationRateMap method is ever reached; a pass naming one is refused */
- (id<MTLRasterizationRateMap>)newRasterizationRateMapWithDescriptor:(MTLRasterizationRateMapDescriptor *)d
{
    NVGMTLLog("newRasterizationRateMapWithDescriptor (%s): rasterization rate maps are not supported", d.label.UTF8String ?: "no label");
    return nil;
}
- (BOOL)supportsPullModelInterpolation { return NO; }
/* supportsShaderBarycentricCoordinates: the BARYCENTRICS claim (NVGMTLCaps.m) */
/* areProgrammableSamplePositionsSupported: the SAMPLE_POSITIONS claim (NVGMTLCaps.m) */
/* Metal's (and Vulkan's standardSampleLocations) positions; AppleMetalOpenGLRenderer reads them and puts them on every
 * render pass descriptor it builds (Firefox's WebGL/WebRender, 14-dic): the pass then has positions that are the
 * standard ones, which are honoured with nothing programmed */
static const MTLSamplePosition k_std1[] = { {0.5f, 0.5f} };
static const MTLSamplePosition k_std2[] = { {0.75f, 0.75f}, {0.25f, 0.25f} };
static const MTLSamplePosition k_std4[] = { {0.375f, 0.125f}, {0.875f, 0.375f}, {0.125f, 0.625f}, {0.625f, 0.875f} };
static const MTLSamplePosition k_std8[] = { {0.5625f, 0.3125f}, {0.4375f, 0.6875f}, {0.8125f, 0.5625f}, {0.3125f, 0.1875f},
                                            {0.1875f, 0.8125f}, {0.0625f, 0.4375f}, {0.6875f, 0.9375f}, {0.9375f, 0.0625f} };
static const MTLSamplePosition *std_positions(NSUInteger n)
{
    return n == 1 ? k_std1 : n == 2 ? k_std2 : n == 4 ? k_std4 : n == 8 ? k_std8 : NULL;
}
- (void)getDefaultSamplePositions:(MTLSamplePosition *)positions count:(NSUInteger)count
{
    const MTLSamplePosition *p = std_positions(count);
    for (NSUInteger i = 0; i < count; i++) positions[i] = p ? p[i] : (MTLSamplePosition){ 0.5f, 0.5f };
}
/* areRasterOrderGroupsSupported: the RASTER_ORDER_GROUPS claim (NVGMTLCaps.m) */
/* tile shaders, imageblocks and framebuffer reads are Apple GPU features (the families Apple8-10 are NO): QuartzCore
 * takes its other path when these are NO (26th/27th K1 census, P6) */
- (BOOL)supportsTileShaders { return NO; }
- (BOOL)isFramebufferReadSupported { return NO; }
- (BOOL)supportsImageBlocks { return NO; }
/* supportsVertexAmplificationCount: claim VERTEX_AMPLIFICATION (NVGMTLCaps.m) */
@end

/* ==== render pipelines =============================================================================================== */
/* what the build callback needs: the two functions' AIR and the compiler (kept by the pipeline object) */
struct render_src {
    struct nvg_shader *shader;
    struct nvg_s3_ctx *s3;
    struct nvg_s3_id layout_id;
    const void *vair; size_t vair_len; char *ventry; char *vfc;
    const void *fair; size_t fair_len; char *fentry; char *ffc;
    const void *oair; size_t oair_len; char *oentry; char *ofc;   /* a mesh pipeline's object function (M11), or none */
    uint32_t vfmt[31];   /* the vertex descriptor's formats by attribute index (tessellated pipelines: the pass-through stages' input types) */
};

/* --color-map for a variant of a color attachment map (rs->color_map), into text[32] */
static const char *color_map_arg(const struct nvg_render_state *rs, char *text)
{
    const uint8_t *m = rs->color_map;
    snprintf(text, 32, "%u,%u,%u,%u,%u,%u,%u,%u", m[0], m[1], m[2], m[3], m[4], m[5], m[6], m[7]);
    return text;
}

static VkResult build_render(void *ctx, const VkGraphicsPipelineCreateInfo *ci, const struct nvg_render_state *rs, VkPipeline *out,
                             char *why, size_t why_len)
{
    struct render_src *k = ctx;
    const char *va[2], *fa[4];
    int vn = 0, fn = 0;
    char map[32];
    if (k->vfc) { va[vn++] = "--fc"; va[vn++] = k->vfc; }
    if (k->ffc) { fa[fn++] = "--fc"; fa[fn++] = k->ffc; }
    if (rs->mapped) { fa[fn++] = "--color-map"; fa[fn++] = color_map_arg(rs, map); }
    struct nvg_shader_fn v = { k->vair, k->vair_len, k->ventry, { 0, 0, 0 }, vn, va };
    struct nvg_shader_fn f = { k->fair, k->fair_len, k->fentry, { 0, 0, 0 }, fn, fa };
    /* the stages in nvg_s3_graphics_pipeline's order (vertex, fragment); their modules are the compiler's */
    VkPipelineShaderStageCreateInfo st[2] = {
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_VERTEX_BIT, VK_NULL_HANDLE, k->ventry, NULL },
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_FRAGMENT_BIT, VK_NULL_HANDLE, k->fentry, NULL } };
    VkGraphicsPipelineCreateInfo c = *ci;
    c.stageCount = 2; c.pStages = st;
    char *err = NULL;
    VkResult r;
    if (rs->tess_control_points) {
        /* a tessellated pipeline: vertex, control, evaluation (Metal's post-tessellation vertex function), fragment. The vertex and
         * control stages are the driver's own compilation of SPIR-V built from the interface (nvg_s3_tess.h), never the app's code */
        VkPipelineShaderStageCreateInfo st4[4] = {
            { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_VERTEX_BIT, VK_NULL_HANDLE, "main", NULL },
            { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT, VK_NULL_HANDLE, "main", NULL },
            { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT, VK_NULL_HANDLE, k->ventry, NULL },
            { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_FRAGMENT_BIT, VK_NULL_HANDLE, k->fentry, NULL } };
        c.stageCount = 4; c.pStages = st4;
        NVGMTLCompileLock();
        r = nvg_shader_tess_pipeline(k->shader, k->s3, &c, &k->layout_id, rs, k->vfmt, &v, &f, out, &err);
        NVGMTLCompileUnlock();
    } else {
        NVGMTLCompileLock();   /* the compiler and the S3 key cache are shared with the compute pipelines */
        r = nvg_shader_render_pipeline(k->shader, k->s3, &c, &k->layout_id, rs, NULL, &v, 0, &f, out, &err);
        NVGMTLCompileUnlock();
    }
    if (r) {
        char msg[1024];
        snprintf(msg, sizeof msg, "%s + %s: %s", k->ventry, k->fentry, err ? err : "the compiler gave no reason");
        if (why && why_len) snprintf(why, why_len, "%s", msg);
        NVGMTLLog("render pipeline %s", msg);
    }
    free(err);
    return r;
}

/* a mesh pipeline's variant: mesh (Metal's mesh function at the draws' threadsPerMeshThreadgroup) + fragment */
static VkResult build_mesh(void *ctx, const VkGraphicsPipelineCreateInfo *ci, const struct nvg_render_state *rs,
                           const uint32_t local[NVG_MESH_KEY_WORDS], VkPipeline *out, char *why, size_t why_len)
{
    struct render_src *k = ctx;
    const char *va[2], *fa[4];
    int vn = 0, fn = 0;
    char map[32];
    if (k->vfc) { va[vn++] = "--fc"; va[vn++] = k->vfc; }
    if (k->ffc) { fa[fn++] = "--fc"; fa[fn++] = k->ffc; }
    if (rs->mapped) { fa[fn++] = "--color-map"; fa[fn++] = color_map_arg(rs, map); }
    const char *oa[4]; int on = 0;
    if (k->ofc) { oa[on++] = "--fc"; oa[on++] = k->ofc; }
    char tg[NVG_TG_SLOTS * 24] = "", *tp = tg;   /* the encoder's setObjectThreadgroupMemoryLength: "n=bytes,..." */
    for (unsigned i = 0; i < NVG_TG_SLOTS; i++)
        if (local[6 + i]) tp += snprintf(tp, (size_t)(tg + sizeof tg - tp), "%s%u=%u", tp == tg ? "" : ",", i, local[6 + i]);
    if (tg[0]) { oa[on++] = "--tg-len"; oa[on++] = tg; }
    struct nvg_shader_fn m = { k->vair, k->vair_len, k->ventry, { local[0], local[1], local[2] }, vn, va };
    struct nvg_shader_fn f = { k->fair, k->fair_len, k->fentry, { 0, 0, 0 }, fn, fa };
    struct nvg_shader_fn o = { k->oair, k->oair_len, k->oentry, { local[3], local[4], local[5] }, on, oa };
    /* nvg_s3_task_pipeline's order with an object function: task, mesh, fragment */
    VkPipelineShaderStageCreateInfo st[3] = {
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_TASK_BIT_EXT, VK_NULL_HANDLE, k->oentry, NULL },
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_MESH_BIT_EXT, VK_NULL_HANDLE, k->ventry, NULL },
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_FRAGMENT_BIT, VK_NULL_HANDLE, k->fentry, NULL } };
    VkGraphicsPipelineCreateInfo c = *ci;
    const int obj = k->oair != NULL;
    c.stageCount = obj ? 3 : 2; c.pStages = obj ? st : st + 1;
    char *err = NULL;
    NVGMTLCompileLock();
    VkResult r = nvg_shader_render_pipeline(k->shader, k->s3, &c, &k->layout_id, rs, obj ? &o : NULL, &m, 1, &f, out, &err);
    NVGMTLCompileUnlock();
    if (r) {
        char msg[1024];
        snprintf(msg, sizeof msg, "%s%s%s (%ux%ux%u) + %s: %s", obj ? k->oentry : "", obj ? " + " : "", k->ventry, local[0], local[1], local[2],
                 k->fentry, err ? err : "the compiler gave no reason");
        if (why && why_len) snprintf(why, why_len, "%s", msg);
        NVGMTLLog("mesh pipeline %s", msg);
    }
    free(err);
    return r;
}

@implementation NVGMTLRenderPipelineState {
@public   /* make_mesh (outside the @implementation) fills them in, as make_render does */
    NVGMTLDevice *_device;
    NSString *_label;
    id<MTLFunction> _vertex, _fragment, _object;   /* their AIR stays alive while variants may be built */
    struct render_src _src;
    struct nvg_render_pipeline *_p;
    BOOL _icb;
    BOOL _skip;   /* a placeholder of a pipeline that could not be built (compositor only): its draws are left out */
    struct nvg_render_color_desc _color[8];   /* NVG_PASS_DUMP: its attachments' blending and write masks */
    NVGMTLFunction *_tileFn;            /* a tile pipeline (NVGMTLTile.m): no Vulkan pipeline, a compute kernel per tile size */
    NSMutableDictionary *_tileKernels;  /* "WxH" -> NVGMTLComputePipelineState */
    uint32_t _tileSamples;
}
@synthesize label = _label;
- (void)dealloc
{
    nvg_render_pipeline_destroy(_device.core, _p);   /* its VkPipelines go once the GPU is done with them */
    free(_src.ventry); free(_src.fentry); free(_src.oentry);   /* the entry names, any length */
    free(_src.vfc); free(_src.ffc); free(_src.ofc);
}
- (struct nvg_render_pipeline *)core { return _p; }
- (uint32_t)nvgTileSamples { return _tileSamples; }
- (NVGMTLComputePipelineState *)nvgTileKernelWidth:(NSUInteger)w height:(NSUInteger)h error:(NSError **)error
{
    if (!_tileFn) { if (error) *error = NVGMTLError(MTLLibraryErrorCompileFailure, @"not a tile pipeline"); return nil; }
    NSString *size = [NSString stringWithFormat:@"%lux%lu", (unsigned long)w, (unsigned long)h];
    @synchronized (self) {
        NVGMTLComputePipelineState *k = _tileKernels[size];
        if (!k && (k = NVGMTLMakeTileKernel(_device, _tileFn, w, h, _tileSamples, error))) _tileKernels[size] = k;
        return k;
    }
}
- (id<MTLDevice>)device { return _device; }
- (BOOL)supportIndirectCommandBuffers { return _icb; }
- (NSUInteger)maxTotalThreadsPerThreadgroup { return _tileFn ? _device.nvgCaps->max_threads_per_group : 0; }   /* tile functions */
- (BOOL)threadgroupSizeMatchesTileSize { return NO; }
- (NSUInteger)imageblockSampleLength { return 0; }

static NSError *pipe_error(NSString *label, NSString *fmt, ...) NS_FORMAT_FUNCTION(2, 3);
static NSError *pipe_error(NSString *label, NSString *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    NSString *s = [[NSString alloc] initWithFormat:fmt arguments:ap];
    va_end(ap);
    NVGMTLLog("render pipeline %s: %s", (label ?: @"").UTF8String, s.UTF8String);
    return NVGMTLError(MTLLibraryErrorCompileFailure, @"render pipeline %@: %@", label ?: @"", s);
}

/* The tessellation fields of the descriptor, for a vertex function whose AIR says it is a post-tessellation one ([[patch(kind, n)]]:
 * vi from its own reflection; the descriptor's tessellation properties mean nothing without one, Metal ignores them too). */
/* whether a function's AIR may write [[viewport_array_index]]: its bitcode keeps metadata strings and symbol names as plain
 * bytes ("air.viewport_array_index", air.set_viewport_array_index_mesh); bytes without any "air." are not readable that
 * way and may write it. A yes only costs a reflection (and a pipeline with every viewport, which draws the same) */
static int air_may_write_viewport(const void *air, size_t len)
{
    if (!air || !len) return 0;
    if (memmem(air, len, "viewport_array_index", 20)) return 1;
    return !memmem(air, len, "air.", 4);
}
static void tess_desc(MTLRenderPipelineDescriptor *d, const struct air2nvvm_info *vi, struct nvg_render_pipeline_desc *p)
{
    p->tess = (struct nvg_tess_desc){ vi->patch_control_points, (uint32_t)vi->patch_kind, (uint32_t)d.tessellationPartitionMode,
                                      (uint32_t)d.tessellationFactorStepFunction, (uint32_t)d.tessellationFactorFormat,
                                      (uint32_t)d.tessellationOutputWindingOrder, (uint32_t)d.tessellationControlPointIndexType,
                                      (uint32_t)d.maxTessellationFactor };
}

static void color_desc(MTLRenderPipelineColorAttachmentDescriptorArray *ca, struct nvg_render_pipeline_desc *p)
{
    for (NSUInteger i = 0; i < 8; i++) {
        MTLRenderPipelineColorAttachmentDescriptor *a = ca[i];
        if (a.pixelFormat == MTLPixelFormatInvalid) continue;
        p->color[i] = (struct nvg_render_color_desc){ (uint32_t)a.pixelFormat, (uint32_t)a.writeMask, a.blendingEnabled ? 1 : 0,
            (uint32_t)a.rgbBlendOperation, (uint32_t)a.alphaBlendOperation, (uint32_t)a.sourceRGBBlendFactor,
            (uint32_t)a.destinationRGBBlendFactor, (uint32_t)a.sourceAlphaBlendFactor, (uint32_t)a.destinationAlphaBlendFactor };
    }
}

/* MTLRenderPipelineDescriptor -> nvg_render_pipeline_desc; nil, or the reason it is refused */
static NSString *pipeline_desc(MTLRenderPipelineDescriptor *d, struct nvg_render_pipeline_desc *p)
{
    memset(p, 0, sizeof *p);
    color_desc(d.colorAttachments, p);
    p->depth_format = (uint32_t)d.depthAttachmentPixelFormat;
    p->stencil_format = (uint32_t)d.stencilAttachmentPixelFormat;
    p->samples = (uint32_t)d.rasterSampleCount;
    p->alpha_to_coverage = d.alphaToCoverageEnabled ? 1 : 0;
    p->alpha_to_one = d.alphaToOneEnabled ? 1 : 0;
    p->rasterization = d.rasterizationEnabled ? 1 : 0;
    p->has_fragment = d.fragmentFunction != nil;
    p->topology_class = (uint32_t)d.inputPrimitiveTopology;
    p->max_vertex_amplification = (uint32_t)d.maxVertexAmplificationCount;
    MTLVertexDescriptor *vd = d.vertexDescriptor;
    if (vd) {
        p->has_vertex_descriptor = 1;
        for (NSUInteger i = 0; i < 31; i++) {
            MTLVertexAttributeDescriptor *a = vd.attributes[i];
            if (a.format == MTLVertexFormatInvalid) continue;
            if (a.offset > UINT32_MAX || a.bufferIndex >= 31) return [NSString stringWithFormat:@"vertex attribute %lu: offset or buffer index out of range", (unsigned long)i];
            p->attr[i] = (struct nvg_vertex_attribute_desc){ (uint32_t)a.format, (uint32_t)a.offset, (uint32_t)a.bufferIndex };
        }
        for (NSUInteger b = 0; b < 31; b++) {
            MTLVertexBufferLayoutDescriptor *l = vd.layouts[b];
            if (l.stride == MTLBufferLayoutStrideDynamic) {   /* the encoder's attributeStride: (Vulkan's dynamic binding stride) */
                if (vd.layouts[b].stepFunction != MTLVertexStepFunctionConstant) p->dynamic_stride_mask |= 1u << b;
                p->layout[b] = (struct nvg_vertex_layout_desc){ 0, (uint32_t)l.stepFunction, (uint32_t)l.stepRate };
                continue;
            }
            if (l.stride > UINT32_MAX || l.stepRate > UINT32_MAX) return [NSString stringWithFormat:@"vertex buffer %lu: stride or step rate out of range", (unsigned long)b];
            p->layout[b] = (struct nvg_vertex_layout_desc){ (uint32_t)l.stride, (uint32_t)l.stepFunction, (uint32_t)l.stepRate };
        }
    }
    return nil;
}

static NVGMTLRenderPipelineState *make_render_exact(NVGMTLDevice *device, MTLRenderPipelineDescriptor *d,
                                                    MTLPipelineOption options, NSError **error)
{
    NSString *label = d.label;
    NVGMTLFunction *vf = (NVGMTLFunction *)d.vertexFunction, *ff = (NVGMTLFunction *)d.fragmentFunction;
    if (!vf) { if (error) *error = pipe_error(label, @"no vertex function"); return nil; }
    if (![vf isKindOfClass:[NVGMTLFunction class]] || (ff && ![ff isKindOfClass:[NVGMTLFunction class]])) {
        if (error) *error = pipe_error(label, @"a function of another device"); return nil;
    }
    if (vf.functionType != MTLFunctionTypeVertex) { if (error) *error = pipe_error(label, @"%@ is not a vertex function", vf.name); return nil; }
    if (ff && ff.functionType != MTLFunctionTypeFragment) { if (error) *error = pipe_error(label, @"%@ is not a fragment function", ff.name); return nil; }
    /* nvg_shader builds vertex + fragment: the fragment's interface gives the vertex stage's outputs and the twin. A pipeline
     * without a fragment function (a depth/stencil-only pass: RenderBox's path_edges, thousands of refusals in K1 12-dic) gets
     * the built-in empty one (builtin/nvg_no_fragment.ll) and writes no colour, as Metal leaves the colour attachments then */
    /* without the measured words of the graphics layout a vertex stage would compile without reaching its table */
    if (!device.graphicsLayoutMeasured) {
        if (error) *error = pipe_error(label, @"the bundle has no measured graphics layout (Resources/graphics-layout/rules.txt, vertex.txt, fragment.txt)");
        return nil;
    }
    NSString *linking = NVGMTLRenderLinkingRefusal(d);   /* package 7 (NVGMTLPipelineCache.m) */
    if (linking) { if (error) *error = pipe_error(label, @"%@", linking); return nil; }
    vf = NVGMTLLinkFunction(vf, d.vertexLinkedFunctions, d.vertexPreloadedLibraries, error);
    if (!vf) return nil;
    if (ff && !(ff = NVGMTLLinkFunction(ff, d.fragmentLinkedFunctions, d.fragmentPreloadedLibraries, error))) return nil;
    struct nvg_render_pipeline_desc pd;
    NSString *bad = pipeline_desc(d, &pd);
    if (bad) { if (error) *error = pipe_error(label, @"%@", bad); return nil; }
    if (!ff) for (unsigned i = 0; i < 8; i++) pd.color[i].write_mask = 0;

    NVGMTLRenderPipelineState *p = [NVGMTLRenderPipelineState new];
    p->_device = device; p->_label = label; p->_vertex = vf; p->_fragment = ff; p->_icb = d.supportIndirectCommandBuffers;
    memcpy(p->_color, pd.color, sizeof p->_color);
    /* the stages' constexpr samplers (package "texturas"): one that Vulkan cannot express refuses the pipeline */
    NSError *se = nil;
    if (!NVGMTLAttachStaticSamplers(p, NVG_LAYOUT_VERTEX, device, vf, &se) || !NVGMTLAttachStaticSamplers(p, NVG_LAYOUT_FRAGMENT, device, ff, &se)) {
        if (error) *error = pipe_error(label, @"%@", se.localizedDescription);
        return nil;
    }
    struct render_src *k = &p->_src;
    k->shader = device.shaderCompiler; k->s3 = device.s3;
    k->vair = vf.air.bytes; k->vair_len = vf.air.length;
    if (ff) { k->fair = ff.air.bytes; k->fair_len = ff.air.length; }
    else { k->fair = nvg_no_fragment_air; k->fair_len = sizeof nvg_no_fragment_air; }
    if (!(k->ventry = strdup(vf.name.UTF8String)) || !(k->fentry = strdup(ff ? ff.name.UTF8String : NVG_NO_FRAGMENT_ENTRY))) {
        if (error) *error = pipe_error(label, @"no memory"); return nil;
    }
    if ((vf.fcArgument && !(k->vfc = strdup(vf.fcArgument.UTF8String))) || (ff.fcArgument && !(k->ffc = strdup(ff.fcArgument.UTF8String)))) {
        if (error) *error = pipe_error(label, @"no memory"); return nil;
    }
    const VkDescriptorSetLayoutCreateInfo *sets[NVG_PIPELINE_SETS]; const VkPushConstantRange *push;
    if (!device.core) { if (error) *error = pipe_error(label, @"no GPU device (see the NVGMetal lines of the log)"); return nil; }
    if (!nvg_render_layout(device.core, sets, &push)) { if (error) *error = pipe_error(label, @"the device has no graphics layout"); return nil; }
    nvg_s3_layout_id(NVG_PIPELINE_SETS, sets, 1, push, &k->layout_id);
    /* framebuffer fetch: the fragment function's [[color(n)]] reads and the texture slots its copies are bound at */
    {
        const char *fa[2]; int fn = 0;
        if (k->ffc) { fa[fn++] = "--fc"; fa[fn++] = k->ffc; }
        struct nvg_shader_fn f = { k->fair, k->fair_len, k->fentry, { 0, 0, 0 }, fn, fa };
        struct air2nvvm_info info; char *ierr = NULL;
        if (nvg_shader_function_info(k->shader, &f, &info, &ierr)) {
            if (error) *error = pipe_error(label, @"%s: %s", k->fentry, ierr ?: "no reflection");
            free(ierr); return nil;
        }
        pd.fetch_mask = info.fetch_mask;
        pd.stencil_export = (int)info.stencil_export;
        memcpy(pd.fetch_slot, info.fetch_slot, sizeof pd.fetch_slot);
    }
    /* tessellation (NVG_TESSELLATION=1: the device layout with the tessellation stages): the vertex function's own reflection says whether it
     * is a post-tessellation one, which this library does not (patchType is none); a reflection that fails leaves the pipeline a plain one */
    /* several viewports: the vertex function's reflection says whether it picks one ([[viewport_array_index]]); the metadata
     * string is looked for first, so the functions that cannot write it (all of WindowServer's) cost no other translation */
    int tess = device.nvgCaps->tess_layout;
    if (tess || air_may_write_viewport(k->vair, k->vair_len)) {
        const char *va[2]; int vn = 0;
        if (k->vfc) { va[vn++] = "--fc"; va[vn++] = k->vfc; }
        struct nvg_shader_fn vfn = { k->vair, k->vair_len, k->ventry, { 0, 0, 0 }, vn, va };
        struct air2nvvm_info vi; char *verr = NULL;
        if (!nvg_shader_function_info_graphics(k->shader, &vfn, &vi, &verr)) {
            if (tess && vi.patch_kind) tess_desc(d, &vi, &pd);
            pd.viewport_index = vi.viewport_index != 0;
        }
        free(verr);
    }
    for (unsigned i = 0; i < 31; i++) k->vfmt[i] = pd.attr[i].format;
    /* checks the descriptor and builds the default variant now: a pipeline refused fails here, not at its first draw */
    char why[512];
    /* the descriptor's binary archives first, then the app cache (package 7); later variants use the app cache */
    NVGMTLArchiveScope as;
    if (!NVGMTLArchiveScopeBegin(&as, device, d.binaryArchives, options, error)) return nil;
    int r = nvg_render_pipeline_create(device.core, &pd, build_render, k, &p->_p, why, sizeof why);
    NVGMTLArchiveScopeEnd(&as);
    if (r) { if (error) *error = pipe_error(label, @"%s (%d)", why, r); return nil; }
    if (p->_icb) [device nvgAddICBPipeline:p];   /* a candidate of GPU-encoded ICB executions (M12 phase 2) */
    return p;
}
/* A diagnostic for a GPU fault in a process that takes no environment (ControlCenter's Xid 69, K1 12-dic): the render
 * pipelines listed in kSkipList, one "<process> <label>" a line, are made as usual and their draws left out, so relaunching
 * the process with one label listed after another says which draw faults. Read at every pipeline creation; no file, no effect. */
static const char kSkipList[] = "/tmp/nvgmetal-skip-pipelines";
static BOOL skip_listed(NSString *label)
{
    if (!label.length) return NO;
    FILE *f = fopen(kSkipList, "r");
    if (!f) return NO;
    char line[512];
    const char *prog = getprogname(), *lab = label.UTF8String;
    BOOL hit = NO;
    while (!hit && fgets(line, sizeof line, f)) {
        char *nl = strchr(line, '\n'); if (nl) *nl = 0;
        char *sp = strchr(line, ' ');
        if (!sp) continue;
        *sp = 0;
        hit = !strcmp(line, prog) && !strcmp(sp + 1, lab);
    }
    fclose(f);
    return hit;
}

/* K1 24H241 18:03: CoreAnimation got nil for one pipeline and WindowServer died, a 40 s watchdog and a hard reboot
 * after it. In the compositor a pipeline that cannot be built is now one that draws nothing: a layer is missing on
 * screen and the session lives. Every one is logged. */
static NVGMTLRenderPipelineState *make_render(NVGMTLDevice *device, MTLRenderPipelineDescriptor *d, MTLPipelineOption options,
                                              NSError **error)
{
    NSError *e = nil;
    MTLRenderPipelineDescriptor *gd = NVGMTLGLRewriteDescriptor(device, d, &e);   /* Apple's GL functions, lowered */
    NVGMTLRenderPipelineState *p = gd ? make_render_exact(device, gd, options, &e) : nil;
    if (p) {   /* M5: the functions its tables name, and its descriptor (additional binary functions) */
        NVGMTLSetTableFunctions(p, 1, d.vertexLinkedFunctions); NVGMTLSetTableFunctions(p, 2, d.fragmentLinkedFunctions);
        NVGMTLSetPipelineDescriptor(p, d, options);
    }
    if (!p && !strcmp(getprogname(), "WindowServer") && d.vertexFunction && d.fragmentFunction) {
        p = [NVGMTLRenderPipelineState new];
        p->_device = device; p->_label = d.label; p->_skip = YES;
        NVGMTLLog("placeholder pipeline %s (%s + %s): its draws are left out: %s", (d.label ?: @"").UTF8String,
                  d.vertexFunction.name.UTF8String, d.fragmentFunction.name.UTF8String,
                  e.localizedDescription.UTF8String ?: "no reason");
        return p;
    }
    if (p && skip_listed(d.label)) {
        p->_skip = YES;
        NVGMTLLog("pipeline %s: its draws are left out (listed in %s, a diagnostic)", (d.label ?: @"").UTF8String, kSkipList);
    }
    if (error) *error = e;
    return p;
}
@end

/* ==== reflection ===================================================================================================== */
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
@interface NVGMTLRenderReflection : MTLRenderPipelineReflection
- (instancetype)initWithVertexBindings:(NSArray<id<MTLBinding>> *)vb fragmentBindings:(NSArray<id<MTLBinding>> *)fb
                       vertexArguments:(NSArray<MTLArgument *> *)va fragmentArguments:(NSArray<MTLArgument *> *)fa;
@end
@implementation NVGMTLRenderReflection {
    NSArray<id<MTLBinding>> *_vb, *_fb;
    NSArray<MTLArgument *> *_va, *_fa;
}
- (instancetype)initWithVertexBindings:(NSArray<id<MTLBinding>> *)vb fragmentBindings:(NSArray<id<MTLBinding>> *)fb
                       vertexArguments:(NSArray<MTLArgument *> *)va fragmentArguments:(NSArray<MTLArgument *> *)fa
{
    if (!(self = [super init])) return nil;
    _vb = vb; _fb = fb; _va = va; _fa = fa;
    return self;
}
- (NSArray<id<MTLBinding>> *)vertexBindings { return _vb; }
- (NSArray<id<MTLBinding>> *)fragmentBindings { return _fb; }
- (NSArray<id<MTLBinding>> *)tileBindings { return @[]; }     /* no tile, object or mesh functions in these pipelines */
- (NSArray<id<MTLBinding>> *)objectBindings { return @[]; }
- (NSArray<id<MTLBinding>> *)meshBindings { return @[]; }
- (NSArray<MTLArgument *> *)vertexArguments { return _va; }
- (NSArray<MTLArgument *> *)fragmentArguments { return _fa; }
- (NSArray<MTLArgument *> *)tileArguments { return nil; }
/* Apple's GL renderer (NVGMTLGL.m): the GL plugin's return data of each stage, and two values it reads */
- (NSData *)vertexPluginReturnData { return NVGMTLGLVertexReturnData(self); }
- (NSData *)fragmentPluginReturnData { return NVGMTLGLFragmentReturnData(self); }
- (uint64_t)usageFlags { return 0; }
- (NSDictionary *)performanceStatistics { return @{}; }
@end

/* The pipeline's reflection, built from both functions' AIR (air2nvvm --reflect): bindings and the same arguments as
 * MTLArgument, buffers with their struct members. Without it the pipeline is refused: an app that asked for reflection
 * would otherwise look its uniforms up in nothing. */
static NVGMTLRenderReflection *render_reflection(MTLRenderPipelineDescriptor *d, NSError **error)
{
    NVGMTLFunction *vf = (NVGMTLFunction *)d.vertexFunction, *ff = (NVGMTLFunction *)d.fragmentFunction;
    NSError *e = nil;
    NSArray<MTLArgument *> *va = NVGMTLArgsArguments(vf, &e);
    /* no fragment function: no fragment arguments */
    NSArray<MTLArgument *> *fa = va ? (ff ? NVGMTLArgsArguments(ff, &e) : @[]) : nil;
    NSArray<id<MTLBinding>> *vb = fa ? NVGMTLArgsBindings(vf, &e) : nil;
    NSArray<id<MTLBinding>> *fb = vb ? (ff ? NVGMTLArgsBindings(ff, &e) : @[]) : nil;
    if (!fb) {
        if (error) *error = pipe_error(d.label, @"reflection was asked for and cannot be made: %@", e.localizedDescription ?: @"no reason");
        return nil;
    }
    return [[NVGMTLRenderReflection alloc] initWithVertexBindings:vb fragmentBindings:fb vertexArguments:va fragmentArguments:fa];
}
#pragma clang diagnostic pop

/* the pipeline and, when asked for (BindingInfo = ArgumentInfo, BufferTypeInfo), its reflection */
/* MTLMeshRenderPipelineDescriptor (Metal 3, NVG_MESH=1: the device's VK_EXT_mesh_shader): [object +] mesh + fragment. The mesh
 * and object functions are compiled per threadsPerMesh/ObjectThreadgroup at the first draw of each size (Metal gives them to the
 * draw, Vulkan to the shader); an object function is Vulkan's task stage with set 3 of the object layout (M11, taskShader) */
static NVGMTLRenderPipelineState *make_mesh(NVGMTLDevice *device, MTLMeshRenderPipelineDescriptor *d, MTLPipelineOption options,
                                            NSError **error)
{
    NSString *label = d.label;
    if (!device.nvgCaps->mesh_layout) {
        if (error) *error = pipe_error(label, @"mesh render pipelines need the device's mesh stage (NVG_MESH=1 and VK_EXT_mesh_shader)");
        return nil;
    }
    NVGMTLFunction *mf = (NVGMTLFunction *)d.meshFunction, *ff = (NVGMTLFunction *)d.fragmentFunction, *of = (NVGMTLFunction *)d.objectFunction;
    if (of) {
        if (!device.nvgCaps->task_stage) { if (error) *error = pipe_error(label, @"object functions need the device's task stage (taskShader)"); return nil; }
        if (![of isKindOfClass:[NVGMTLFunction class]]) { if (error) *error = pipe_error(label, @"a function of another device"); return nil; }
        if (of.functionType != MTLFunctionTypeObject) { if (error) *error = pipe_error(label, @"%@ is not an object function", of.name); return nil; }
    }
    if (!mf) { if (error) *error = pipe_error(label, @"no mesh function"); return nil; }
    if (![mf isKindOfClass:[NVGMTLFunction class]] || (ff && ![ff isKindOfClass:[NVGMTLFunction class]])) {
        if (error) *error = pipe_error(label, @"a function of another device"); return nil;
    }
    if (mf.functionType != MTLFunctionTypeMesh) { if (error) *error = pipe_error(label, @"%@ is not a mesh function", mf.name); return nil; }
    if (ff && ff.functionType != MTLFunctionTypeFragment) { if (error) *error = pipe_error(label, @"%@ is not a fragment function", ff.name); return nil; }
    if (!device.graphicsLayoutMeasured) {
        if (error) *error = pipe_error(label, @"the bundle has no measured graphics layout (Resources/graphics-layout/rules.txt, vertex.txt, fragment.txt)");
        return nil;
    }
    /* linked functions of every stage, as a render pipeline's (direct calls and table calls, NVGMTLLinkFunction): the mesh
     * descriptor has no preloaded libraries */
    NSString *linking = NVGMTLMeshLinkingRefusal(d);
    if (linking) { if (error) *error = pipe_error(label, @"%@", linking); return nil; }
    if (!(mf = NVGMTLLinkFunction(mf, d.meshLinkedFunctions, nil, error))) return nil;
    if (of && !(of = NVGMTLLinkFunction(of, d.objectLinkedFunctions, nil, error))) return nil;
    if (ff && !(ff = NVGMTLLinkFunction(ff, d.fragmentLinkedFunctions, nil, error))) return nil;
    struct nvg_render_pipeline_desc pd;
    memset(&pd, 0, sizeof pd);
    color_desc(d.colorAttachments, &pd);
    pd.depth_format = (uint32_t)d.depthAttachmentPixelFormat;
    pd.stencil_format = (uint32_t)d.stencilAttachmentPixelFormat;
    pd.samples = (uint32_t)d.rasterSampleCount;
    pd.alpha_to_coverage = d.alphaToCoverageEnabled ? 1 : 0;
    pd.alpha_to_one = d.alphaToOneEnabled ? 1 : 0;
    pd.rasterization = d.rasterizationEnabled ? 1 : 0;
    pd.has_fragment = ff != nil;
    pd.max_vertex_amplification = (uint32_t)d.maxVertexAmplificationCount;
    pd.mesh = 1;
    pd.object = of != nil;
    pd.viewport_index = air_may_write_viewport(mf.air.bytes, mf.air.length);
    if (!ff) for (unsigned i = 0; i < 8; i++) pd.color[i].write_mask = 0;

    NVGMTLRenderPipelineState *p = [NVGMTLRenderPipelineState new];
    p->_device = device; p->_label = label; p->_vertex = mf; p->_fragment = ff; p->_icb = d.supportIndirectCommandBuffers;
    memcpy(p->_color, pd.color, sizeof p->_color);
    NSError *se = nil;
    if (!NVGMTLAttachStaticSamplers(p, NVG_LAYOUT_VERTEX, device, mf, &se) || !NVGMTLAttachStaticSamplers(p, NVG_LAYOUT_FRAGMENT, device, ff, &se) ||
        !NVGMTLAttachStaticSamplers(p, NVG_LAYOUT_OBJECT, device, of, &se)) {
        if (error) *error = pipe_error(label, @"%@", se.localizedDescription);
        return nil;
    }
    p->_object = of;
    struct render_src *k = &p->_src;
    if (of) {
        k->oair = of.air.bytes; k->oair_len = of.air.length;
        if (!(k->oentry = strdup(of.name.UTF8String))) { if (error) *error = pipe_error(label, @"no memory"); return nil; }
        if (of.fcArgument && !(k->ofc = strdup(of.fcArgument.UTF8String))) { if (error) *error = pipe_error(label, @"no memory"); return nil; }
    }
    k->shader = device.shaderCompiler; k->s3 = device.s3;
    k->vair = mf.air.bytes; k->vair_len = mf.air.length;
    if (ff) { k->fair = ff.air.bytes; k->fair_len = ff.air.length; }
    else { k->fair = nvg_no_fragment_air; k->fair_len = sizeof nvg_no_fragment_air; }
    if (!(k->ventry = strdup(mf.name.UTF8String)) || !(k->fentry = strdup(ff ? ff.name.UTF8String : NVG_NO_FRAGMENT_ENTRY))) {
        if (error) *error = pipe_error(label, @"no memory"); return nil;
    }
    if ((mf.fcArgument && !(k->vfc = strdup(mf.fcArgument.UTF8String))) || (ff.fcArgument && !(k->ffc = strdup(ff.fcArgument.UTF8String)))) {
        if (error) *error = pipe_error(label, @"no memory"); return nil;
    }
    const VkDescriptorSetLayoutCreateInfo *sets[4]; const VkPushConstantRange *push;
    if (of) {   /* the object layout: sets 0, 1, heap and the object set 3 */
        if (!nvg_render_object_layout(device.core, sets, &push)) { if (error) *error = pipe_error(label, @"the device has no object layout"); return nil; }
        nvg_s3_layout_id(4, sets, 1, push, &k->layout_id);
    } else {
        if (!nvg_render_layout(device.core, sets, &push)) { if (error) *error = pipe_error(label, @"the device has no graphics layout"); return nil; }
        nvg_s3_layout_id(NVG_PIPELINE_SETS, sets, 1, push, &k->layout_id);
    }
    {   /* framebuffer fetch of the fragment function, as in a vertex pipeline */
        const char *fa[2]; int fn = 0;
        if (k->ffc) { fa[fn++] = "--fc"; fa[fn++] = k->ffc; }
        struct nvg_shader_fn f = { k->fair, k->fair_len, k->fentry, { 0, 0, 0 }, fn, fa };
        struct air2nvvm_info info; char *ierr = NULL;
        if (nvg_shader_function_info(k->shader, &f, &info, &ierr)) {
            if (error) *error = pipe_error(label, @"%s: %s", k->fentry, ierr ?: "no reflection");
            free(ierr); return nil;
        }
        pd.fetch_mask = info.fetch_mask;
        pd.stencil_export = (int)info.stencil_export;
        memcpy(pd.fetch_slot, info.fetch_slot, sizeof pd.fetch_slot);
    }
    char why[512];
    NVGMTLArchiveScope as;
    if (!NVGMTLArchiveScopeBegin(&as, device, d.binaryArchives, options, error)) return nil;
    int r = nvg_render_mesh_pipeline_create(device.core, &pd, build_mesh, k, &p->_p, why, sizeof why);
    NVGMTLArchiveScopeEnd(&as);
    if (r) { if (error) *error = pipe_error(label, @"%s (%d)", why, r); return nil; }
    return p;
}

static id<MTLRenderPipelineState> make_with_reflection(NVGMTLDevice *device, MTLRenderPipelineDescriptor *d, MTLPipelineOption options,
                                                       MTLRenderPipelineReflection **reflection, NSError **error)
{
    if (reflection) *reflection = nil;
    MTLRenderPipelineDescriptor *gd = NVGMTLGLRewriteDescriptor(device, d, error);
    if (!gd) return nil;
    id<MTLRenderPipelineState> p = make_render(device, gd, options, error);
    /* Apple's GL renderer reads its plugin's return data from the reflection, whatever options it passed */
    const BOOL gl = NVGMTLGLHasReturnData(gd);
    if (!p || !reflection || (!gl && !(options & (MTLPipelineOptionBindingInfo | MTLPipelineOptionBufferTypeInfo)))) return p;
    NSError *re = nil;
    NVGMTLRenderReflection *r = render_reflection(gd, &re);
    if (!r && gl) {
        /* the renderer looks its uniforms up in the return data, not in the bindings: the pipeline stands, said once */
        static int said;
        if (!__atomic_exchange_n(&said, 1, __ATOMIC_RELAXED))
            NVGMTLLog("GL: pipeline reflection without bindings (%s)", re.localizedDescription.UTF8String ?: "no reason");
        r = [[NVGMTLRenderReflection alloc] initWithVertexBindings:@[] fragmentBindings:@[] vertexArguments:@[] fragmentArguments:@[]];
    }
    if (!r) { if (error) *error = re; return nil; }   /* the pipeline object is released: refused as a whole */
    if (gl) NVGMTLGLTagReflection(r, gd);
    *reflection = r;
    return p;
}

@implementation NVGMTLDevice (RenderPipelines)
- (id<MTLRenderPipelineState>)newRenderPipelineStateWithDescriptor:(MTLRenderPipelineDescriptor *)d error:(NSError **)error
{ if (error) *error = nil;
    return make_render(self, d, MTLPipelineOptionNone, error);
}
- (id<MTLRenderPipelineState>)newRenderPipelineStateWithDescriptor:(MTLRenderPipelineDescriptor *)d options:(MTLPipelineOption)options
                                                        reflection:(MTLAutoreleasedRenderPipelineReflection *)reflection error:(NSError **)error
{ if (error) *error = nil;
    MTLRenderPipelineReflection *r = nil;
    id<MTLRenderPipelineState> p = make_with_reflection(self, d, options, reflection ? &r : NULL, error);
    if (reflection) *reflection = r;
    return p;
}
- (void)newRenderPipelineStateWithDescriptor:(MTLRenderPipelineDescriptor *)d completionHandler:(MTLNewRenderPipelineStateCompletionHandler)handler
{
    MTLRenderPipelineDescriptor *dc = [d copy];
    NVGMTLCompileAsync(^{   /* NVGMTLPipelineCache.h: compile queue, handler on a global queue */
        NSError *e = nil;
        id<MTLRenderPipelineState> p = make_render(self, dc, MTLPipelineOptionNone, &e);
        NVGMTLDeliver(^{ handler(p, e); });
    });
}
- (void)newRenderPipelineStateWithDescriptor:(MTLRenderPipelineDescriptor *)d options:(MTLPipelineOption)options
                           completionHandler:(MTLNewRenderPipelineStateWithReflectionCompletionHandler)handler
{
    MTLRenderPipelineDescriptor *dc = [d copy];
    NVGMTLCompileAsync(^{
        NSError *e = nil;
        MTLRenderPipelineReflection *r = nil;
        id<MTLRenderPipelineState> p = make_with_reflection(self, dc, options, &r, &e);
        NVGMTLDeliver(^{ handler(p, r, e); });
    });
}
- (id<MTLRenderPipelineState>)newRenderPipelineStateWithTileDescriptor:(MTLTileRenderPipelineDescriptor *)d options:(MTLPipelineOption)options
                                                            reflection:(MTLAutoreleasedRenderPipelineReflection *)reflection error:(NSError **)error
{ if (error) *error = nil;
    if (reflection) *reflection = nil;
    if (![(id)d.tileFunction isKindOfClass:[NVGMTLFunction class]]) {
        if (error) *error = pipe_error(d.label, @"tile pipeline: no tile function of this device");
        return nil;
    }
    NSString *linking = NVGMTLTileLinkingRefusal(d);
    if (linking) {
        if (error) *error = pipe_error(d.label, @"tile pipeline: %@", linking);
        return nil;
    }
    /* the linked and binary functions go into the tile function's AIR, as into any other stage's */
    NVGMTLFunction *tf = NVGMTLLinkFunction((NVGMTLFunction *)d.tileFunction, d.linkedFunctions, d.preloadedLibraries, error);
    if (!tf) return nil;
    NVGMTLRenderPipelineState *p = [NVGMTLRenderPipelineState new];
    p->_device = (NVGMTLDevice *)self; p->_label = d.label;
    p->_tileFn = tf; p->_tileKernels = [NSMutableDictionary new];
    p->_tileSamples = d.rasterSampleCount ? (uint32_t)d.rasterSampleCount : 1;
    NSError *e = nil;   /* the usual size now, so a function that cannot be carried fails here */
    if (![p nvgTileKernelWidth:32 height:32 error:&e]) {
        if (error) *error = pipe_error(d.label, @"tile pipeline: %@", e.localizedDescription);
        return nil;
    }
    NVGMTLSetTableFunctions(p, 5, d.linkedFunctions);
    NVGMTLSetPipelineDescriptor(p, d, options);
    return p;
}
- (id<MTLRenderPipelineState>)newRenderPipelineStateWithMeshDescriptor:(MTLMeshRenderPipelineDescriptor *)d options:(MTLPipelineOption)options
                                                            reflection:(MTLAutoreleasedRenderPipelineReflection *)reflection error:(NSError **)error
{ if (error) *error = nil;
    if (reflection) *reflection = nil;
    id<MTLRenderPipelineState> p = make_mesh(self, d, options, error);
    if (p) { NVGMTLSetTableFunctions(p, 2, d.fragmentLinkedFunctions); NVGMTLSetTableFunctions(p, 3, d.objectLinkedFunctions);
             NVGMTLSetTableFunctions(p, 4, d.meshLinkedFunctions); NVGMTLSetPipelineDescriptor(p, d, options); }
    return p;
}
- (void)newRenderPipelineStateWithMeshDescriptor:(MTLMeshRenderPipelineDescriptor *)d options:(MTLPipelineOption)options
                               completionHandler:(MTLNewRenderPipelineStateWithReflectionCompletionHandler)handler
{
    MTLMeshRenderPipelineDescriptor *dc = [d copy];
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        NSError *e = nil;
        id<MTLRenderPipelineState> p = make_mesh(self, dc, options, &e);
        if (p) { NVGMTLSetTableFunctions(p, 2, dc.fragmentLinkedFunctions); NVGMTLSetTableFunctions(p, 3, dc.objectLinkedFunctions);
                 NVGMTLSetTableFunctions(p, 4, dc.meshLinkedFunctions); NVGMTLSetPipelineDescriptor(p, dc, options); }
        NVGMTLDeliver(^{ handler(p, nil, e); });
    });
}
@end

/* ==== depth-stencil state (plain data: Vulkan 1.3 sets it dynamically) =============================================== */
@interface NVGMTLDepthStencilState ()
- (instancetype)initWithDevice:(NVGMTLDevice *)device descriptor:(MTLDepthStencilDescriptor *)d;
@end
@implementation NVGMTLDepthStencilState {
    NVGMTLDevice *_device;
    NSString *_label;
    struct nvg_depth_stencil_desc _ds;
}
@synthesize label = _label;
- (id<MTLDevice>)device { return _device; }
- (const struct nvg_depth_stencil_desc *)desc { return &_ds; }
/* what AppleMetalOpenGLRenderer asks of the state (private to Metal, answered from the descriptor) */
static BOOL face_writes(int on, const struct nvg_stencil_desc *f)
{
    return on && f->write_mask && (f->stencil_fail != MTLStencilOperationKeep || f->depth_fail != MTLStencilOperationKeep ||
                                   f->pass != MTLStencilOperationKeep);
}
- (BOOL)writesDepth { return _ds.depth_write != 0; }
- (BOOL)readsDepth { return _ds.depth_compare != MTLCompareFunctionAlways; }
- (BOOL)writesStencil { return face_writes(_ds.front_enabled, &_ds.front) || face_writes(_ds.back_enabled, &_ds.back); }
- (BOOL)readsStencil
{
    return (_ds.front_enabled && _ds.front.compare != MTLCompareFunctionAlways && _ds.front.compare != MTLCompareFunctionNever) ||
           (_ds.back_enabled && _ds.back.compare != MTLCompareFunctionAlways && _ds.back.compare != MTLCompareFunctionNever);
}
static int stencil_desc(MTLStencilDescriptor *s, struct nvg_stencil_desc *o)
{
    if (!s) return 0;
    *o = (struct nvg_stencil_desc){ (uint32_t)s.stencilCompareFunction, (uint32_t)s.stencilFailureOperation,
                                    (uint32_t)s.depthFailureOperation, (uint32_t)s.depthStencilPassOperation, s.readMask, s.writeMask };
    /* Always with Keep everywhere is Metal's default: no stencil test */
    return !(o->compare == MTLCompareFunctionAlways && o->stencil_fail == MTLStencilOperationKeep &&
             o->depth_fail == MTLStencilOperationKeep && o->pass == MTLStencilOperationKeep);
}
- (instancetype)initWithDevice:(NVGMTLDevice *)device descriptor:(MTLDepthStencilDescriptor *)d
{
    if (!(self = [super init])) return nil;
    _device = device; _label = d.label;
    nvg_depth_stencil_default(&_ds);
    /* Always with no write is no depth test; a stencil side left at Metal's default is no stencil test */
    _ds.depth_compare = (uint32_t)d.depthCompareFunction;
    _ds.depth_write = d.depthWriteEnabled ? 1 : 0;
    _ds.front_enabled = stencil_desc(d.frontFaceStencil, &_ds.front);
    _ds.back_enabled = stencil_desc(d.backFaceStencil, &_ds.back);
    return self;
}
@end

@implementation NVGMTLDevice (DepthStencil)
- (id<MTLDepthStencilState>)newDepthStencilStateWithDescriptor:(MTLDepthStencilDescriptor *)d
{
    return [[NVGMTLDepthStencilState alloc] initWithDevice:self descriptor:d];
}
@end

/* ==== render passes =================================================================================================== */
static struct nvg_texture *tex_core(id<MTLTexture> t)
{
#ifdef NVGMTL_HAVE_TEXTURES
    if ([(id)t isKindOfClass:[NVGMTLTexture class]]) return ((NVGMTLTexture *)t).core;
#endif
    (void)t;
    return NULL;
}

/* one attachment; nil, or the reason */
static NSString *attachment(MTLRenderPassAttachmentDescriptor *a, const char *what, struct nvg_render_attachment *o, NVGMTLCommandBuffer *cb)
{
    memset(o, 0, sizeof *o);
    if (!a.texture) return nil;
    if (!(o->texture = tex_core(a.texture)))
        return [NSString stringWithFormat:@"%s attachment: not a texture of this device%s", what,
#ifdef NVGMTL_HAVE_TEXTURES
                ""
#else
                " (the textures package is not built in)"
#endif
               ];
    [cb keep:a.texture];
    o->level = (uint32_t)a.level; o->slice = (uint32_t)a.slice; o->depth_plane = (uint32_t)a.depthPlane;
    o->load = (uint32_t)a.loadAction; o->store = (uint32_t)a.storeAction;
    /* custom sample positions on a colour attachment: every sample is stored as drawn, with the pass's positions (M9),
     * so the option changes nothing there; depth and stencil keep the refusal (their contents across a layout transition
     * follow the sample locations, which no barrier here carries yet) */
    if (a.storeActionOptions & ~(MTLStoreActionOptions)MTLStoreActionOptionCustomSamplePositions ||
        (a.storeActionOptions && ![a isKindOfClass:[MTLRenderPassColorAttachmentDescriptor class]]))
        return [NSString stringWithFormat:@"%s attachment: store action options (custom sample positions) are not supported", what];
    if (a.resolveTexture) {
        if (!(o->resolve = tex_core(a.resolveTexture))) return [NSString stringWithFormat:@"%s attachment: the resolve texture is not a texture of this device", what];
        [cb keep:a.resolveTexture];
        o->resolve_level = (uint32_t)a.resolveLevel; o->resolve_slice = (uint32_t)a.resolveSlice; o->resolve_depth_plane = (uint32_t)a.resolveDepthPlane;
    }
    return nil;
}

/* positions on the pass: none, or the standard ones for their count (what getDefaultSamplePositions:count: gives), are
 * what the GPU does anyway; any other set is programmed with VK_EXT_sample_locations (nvg_render_begin refuses it
 * where the device lacks it at the pass's sample count) */
static NSString *sample_positions(MTLRenderPassDescriptor *d, struct nvg_render_pass_desc *p)
{
    NSUInteger n = [d getSamplePositions:NULL count:0];
    if (!n) return nil;
    MTLSamplePosition got[16];
    if (n > 16) return [NSString stringWithFormat:@"%lu sample positions (at most 16)", (unsigned long)n];
    [d getSamplePositions:got count:n];
    const MTLSamplePosition *std = std_positions(n);
    for (NSUInteger i = 0; std && i < n; i++)
        if (fabsf(got[i].x - std[i].x) > 1.f / 32 || fabsf(got[i].y - std[i].y) > 1.f / 32) { std = NULL; break; }
    if (std) return nil;
    p->nsample_positions = (uint32_t)n;
    for (NSUInteger i = 0; i < n; i++) { p->sample_positions[i][0] = got[i].x; p->sample_positions[i][1] = got[i].y; }
    return nil;
}

static NSString *pass_desc(MTLRenderPassDescriptor *d, struct nvg_render_pass_desc *p, NVGMTLCommandBuffer *cb)
{
    memset(p, 0, sizeof *p);
    NSString *bad;
    for (NSUInteger i = 0; i < 8; i++) {
        MTLRenderPassColorAttachmentDescriptor *a = d.colorAttachments[i];
        if ((bad = attachment(a, "color", &p->color[i], cb))) return bad;
        MTLClearColor cc = a.clearColor;
        p->color[i].clear[0] = cc.red; p->color[i].clear[1] = cc.green; p->color[i].clear[2] = cc.blue; p->color[i].clear[3] = cc.alpha;
    }
    if ((bad = attachment(d.depthAttachment, "depth", &p->depth, cb))) return bad;
    p->depth.clear[0] = d.depthAttachment.clearDepth;
    p->depth.resolve_filter = (uint32_t)d.depthAttachment.depthResolveFilter;
    if ((bad = attachment(d.stencilAttachment, "stencil", &p->stencil, cb))) return bad;
    p->stencil.clear_stencil = d.stencilAttachment.clearStencil;
    p->stencil.resolve_filter = (uint32_t)d.stencilAttachment.stencilResolveFilter;
    p->width = (uint32_t)d.renderTargetWidth; p->height = (uint32_t)d.renderTargetHeight;
    p->layers = (uint32_t)d.renderTargetArrayLength;
    p->default_samples = (uint32_t)d.defaultRasterSampleCount;
    if (d.visibilityResultBuffer) {
        id<MTLBuffer> b = d.visibilityResultBuffer;
        if (![(id)b isKindOfClass:[NVGMTLBuffer class]] || !(p->visibility_buffer = [(NVGMTLBuffer *)b core]))
            return @"visibility result buffer is not an NVGMetal buffer";
        [cb keep:b];
    }
    if (d.rasterizationRateMap) return @"rasterization rate maps are not supported";
    if ((bad = sample_positions(d, p))) return bad;
    /* counter sample buffers: sampled around the pass (NVGMTLSampleRenderPass, NVGMTLSync.m) */
    return nil;
}
static BOOL pass_has_samples(MTLRenderPassDescriptor *d)
{
    for (NSUInteger i = 0; i < 4; i++) if (d.sampleBufferAttachments[i].sampleBuffer) return YES;
    return NO;
}
void NVGMTLSampleRenderPass(NVGMTLCommandBuffer *cb, MTLRenderPassDescriptor *d, BOOL atEnd);

@implementation NVGMTLCommandBuffer (Render)
- (id<MTLRenderCommandEncoder>)renderCommandEncoderWithDescriptor:(MTLRenderPassDescriptor *)d
{
    struct nvg_render_pass_desc p;
    NSString *bad = pass_desc(d, &p, self);
    if (bad) {
        NVGMTLLog("renderCommandEncoderWithDescriptor: %s", bad.UTF8String);
        [self failEncoding:NVGMTLError(MTLCommandBufferErrorInvalidResource, @"render pass: %@", bad)];
        return nil;
    }
    const BOOL samples = pass_has_samples(d);
    if (samples) NVGMTLSampleRenderPass(self, d, NO);   /* before the encoder opens: outside the pass */
    NVGMTLRenderCommandEncoder *e = [[NVGMTLRenderCommandEncoder alloc] initWithCommandBuffer:self];
    if (![self beginEncoder:e]) return nil;
    NVGMTLPassDumpBegin(e);   /* NVG_PASS_DUMP: inert unless asked */
    for (NSUInteger k = 0; k < 8; k++) NVGMTLPassDumpBind(e, d.colorAttachments[k].texture, YES);
    NVGMTLPassDumpBind(e, d.depthAttachment.texture, YES);
    if (NVGMTLPassDumpRecording(e)) {
        NSMutableString *ls = [NSMutableString stringWithString:@"actions"];
        for (NSUInteger k = 0; k < 8; k++) {
            MTLRenderPassColorAttachmentDescriptor *a = d.colorAttachments[k];
            if (a.texture) [ls appendFormat:@" c%lu:l%lu/s%lu", (unsigned long)k, (unsigned long)a.loadAction, (unsigned long)a.storeAction];
        }
        if (d.depthAttachment.texture) [ls appendFormat:@" d:l%lu/s%lu", (unsigned long)d.depthAttachment.loadAction, (unsigned long)d.depthAttachment.storeAction];
        if (d.stencilAttachment.texture) [ls appendFormat:@" s:l%lu/s%lu", (unsigned long)d.stencilAttachment.loadAction, (unsigned long)d.stencilAttachment.storeAction];
        NVGMTLPassDumpName(e, ls);
    }
    if (NVGMTLHangTrace()) {
        for (NSUInteger k = 0; k < 8; k++) {
            MTLRenderPassColorAttachmentDescriptor *a = d.colorAttachments[k];
            if (a.texture) NVGMTL_TRACE(self, @"pass color%lu fmt %lu %lux%lu x%lu type %lu storage %lu usage %lx io %d l%lu s%lu load %lu store %lu resolve %p",
                                        (unsigned long)k, (unsigned long)a.texture.pixelFormat, (unsigned long)a.texture.width,
                                        (unsigned long)a.texture.height, (unsigned long)a.texture.sampleCount,
                                        (unsigned long)a.texture.textureType, (unsigned long)a.texture.storageMode,
                                        (unsigned long)a.texture.usage, a.texture.iosurface != NULL, (unsigned long)a.level,
                                        (unsigned long)a.slice, (unsigned long)a.loadAction, (unsigned long)a.storeAction,
                                        (__bridge void *)a.resolveTexture);
        }
        id<MTLTexture> dt = d.depthAttachment.texture, st = d.stencilAttachment.texture;
        if (dt) NVGMTL_TRACE(self, @"pass depth fmt %lu %lux%lu x%lu storage %lu load %lu store %lu clear %g", (unsigned long)dt.pixelFormat,
                             (unsigned long)dt.width, (unsigned long)dt.height, (unsigned long)dt.sampleCount, (unsigned long)dt.storageMode,
                             (unsigned long)d.depthAttachment.loadAction, (unsigned long)d.depthAttachment.storeAction, d.depthAttachment.clearDepth);
        if (st) NVGMTL_TRACE(self, @"pass stencil fmt %lu load %lu store %lu", (unsigned long)st.pixelFormat,
                             (unsigned long)d.stencilAttachment.loadAction, (unsigned long)d.stencilAttachment.storeAction);
        NVGMTL_TRACE(self, @"pass %lux%lu layers %lu samples %lu vis %p", (unsigned long)d.renderTargetWidth, (unsigned long)d.renderTargetHeight,
                     (unsigned long)d.renderTargetArrayLength, (unsigned long)d.defaultRasterSampleCount, (__bridge void *)d.visibilityResultBuffer);
    }
    if (samples) [e nvgSampleAtEnd:[d copy]];
    [e nvgSetTileWidth:d.tileWidth height:d.tileHeight];
    char why[256];
    if (nvg_render_begin(self.cmd, &p, why, sizeof why)) {
        [self endEncoder:e];
        NVGMTLLog("renderCommandEncoderWithDescriptor: %s", why);
        [self failEncoding:NVGMTLError(MTLCommandBufferErrorInvalidResource, @"render pass: %s", why)];
        return nil;
    }
    return e;
}
/* parallelRenderCommandEncoderWithDescriptor: is the Angry Birds package's (NVGMTLParallelRender.m), over this one */
@end

/* ==== render encoder ================================================================================================== */
@implementation NVGMTLRenderCommandEncoder {
    NVGMTLCommandBuffer *_cb;
    struct nvg_cmd *_c;
    NSString *_label;
    id _pipeline;   /* the bound pipeline, held so that setting it again costs nothing (Core Animation does per draw) */
    BOOL _skip;     /* it is a placeholder: no draw reaches the core */
    id _dss;        /* the bound depth-stencil state, likewise */
    MTLRenderPassDescriptor *_samplePass;   /* the pass's counter sample attachments, sampled again at its end */
    BOOL _mapped;       /* setColorAttachmentMap: not the identity */
    uint8_t _cmap[8];
}
@synthesize label = _label;
- (instancetype)initWithCommandBuffer:(NVGMTLCommandBuffer *)cb
{
    if (!(self = [super init])) return nil;
    _cb = cb; _c = cb.cmd;
    return self;
}
- (struct nvg_cmd *)core { return _c; }
/* the next sub-encoder of a parallel encoder starts from Metal's defaults: the core's state and what this encoder keeps
 * to skip a pipeline or depth-stencil state set again (else the next sub-encoder's same state never reaches the core,
 * whose own was reset: its draws then ran with depth test and writes off, No Man's Sky's plants over its character) */
- (void)nvgResetState
{
    _mapped = NO;
    _pipeline = nil; _skip = NO; _dss = nil;
    nvg_render_reset_state(_c);
}
- (void)nvgSampleAtEnd:(MTLRenderPassDescriptor *)d { _samplePass = d; }
- (NVGMTLCommandBuffer *)nvgCommandBuffer { return _cb; }
- (id<MTLCommandBuffer>)commandBuffer { return _cb; }   /* the encoder's command buffer (C-120: engines ask it) */
- (id<MTLDevice>)device { return _cb.device; }
- (void)refuse:(NSString *)what
{
    NVGMTLLog("render encoder: %s", what.UTF8String);
    [_cb failEncoding:NVGMTLError(MTLCommandBufferErrorNotPermitted, @"render encoder: %@", what)];
}

/* -- state -- */
- (void)setRenderPipelineState:(id<MTLRenderPipelineState>)state
{
    if (state && ((NVGMTLRenderPipelineState *)state)->_tileFn) {   /* used by dispatchThreadsPerTile: only */
        [_cb keep:state];
        [self nvgSetTilePipeline:(NVGMTLRenderPipelineState *)state];
        return;
    }
    if (state && state == _pipeline) return;   /* the pipeline is held, so the same pointer is the same pipeline */
    _pipeline = state;
    _skip = state && ((NVGMTLRenderPipelineState *)state)->_skip;
    if (_mapped) [self nvgApplyColorMap];
    if (state && NVGMTLPassDumpRecording(self)) {
        NVGMTLRenderPipelineState *p = (NVGMTLRenderPipelineState *)state;
        NSMutableString *cs = [NSMutableString string];
        for (unsigned i = 0; i < 8; i++) {
            const struct nvg_render_color_desc *c = &p->_color[i];
            if (!c->pixel_format) continue;
            [cs appendFormat:@" c%u:f%u/wm%x", i, c->pixel_format, c->write_mask];
            if (c->blending) [cs appendFormat:@"/b%u,%u,%u,%u,%u,%u", c->rgb_op, c->src_rgb, c->dst_rgb, c->alpha_op, c->src_alpha, c->dst_alpha];
        }
        NVGMTLPassDumpName(self, [NSString stringWithFormat:@"render %@ v:%@ f:%@%@", p->_label ?: @"",
                                  NVGMTLPassDumpFunction(p->_vertex), NVGMTLPassDumpFunction(p->_fragment), cs]);
    }
    if (state && NVGMTLHangTrace()) {
        NVGMTLRenderPipelineState *p = (NVGMTLRenderPipelineState *)state;
        [_cb nvgTrace:[NSString stringWithFormat:@"render %@ v:%@ f:%@", p->_label ?: @"", p->_vertex.name ?: @"-", p->_fragment.name ?: @"-"]];
    }
    [_cb keep:state];
    nvg_render_set_pipeline(_c, state ? ((NVGMTLRenderPipelineState *)state).core : NULL);
    NVGMTLBindStaticSamplers(_c, NVG_LAYOUT_VERTEX, state);
    NVGMTLBindStaticSamplers(_c, NVG_LAYOUT_FRAGMENT, state);
    if (state && ((NVGMTLRenderPipelineState *)state)->_object) NVGMTLBindStaticSamplers(_c, NVG_LAYOUT_OBJECT, state);
}
- (void)setDepthStencilState:(id<MTLDepthStencilState>)state
{
    if (state && state == _dss) return;
    _dss = state;
    [_cb keep:state];
    nvg_render_set_depth_stencil(_c, state ? [(NVGMTLDepthStencilState *)state desc] : NULL);
}
- (void)setViewport:(MTLViewport)v { nvg_render_set_viewport(_c, v.originX, v.originY, v.width, v.height, v.znear, v.zfar); }
- (void)setViewports:(const MTLViewport[])v count:(NSUInteger)n
{
    double a[NVG_RENDER_VIEWPORTS * 6];
    uint32_t m = n > NVG_RENDER_VIEWPORTS ? NVG_RENDER_VIEWPORTS + 1 : (uint32_t)n;   /* past 16: the core says why */
    for (uint32_t i = 0; i < m && i < NVG_RENDER_VIEWPORTS; i++) {
        double *q = a + 6 * i; q[0] = v[i].originX; q[1] = v[i].originY; q[2] = v[i].width; q[3] = v[i].height; q[4] = v[i].znear; q[5] = v[i].zfar;
    }
    nvg_render_set_viewports(_c, a, m);
}
- (void)setScissorRect:(MTLScissorRect)r { nvg_render_set_scissor(_c, (uint32_t)r.x, (uint32_t)r.y, (uint32_t)r.width, (uint32_t)r.height); }
- (void)setScissorRects:(const MTLScissorRect[])r count:(NSUInteger)n
{
    uint32_t a[NVG_RENDER_VIEWPORTS * 4];
    uint32_t m = n > NVG_RENDER_VIEWPORTS ? NVG_RENDER_VIEWPORTS + 1 : (uint32_t)n;
    for (uint32_t i = 0; i < m && i < NVG_RENDER_VIEWPORTS; i++) {
        uint32_t *q = a + 4 * i; q[0] = (uint32_t)r[i].x; q[1] = (uint32_t)r[i].y; q[2] = (uint32_t)r[i].width; q[3] = (uint32_t)r[i].height;
    }
    nvg_render_set_scissors(_c, a, m);
}
- (void)setCullMode:(MTLCullMode)m { nvg_render_set_cull(_c, (uint32_t)m); }
/* MTLRenderCommandEncoderSPI (Apple's GL renderer, at the start of each pass): GL's restart switch for strips; Vulkan, as
 * Metal, restarts only at the all-ones index of the index type */
- (void)setPrimitiveRestartEnabled:(BOOL)on index:(NSUInteger)index
{
    nvg_render_set_primitive_restart(_c, on);
    if (on && index != 0xffffu && index != 0xffffffffu) {
        static int said;
        if (!__atomic_exchange_n(&said, 1, __ATOMIC_RELAXED)) NVGMTLLog("setPrimitiveRestartEnabled: index 0x%lx: strips restart at the all-ones index only", (unsigned long)index);
    }
}
/* MTLRenderCommandEncoderSPI: 0 = first vertex (Metal's), 1 = last (GL's). The GL renderer sends 1 only when its device
 * profile says the encoder takes it, which this device does not claim: it rewrites the index buffers itself then */
- (void)setProvokingVertexMode:(NSUInteger)mode
{
    if (mode) {
        static int said;
        if (!__atomic_exchange_n(&said, 1, __ATOMIC_RELAXED)) NVGMTLLog("setProvokingVertexMode:%lu: the first vertex provokes (no last-vertex claim)", (unsigned long)mode);
    }
}
/* MTLRenderCommandEncoderSPI, sent by Apple's GL renderer for glLineWidth (SEL-005): lines are one pixel wide, as Metal
 * rasterizes them; a wider one is drawn one pixel wide and said once (no wide-line rasterization is claimed) */
- (void)setLineWidth:(float)width
{
    if (width != 1.0f) {
        static int said;
        if (!__atomic_exchange_n(&said, 1, __ATOMIC_RELAXED)) NVGMTLLog("setLineWidth:%g: lines are drawn 1 pixel wide", (double)width);
    }
}
- (void)setFrontFacingWinding:(MTLWinding)w { nvg_render_set_winding(_c, (uint32_t)w); }
- (void)setTriangleFillMode:(MTLTriangleFillMode)m { nvg_render_set_fill(_c, (uint32_t)m); }
- (void)setDepthClipMode:(MTLDepthClipMode)m { nvg_render_set_depth_clip(_c, (uint32_t)m); }
- (void)setDepthBias:(float)bias slopeScale:(float)slope clamp:(float)clamp { nvg_render_set_depth_bias(_c, bias, slope, clamp); }
- (void)setDepthTestMinBound:(float)minBound maxBound:(float)maxBound { nvg_render_set_depth_bounds(_c, minBound, maxBound); }
/* the map the next draws use: the encoder's, unless the pipeline was made to ignore it (Metal 4's identity state) */
- (void)nvgApplyColorMap
{
    NVGMTLRenderPipelineState *p = (NVGMTLRenderPipelineState *)_pipeline;
    nvg_render_set_color_map(_c, _mapped && !(p && p.nvgIdentityColorMap) ? _cmap : NULL);
}
- (void)setColorAttachmentMap:(MTLLogicalToPhysicalColorAttachmentMap *)mapping
{
    _mapped = NO;
    for (NSUInteger i = 0; i < 8; i++) {
        const NSUInteger at = mapping ? [mapping getPhysicalIndexForLogicalIndex:i] : i;
        _cmap[i] = (uint8_t)(at < 8 ? at : 8);
        _mapped |= at != i;
    }
    [self nvgApplyColorMap];
}
- (uint32_t)nvgColorAt:(uint32_t)logical tile:(id)pipeline
{
    return _mapped && !((NVGMTLRenderPipelineState *)pipeline).nvgIdentityColorMap ? _cmap[logical & 7] : logical;
}
- (void)setBlendColorRed:(float)r green:(float)g blue:(float)b alpha:(float)a { nvg_render_set_blend_color(_c, r, g, b, a); }
- (void)setStencilReferenceValue:(uint32_t)v { nvg_render_set_stencil_ref(_c, v, v); }
- (void)setStencilFrontReferenceValue:(uint32_t)f backReferenceValue:(uint32_t)b { nvg_render_set_stencil_ref(_c, f, b); }
- (void)setVisibilityResultMode:(MTLVisibilityResultMode)mode offset:(NSUInteger)offset
{
    nvg_render_set_visibility(_c, (uint32_t)mode, offset);
}
- (void)setVertexAmplificationCount:(NSUInteger)count viewMappings:(const MTLVertexAmplificationViewMapping *)m
{
    /* M10: a multiview pass (nvg_render_set_amplification); the mappings as { render target offset, viewport offset } */
    uint32_t map[32][2];
    if (count > 32) { [self refuse:[NSString stringWithFormat:@"vertex amplification %lu: past 32 views", (unsigned long)count]]; return; }
    for (NSUInteger i = 0; m && i < count; i++) { map[i][0] = m[i].renderTargetArrayIndexOffset; map[i][1] = m[i].viewportArrayIndexOffset; }
    nvg_render_set_amplification(_c, (uint32_t)count, m ? (const uint32_t (*)[2])map : NULL);
}
- (void)setColorStoreAction:(MTLStoreAction)a atIndex:(NSUInteger)i { nvg_render_set_store_action(_c, (uint32_t)i, (uint32_t)a); }
- (void)setDepthStoreAction:(MTLStoreAction)a { nvg_render_set_store_action(_c, NVG_RENDER_ATTACHMENT_DEPTH, (uint32_t)a); }
- (void)setStencilStoreAction:(MTLStoreAction)a { nvg_render_set_store_action(_c, NVG_RENDER_ATTACHMENT_STENCIL, (uint32_t)a); }
- (void)setColorStoreActionOptions:(MTLStoreActionOptions)o atIndex:(NSUInteger)i
{
    /* custom sample positions on colour: nothing changes in how its samples are stored (attachment() above) */
    if (o & ~(MTLStoreActionOptions)MTLStoreActionOptionCustomSamplePositions)
        [self refuse:[NSString stringWithFormat:@"store action options %#lx on color %lu are not supported", (unsigned long)o, (unsigned long)i]];
}
- (void)setDepthStoreActionOptions:(MTLStoreActionOptions)o { if (o != MTLStoreActionOptionNone) [self refuse:@"depth store action options are not supported"]; }
- (void)setStencilStoreActionOptions:(MTLStoreActionOptions)o { if (o != MTLStoreActionOptionNone) [self refuse:@"stencil store action options are not supported"]; }

/* -- buffers ([[buffer(n)]] of each stage; also vertex buffer n when the vertex descriptor reads it) -- */
/* NVG_PASS_DUMP's letter for a render stage */
static char dump_stage(uint32_t stage) { return stage == NVG_RENDER_STAGE_FRAGMENT ? 'f' : stage == NVG_RENDER_STAGE_OBJECT ? 'o' : 'v'; }
static void set_off(NVGMTLRenderCommandEncoder *e, uint32_t stage, NSUInteger o, NSUInteger i)
{
    NVGMTLPassDumpOffset(e, dump_stage(stage), i, o);
    nvg_render_set_offset(e->_c, stage, (uint32_t)i, o);
}
static void set_bytes(NVGMTLRenderCommandEncoder *e, uint32_t stage, const void *bytes, NSUInteger len, NSUInteger i)
{
    NVGMTLPassDumpBytes(e, dump_stage(stage), i, bytes, len);
    nvg_render_set_bytes(e->_c, stage, (uint32_t)i, bytes, len);
}
static void set_buf(NVGMTLRenderCommandEncoder *e, uint32_t stage, id<MTLBuffer> b, NSUInteger off, NSUInteger i)
{
    [e->_cb keep:b];
    NVGMTLPassDumpBuffer(e, dump_stage(stage), i, b, off);
    if (NVGMTLHangTrace() && b) {
        const BOOL cpu = b.storageMode != MTLStorageModePrivate && b.storageMode != MTLStorageModeMemoryless && off < b.length;
        NVGMTL_TRACE(e->_cb, @"%s buffer %lu off %lu of %lu storage %lu%s%@", stage == NVG_RENDER_STAGE_VERTEX ? "vertex" : "fragment",
                     (unsigned long)i, (unsigned long)off, (unsigned long)b.length, (unsigned long)b.storageMode, cpu ? ": " : "",
                     cpu ? NVGMTLTraceWords((const uint8_t *)b.contents + off, b.length - off) : @"");
    }
    nvg_render_set_buffer(e->_c, stage, (uint32_t)i, b ? ((NVGMTLBuffer *)b).core : NULL, off);
}
- (void)setVertexBuffer:(id<MTLBuffer>)b offset:(NSUInteger)o atIndex:(NSUInteger)i { set_buf(self, NVG_RENDER_STAGE_VERTEX, b, o, i); }
- (void)setFragmentBuffer:(id<MTLBuffer>)b offset:(NSUInteger)o atIndex:(NSUInteger)i { set_buf(self, NVG_RENDER_STAGE_FRAGMENT, b, o, i); }
- (void)setVertexBufferOffset:(NSUInteger)o atIndex:(NSUInteger)i { set_off(self, NVG_RENDER_STAGE_VERTEX, o, i); }
- (void)setFragmentBufferOffset:(NSUInteger)o atIndex:(NSUInteger)i { set_off(self, NVG_RENDER_STAGE_FRAGMENT, o, i); }
- (void)setVertexBuffers:(const id<MTLBuffer> __unsafe_unretained[])b offsets:(const NSUInteger[])o withRange:(NSRange)r
{
    for (NSUInteger k = 0; k < r.length; k++) set_buf(self, NVG_RENDER_STAGE_VERTEX, b[k], o[k], r.location + k);
}
- (void)setFragmentBuffers:(const id<MTLBuffer> __unsafe_unretained[])b offsets:(const NSUInteger[])o withRange:(NSRange)r
{
    for (NSUInteger k = 0; k < r.length; k++) set_buf(self, NVG_RENDER_STAGE_FRAGMENT, b[k], o[k], r.location + k);
}
- (void)setVertexBytes:(const void *)bytes length:(NSUInteger)len atIndex:(NSUInteger)i
{
    NVGMTL_TRACE(_cb, @"vertex bytes %lu len %lu: %@", (unsigned long)i, (unsigned long)len, NVGMTLTraceWords(bytes, len));
    set_bytes(self, NVG_RENDER_STAGE_VERTEX, bytes, len, i);
}
- (void)setFragmentBytes:(const void *)bytes length:(NSUInteger)len atIndex:(NSUInteger)i
{
    NVGMTL_TRACE(_cb, @"fragment bytes %lu len %lu: %@", (unsigned long)i, (unsigned long)len, NVGMTLTraceWords(bytes, len));
    set_bytes(self, NVG_RENDER_STAGE_FRAGMENT, bytes, len, i);
}
/* dynamic strides (MTLBufferLayoutStrideDynamic in the pipeline's vertex descriptor): the stride rides with the buffer */
- (void)setVertexBuffer:(id<MTLBuffer>)b offset:(NSUInteger)o attributeStride:(NSUInteger)s atIndex:(NSUInteger)i
{
    set_buf(self, NVG_RENDER_STAGE_VERTEX, b, o, i);
    nvg_render_set_vertex_stride(_c, (uint32_t)i, s > UINT32_MAX ? UINT32_MAX : (uint32_t)s);
}
- (void)setVertexBuffers:(const id<MTLBuffer> __unsafe_unretained[])b offsets:(const NSUInteger[])o attributeStrides:(const NSUInteger[])s
               withRange:(NSRange)r
{
    for (NSUInteger k = 0; k < r.length; k++) [self setVertexBuffer:b[k] offset:o[k] attributeStride:s[k] atIndex:r.location + k];
}
- (void)setVertexBufferOffset:(NSUInteger)o attributeStride:(NSUInteger)s atIndex:(NSUInteger)i
{
    set_off(self, NVG_RENDER_STAGE_VERTEX, o, i);
    nvg_render_set_vertex_stride(_c, (uint32_t)i, s > UINT32_MAX ? UINT32_MAX : (uint32_t)s);
}
- (void)setVertexBytes:(const void *)bytes length:(NSUInteger)len attributeStride:(NSUInteger)s atIndex:(NSUInteger)i
{
    set_bytes(self, NVG_RENDER_STAGE_VERTEX, bytes, len, i);
    nvg_render_set_vertex_stride(_c, (uint32_t)i, s > UINT32_MAX ? UINT32_MAX : (uint32_t)s);
}

/* -- the mesh stage (Metal 3): its [[buffer(n)]] are set 0's, as the vertex stage's (the two never share a pipeline); object
 * functions are refused at pipeline creation, so their bindings are only refused if a draw would need them -- */
- (void)setMeshBuffer:(id<MTLBuffer>)b offset:(NSUInteger)o atIndex:(NSUInteger)i { set_buf(self, NVG_RENDER_STAGE_VERTEX, b, o, i); }
- (void)setMeshBufferOffset:(NSUInteger)o atIndex:(NSUInteger)i { set_off(self, NVG_RENDER_STAGE_VERTEX, o, i); }
- (void)setMeshBuffers:(const id<MTLBuffer> __unsafe_unretained[])b offsets:(const NSUInteger[])o withRange:(NSRange)r
{
    for (NSUInteger k = 0; k < r.length; k++) set_buf(self, NVG_RENDER_STAGE_VERTEX, b[k], o[k], r.location + k);
}
- (void)setMeshBytes:(const void *)bytes length:(NSUInteger)len atIndex:(NSUInteger)i
{
    set_bytes(self, NVG_RENDER_STAGE_VERTEX, bytes, len, i);
}
- (void)setObjectBuffer:(id<MTLBuffer>)b offset:(NSUInteger)o atIndex:(NSUInteger)i { set_buf(self, NVG_RENDER_STAGE_OBJECT, b, o, i); }
- (void)setObjectBufferOffset:(NSUInteger)o atIndex:(NSUInteger)i { set_off(self, NVG_RENDER_STAGE_OBJECT, o, i); }
- (void)setObjectBuffers:(const id<MTLBuffer> __unsafe_unretained[])b offsets:(const NSUInteger[])o withRange:(NSRange)r
{
    for (NSUInteger k = 0; k < r.length; k++) set_buf(self, NVG_RENDER_STAGE_OBJECT, b[k], o[k], r.location + k);
}
- (void)setObjectBytes:(const void *)bytes length:(NSUInteger)len atIndex:(NSUInteger)i
{
    set_bytes(self, NVG_RENDER_STAGE_OBJECT, bytes, len, i);
}
/* threadgroup memory of an object function ([[threadgroup(n)]] sized by the encoder): the mesh variant is built with it
 * (air2nvvm --tg-len on the object stage), as setThreadgroupMemoryLength does for kernels */
- (void)setObjectThreadgroupMemoryLength:(NSUInteger)len atIndex:(NSUInteger)i
{
    nvg_render_set_object_threadgroup_bytes(_c, i > UINT32_MAX ? UINT32_MAX : (uint32_t)i, len > UINT32_MAX ? UINT32_MAX : (uint32_t)len);
}
static uint32_t clamp_u32(NSUInteger v) { return v > UINT32_MAX ? UINT32_MAX : (uint32_t)v; }
- (void)drawMeshThreadgroups:(MTLSize)g threadsPerObjectThreadgroup:(MTLSize)o threadsPerMeshThreadgroup:(MTLSize)m
{
    if (_skip) return;
    /* with an object function g counts object threadgroups of o threads (the core ignores o without one, as Metal does) */
    const uint32_t groups[3] = { clamp_u32(g.width), clamp_u32(g.height), clamp_u32(g.depth) };
    const uint32_t local[3] = { clamp_u32(m.width), clamp_u32(m.height), clamp_u32(m.depth) };
    const uint32_t olocal[3] = { clamp_u32(o.width), clamp_u32(o.height), clamp_u32(o.depth) };
    nvg_render_draw_mesh(_c, groups, local, olocal);
}
- (void)drawMeshThreads:(MTLSize)t threadsPerObjectThreadgroup:(MTLSize)o threadsPerMeshThreadgroup:(MTLSize)m
{
    /* the grid of threads is the object grid with an object function, else the mesh grid: whole threadgroups only */
    const MTLSize g = (_pipeline && ((NVGMTLRenderPipelineState *)_pipeline)->_object) ? o : m;
    const NSUInteger mw = g.width ? g.width : 1, mh = g.height ? g.height : 1, md = g.depth ? g.depth : 1;
    if (t.width % mw || t.height % mh || t.depth % md) {
        [self refuse:@"drawMeshThreads: a thread count that is not whole mesh threadgroups (partial threadgroups are not supported)"];
        return;
    }
    [self drawMeshThreadgroups:MTLSizeMake(t.width / mw, t.height / mh, t.depth / md) threadsPerObjectThreadgroup:o threadsPerMeshThreadgroup:m];
}
- (void)drawMeshThreadgroupsWithIndirectBuffer:(id<MTLBuffer>)b indirectBufferOffset:(NSUInteger)off
                   threadsPerObjectThreadgroup:(MTLSize)o threadsPerMeshThreadgroup:(MTLSize)m
{
    if (_skip) return;
    if (b && ![(id)b isKindOfClass:[NVGMTLBuffer class]]) { [self refuse:@"drawMeshThreadgroupsWithIndirectBuffer: a buffer that is not NVGMetal's"]; return; }
    [_cb keep:b];
    const uint32_t local[3] = { clamp_u32(m.width), clamp_u32(m.height), clamp_u32(m.depth) };
    const uint32_t olocal[3] = { clamp_u32(o.width), clamp_u32(o.height), clamp_u32(o.depth) };
    nvg_render_draw_mesh_indirect(_c, b ? ((NVGMTLBuffer *)b).core : NULL, (uint64_t)off, local, olocal);
}

/* -- draws -- */
- (void)drawPrimitives:(MTLPrimitiveType)t vertexStart:(NSUInteger)s vertexCount:(NSUInteger)n instanceCount:(NSUInteger)ic baseInstance:(NSUInteger)bi
{
    NVGMTL_TRACE(_cb, @"draw prim %lu %lu+%lu x%lu%s", (unsigned long)t, (unsigned long)s, (unsigned long)n, (unsigned long)ic, _skip ? " skip" : "");
    if (!_skip) nvg_render_draw(_c, (uint32_t)t, (uint32_t)s, (uint32_t)n, (uint32_t)ic, (uint32_t)bi);
}
- (void)drawPrimitives:(MTLPrimitiveType)t vertexStart:(NSUInteger)s vertexCount:(NSUInteger)n instanceCount:(NSUInteger)ic
{
    [self drawPrimitives:t vertexStart:s vertexCount:n instanceCount:ic baseInstance:0];
}
- (void)drawPrimitives:(MTLPrimitiveType)t vertexStart:(NSUInteger)s vertexCount:(NSUInteger)n
{
    [self drawPrimitives:t vertexStart:s vertexCount:n instanceCount:1 baseInstance:0];
}
- (void)drawIndexedPrimitives:(MTLPrimitiveType)t indexCount:(NSUInteger)n indexType:(MTLIndexType)it indexBuffer:(id<MTLBuffer>)ib
            indexBufferOffset:(NSUInteger)io instanceCount:(NSUInteger)ic baseVertex:(NSInteger)bv baseInstance:(NSUInteger)bi
{
    [_cb keep:ib];
    /* 29th K1: a Xid 69 on the 3D class's indexed draw (DRAW_INDEX_BUFFER_BEGIN_END_B, count 4) in SecurityAgent.
     * The first indexed draws of each process are logged with everything that reaches the class, to find which one. */
    static int logged;
    if (__atomic_fetch_add(&logged, 1, __ATOMIC_RELAXED) < 64) {
        struct nvg_buffer *core = ib && [(id)ib respondsToSelector:@selector(core)] ? [(NVGMTLBuffer *)ib core] : NULL;
        NVGMTLLog("drawIndexed: prim %lu, %lu indices of type %lu at offset %lu (%%4 = %lu), buffer %s length %lu storage %lu, "
                  "instances %lu, baseVertex %ld, baseInstance %lu, core %s; pipeline %s (%p%s), depth-stencil %p",
                  (unsigned long)t, (unsigned long)n, (unsigned long)it, (unsigned long)io, (unsigned long)(io % 4),
                  ib ? object_getClassName(ib) : "nil", (unsigned long)ib.length, (unsigned long)ib.storageMode,
                  (unsigned long)ic, (long)bv, (unsigned long)bi, core ? "yes" : "NO",
                  _pipeline ? (((NVGMTLRenderPipelineState *)_pipeline).label ?: @"").UTF8String : "NONE", (__bridge void *)_pipeline,
                  _skip ? ", placeholder" : "", (__bridge void *)_dss);
    }
    NVGMTL_TRACE(_cb, @"drawIndexed prim %lu n %lu type %lu off %lu x%lu bv %ld (ib %lu B)%s", (unsigned long)t, (unsigned long)n,
                 (unsigned long)it, (unsigned long)io, (unsigned long)ic, (long)bv, (unsigned long)ib.length, _skip ? " skip" : "");
    if (_skip) return;
    nvg_render_draw_indexed(_c, (uint32_t)t, (uint32_t)n, (uint32_t)it, ib ? ((NVGMTLBuffer *)ib).core : NULL, io, (uint32_t)ic,
                            (int32_t)bv, (uint32_t)bi);
}
- (void)drawIndexedPrimitives:(MTLPrimitiveType)t indexCount:(NSUInteger)n indexType:(MTLIndexType)it indexBuffer:(id<MTLBuffer>)ib
            indexBufferOffset:(NSUInteger)io instanceCount:(NSUInteger)ic
{
    [self drawIndexedPrimitives:t indexCount:n indexType:it indexBuffer:ib indexBufferOffset:io instanceCount:ic baseVertex:0 baseInstance:0];
}
- (void)drawIndexedPrimitives:(MTLPrimitiveType)t indexCount:(NSUInteger)n indexType:(MTLIndexType)it indexBuffer:(id<MTLBuffer>)ib
            indexBufferOffset:(NSUInteger)io
{
    [self drawIndexedPrimitives:t indexCount:n indexType:it indexBuffer:ib indexBufferOffset:io instanceCount:1 baseVertex:0 baseInstance:0];
}
- (void)drawPrimitives:(MTLPrimitiveType)t indirectBuffer:(id<MTLBuffer>)b indirectBufferOffset:(NSUInteger)o
{
    [_cb keep:b];
    NVGMTL_TRACE(_cb, @"drawIndirect prim %lu off %lu", (unsigned long)t, (unsigned long)o);
    if (!_skip) nvg_render_draw_indirect(_c, (uint32_t)t, b ? ((NVGMTLBuffer *)b).core : NULL, o);
}
- (void)drawIndexedPrimitives:(MTLPrimitiveType)t indexType:(MTLIndexType)it indexBuffer:(id<MTLBuffer>)ib indexBufferOffset:(NSUInteger)io
               indirectBuffer:(id<MTLBuffer>)b indirectBufferOffset:(NSUInteger)o
{
    [_cb keep:ib]; [_cb keep:b];
    NVGMTL_TRACE(_cb, @"drawIndexedIndirect prim %lu off %lu", (unsigned long)t, (unsigned long)o);
    if (!_skip) nvg_render_draw_indexed_indirect(_c, (uint32_t)t, (uint32_t)it, ib ? ((NVGMTLBuffer *)ib).core : NULL, io,
                                     b ? ((NVGMTLBuffer *)b).core : NULL, o);
}

/* -- tessellation (NVG_TESSELLATION=1 and a post-tessellation vertex function): the factors are state, drawPatches draws the patches
 * of the pipeline's control points; the indirect forms, patch index buffers and a patch start stay refused (nvg_render.h) -- */
- (void)setTessellationFactorBuffer:(id<MTLBuffer>)b offset:(NSUInteger)o instanceStride:(NSUInteger)s
{
    [_cb keep:b];
    if (!_skip) nvg_render_set_tess_factors(_c, b ? ((NVGMTLBuffer *)b).core : NULL, o, s);
}
- (void)setTessellationFactorScale:(float)scale { if (!_skip) nvg_render_set_tess_factor_scale(_c, scale); }
/* the draw's control point count is the pipeline's (Metal's numberOfPatchControlPoints) */
- (BOOL)patchesOf:(NSUInteger)cp
{
    NVGMTLRenderPipelineState *ps = (NVGMTLRenderPipelineState *)_pipeline;
    const struct nvg_render_state *rs = ps && ps.core ? nvg_render_pipeline_state(ps.core) : NULL;
    if (rs && rs->tess_control_points && rs->tess_control_points != cp) {
        [self refuse:[NSString stringWithFormat:@"drawPatches of %lu control points with a pipeline of %u", (unsigned long)cp, rs->tess_control_points]];
        return NO;
    }
    return YES;
}
- (void)drawPatches:(NSUInteger)cp patchStart:(NSUInteger)ps patchCount:(NSUInteger)pc patchIndexBuffer:(id<MTLBuffer>)pib
    patchIndexBufferOffset:(NSUInteger)pio instanceCount:(NSUInteger)ic baseInstance:(NSUInteger)bi
{
    (void)pio;
    [_cb keep:pib];
    if (_skip || ![self patchesOf:cp]) return;
    nvg_render_draw_patches(_c, (uint32_t)ps, (uint32_t)pc, pib ? ((NVGMTLBuffer *)pib).core : NULL, NULL, 0, (uint32_t)ic, (uint32_t)bi);
}
- (void)drawPatches:(NSUInteger)cp patchIndexBuffer:(id<MTLBuffer>)pib patchIndexBufferOffset:(NSUInteger)pio
     indirectBuffer:(id<MTLBuffer>)ib indirectBufferOffset:(NSUInteger)io
{
    (void)pib; (void)pio; (void)ib; (void)io;
    [self refuse:[NSString stringWithFormat:@"drawPatches indirect (%lu control points): not supported", (unsigned long)cp]];
}
- (void)drawIndexedPatches:(NSUInteger)cp patchStart:(NSUInteger)ps patchCount:(NSUInteger)pc patchIndexBuffer:(id<MTLBuffer>)pib
    patchIndexBufferOffset:(NSUInteger)pio controlPointIndexBuffer:(id<MTLBuffer>)cib controlPointIndexBufferOffset:(NSUInteger)cio
             instanceCount:(NSUInteger)ic baseInstance:(NSUInteger)bi
{
    (void)pio;
    [_cb keep:pib]; [_cb keep:cib];
    if (_skip || ![self patchesOf:cp]) return;
    nvg_render_draw_patches(_c, (uint32_t)ps, (uint32_t)pc, pib ? ((NVGMTLBuffer *)pib).core : NULL, cib ? ((NVGMTLBuffer *)cib).core : NULL,
                            cio, (uint32_t)ic, (uint32_t)bi);
}
- (void)drawIndexedPatches:(NSUInteger)cp patchIndexBuffer:(id<MTLBuffer>)pib patchIndexBufferOffset:(NSUInteger)pio
   controlPointIndexBuffer:(id<MTLBuffer>)cib controlPointIndexBufferOffset:(NSUInteger)cio indirectBuffer:(id<MTLBuffer>)ib
      indirectBufferOffset:(NSUInteger)io
{
    (void)pib; (void)pio; (void)cib; (void)cio; (void)ib; (void)io;
    [self refuse:[NSString stringWithFormat:@"drawIndexedPatches indirect (%lu control points): not supported", (unsigned long)cp]];
}

/* -- ordering inside the pass: a barrier ends the segment, the next one's barriers order after it -- */
- (void)memoryBarrierWithScope:(MTLBarrierScope)scope afterStages:(MTLRenderStages)after beforeStages:(MTLRenderStages)before
{
    (void)scope; (void)after; (void)before;
    nvg_render_memory_barrier(_c);
}
- (void)memoryBarrierWithResources:(const id<MTLResource> __unsafe_unretained[])r count:(NSUInteger)n
                       afterStages:(MTLRenderStages)after beforeStages:(MTLRenderStages)before
{
    (void)r; (void)n; (void)after; (void)before;
    nvg_render_memory_barrier(_c);
}
- (void)textureBarrier { nvg_render_memory_barrier(_c); }

- (void)insertDebugSignpost:(NSString *)s { [_cb nvgSignpost:s]; }
- (void)pushDebugGroup:(NSString *)s { (void)s; }
- (void)popDebugGroup {}
- (void)endEncoding
{
    nvg_render_end(_c);
    [_cb endEncoder:self];
    NVGMTLPassDumpEnd(_cb, self, "render");
    if (_samplePass) { NVGMTLSampleRenderPass(_cb, _samplePass, YES); _samplePass = nil; }   /* after the pass */
}
@end
