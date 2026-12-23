/* SPDX-License-Identifier: Apache-2.0 */
/* nvg-core render (nvg_render.h). */
#include <math.h>
#include "nvg_render.h"
#include "nvg_device_internal.h"
#include <stdatomic.h>
#include "nvg_texture.h"
#include "nvg_texture_ext.h"
#include "nvg_draw_cache.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* framebuffer fetch (fetch_prepare) needs the textures package; the render package's own host test links without it, and
 * a fetch draw there fails with a reason instead of the link */
int nvg_texture_create(struct nvg_device *, const struct nvg_texture_desc *, struct nvg_texture **, char *, size_t) __attribute__((weak));
void nvg_texture_destroy(struct nvg_device *, struct nvg_texture *) __attribute__((weak));
void nvg_blit_copy_texture(struct nvg_cmd *, struct nvg_texture *, uint32_t, uint32_t, const uint32_t[3], const uint32_t[3],
                           struct nvg_texture *, uint32_t, uint32_t, const uint32_t[3]) __attribute__((weak));
void nvg_stage_set_texture(struct nvg_cmd *, int, uint32_t, struct nvg_texture *) __attribute__((weak));
int nvg_texture_create_view(struct nvg_device *, struct nvg_texture *, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t,
                            struct nvg_texture **, char *, size_t) __attribute__((weak));
VkImageView nvg_texture_sampled_view(const struct nvg_texture *) __attribute__((weak));
void nvg_texture_pin(struct nvg_cmd *, struct nvg_texture *) __attribute__((weak));
int nvg_texture_is_linear(const struct nvg_texture *) __attribute__((weak));
int nvg_texture_is_storage(const struct nvg_texture *) __attribute__((weak));
void nvg_blit_convert(struct nvg_cmd *, struct nvg_texture *, uint32_t, uint32_t, struct nvg_texture *, uint32_t, uint32_t, uint32_t,
                      uint32_t) __attribute__((weak));
uint32_t nvg_texture_levels_gen(struct nvg_cmd *, int) __attribute__((weak));
int nvg_texture_levels_table(struct nvg_cmd *, int, uint64_t *) __attribute__((weak));
void nvg_blit_copy_aspect(struct nvg_cmd *, struct nvg_texture *, uint32_t, uint32_t, struct nvg_texture *, uint32_t, uint32_t, int,
                          uint32_t, uint32_t, const struct nvg_buffer *) __attribute__((weak));

#define NSTAGES 3   /* vertex (or mesh), fragment, object */
#define NVG_STAGE_TESS_CONTROL_SHADER 0x00000010ull   /* VK_PIPELINE_STAGE_2_TESSELLATION_CONTROL_SHADER_BIT */
#define NVG_STAGE_TESS_EVAL_SHADER    0x00000020ull   /* ... _TESSELLATION_EVALUATION_SHADER_BIT: Metal's vertex function of a tessellated pipeline */
#define NVG_STAGE_MESH_SHADER         0x00100000ull   /* VK_PIPELINE_STAGE_2_MESH_SHADER_BIT_EXT: Metal's mesh function */
#define VIS_QUERIES_PER_POOL 64u
static const int stage_layout[NSTAGES] = { NVG_LAYOUT_VERTEX, NVG_LAYOUT_FRAGMENT, NVG_LAYOUT_OBJECT };
static const uint32_t stage_set[NSTAGES] = { 0, 1, 3 };   /* the set index of each stage's table (the object layout's set 3) */

/* ---- vertex formats -------------------------------------------------------------------------------------------------- */
static const struct { uint16_t vk; uint8_t bytes; } vfmt[56] = {
    [1] = { VK_FORMAT_R8G8_UINT, 2 },          [2] = { VK_FORMAT_R8G8B8_UINT, 3 },        [3] = { VK_FORMAT_R8G8B8A8_UINT, 4 },
    [4] = { VK_FORMAT_R8G8_SINT, 2 },          [5] = { VK_FORMAT_R8G8B8_SINT, 3 },        [6] = { VK_FORMAT_R8G8B8A8_SINT, 4 },
    [7] = { VK_FORMAT_R8G8_UNORM, 2 },         [8] = { VK_FORMAT_R8G8B8_UNORM, 3 },       [9] = { VK_FORMAT_R8G8B8A8_UNORM, 4 },
    [10] = { VK_FORMAT_R8G8_SNORM, 2 },        [11] = { VK_FORMAT_R8G8B8_SNORM, 3 },      [12] = { VK_FORMAT_R8G8B8A8_SNORM, 4 },
    [13] = { VK_FORMAT_R16G16_UINT, 4 },       [14] = { VK_FORMAT_R16G16B16_UINT, 6 },    [15] = { VK_FORMAT_R16G16B16A16_UINT, 8 },
    [16] = { VK_FORMAT_R16G16_SINT, 4 },       [17] = { VK_FORMAT_R16G16B16_SINT, 6 },    [18] = { VK_FORMAT_R16G16B16A16_SINT, 8 },
    [19] = { VK_FORMAT_R16G16_UNORM, 4 },      [20] = { VK_FORMAT_R16G16B16_UNORM, 6 },   [21] = { VK_FORMAT_R16G16B16A16_UNORM, 8 },
    [22] = { VK_FORMAT_R16G16_SNORM, 4 },      [23] = { VK_FORMAT_R16G16B16_SNORM, 6 },   [24] = { VK_FORMAT_R16G16B16A16_SNORM, 8 },
    [25] = { VK_FORMAT_R16G16_SFLOAT, 4 },     [26] = { VK_FORMAT_R16G16B16_SFLOAT, 6 },  [27] = { VK_FORMAT_R16G16B16A16_SFLOAT, 8 },
    [28] = { VK_FORMAT_R32_SFLOAT, 4 },        [29] = { VK_FORMAT_R32G32_SFLOAT, 8 },     [30] = { VK_FORMAT_R32G32B32_SFLOAT, 12 },
    [31] = { VK_FORMAT_R32G32B32A32_SFLOAT, 16 },
    [32] = { VK_FORMAT_R32_SINT, 4 },          [33] = { VK_FORMAT_R32G32_SINT, 8 },       [34] = { VK_FORMAT_R32G32B32_SINT, 12 },
    [35] = { VK_FORMAT_R32G32B32A32_SINT, 16 },
    [36] = { VK_FORMAT_R32_UINT, 4 },          [37] = { VK_FORMAT_R32G32_UINT, 8 },       [38] = { VK_FORMAT_R32G32B32_UINT, 12 },
    [39] = { VK_FORMAT_R32G32B32A32_UINT, 16 },
    [40] = { VK_FORMAT_A2B10G10R10_SNORM_PACK32, 4 }, [41] = { VK_FORMAT_A2B10G10R10_UNORM_PACK32, 4 },
    [42] = { VK_FORMAT_B8G8R8A8_UNORM, 4 },
    [45] = { VK_FORMAT_R8_UINT, 1 },           [46] = { VK_FORMAT_R8_SINT, 1 },           [47] = { VK_FORMAT_R8_UNORM, 1 },
    [48] = { VK_FORMAT_R8_SNORM, 1 },          [49] = { VK_FORMAT_R16_UINT, 2 },          [50] = { VK_FORMAT_R16_SINT, 2 },
    [51] = { VK_FORMAT_R16_UNORM, 2 },         [52] = { VK_FORMAT_R16_SNORM, 2 },         [53] = { VK_FORMAT_R16_SFLOAT, 2 },
    [54] = { VK_FORMAT_B10G11R11_UFLOAT_PACK32, 4 }, [55] = { VK_FORMAT_E5B9G9R9_UFLOAT_PACK32, 4 },
};
VkFormat nvg_vertex_format(uint32_t f, uint32_t *bytes)
{
    if (bytes) *bytes = 0;
    if (f >= sizeof vfmt / sizeof *vfmt || !vfmt[f].vk) return VK_FORMAT_UNDEFINED;
    if (bytes) *bytes = vfmt[f].bytes;
    return (VkFormat)vfmt[f].vk;
}
/* Query the actual proprietary ICD rather than blacklist optional packed vertex formats. */
static int vertex_format_supported(struct nvg_device *d, VkFormat f)
{
    PFN_vkGetPhysicalDeviceFormatProperties get =
        (PFN_vkGetPhysicalDeviceFormatProperties)nvg_dev_iproc(d, "vkGetPhysicalDeviceFormatProperties");
    VkFormatProperties p = {0};
    if (!get) return 0;
    get(nvg_device_physical(d), f, &p);
    return (p.bufferFeatures & VK_FORMAT_FEATURE_VERTEX_BUFFER_BIT) != 0;
}

/* ---- per device: entry points, the graphics layout (the integrator's) and the secondary command pools ------------------- */
/* a pool of the segments' secondary command buffers. Resetting a pool does not free its command buffers: they stay with
 * it and are recorded again (allocating new ones each time left about 28 KB of host memory behind per render segment) */
struct segpool { VkCommandPool pool; VkCommandBuffer *cbs; size_t ncbs, capcbs, used; };
struct rdev {
    pthread_mutex_t mu;
    VkPipelineLayout layout;          /* nvg_device_graphics_layout */
    VkPipelineLayout olayout;         /* nvg_device_object_layout: pipelines with an object function (M11), or none */
    uint32_t family, max_divisor;
    VkPhysicalDeviceDepthStencilResolveProperties resolve;
    struct segpool *cpools; size_t ncpools, capcpools;
    /* optimal stand-ins of linear attachments that the GPU is done with (rcmd_free), kept for the next command buffer:
     * an app that draws to its drawable beside a depth needs one every frame, and with VRAM full a new one each frame is
     * refused (No Man's Sky, reinicio21: a 1280x720 stand-in refused, its command buffer failed and the game stopped) */
#define NVG_STANDIN_SPARES 4
    struct nvg_texture *spare[NVG_STANDIN_SPARES]; uint32_t nspare;
    atomic_int hooked;                   /* B5 hooks registered */
    struct nvg_render_pipeline *pipes;   /* every live pipeline: its variants end with a lost device (B5) */
    PFN_vkCreateCommandPool CreateCommandPool;
    PFN_vkDestroyCommandPool DestroyCommandPool;
    PFN_vkResetCommandPool ResetCommandPool;
    PFN_vkAllocateCommandBuffers AllocateCommandBuffers;
    PFN_vkBeginCommandBuffer BeginCommandBuffer;
    PFN_vkEndCommandBuffer EndCommandBuffer;
    PFN_vkCmdBeginRendering CmdBeginRendering;
    PFN_vkCmdEndRendering CmdEndRendering;
    PFN_vkCmdExecuteCommands CmdExecuteCommands;
    PFN_vkCmdBindVertexBuffers CmdBindVertexBuffers;
    PFN_vkCmdBindVertexBuffers2 CmdBindVertexBuffers2;
    PFN_vkCmdBindIndexBuffer CmdBindIndexBuffer;
    PFN_vkCmdDraw CmdDraw;
    PFN_vkCmdDrawIndexed CmdDrawIndexed;
    PFN_vkCmdSetViewport CmdSetViewport;
    PFN_vkCmdSetScissor CmdSetScissor;
    PFN_vkCmdSetCullMode CmdSetCullMode;
    PFN_vkCmdSetFrontFace CmdSetFrontFace;
    PFN_vkCmdSetDepthBias CmdSetDepthBias;
    PFN_vkCmdSetDepthBiasEnable CmdSetDepthBiasEnable;
    PFN_vkCmdSetBlendConstants CmdSetBlendConstants;
    PFN_vkCmdSetStencilReference CmdSetStencilReference;
    PFN_vkCmdSetStencilCompareMask CmdSetStencilCompareMask;
    PFN_vkCmdSetStencilWriteMask CmdSetStencilWriteMask;
    PFN_vkCmdSetDepthTestEnable CmdSetDepthTestEnable;
    PFN_vkCmdSetDepthWriteEnable CmdSetDepthWriteEnable;
    PFN_vkCmdSetDepthCompareOp CmdSetDepthCompareOp;
    PFN_vkCmdSetStencilTestEnable CmdSetStencilTestEnable;
    PFN_vkCmdSetStencilOp CmdSetStencilOp;
    PFN_vkCmdSetPrimitiveTopology CmdSetPrimitiveTopology;
    PFN_vkCmdSetPrimitiveRestartEnable CmdSetPrimitiveRestartEnable;
    PFN_vkCreateQueryPool CreateQueryPool;
    PFN_vkDestroyQueryPool DestroyQueryPool;
    PFN_vkCmdResetQueryPool CmdResetQueryPool;
    PFN_vkCmdBeginQuery CmdBeginQuery;
    PFN_vkCmdEndQuery CmdEndQuery;
    PFN_vkCmdCopyQueryPoolResults CmdCopyQueryPoolResults;
    /* framebuffer fetch without copies (caps.fetch_local): spelled out, local_read is newer than some headers */
    void (*CmdSetAttachmentFeedbackLoopEnableEXT)(VkCommandBuffer, VkImageAspectFlags);
    PFN_vkCmdSetPolygonModeEXT CmdSetPolygonModeEXT; PFN_vkCmdSetDepthClampEnableEXT CmdSetDepthClampEnableEXT;   /* caps.dyn_fill_clamp (PA8) */
    PFN_vkCmdPipelineBarrier2 CmdPipelineBarrier2;
    PFN_vkCmdDrawMeshTasksEXT CmdDrawMeshTasksEXT;   /* caps.mesh_layout */
    PFN_vkCmdDrawMeshTasksIndirectEXT CmdDrawMeshTasksIndirectEXT;
    void (*CmdSetSampleLocationsEXT)(VkCommandBuffer, const void *);   /* caps.sample_locations */
};

#define RPA(name) (r->name = (PFN_vk##name)nvg_dev_proc(d, "vk" #name))
/* runs under d->mu (nvg_dev_ext): no nvg_dev_alloc_memory, no d->mu */
static void rdev_fns(struct nvg_device *d, struct rdev *r)
{
    r->layout = VK_NULL_HANDLE;
    RPA(CreateCommandPool); RPA(DestroyCommandPool); RPA(ResetCommandPool); RPA(AllocateCommandBuffers);
    RPA(BeginCommandBuffer); RPA(EndCommandBuffer);
    RPA(CmdBeginRendering); RPA(CmdEndRendering); RPA(CmdExecuteCommands); RPA(CmdBindVertexBuffers); RPA(CmdBindVertexBuffers2); RPA(CmdBindIndexBuffer);
    RPA(CmdDraw); RPA(CmdDrawIndexed); RPA(CmdSetViewport); RPA(CmdSetScissor); RPA(CmdSetCullMode); RPA(CmdSetFrontFace);
    RPA(CmdSetDepthBias); RPA(CmdSetDepthBiasEnable); RPA(CmdSetBlendConstants); RPA(CmdSetStencilReference);
    RPA(CmdSetStencilCompareMask); RPA(CmdSetStencilWriteMask); RPA(CmdSetDepthTestEnable); RPA(CmdSetDepthWriteEnable);
    RPA(CmdSetDepthCompareOp); RPA(CmdSetStencilTestEnable); RPA(CmdSetStencilOp); RPA(CmdSetPrimitiveTopology);
    RPA(CmdSetPrimitiveRestartEnable);
    for (void **p = (void **)&r->CreateCommandPool; p <= (void **)&r->CmdSetPrimitiveRestartEnable; p++)
        if (!*p) return;   /* layout stays VK_NULL_HANDLE: the render package reports it */
    RPA(CreateQueryPool); RPA(DestroyQueryPool); RPA(CmdResetQueryPool);
    RPA(CmdBeginQuery); RPA(CmdEndQuery); RPA(CmdCopyQueryPoolResults);
    RPA(CmdPipelineBarrier2);   /* synchronization2 is required of the device (nvg_device.h) */
    if (d->caps.mesh_layout) { RPA(CmdDrawMeshTasksEXT); RPA(CmdDrawMeshTasksIndirectEXT); }
    if (d->caps.sample_locations) r->CmdSetSampleLocationsEXT = (void (*)(VkCommandBuffer, const void *))nvg_dev_proc(d, "vkCmdSetSampleLocationsEXT");
    if (d->caps.dyn_fill_clamp) {
        r->CmdSetPolygonModeEXT = (PFN_vkCmdSetPolygonModeEXT)nvg_dev_proc(d, "vkCmdSetPolygonModeEXT");
        r->CmdSetDepthClampEnableEXT = (PFN_vkCmdSetDepthClampEnableEXT)nvg_dev_proc(d, "vkCmdSetDepthClampEnableEXT");
    }
    if (d->caps.fetch_local)
        r->CmdSetAttachmentFeedbackLoopEnableEXT = (void (*)(VkCommandBuffer, VkImageAspectFlags))nvg_dev_proc(d, "vkCmdSetAttachmentFeedbackLoopEnableEXT");
    r->family = d->caps.queue_family;
    r->resolve.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DEPTH_STENCIL_RESOLVE_PROPERTIES;
    PFN_vkGetPhysicalDeviceProperties2 get_props =
        (PFN_vkGetPhysicalDeviceProperties2)nvg_dev_iproc(d, "vkGetPhysicalDeviceProperties2");
    if (get_props) {
        VkPhysicalDeviceProperties2 p2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, .pNext = &r->resolve };
        get_props(nvg_device_physical(d), &p2);
    }
    /* the largest instance step rate an attribute divisor takes (VK_KHR/EXT_vertex_attribute_divisor) */
    if (d->caps.vertex_divisor) {
        PFN_vkGetPhysicalDeviceProperties2 gp2 = (PFN_vkGetPhysicalDeviceProperties2)nvg_dev_iproc(d, "vkGetPhysicalDeviceProperties2");
        VkPhysicalDeviceVertexAttributeDivisorPropertiesEXT dv = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VERTEX_ATTRIBUTE_DIVISOR_PROPERTIES_EXT };
        VkPhysicalDeviceProperties2 p2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, .pNext = &dv };
        if (gp2) { gp2(d->phys, &p2); r->max_divisor = dv.maxVertexAttribDivisor; }
    }
    r->layout = nvg_device_graphics_layout(d, NULL, NULL);
    r->olayout = nvg_device_object_layout(d, NULL, NULL);
}
static void *rdev_make(struct nvg_device *d)
{
    struct rdev *r = calloc(1, sizeof *r);
    if (!r) return NULL;
    pthread_mutex_init(&r->mu, NULL);
    rdev_fns(d, r);
    return r;
}
static void rdev_destroy(struct nvg_device *d, void *e)
{
    struct rdev *r = e;
    for (size_t i = 0; i < r->ncpools; i++) { r->DestroyCommandPool(d->dev, r->cpools[i].pool, NULL); free(r->cpools[i].cbs); }
    free(r->cpools);
    for (uint32_t i = 0; i < r->nspare; i++) if (nvg_texture_destroy) nvg_texture_destroy(d, r->spare[i]);
    pthread_mutex_destroy(&r->mu);
    free(r);
}
static int rb_can(struct nvg_device *d, void *p, char *why, size_t n) { (void)d; (void)p; (void)why; (void)n; return 1; }
static void rb_detach(struct nvg_device *d, void *p);
static int rb_attach(struct nvg_device *d, void *p);
static struct rdev *rdev(struct nvg_device *d)
{
    struct rdev *r = nvg_dev_ext(d, NVG_EXT_RENDER, rdev_make, rdev_destroy);
    /* B5 hooks once (not in rdev_make: nvg_dev_ext holds d->mu, which nvg_dev_ext_rebuild takes) */
    if (r && !atomic_load(&r->hooked) && !atomic_exchange(&r->hooked, 1)) { nvg_dev_ext_rebuild(d, NVG_EXT_RENDER, rb_can, rb_detach, rb_attach); }
    return r && r->layout ? r : NULL;
}
VkPipelineLayout nvg_render_layout(struct nvg_device *d, const VkDescriptorSetLayoutCreateInfo *sets[NVG_PIPELINE_SETS],
                                   const VkPushConstantRange **push)
{
    return nvg_device_graphics_layout(d, sets, push);
}
VkPipelineLayout nvg_render_object_layout(struct nvg_device *d, const VkDescriptorSetLayoutCreateInfo *sets[4], const VkPushConstantRange **push)
{
    return nvg_device_object_layout(d, sets, push);
}
/* the layout a pipeline is built and bound with, and its push range */
static VkPipelineLayout pipe_layout(struct nvg_device *d, const struct nvg_render_pipeline_desc *desc, const VkPushConstantRange **push)
{
    return desc->object ? nvg_device_object_layout(d, NULL, push) : nvg_device_graphics_layout(d, NULL, push);
}

/* ---- render pipelines ------------------------------------------------------------------------------------------------ */
struct rvariant { uint64_t key; VkPipeline pipe; };
/* a pass's attachment formats (MTLPixelFormat) a variant renders to, when they are not the pipeline's own (C-081, C-099) */
struct rfmt { uint32_t color[8], depth, stencil; };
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
        for (uint32_t i = 0; i < ncolor; i++) {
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
    VkDynamicState dynf[sizeof dyn / sizeof *dyn + 3];
    const int mesh = p->desc.mesh;
    uint32_t ndyn = (uint32_t)(sizeof dyn / sizeof *dyn) - (tess || mesh ? 2u : 0u);   /* a mesh pipeline has no input assembly either */
    memcpy(dynf, dyn, ndyn * sizeof *dyn);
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
    int own = f->depth == p->desc.depth_format && f->stencil == p->desc.stencil_format;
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

/* ---- per command buffer ------------------------------------------------------------------------------------------------ */
struct stage {
    uint64_t addr[NVG_ADDRESS_TABLE_ENTRIES];
    const struct nvg_buffer *buf[NVG_ADDRESS_TABLE_ENTRIES];
    uint64_t off[NVG_ADDRESS_TABLE_ENTRIES];
    VkBuffer bytes_buf[NVG_ADDRESS_TABLE_ENTRIES];   /* setBytes: the upload chunk and offset (vertex fetch) */
    uint64_t bytes_off[NVG_ADDRESS_TABLE_ENTRIES];
    uint32_t vstride[NVG_ADDRESS_TABLE_ENTRIES];      /* attributeStride: of the vertex stage's buffers (dynamic-stride layouts) */
    int table_dirty, bind_dirty, uses_dirty;
    uint32_t lv_gen;                  /* the levels table's generation the table was written with (nvg_texture_levels_gen) */
    VkDescriptorSet set;              /* the table's set when no package binds anything in the stage */
    VkBuffer set_buffer;              /* the chunk that set points at */
    uint32_t dyn_off;
    VkDeviceAddress table_va;         /* the table's GPU address (the object stage's, pushed: NVG_OBJECT_PUSH_TABLE) */
    VkDescriptorSet bound;            /* the set bound in the current segment (bind_dirty: none yet) */
    /* the last set made with the packages' bindings (textures, samplers): reused while their writes and the table's
     * chunk are the same, which Core Animation's draws mostly are (one texture for many draws) */
    VkDescriptorSet xset;
    VkBuffer xset_buffer;
    uint32_t nsig;
    struct wsig { uint32_t binding, type; uint64_t a, b, c; } sig[NVG_ARGS_BINDINGS];
};
/* groups of dynamic state, recorded only when changed (Core Animation changes the scissor or viewport per draw) */
enum { DYN_VIEWPORT = 1u, DYN_SCISSOR = 2u, DYN_RASTER = 4u, DYN_BLEND = 8u, DYN_DS = 16u, DYN_REF = 32u, DYN_ALL = 63u };
struct att {   /* one attachment of the pass as Vulkan begins it */
    struct nvg_texture *tex, *res;
    VkImageView view, res_view;
    uint32_t load, store;
    VkClearValue clear;
    VkResolveModeFlagBits mode;
    struct nvg_hz_use use, res_use;
    uint32_t level, base, nlay;   /* the level and slices of the texture the pass renders to (framebuffer fetch copies them) */
    /* a linear colour attachment or resolve target drawn through a stand-in (tex / res): the texture to copy back to */
    struct nvg_texture *linear, *res_linear;
    /* depth or stencil of a pass with both in different textures (split_ds): the texture, level and slice the stand-in
     * takes the aspect from (load) and gives it back to (store) */
    struct nvg_texture *split; uint32_t split_level, split_slice;
};
struct standin { struct nvg_texture *t; unsigned pass; };
struct use_slot { uint64_t key; uint32_t index; };
struct vis_query { VkQueryPool pool; uint32_t index; uint64_t offset; };
struct vis_gpu;
static void vis_gpu_free(struct vis_gpu *g);
struct rcmd {
    uint32_t nsloc; float sloc[16][2];   /* the pass's programmable sample positions (0: the standard ones) */
    uint32_t otg[NVG_TG_SLOTS];          /* setObjectThreadgroupMemoryLength per index (0: unset) */
    uint32_t view_mask;                  /* setVertexAmplificationCount (multiview), 0: none; a change ends the segment */
    uint32_t seg_view_mask;              /* the view mask of the segment being ended (its pass) */
    struct nvg_cmd *c;
    struct rdev *r;
    VkPipelineLayout lay;                /* the layout the segment's sets are bound with (graphics or object), none: not yet */
    struct segpool sp;
    struct nvg_render_stats st;
    /* the encoder */
    int active;
    struct att color[8], depth, stencil;   /* stencil.tex set only when it is not the depth texture */
    int ds_combined;
    uint32_t ncolor, layers, samples;
    VkExtent2D extent;
    uint32_t pass_fmt[8], pass_depth_fmt, pass_stencil_fmt;   /* MTLPixelFormat, for the pipeline match */
    VkFormat color_vk[8], depth_vk, stencil_vk;
    VkCommandBuffer seg;
    unsigned segment;
    struct standin *standins; size_t nstandins, capstandins;   /* optimal-tiled, destroyed with the command buffer */
    char standin_why[160];   /* why the last stand-in could not be made (nvg_texture_create) */
    struct nvg_buffer **vias; size_t nvias, capvias;           /* split depth/stencil copies' buffers, destroyed with it too */
    struct nvg_buffer *via;                                     /* this pass's (split_ds_begin) */
    unsigned pass;
    const struct nvg_buffer *vis_buffer;
    struct vis_gpu *vis_gpu;         /* a Private buffer's accumulated offsets: summed by a kernel once the encoder ends */
    struct vis_query *vis; size_t nvis, capvis, vis_pass, vis_segment;
    VkQueryPool *vis_pools; size_t npools, cappools;
    uint32_t vp_empty;               /* bit i: viewport i had a zero width or height (its draws get an empty scissor) */
    uint32_t nvp, nsc;               /* how many viewports and scissor rectangles the encoder set (setViewports / setScissorRects) */
    uint32_t vp_recorded;            /* how many the segment's command buffer has (the bound pipeline's count) */
    int vis_active, vis_resume;      /* vis_resume: a query was open when a segment broke; the next segment reopens it */
    uint64_t vis_cur; uint32_t vis_flags;
    struct nvg_hz_use *uses; size_t nuses, capuses;
    struct use_slot *hash; size_t caphash;
    /* state */
    struct nvg_render_pipeline *pipe;
    VkPipeline bound;
    int pipe_checked;
    uint64_t pipe_fkey;            /* fmt_key of the pipeline for this pass (valid with pipe_checked) */
    uint32_t fc_rec;   /* the fill << 1 | clip recorded in this command buffer as dynamic state (caps.dyn_fill_clamp), UINT32_MAX none */
    uint64_t last_key; VkPipeline last_vp; unsigned last_gen;   /* the last variant of this pipeline drawn with (PA8): no lock, no search */
    struct nvg_texture *tscratch[8];   /* tile functions: the storage twin of colour attachment n */
    uint32_t tile_twins;               /* ... the attachments the running tile function reaches through their twin */
    struct nvg_texture *fscratch[8];   /* framebuffer fetch: the copy of colour attachment n a draw reads (2D array, the attachment's size) */
    struct nvg_texture *fview[8];      /* ... or, without copies (caps.fetch_local), a 2D array view of attachment n itself (its level and slices) */
    VkImageView fview_of[8];           /* the attachment view fview[n] was made for (a new pass or attachment makes it again) */
    int fetch_valid;                   /* the copies hold what the attachments hold now: no draw has been recorded since */
    int floop_valid;                   /* without copies: no draw recorded since the last by-region barrier of the segment */
    struct nvg_depth_stencil_desc ds;
    VkViewport viewport[NVG_RENDER_VIEWPORTS]; VkRect2D scissor[NVG_RENDER_VIEWPORTS];
    uint32_t cull, winding, fill, clip, ref_front, ref_back;
    int restart_off;            /* setPrimitiveRestartEnabled:NO (GL): strips do not restart */
    float bias, slope, bias_clamp, blend[4];
    uint32_t dyn_dirty;   /* DYN_*: the groups of dynamic state to record before the next draw */
    struct nvg_draw_cache dc;
    const struct nvg_buffer *tess_buf; uint64_t tess_off, tess_stride; float tess_scale; int tess_scale_set;   /* the tessellation factor buffer and scale */
    struct stage s[NSTAGES];
};

static void *rcmd_make(struct nvg_cmd *c)
{
    struct rcmd *x = calloc(1, sizeof *x);
    if (x) { x->c = c; x->r = rdev(c->d); }
    if (x && !x->r) { free(x); x = NULL; }
    return x;
}
static void rcmd_free(struct nvg_cmd *c, void *e)
{
    struct rcmd *x = e;
    struct nvg_device *d = c->d;
    struct rdev *r = x->r;
    /* the GPU is done with this command buffer (or it was never committed): its pool goes back for reuse */
    if (x->sp.pool) {
        int full = r->ResetCommandPool(d->dev, x->sp.pool, 0) != VK_SUCCESS;   /* its command buffers are initial again */
        x->sp.used = 0;
        pthread_mutex_lock(&r->mu);
        if (!full) full = nvg_grow((void **)&r->cpools, &r->capcpools, r->ncpools + 1, sizeof *r->cpools);
        if (!full) r->cpools[r->ncpools++] = x->sp;
        pthread_mutex_unlock(&r->mu);
        if (full) { r->DestroyCommandPool(d->dev, x->sp.pool, NULL); free(x->sp.cbs); }
    }
    for (size_t i = 0; i < x->npools; i++)
        r->DestroyQueryPool(d->dev, x->vis_pools[i], NULL);
    free(x->vis_pools); free(x->vis);
    for (int i = 0; i < 8; i++) if (x->tscratch[i] && nvg_texture_destroy) nvg_texture_destroy(d, x->tscratch[i]);
    for (int i = 0; i < 8; i++) if (x->fscratch[i] && nvg_texture_destroy) nvg_texture_destroy(d, x->fscratch[i]);   /* once the GPU is done with them */
    for (int i = 0; i < 8; i++) if (x->fview[i] && nvg_texture_destroy) nvg_texture_destroy(d, x->fview[i]);
    for (size_t i = 0; i < x->nstandins; i++) {
        struct nvg_texture *t = x->standins[i].t, *old = NULL;
        pthread_mutex_lock(&r->mu);
        if (r->nspare < NVG_STANDIN_SPARES) r->spare[r->nspare++] = t, t = NULL;
        else old = r->spare[0], memmove(r->spare, r->spare + 1, (NVG_STANDIN_SPARES - 1) * sizeof *r->spare),
             r->spare[NVG_STANDIN_SPARES - 1] = t, t = NULL;   /* the oldest goes: the newest are what the app draws now */
        pthread_mutex_unlock(&r->mu);
        if (old) nvg_texture_destroy(d, old);
    }
    free(x->standins);
    for (size_t i = 0; i < x->nvias; i++) nvg_buffer_destroy(d, x->vias[i]);
    free(x->vias);
    vis_gpu_free(x->vis_gpu);
    free(x->uses); free(x->hash);
    free(x);
}
static struct rcmd *rcmd(struct nvg_cmd *c) { return nvg_cmd_ext(c, NVG_EXT_RENDER, rcmd_make, rcmd_free); }
/* ---- B5: a rebuilt device ----
 * Pipelines keep their description and build again at their next draw; the secondary pools (free and held by command
 * buffers that outlive the loss) and the visibility query pools are the lost device's: they end here. */
static void rb_detach(struct nvg_device *d, void *p)
{
    struct rdev *r = p;
    pthread_mutex_lock(&r->mu);
    for (struct nvg_render_pipeline *q = r->pipes; q; q = q->pnext) {
        pthread_mutex_lock(&q->mu);
        for (unsigned i = 0; i < q->n; i++) d->vk.DestroyPipeline(d->dev, q->v[i].pipe, NULL);
        q->n = 0;
        __atomic_add_fetch(&q->gen, 1, __ATOMIC_RELEASE);
        pthread_mutex_unlock(&q->mu);
    }
    for (size_t i = 0; i < r->ncpools; i++) { r->DestroyCommandPool(d->dev, r->cpools[i].pool, NULL); free(r->cpools[i].cbs); }
    r->ncpools = 0;
    pthread_mutex_unlock(&r->mu);
    pthread_mutex_lock(&d->mu);
    for (struct nvg_cmd *c = d->cmds; c; c = c->cnext) {
        struct rcmd *x = c->ext[NVG_EXT_RENDER];
        if (!x) continue;
        if (x->sp.pool) r->DestroyCommandPool(d->dev, x->sp.pool, NULL);
        free(x->sp.cbs);
        memset(&x->sp, 0, sizeof x->sp);
        for (size_t i = 0; i < x->npools; i++) r->DestroyQueryPool(d->dev, x->vis_pools[i], NULL);
        x->npools = 0;
        x->seg = VK_NULL_HANDLE; x->bound = VK_NULL_HANDLE; x->lay = VK_NULL_HANDLE;
    }
    pthread_mutex_unlock(&d->mu);
}
static int rb_attach(struct nvg_device *d, void *p)
{
    struct rdev *r = p;
    rdev_fns(d, r);
    return r->layout ? 0 : -1;
}

/* the encoder's state, NULL (and the command buffer failed) when no render encoder is open */
static struct rcmd *enc(struct nvg_cmd *c, const char *what)
{
    struct rcmd *x = nvg_cmd_ext(c, NVG_EXT_RENDER, NULL, NULL);
    if (!x || !x->active) { nvg_cmd_fail(c, -1, "%s outside a render encoder", what); return NULL; }
    return x;
}

/* ---- uses of the current segment (one barrier point when it ends) --------------------------------------------------- */
static uint64_t use_key(const struct nvg_hz_use *u)
{
    uint64_t k = u->rid * 0x9e3779b97f4a7c15ull ^ ((uint64_t)u->base_mip << 48 | (uint64_t)u->mip_count << 32 |
                                                   (uint64_t)u->base_layer << 16 | u->layer_count);
    return k ? k : 1;
}
static int use_add(struct rcmd *x, const struct nvg_hz_use *u)
{
    if (!u->rid) return 0;
    if (x->nuses * 2 >= x->caphash) {   /* grow and rehash */
        size_t cap = x->caphash ? x->caphash * 2 : 64;
        struct use_slot *h = calloc(cap, sizeof *h);
        if (!h) return -1;
        for (size_t i = 0; i < x->nuses; i++) {
            uint64_t k = use_key(&x->uses[i]);
            size_t j = k & (cap - 1);
            while (h[j].key) j = (j + 1) & (cap - 1);
            h[j] = (struct use_slot){ k, (uint32_t)i };
        }
        free(x->hash); x->hash = h; x->caphash = cap;
    }
    uint64_t k = use_key(u);
    size_t j = k & (x->caphash - 1);
    for (; x->hash[j].key; j = (j + 1) & (x->caphash - 1)) {
        struct nvg_hz_use *e = &x->uses[x->hash[j].index];
        if (x->hash[j].key == k && e->rid == u->rid && e->base_mip == u->base_mip && e->mip_count == u->mip_count &&
            e->base_layer == u->base_layer && e->layer_count == u->layer_count && e->layout == u->layout) {
            e->stages |= u->stages; e->access |= u->access;
            return 0;
        }
    }
    if (nvg_grow((void **)&x->uses, &x->capuses, x->nuses + 1, sizeof *x->uses)) return -1;
    x->hash[j] = (struct use_slot){ k, (uint32_t)x->nuses };
    x->uses[x->nuses++] = *u;
    return 0;
}
static void uses_reset(struct rcmd *x)
{
    x->nuses = 0;
    if (x->hash) memset(x->hash, 0, x->caphash * sizeof *x->hash);
}
int nvg_render_use(struct nvg_cmd *c, const struct nvg_hz_use *u, size_t n)
{
    struct rcmd *x = enc(c, "useResource");
    if (!x) return -1;
    for (size_t i = 0; i < n; i++)
        if (use_add(x, &u[i])) { nvg_cmd_fail(c, VK_ERROR_OUT_OF_HOST_MEMORY, "render encoder uses"); return -1; }
    return 0;
}

/* ---- render pass -------------------------------------------------------------------------------------------------------- */
/* one attachment of the descriptor: its view, its extent at the level, and its use */
static int att_setup(struct rcmd *x, const struct nvg_render_attachment *a, struct att *o, int kind, uint32_t layers,
                     VkExtent2D *ext, uint32_t *samples, char *why, size_t why_len)
{
    struct nvg_device *d = x->c->d;
    static const char *const kn[3] = { "color", "depth", "stencil" };
    struct nvg_texture *t = a->texture;
    memset(o, 0, sizeof *o);
    /* usage 0 is MTLTextureUsageUnknown: any use (CoreAnimation's drawables and WindowServer's surfaces come so; the
     * textures package made the image with every usage its format allows) */
    if (t->desc.usage && !(t->desc.usage & NVG_TEX_USAGE_RENDER_TARGET)) REFUSE("%s attachment: the texture's usage lacks RenderTarget", kn[kind]);
    if (a->level >= t->mips) REFUSE("%s attachment: level %u of a texture with %u", kn[kind], a->level, t->mips);
    int is3d = t->desc.type == NVG_TEX_3D;
    uint32_t base = is3d ? a->depth_plane : a->slice;
    uint32_t avail = is3d ? ((t->desc.depth >> a->level) ? (t->desc.depth >> a->level) : 1) : t->layers;
    if (base >= avail || layers > avail - base) REFUSE("%s attachment: slice %u + %u layers outside the texture", kn[kind], base, layers);
    if (a->load > NVG_LOAD_CLEAR || a->store > NVG_STORE_CUSTOM_RESOLVE) REFUSE("%s attachment: load or store action out of range", kn[kind]);
    if (a->store == NVG_STORE_CUSTOM_RESOLVE) REFUSE("%s attachment: MTLStoreActionCustomSampleDepthStore: programmable sample positions are not supported", kn[kind]);
    o->tex = t; o->load = a->load; o->store = a->store;
    if (nvg_texture_pin) nvg_texture_pin(x->c, t);   /* before its attachment view is read */
    o->view = nvg_texture_attachment_view(d, t, a->level, base, layers);
    if (!o->view) REFUSE("%s attachment: no view of level %u, slice %u", kn[kind], a->level, base);
    uint32_t w = t->desc.width >> a->level, h = t->desc.height >> a->level;
    w = w ? w : 1; h = h ? h : 1;
    if (!ext->width || w < ext->width) ext->width = w;
    if (!ext->height || h < ext->height) ext->height = h;
    uint32_t s = t->desc.sample_count ? t->desc.sample_count : 1;
    if (*samples && *samples != s) REFUSE("%s attachment: %u samples where another attachment has %u", kn[kind], s, *samples);
    *samples = s;
    struct nvg_render_format f;
    nvg_render_pixel_format(t->desc.pixel_format, &f);
    if (kind == 0) {
        o->clear.color.float32[0] = (float)a->clear[0]; o->clear.color.float32[1] = (float)a->clear[1];
        o->clear.color.float32[2] = (float)a->clear[2]; o->clear.color.float32[3] = (float)a->clear[3];
        if (f.integer) {   /* integer formats clear with integer values (Metal's MTLClearColor holds them as doubles) */
            for (int i = 0; i < 4; i++) o->clear.color.int32[i] = (int32_t)a->clear[i];
            if (strstr(f.name, "Uint")) for (int i = 0; i < 4; i++) o->clear.color.uint32[i] = (uint32_t)a->clear[i];
        }
    } else {
        o->clear.depthStencil.depth = (float)a->clear[0];
        o->clear.depthStencil.stencil = a->clear_stencil;
    }
    uint32_t lc = is3d ? 1 : layers, bl = is3d ? 0 : base;
    o->use = nvg_texture_use(t, a->level, 1, bl, lc, 0, 0, 0);
    o->level = a->level; o->base = bl; o->nlay = lc;
    if (kind == 0) {
        o->use.stages = NVG_STAGE_COLOR_ATTACHMENT_OUT;
        o->use.access = NVG_ACCESS_COLOR_ATTACHMENT_READ | NVG_ACCESS_COLOR_ATTACHMENT_WRITE;
        o->use.layout = NVG_LAYOUT_COLOR_ATTACHMENT;
    } else {
        o->use.stages = NVG_STAGE_EARLY_FRAGMENT_TESTS | NVG_STAGE_LATE_FRAGMENT_TESTS;
        o->use.access = NVG_ACCESS_DEPTH_STENCIL_READ | NVG_ACCESS_DEPTH_STENCIL_WRITE;
        o->use.layout = NVG_LAYOUT_DEPTH_STENCIL;
    }
    /* resolve */
    int resolving = a->store == NVG_STORE_RESOLVE || a->store == NVG_STORE_STORE_AND_RESOLVE;
    if (!resolving && !(a->store == NVG_STORE_UNKNOWN && a->resolve)) return 0;
    struct nvg_texture *rt = a->resolve;
    if (!rt) REFUSE("%s attachment: a resolve store action with no resolve texture", kn[kind]);
    if (s < 2) REFUSE("%s attachment: a resolve store action on a texture with one sample", kn[kind]);
    if (rt->desc.sample_count > 1) REFUSE("%s attachment: the resolve texture has %u samples", kn[kind], rt->desc.sample_count);
    if (rt->desc.pixel_format != t->desc.pixel_format) REFUSE("%s attachment: the resolve texture's format differs", kn[kind]);
    if (a->resolve_level >= rt->mips) REFUSE("%s attachment: resolve level %u of a texture with %u", kn[kind], a->resolve_level, rt->mips);
    int r3d = rt->desc.type == NVG_TEX_3D;
    uint32_t rb = r3d ? a->resolve_depth_plane : a->resolve_slice;
    uint32_t rw = rt->desc.width >> a->resolve_level, rh = rt->desc.height >> a->resolve_level;
    rw = rw ? rw : 1; rh = rh ? rh : 1;
    if (rw < ext->width) ext->width = rw;
    if (rh < ext->height) ext->height = rh;
    if (rt->image == t->image) REFUSE("%s attachment: resolve target aliases the multisample image", kn[kind]);
    o->res = rt;
    if (nvg_texture_pin) nvg_texture_pin(x->c, rt);
    o->res_view = nvg_texture_attachment_view(d, rt, a->resolve_level, rb, layers);
    if (!o->res_view) REFUSE("%s attachment: no view of the resolve texture", kn[kind]);
    if (kind == 0) {
        if (f.integer) REFUSE("color attachment: %s is an integer format, which Metal does not resolve", f.name);
        o->mode = VK_RESOLVE_MODE_AVERAGE_BIT;
    } else if (kind == 1) {
        switch (a->resolve_filter) {
        case NVG_DEPTH_RESOLVE_SAMPLE0: o->mode = VK_RESOLVE_MODE_SAMPLE_ZERO_BIT; break;
        case NVG_DEPTH_RESOLVE_MIN: o->mode = VK_RESOLVE_MODE_MIN_BIT; break;
        case NVG_DEPTH_RESOLVE_MAX: o->mode = VK_RESOLVE_MODE_MAX_BIT; break;
        default: REFUSE("unknown depth resolve filter %u", a->resolve_filter);
        }
        if (!(x->r->resolve.supportedDepthResolveModes & o->mode))
            REFUSE("depth resolve filter %u is not supported by the Vulkan ICD", a->resolve_filter);
    } else {
        if (a->resolve_filter != NVG_STENCIL_RESOLVE_SAMPLE0) REFUSE("stencil resolve filter %u: only Sample0", a->resolve_filter);
        o->mode = VK_RESOLVE_MODE_SAMPLE_ZERO_BIT;
        if (!(x->r->resolve.supportedStencilResolveModes & o->mode))
            REFUSE("stencil sample-zero resolve is not supported by the Vulkan ICD");
    }
    /* resolves run in the color attachment output stage, for depth and stencil too */
    o->res_use = nvg_texture_use(rt, a->resolve_level, 1, r3d ? 0 : rb, r3d ? 1 : layers,
                                 NVG_STAGE_COLOR_ATTACHMENT_OUT, NVG_ACCESS_COLOR_ATTACHMENT_WRITE,
                                 kind ? NVG_LAYOUT_DEPTH_STENCIL : NVG_LAYOUT_COLOR_ATTACHMENT);
    if (kind) {
        o->res_use.stages |= NVG_STAGE_LATE_FRAGMENT_TESTS | NVG_STAGE_EARLY_FRAGMENT_TESTS;
        o->res_use.access |= NVG_ACCESS_DEPTH_STENCIL_WRITE | NVG_ACCESS_DEPTH_STENCIL_READ;
        o->use.stages |= NVG_STAGE_COLOR_ATTACHMENT_OUT;
        o->use.access |= NVG_ACCESS_COLOR_ATTACHMENT_READ;
    }
    return 0;
}

static void state_defaults(struct rcmd *x)
{
    x->pipe = NULL; x->pipe_checked = 0; x->fetch_valid = 0; x->floop_valid = 0;
    nvg_depth_stencil_default(&x->ds);
    x->viewport[0] = (VkViewport){ 0, 0, (float)x->extent.width, (float)x->extent.height, 0, 1 };
    x->scissor[0] = (VkRect2D){ { 0, 0 }, x->extent }; x->vp_empty = 0; x->nvp = 1; x->nsc = 1;
    x->cull = NVG_CULL_NONE; x->winding = NVG_WINDING_CLOCKWISE; x->fill = NVG_FILL_FILL; x->clip = NVG_DEPTH_CLIP; x->restart_off = 0;
    x->bias = x->slope = x->bias_clamp = 0; x->ref_front = x->ref_back = 0;
    memset(x->blend, 0, sizeof x->blend);
    memset(x->s, 0, sizeof x->s); memset(x->otg, 0, sizeof x->otg);
    for (int s = 0; s < NSTAGES; s++) x->s[s].table_dirty = x->s[s].uses_dirty = 1;
}

/* an optimal-tiled 2D image of the given size and format that no other attachment of this pass has */
static struct nvg_texture *standin_make(struct rcmd *x, uint32_t pixel_format, uint32_t width, uint32_t height)
{
    for (size_t i = 0; i < x->nstandins; i++) {
        struct standin *s = &x->standins[i];
        if (s->pass != x->pass && s->t->desc.width == width && s->t->desc.height == height &&
            s->t->desc.pixel_format == pixel_format) { s->pass = x->pass; return s->t; }
    }
    if (nvg_grow((void **)&x->standins, &x->capstandins, x->nstandins + 1, sizeof *x->standins)) return NULL;
    struct nvg_texture *k = NULL;
    pthread_mutex_lock(&x->r->mu);
    for (uint32_t i = 0; i < x->r->nspare; i++) {
        struct nvg_texture *t = x->r->spare[i];
        if (t->desc.width == width && t->desc.height == height && t->desc.pixel_format == pixel_format) {
            k = t;
            memmove(&x->r->spare[i], &x->r->spare[i + 1], (x->r->nspare - i - 1) * sizeof *x->r->spare);
            x->r->nspare--;
            break;
        }
    }
    pthread_mutex_unlock(&x->r->mu);
    if (k) { x->standins[x->nstandins++] = (struct standin){ k, x->pass }; return k; }
    struct nvg_texture_desc td = { NVG_TEX_2D, pixel_format, width, height, 1, 1, 1, 1,
                                   NVG_TEX_USAGE_RENDER_TARGET | NVG_TEX_USAGE_READ, NVG_STORAGE_PRIVATE, 0 };
    struct nvg_texture *n = NULL;
    char why[160];
    if (nvg_texture_create(x->c->d, &td, &n, why, sizeof why)) {
        snprintf(x->standin_why, sizeof x->standin_why, "%s", why);
        return NULL;
    }
    x->standins[x->nstandins++] = (struct standin){ n, x->pass };
    return n;
}
static struct nvg_texture *standin_get(struct rcmd *x, const struct nvg_texture *t)
{
    return standin_make(x, t->desc.pixel_format, t->desc.width, t->desc.height);
}

/* Depth and stencil in different textures (Depth32Float + Stencil8, which Metal allows): Vulkan renders both from one image,
 * so the pass draws to a Depth32Float_Stencil8 stand-in of the attachments' size; each aspect is copied in when its
 * attachment loads and back when it stores, so both textures end as Metal leaves them. */
static uint32_t lvl_dim(uint32_t base, uint32_t mip) { uint32_t v = mip < 32 ? base >> mip : 0; return v ? v : 1; }
static int split_ds_begin(struct rcmd *x, const struct nvg_render_pass_desc *p, char *why, size_t why_len)
{
    struct nvg_texture *dt = p->depth.texture, *st = p->stencil.texture;
    if (!nvg_texture_create || !nvg_blit_copy_aspect)
        REFUSE("depth and stencil attachments are different textures: the textures package is not linked");
    if (dt->desc.pixel_format != 252 || st->desc.pixel_format != 253)
        REFUSE("depth and stencil attachments are different textures (%u and %u): only Depth32Float with Stencil8 is drawn through one stand-in",
               dt->desc.pixel_format, st->desc.pixel_format);
    if (dt->desc.sample_count > 1 || st->desc.sample_count > 1 || p->depth.resolve || p->stencil.resolve)
        REFUSE("depth and stencil attachments are different multisampled or resolved textures: not drawn through a stand-in yet");
    if ((p->layers ? p->layers : 1) > 1 || dt->desc.type == NVG_TEX_3D || st->desc.type == NVG_TEX_3D)
        REFUSE("depth and stencil attachments are different textures in a layered pass: not drawn through a stand-in yet");
    const uint32_t w = lvl_dim(dt->desc.width, p->depth.level), h = lvl_dim(dt->desc.height, p->depth.level);
    if (w != lvl_dim(st->desc.width, p->stencil.level) || h != lvl_dim(st->desc.height, p->stencil.level))
        REFUSE("depth and stencil attachments of different sizes");
    struct nvg_texture *s = standin_make(x, 260, w, h);
    if (!s) REFUSE("depth and stencil attachments are different textures: no Depth32Float_Stencil8 stand-in");
    VkImageView v = nvg_texture_attachment_view(x->c->d, s, 0, 0, 1);
    if (!v) REFUSE("depth and stencil attachments are different textures: no view of the stand-in");
    x->via = NULL;
    if (p->depth.load == NVG_LOAD_LOAD || p->stencil.load == NVG_LOAD_LOAD || p->depth.store == NVG_STORE_STORE ||
        p->stencil.store == NVG_STORE_STORE || p->depth.store == NVG_STORE_UNKNOWN || p->stencil.store == NVG_STORE_UNKNOWN) {
        if (nvg_grow((void **)&x->vias, &x->capvias, x->nvias + 1, sizeof *x->vias) ||
            nvg_buffer_create(x->c->d, (uint64_t)w * h * 4, NVG_STORAGE_PRIVATE, &x->via))
            REFUSE("depth and stencil attachments are different textures: no memory for the copies");
        x->vias[x->nvias++] = x->via;
    }
    struct nvg_hz_use u = nvg_texture_use(s, 0, 1, 0, 1, x->depth.use.stages | x->stencil.use.stages,
                                          x->depth.use.access | x->stencil.use.access, x->depth.use.layout);
    x->depth.split = dt; x->depth.split_level = p->depth.level; x->depth.split_slice = p->depth.slice;
    x->stencil.split = st; x->stencil.split_level = p->stencil.level; x->stencil.split_slice = p->stencil.slice;
    x->depth.tex = x->stencil.tex = s; x->depth.view = x->stencil.view = v; x->depth.use = x->stencil.use = u;
    x->depth.level = x->stencil.level = 0; x->depth.base = x->stencil.base = 0;
    x->ds_combined = 1;
    x->depth_vk = x->stencil_vk = s->format;
    return 0;
}

static int standin_swap(struct rcmd *x, struct nvg_texture **tex, VkImageView *view, struct nvg_hz_use *use,
                        struct nvg_texture **linear)
{
    x->standin_why[0] = 0;
    struct nvg_texture *s = standin_get(x, *tex);
    if (!s) return -1;
    VkImageView v = nvg_texture_attachment_view(x->c->d, s, 0, 0, 1);
    if (!v) { snprintf(x->standin_why, sizeof x->standin_why, "no attachment view of the stand-in"); return -1; }
    struct nvg_hz_use u = nvg_texture_use(s, 0, 1, 0, 1, use->stages, use->access, use->layout);
    *linear = *tex; *tex = s; *view = v; *use = u;
    return 0;
}

/* NVIDIA's 3D engine faults (Xid 69, and the command buffer never completes) drawing to a pitch-linear colour target beside
 * a depth/stencil or a block-linear colour target, and a resolve into a linear image lands in block-linear order (K1 12-dic,
 * ControlCenter drawing into its IOSurface). Such attachments are drawn to an optimal stand-in, copied in if the pass loads
 * and back at the end if it stores. */
static int standins_begin(struct rcmd *x, char *why, size_t why_len)
{
    if (!nvg_texture_is_linear || !nvg_texture_create || !nvg_blit_copy_texture) return 0;
    int beside = x->depth.tex != NULL || x->stencil.tex != NULL;
    for (uint32_t i = 0; i < x->ncolor; i++)
        if (x->color[i].tex && !nvg_texture_is_linear(x->color[i].tex)) beside = 1;
    x->pass++;
    for (uint32_t i = 0; i < x->ncolor; i++) {
        struct att *a = &x->color[i];
        if (!a->tex) continue;
        if (beside && nvg_texture_is_linear(a->tex) && standin_swap(x, &a->tex, &a->view, &a->use, &a->linear))
            REFUSE("color attachment %u: no optimal stand-in for the linear texture (%ux%u, pixel format %u): %s", i,
                   a->tex->desc.width, a->tex->desc.height, a->tex->desc.pixel_format, x->standin_why);
        if (a->res && nvg_texture_is_linear(a->res) && standin_swap(x, &a->res, &a->res_view, &a->res_use, &a->res_linear))
            REFUSE("color attachment %u: no optimal stand-in for the linear resolve texture: %s", i, x->standin_why);
    }
    return 0;
}

int nvg_render_begin(struct nvg_cmd *c, const struct nvg_render_pass_desc *p, char *why, size_t why_len)
{
    nvg_say(why, why_len, "ok");
    struct rcmd *x = rcmd(c);
    if (!x) REFUSE("render encoder: the graphics layout could not be made, or no memory");
    if (x->active || c->in_compute) REFUSE("an encoder is already open on this command buffer");
    if (p->visibility_buffer && (!p->visibility_buffer->buffer || p->visibility_buffer->length < 8 ||
        !x->r->CreateQueryPool || !x->r->DestroyQueryPool || !x->r->CmdResetQueryPool ||
        !x->r->CmdBeginQuery || !x->r->CmdEndQuery || !x->r->CmdCopyQueryPoolResults))
        REFUSE("visibilityResultBuffer: invalid buffer or missing Vulkan query entry points");
    uint32_t layers = p->layers ? p->layers : 1;
    VkExtent2D ext = { 0, 0 };
    uint32_t samples = 0;
    memset(x->color, 0, sizeof x->color); memset(&x->depth, 0, sizeof x->depth); memset(&x->stencil, 0, sizeof x->stencil);
    memset(x->pass_fmt, 0, sizeof x->pass_fmt);
    x->ncolor = 0; x->ds_combined = 0;
    x->pass_depth_fmt = x->pass_stencil_fmt = 0;
    x->depth_vk = x->stencil_vk = VK_FORMAT_UNDEFINED;
    for (uint32_t i = 0; i < 8; i++) {
        x->color_vk[i] = VK_FORMAT_UNDEFINED;
        if (!p->color[i].texture) continue;
        struct nvg_render_format f;
        if (nvg_render_pixel_format(p->color[i].texture->desc.pixel_format, &f) || f.depth || f.stencil)
            REFUSE("color attachment %u: the texture's format is not a color format", i);
        if (att_setup(x, &p->color[i], &x->color[i], 0, layers, &ext, &samples, why, why_len)) return -1;
        x->color_vk[i] = p->color[i].texture->format;
        x->pass_fmt[i] = p->color[i].texture->desc.pixel_format;
        x->ncolor = i + 1;
    }
    struct nvg_texture *dt = p->depth.texture, *st = p->stencil.texture;
    if (dt) {
        struct nvg_render_format f;
        if (nvg_render_pixel_format(dt->desc.pixel_format, &f) || !f.depth) REFUSE("depth attachment: the texture has no depth");
        if (att_setup(x, &p->depth, &x->depth, 1, layers, &ext, &samples, why, why_len)) return -1;
        x->depth_vk = dt->format; x->pass_depth_fmt = dt->desc.pixel_format;
    }
    if (st) {
        struct nvg_render_format f;
        if (nvg_render_pixel_format(st->desc.pixel_format, &f) || !f.stencil) REFUSE("stencil attachment: the texture has no stencil");
        if (dt && dt != st) {   /* two textures: one stand-in (split_ds_begin) */
            if (att_setup(x, &p->stencil, &x->stencil, 2, layers, &ext, &samples, why, why_len)) return -1;
        } else if (dt) {   /* one image: the stencil's load, store and clear join the depth's view */
            if (p->stencil.level != p->depth.level || p->stencil.slice != p->depth.slice) REFUSE("depth and stencil attachments name different levels or slices");
            struct att tmp;
            if (att_setup(x, &p->stencil, &tmp, 2, layers, &ext, &samples, why, why_len)) return -1;
            x->stencil = tmp; x->stencil.view = x->depth.view; x->ds_combined = 1;
        } else if (att_setup(x, &p->stencil, &x->stencil, 2, layers, &ext, &samples, why, why_len)) return -1;
        x->stencil_vk = st->format; x->pass_stencil_fmt = st->desc.pixel_format;
        if (dt && dt != st && split_ds_begin(x, p, why, why_len)) return -1;
    }
    if (!x->ncolor && !dt && !st) {
        if (!p->width || !p->height) REFUSE("a render pass without attachments needs renderTargetWidth and renderTargetHeight");
        samples = p->default_samples ? p->default_samples : 1;
        if (!samples_ok(samples, c->d->caps.props.limits.framebufferNoAttachmentsSampleCounts)) REFUSE("defaultRasterSampleCount %u", samples);
    }
    if (p->width && (!ext.width || p->width < ext.width)) ext.width = p->width;
    if (p->height && (!ext.height || p->height < ext.height)) ext.height = p->height;
    const VkPhysicalDeviceLimits *lim = &c->d->caps.props.limits;
    if (ext.width > lim->maxFramebufferWidth || ext.height > lim->maxFramebufferHeight || layers > lim->maxFramebufferLayers)
        REFUSE("render target %ux%u x %u layers past the device's limits", ext.width, ext.height, layers);
    x->extent = ext; x->layers = layers; x->samples = samples;
    x->nsloc = 0; x->view_mask = 0; x->seg_view_mask = 0;
    if (p->nsample_positions) {
        if (!(c->d->caps.sample_locations & samples) || !x->r->CmdSetSampleLocationsEXT)
            REFUSE("programmable sample positions at %u samples: the device's sampleLocationSampleCounts (0x%x) lack it", samples, c->d->caps.sample_locations);
        if (p->nsample_positions != samples) REFUSE("%u sample positions for a %u-sample pass", p->nsample_positions, samples);
        for (uint32_t i = 0; i < samples; i++)
            if (!(p->sample_positions[i][0] >= 0 && p->sample_positions[i][0] <= 0.9375f && p->sample_positions[i][1] >= 0 && p->sample_positions[i][1] <= 0.9375f))
                REFUSE("sample position %u (%g, %g) is outside [0, 15/16]", i, p->sample_positions[i][0], p->sample_positions[i][1]);
        x->nsloc = samples; memcpy(x->sloc, p->sample_positions, sizeof x->sloc);
    }
    if (standins_begin(x, why, why_len)) return -1;
    x->vis_buffer = p->visibility_buffer;
    x->vis_pass = x->vis_segment = x->nvis; x->vis_active = x->vis_resume = 0;
    x->active = 1; x->segment = 0; x->seg = VK_NULL_HANDLE;
    uses_reset(x);
    state_defaults(x);
    for (uint32_t i = 0; i < x->ncolor; i++) {
        const struct att *a = &x->color[i];
        if (!a->linear || a->load != NVG_LOAD_LOAD) continue;
        const uint32_t origin[3] = { 0, 0, 0 }, size[3] = { a->linear->desc.width, a->linear->desc.height, 1 };
        nvg_blit_copy_texture(c, a->linear, 0, 0, origin, size, a->tex, 0, 0, origin);
    }
    for (int k = 0; k < 2; k++) {   /* depth and stencil in two textures: what each loads goes into the stand-in */
        const struct att *a = k ? &x->stencil : &x->depth;
        if (a->split && a->load == NVG_LOAD_LOAD)
            nvg_blit_copy_aspect(c, a->split, a->split_slice, a->split_level, a->tex, 0, 0, k, x->extent.width, x->extent.height, x->via);
    }
    return 0;
}

void nvg_render_set_store_action(struct nvg_cmd *c, uint32_t i, uint32_t store)
{
    struct rcmd *x = enc(c, "setStoreAction");
    if (!x) return;
    struct att *a = i < 8 ? &x->color[i] : i == NVG_RENDER_ATTACHMENT_DEPTH ? &x->depth : i == NVG_RENDER_ATTACHMENT_STENCIL ? &x->stencil : NULL;
    if (!a || !a->tex) { nvg_cmd_fail(c, -1, "setStoreAction on attachment %u, which the pass does not have", i); return; }
    if (a->store != NVG_STORE_UNKNOWN) { nvg_cmd_fail(c, -1, "setStoreAction on attachment %u, whose store action is not Unknown", i); return; }
    if (store == NVG_STORE_RESOLVE || store == NVG_STORE_STORE_AND_RESOLVE) {
        if (!a->res) { nvg_cmd_fail(c, -1, "setStoreAction resolve on attachment %u, which has no resolve texture", i); return; }
    } else if (store != NVG_STORE_DONT_CARE && store != NVG_STORE_STORE) { nvg_cmd_fail(c, -1, "setStoreAction %u", store); return; }
    a->store = store;
}

/* begins the segment's secondary command buffer */
static void visibility_begin(struct rcmd *x, uint64_t offset, uint32_t flags);
static VkCommandBuffer segment(struct rcmd *x)
{
    if (x->seg) return x->seg;
    struct nvg_cmd *c = x->c;
    struct nvg_device *d = c->d;
    struct rdev *r = x->r;
    VkResult res;
    if (!x->sp.pool) {
        pthread_mutex_lock(&r->mu);
        if (r->ncpools) x->sp = r->cpools[--r->ncpools];
        pthread_mutex_unlock(&r->mu);
        if (!x->sp.pool) {
            VkCommandPoolCreateInfo pi = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, NULL, VK_COMMAND_POOL_CREATE_TRANSIENT_BIT, r->family };
            if ((res = r->CreateCommandPool(d->dev, &pi, NULL, &x->sp.pool))) { x->sp.pool = VK_NULL_HANDLE; nvg_cmd_fail(c, res, "command pool for render: %d", res); return VK_NULL_HANDLE; }
        }
    }
    if (x->sp.used == x->sp.ncbs) {
        VkCommandBufferAllocateInfo ai = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, NULL, x->sp.pool, VK_COMMAND_BUFFER_LEVEL_SECONDARY, 1 };
        VkCommandBuffer made;
        if (nvg_grow((void **)&x->sp.cbs, &x->sp.capcbs, x->sp.ncbs + 1, sizeof *x->sp.cbs)) { nvg_cmd_fail(c, -1, "no memory for a secondary command buffer"); return VK_NULL_HANDLE; }
        if ((res = r->AllocateCommandBuffers(d->dev, &ai, &made))) { nvg_cmd_fail(c, res, "secondary command buffer: %d", res); return VK_NULL_HANDLE; }
        x->sp.cbs[x->sp.ncbs++] = made;
    }
    VkCommandBuffer cb = x->sp.cbs[x->sp.used++];
    VkCommandBufferInheritanceRenderingInfo ir = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_INHERITANCE_RENDERING_INFO, NULL, 0, x->view_mask, x->ncolor,
        x->color_vk, x->ds_combined || x->depth.tex ? x->depth_vk : VK_FORMAT_UNDEFINED, x->stencil_vk, (VkSampleCountFlagBits)x->samples };
    VkCommandBufferInheritanceInfo ii = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_INHERITANCE_INFO, &ir, VK_NULL_HANDLE, 0, VK_NULL_HANDLE, VK_FALSE, 0, 0 };
    VkCommandBufferBeginInfo bi = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, NULL,
                                    VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT | VK_COMMAND_BUFFER_USAGE_RENDER_PASS_CONTINUE_BIT, &ii };
    if ((res = r->BeginCommandBuffer(cb, &bi))) { nvg_cmd_fail(c, res, "secondary command buffer begin: %d", res); return VK_NULL_HANDLE; }
    x->seg = cb; x->seg_view_mask = x->view_mask;
    if (x->vis_resume) { x->vis_resume = 0; visibility_begin(x, x->vis_cur, x->vis_flags); }
    /* nothing carries over from another command buffer: every binding and dynamic state is recorded again */
    x->bound = VK_NULL_HANDLE; x->lay = VK_NULL_HANDLE;
    x->dyn_dirty = DYN_ALL; x->fc_rec = UINT32_MAX;   /* fill and clip too (caps.dyn_fill_clamp) */
    nvg_draw_cache_reset(&x->dc);
    for (int s = 0; s < NSTAGES; s++) x->s[s].bind_dirty = 1;
    x->st.segments++;
    return cb;
}

/* Queries execute in the segment's secondary command buffer; resets and result
 * copies are recorded on the primary outside dynamic rendering. Each slot is
 * allocated once per command buffer and held until completion. */
static void visibility_end(struct rcmd *x)
{
    if (!x->vis_active) return;
    const struct vis_query *q = &x->vis[x->nvis - 1];
    x->r->CmdEndQuery(x->seg, q->pool, q->index);
    x->vis_active = 0;
}

static void visibility_begin(struct rcmd *x, uint64_t offset, uint32_t flags)
{
    struct nvg_cmd *c = x->c;
    VkCommandBuffer cb = segment(x);
    if (!cb || c->error) return;
    if (nvg_grow((void **)&x->vis, &x->capvis, x->nvis + 1, sizeof *x->vis)) {
        nvg_cmd_fail(c, VK_ERROR_OUT_OF_HOST_MEMORY, "visibility records"); return;
    }
    const uint32_t index = (uint32_t)(x->nvis % VIS_QUERIES_PER_POOL);
    if (!index) {
        if (nvg_grow((void **)&x->vis_pools, &x->cappools, x->npools + 1, sizeof *x->vis_pools)) {
            nvg_cmd_fail(c, VK_ERROR_OUT_OF_HOST_MEMORY, "visibility pool list"); return;
        }
        VkQueryPoolCreateInfo ci = { .sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO,
                                     .queryType = VK_QUERY_TYPE_OCCLUSION, .queryCount = VIS_QUERIES_PER_POOL };
        VkQueryPool pool = VK_NULL_HANDLE;
        VkResult r = x->r->CreateQueryPool(c->d->dev, &ci, NULL, &pool);
        if (r) { nvg_cmd_fail(c, r, "visibility query pool: %d", r); return; }
        x->vis_pools[x->npools++] = pool;
    }
    VkQueryPool pool = x->vis_pools[x->npools - 1];
    x->vis[x->nvis++] = (struct vis_query){ pool, index, offset };
    x->r->CmdBeginQuery(cb, pool, index, flags);
    x->vis_active = 1; x->vis_cur = offset; x->vis_flags = flags;
}

/* Metal's two modes on one Vulkan occlusion query: Counting needs the exact sample count (occlusionQueryPrecise);
 * Boolean only needs "zero or not", which a precise count also answers, and a non-precise query answers when the
 * device has no precise one. An offset used again in the same pass (or a query that a fence or barrier split into two
 * segments) accumulates, as in Metal: each use is its own query and the pass end adds them (visibility_copy). */
void nvg_render_set_visibility(struct nvg_cmd *c, uint32_t mode, uint64_t offset)
{
    struct rcmd *x = enc(c, "setVisibilityResultMode");
    if (!x || c->error) return;
    if (mode == 0) { visibility_end(x); x->vis_resume = 0; return; }
    if (mode > 2) { nvg_cmd_fail(c, -1, "unknown MTLVisibilityResultMode %u", mode); return; }
    const int precise = c->d->caps.occlusion_query_precise != 0;
    if (mode == 2 && !precise) {
        nvg_cmd_fail(c, -1, "MTLVisibilityResultModeCounting needs occlusionQueryPrecise, which the device does not have");
        return;
    }
    if (!x->vis_buffer || (offset & 7) || offset > x->vis_buffer->length ||
        x->vis_buffer->length - offset < 8) {
        nvg_cmd_fail(c, -1, "visibility offset must name an aligned uint64 in the result buffer"); return;
    }
    const uint32_t flags = precise ? VK_QUERY_CONTROL_PRECISE_BIT : 0;
    if (x->vis_active && x->vis_cur == offset && x->vis_flags == flags) return;
    visibility_end(x);
    x->vis_resume = 0;
    visibility_begin(x, offset, flags);
}

/* Private result buffer: the queries go to a GPU-only scratch buffer and nvg_vis_sum (the kernel the frontal registers,
 * AIR through the same compiler as any Metal kernel) writes each group's sum after the encoder ends. desc: the group
 * count, then per group the result's uint64 index, its first scratch slot and its query count. */
struct vis_gpu { struct nvg_device *d; struct nvg_buffer *scratch, *desc; const struct nvg_buffer *vis_dst; uint32_t n; };
static void vis_gpu_free(struct vis_gpu *g)
{
    if (!g) return;
    nvg_buffer_destroy(g->d, g->scratch); nvg_buffer_destroy(g->d, g->desc);
    free(g);
}
static void vis_gpu_done(void *ctx, struct nvg_cb *cb) { (void)cb; vis_gpu_free(ctx); }

struct vis_sum { struct nvg_device *d; struct nvg_buffer *scratch; uint8_t *dst; uint64_t dst_len; size_t n;
                 struct { uint64_t off; uint32_t first, count; } g[]; };
static void vis_sum_done(void *ctx, struct nvg_cb *cb)
{
    struct vis_sum *s = ctx;
    if (nvg_cb_status(cb) == NVG_CB_COMPLETED)
        for (size_t i = 0; i < s->n; i++) {
            uint64_t sum = 0, v;
            for (uint32_t k = 0; k < s->g[i].count; k++) {
                memcpy(&v, (const uint8_t *)s->scratch->contents + 8 * ((size_t)s->g[i].first + k), 8);
                sum += v;
            }
            if (s->g[i].off + 8 <= s->dst_len) memcpy(s->dst + s->g[i].off, &sum, 8);
        }
    nvg_buffer_destroy(s->d, s->scratch);
    free(s);
}

/* The pass's results go to the visibility buffer once its last segment ended (on the primary, outside rendering). An
 * offset with one query gets it copied in place; an offset with several gets each copied to a staging buffer and their
 * sum written by the CPU when the command buffer completes, before the app's completion handlers and before
 * waitUntilCompleted returns, when the device has no nvg_vis_sum kernel. With it (the frontal registers it), every
 * buffer gets the sums from that kernel dispatched after the encoder ends (struct vis_gpu), so a blit or a pass later
 * in the same command buffer reads them, as in Metal; a Private buffer without it is refused with the reason. */
static void visibility_copy(struct rcmd *x, VkCommandBuffer pcb)
{
    struct nvg_cmd *c = x->c;
    struct rdev *r = x->r;
    const size_t first = x->vis_pass, n = x->nvis - first;
    if (!n || c->error) return;
    size_t ngroups = 0, nextra = 0;
    for (size_t i = first; i < x->nvis; i++) {
        size_t seen = 0, before = 0;
        for (size_t j = first; j < x->nvis; j++)
            if (x->vis[j].offset == x->vis[i].offset) { seen++; if (j < i) before++; }
        if (seen > 1) { nextra++; if (!before) ngroups++; }
    }
    struct vis_sum *sum = NULL;
    struct vis_gpu *gpu = NULL;
    if (ngroups) {
        if (!x->vis_buffer->contents && !c->d->vis_sum_kernel) {
            nvg_cmd_fail(c, -1, "visibility: an offset used more than once in a pass accumulates; with a Private result "
                                "buffer that sum needs the nvg_vis_sum kernel, which this device has not (use Shared or Managed)");
            return;
        }
        sum = calloc(1, sizeof *sum + ngroups * sizeof sum->g[0]);
        if (!sum) { nvg_cmd_fail(c, VK_ERROR_OUT_OF_HOST_MEMORY, "visibility accumulation"); return; }
        /* the kernel whenever the device has it: Metal's sums are in the buffer when the pass ends, so a blit or a draw
         * later in the same command buffer reads them; the CPU sum at completion is only the fallback without it */
        if (c->d->vis_sum_kernel) {
            if (!(gpu = calloc(1, sizeof *gpu))) { free(sum); nvg_cmd_fail(c, VK_ERROR_OUT_OF_HOST_MEMORY, "visibility accumulation"); return; }
            gpu->d = c->d; gpu->vis_dst = x->vis_buffer;
            if (nvg_buffer_create(c->d, nextra * 8, NVG_STORAGE_PRIVATE, &gpu->scratch) ||
                nvg_buffer_create_staging(c->d, 4 + 12 * (uint64_t)ngroups, &gpu->desc)) {
                vis_gpu_free(gpu); free(sum); nvg_cmd_fail(c, VK_ERROR_OUT_OF_HOST_MEMORY, "visibility accumulation scratch"); return;
            }
            sum->scratch = gpu->scratch;
        } else if (nvg_buffer_create_staging(c->d, nextra * 8, &sum->scratch)) {
            free(sum); nvg_cmd_fail(c, VK_ERROR_OUT_OF_HOST_MEMORY, "visibility accumulation staging"); return;
        }
        sum->d = c->d; sum->dst = x->vis_buffer->contents; sum->dst_len = x->vis_buffer->length;
    }
    struct nvg_hz_use u[2] = { { x->vis_buffer->rid, 0, 0, 0, 0, NVG_STAGE_TRANSFER, NVG_ACCESS_TRANSFER_WRITE, 0 },
                               { sum ? sum->scratch->rid : 0, 0, 0, 0, 0, NVG_STAGE_TRANSFER, NVG_ACCESS_TRANSFER_WRITE, 0 } };
    if (nvg_cmd_point(c, u, sum ? 2 : 1)) {
        if (gpu) vis_gpu_free(gpu); else if (sum) nvg_buffer_destroy(c->d, sum->scratch);
        free(sum); return;
    }
    if (sum) {   /* the staging buffer may be a recycled one whose last reads the tracker no longer knows (new rid) */
        VkMemoryBarrier2 wb = { VK_STRUCTURE_TYPE_MEMORY_BARRIER_2, NULL, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT,
                                VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT };
        VkDependencyInfo wd = { VK_STRUCTURE_TYPE_DEPENDENCY_INFO, NULL, 0, 1, &wb, 0, NULL, 0, NULL };
        r->CmdPipelineBarrier2(pcb, &wd);
    }
    for (size_t i = first; i < x->nvis; i++) {
        const struct vis_query *q = &x->vis[i];
        size_t seen = 0, head = i;
        for (size_t j = first; j < x->nvis; j++)
            if (x->vis[j].offset == q->offset) { if (!seen) head = j; seen++; }
        if (seen == 1) {
            r->CmdCopyQueryPoolResults(pcb, q->pool, q->index, 1, x->vis_buffer->buffer, q->offset, 8,
                                       VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT);
            continue;
        }
        if (head == i) sum->g[sum->n++].off = q->offset;   /* first use of an accumulated offset: its group */
    }
    /* each group's queries into its own contiguous run of staging slots */
    uint32_t slot = 0;
    for (size_t g = 0; sum && g < sum->n; g++) {
        sum->g[g].first = slot;
        for (size_t i = first; i < x->nvis; i++) {
            const struct vis_query *q = &x->vis[i];
            if (q->offset != sum->g[g].off) continue;
            r->CmdCopyQueryPoolResults(pcb, q->pool, q->index, 1, sum->scratch->buffer, 8ull * slot, 8,
                                       VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT);
            slot++; sum->g[g].count++;
        }
    }
    if (gpu) {   /* the kernel reads the scratch slots after the encoder ends; the tracker orders the copies before it */
        uint32_t *w = gpu->desc->contents;
        w[0] = gpu->n = (uint32_t)sum->n;
        for (size_t g = 0; g < sum->n; g++) {
            w[1 + 3 * g] = (uint32_t)(sum->g[g].off / 8); w[2 + 3 * g] = sum->g[g].first; w[3 + 3 * g] = sum->g[g].count;
        }
        free(sum);
        vis_gpu_free(x->vis_gpu);
        x->vis_gpu = gpu;
        return;
    }
    if (sum) {
        VkMemoryBarrier2 mb = { VK_STRUCTURE_TYPE_MEMORY_BARRIER_2, NULL, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                                VK_PIPELINE_STAGE_2_HOST_BIT, VK_ACCESS_2_HOST_READ_BIT };
        VkDependencyInfo di = { VK_STRUCTURE_TYPE_DEPENDENCY_INFO, NULL, 0, 1, &mb, 0, NULL, 0, NULL };
        r->CmdPipelineBarrier2(pcb, &di);
        if (nvg_cb_on_completed(c->cb, vis_sum_done, sum)) {
            nvg_buffer_destroy(c->d, sum->scratch); free(sum);
            nvg_cmd_fail(c, VK_ERROR_OUT_OF_HOST_MEMORY, "visibility accumulation handler");
        }
    }
}

/* after the encoder: one thread per accumulated offset, in a compute encoder of NVGMetal's own */
static void visibility_gpu_sum(struct nvg_cmd *c, struct vis_gpu *g)
{
    if (c->error || nvg_compute_begin(c)) { vis_gpu_free(g); if (!c->error) nvg_cmd_fail(c, -1, "visibility sum: an encoder is open"); return; }
    nvg_compute_set_kernel(c, c->d->vis_sum_kernel);
    nvg_compute_set_buffer(c, 0, g->scratch, 0);
    nvg_compute_set_buffer(c, 1, g->vis_dst, 0);
    nvg_compute_set_buffer(c, 2, g->desc, 0);
    const uint32_t threads[3] = { g->n, 1, 1 }, tg[3] = { 32, 1, 1 };
    int r = nvg_compute_dispatch_threads(c, threads, tg);
    nvg_compute_end(c);
    if (r || c->error || nvg_cb_on_completed(c->cb, vis_gpu_done, g)) {
        vis_gpu_free(g);   /* deferred destroy: the GPU may still read them */
        if (!c->error) nvg_cmd_fail(c, VK_ERROR_OUT_OF_HOST_MEMORY, "visibility sum");
    }
}

static int resolves(const struct att *a)
{
    return a->res && (a->store == NVG_STORE_RESOLVE || a->store == NVG_STORE_STORE_AND_RESOLVE);
}

/* Combined depth/stencil resolve must honor the driver's independence rules. */
static int resolve_pair_valid(struct rcmd *x)
{
    if (!x->ds_combined) return 1;
    const int dep = resolves(&x->depth), sten = resolves(&x->stencil);
    if (!dep && !sten) return 1;
    if (dep != sten) return x->r->resolve.independentResolveNone != 0;
    if (x->depth.res_view != x->stencil.res_view) return 0;
    return x->depth.mode == x->stencil.mode || x->r->resolve.independentResolve;
}

static void fill_att(const struct att *a, VkRenderingAttachmentInfo *o, int first, int last, VkImageLayout layout, VkImageLayout res_layout)
{
    *o = (VkRenderingAttachmentInfo){ .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO };
    if (!a->tex) return;
    o->imageView = a->view;
    o->imageLayout = layout;
    /* Metal's DontCare/DontCare: on the tile GPUs nothing is loaded or written back, so memory keeps what earlier passes
     * left, and apps read it later (No Man's Sky: the second G-buffer pass has its RG16Float target DontCare/DontCare, then
     * a pass samples it; NVIDIA's DONT_CARE leaves NaN and 65504 there). The pass loads it and the store touches nothing:
     * STORE_OP_NONE keeps what the pass does not write. */
    const int untouched = a->load == NVG_LOAD_DONT_CARE && a->store == NVG_STORE_DONT_CARE && !a->res;
    o->loadOp = !first ? VK_ATTACHMENT_LOAD_OP_LOAD : a->load == NVG_LOAD_LOAD || untouched ? VK_ATTACHMENT_LOAD_OP_LOAD
              : a->load == NVG_LOAD_CLEAR ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    /* Metal's DontCare after Load: on the tile GPUs Metal was made for, nothing is written back and memory keeps what the
     * pass loaded, and apps rely on it (No Man's Sky: G-buffer pass with depth Load/DontCare, then 8x8 blocks in what reads it).
     * NVIDIA's DONT_CARE drops the compressed tiles instead (8x8 blocks of garbage): a loaded attachment is stored. */
    const int loaded = !first || a->load == NVG_LOAD_LOAD;
    int store = !last || a->store == NVG_STORE_STORE || a->store == NVG_STORE_STORE_AND_RESOLVE || a->store == NVG_STORE_UNKNOWN ||
                (loaded && a->store == NVG_STORE_DONT_CARE);
    o->storeOp = store ? VK_ATTACHMENT_STORE_OP_STORE : untouched ? VK_ATTACHMENT_STORE_OP_NONE : VK_ATTACHMENT_STORE_OP_DONT_CARE;
    o->clearValue = a->clear;
    if (last && a->res && (a->store == NVG_STORE_RESOLVE || a->store == NVG_STORE_STORE_AND_RESOLVE)) {
        o->resolveMode = a->mode;
        o->resolveImageView = a->res_view;
        o->resolveImageLayout = res_layout;   /* the resolve target is its own image: never the attachment's GENERAL */
    }
}

/* ends the segment: its barriers, then the pass around the secondary */
static void segment_end(struct rcmd *x, int last)
{
    struct nvg_cmd *c = x->c;
    struct rdev *r = x->r;
    if (x->vis_active) {
        visibility_end(x);
        if (!last) x->vis_resume = 1;   /* the next segment reopens it at the same offset; visibility_copy adds them */
    }
    VkCommandBuffer seg = x->seg;
    x->seg = VK_NULL_HANDLE;
    if (seg) {
        VkResult res = r->EndCommandBuffer(seg);
        if (res) nvg_cmd_fail(c, res, "secondary command buffer end: %d", res);
    }
    int first = x->segment == 0;
    x->segment++;
    if (c->error) { uses_reset(x); return; }
    if (last && !resolve_pair_valid(x)) {
        nvg_cmd_fail(c, -1, "combined depth/stencil resolve is incompatible with ICD capabilities or target views");
        uses_reset(x); return;
    }
    /* the attachments' uses join the draws' */
    for (uint32_t i = 0; i < x->ncolor; i++) {
        if (!x->color[i].tex) continue;
        if (use_add(x, &x->color[i].use)) goto oom;
        if (last && resolves(&x->color[i]) && use_add(x, &x->color[i].res_use)) goto oom;
    }
    struct att *dsa[2] = { &x->depth, x->ds_combined ? NULL : &x->stencil };
    for (int i = 0; i < 2; i++) {
        if (!dsa[i] || !dsa[i]->tex) continue;
        if (use_add(x, &dsa[i]->use)) goto oom;
    }
    struct att *res_ds[2] = { &x->depth, &x->stencil };
    for (int i = 0; i < 2; i++)
        if (last && res_ds[i]->res && (res_ds[i]->store == NVG_STORE_RESOLVE || res_ds[i]->store == NVG_STORE_STORE_AND_RESOLVE) &&
            use_add(x, &res_ds[i]->res_use)) goto oom;
    /* an attachment the segment also reads or writes another way (a texture sampled while it is the attachment, K1 24H241
     * 18:03) is put in GENERAL by the tracker (nvg_hz_point): the pass must name that layout, not the attachment one
     * (VUID-vkCmdBeginRendering-pRenderingInfo-09592, validation layers 1.4.3xx) */
    VkImageLayout lay[3 + 8];
    struct att *all[3 + 8] = { &x->depth, &x->stencil, NULL };
    for (uint32_t i = 0; i < x->ncolor; i++) all[3 + i] = &x->color[i];
    for (uint32_t i = 0; i < 3 + x->ncolor; i++) {
        lay[i] = i < 2 ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        if (!all[i] || !all[i]->tex) continue;
        for (size_t u = 0; u < x->nuses; u++)
            if (x->uses[u].rid == all[i]->use.rid && x->uses[u].layout != all[i]->use.layout) { lay[i] = VK_IMAGE_LAYOUT_GENERAL; break; }
    }
    if (nvg_cmd_point(c, x->uses, x->nuses)) { uses_reset(x); return; }
    uses_reset(x);
    VkRenderingAttachmentInfo col[8], dep, sten;
    for (uint32_t i = 0; i < x->ncolor; i++) fill_att(&x->color[i], &col[i], first, last, lay[3 + i], VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    fill_att(&x->depth, &dep, first, last, lay[0], VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
    fill_att(&x->stencil, &sten, first, last, x->ds_combined ? lay[0] : lay[1], VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
    if (x->ds_combined) sten.imageView = x->depth.view;
    VkRenderingInfo ri = { VK_STRUCTURE_TYPE_RENDERING_INFO, NULL, seg ? VK_RENDERING_CONTENTS_SECONDARY_COMMAND_BUFFERS_BIT : 0,
                           { { 0, 0 }, x->extent }, x->layers, seg ? x->seg_view_mask : 0, x->ncolor, col,
                           dep.imageView ? &dep : NULL, sten.imageView ? &sten : NULL };
    VkCommandBuffer pcb = nvg_cb_vk(c->cb);
    for (size_t i = x->vis_segment; i < x->nvis; i++)
        r->CmdResetQueryPool(pcb, x->vis[i].pool, x->vis[i].index, 1);
    r->CmdBeginRendering(pcb, &ri);
    if (seg) r->CmdExecuteCommands(pcb, 1, &seg);
    r->CmdEndRendering(pcb);
    x->vis_segment = x->nvis;
    if (last) visibility_copy(x, pcb);
    for (uint32_t k = 0; last && k < x->ncolor; k++) {   /* the stand-ins go back to their linear textures */
        const struct att *a = &x->color[k];
        const uint32_t origin[3] = { 0, 0, 0 }, size[3] = { x->extent.width, x->extent.height, 1 };
        if (a->linear && (a->store == NVG_STORE_STORE || a->store == NVG_STORE_STORE_AND_RESOLVE || a->store == NVG_STORE_UNKNOWN))
            nvg_blit_copy_texture(c, a->tex, 0, 0, origin, size, a->linear, 0, 0, origin);
        if (a->res_linear && resolves(a))
            nvg_blit_copy_texture(c, a->res, 0, 0, origin, size, a->res_linear, 0, 0, origin);
    }
    for (int k = 0; last && k < 2; k++) {   /* and each aspect the pass stores goes back to its own texture */
        const struct att *a = k ? &x->stencil : &x->depth;
        if (a->split && (a->store == NVG_STORE_STORE || a->store == NVG_STORE_UNKNOWN))
            nvg_blit_copy_aspect(c, a->tex, 0, 0, a->split, a->split_slice, a->split_level, k, x->extent.width, x->extent.height, x->via);
    }
    return;
oom:
    uses_reset(x);
    nvg_cmd_fail(c, VK_ERROR_OUT_OF_HOST_MEMORY, "render encoder uses");
}

void nvg_render_memory_barrier(struct nvg_cmd *c)
{
    struct rcmd *x = enc(c, "memoryBarrier");
    if (x) segment_end(x, 0);
}
/* waitForFence:beforeStages: and sampleCountersInBuffer: inside the pass: the draws recorded so far run first (their
 * segment ends), so what the caller records next into the primary command buffer (a barrier, a timestamp) orders
 * after them and before the draws that follow. A segment with nothing recorded yet is not ended: the primary's next
 * command already comes before its pass. */
int nvg_render_break(struct nvg_cmd *c, const char *what)
{
    struct rcmd *x = enc(c, what);
    if (!x) return -1;
    if (x->seg) segment_end(x, 0);
    if (c->error) return -1;
    x->st.breaks++;
    return 0;
}
/* dispatchThreadsPerTile:. Vulkan has no tile memory, so the tile function runs as a compute kernel between two segments of
 * the pass (air2nvvm --tile): the draws so far run, the kernel reads and writes the colour attachments as storage images,
 * and the next segment loads them. An attachment the kernel cannot write as it is (no STORAGE usage: a plain render
 * target, sRGB, a level or slice of a larger texture) goes through a twin, copied in and back. Method from the driver of
 * reference (plugin/NVMTLObjects.m, commit 9b26f25, GPL-3.0-only), Copyright (C) NullMoth Systems.
 * begin: tex[n] is what the kernel's texture 120+n must be; the caller binds it and the rest with nvg_compute_* and
 * dispatches, then calls end. */
static void tile_barrier(struct nvg_cmd *c)
{
    VkMemoryBarrier2 mb = { VK_STRUCTURE_TYPE_MEMORY_BARRIER_2, NULL, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT,
                            VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT };
    VkDependencyInfo di = { VK_STRUCTURE_TYPE_DEPENDENCY_INFO, NULL, 0, 1, &mb, 0, NULL, 0, NULL };
    PFN_vkCmdPipelineBarrier2 pb = (PFN_vkCmdPipelineBarrier2)c->d->gdpa(c->d->dev, "vkCmdPipelineBarrier2");
    if (pb) pb(nvg_cb_vk(c->cb), &di);
}
/* one sample: a converting blit; several: a raw copy between images of the same format (a blit takes one sample only) */
static void tile_copy(struct nvg_cmd *c, struct nvg_texture *src, uint32_t ss, uint32_t sm, struct nvg_texture *dst, uint32_t ds,
                      uint32_t dm, uint32_t w, uint32_t h)
{
    const uint32_t o[3] = { 0, 0, 0 }, size[3] = { w, h, 1 };
    if (src->desc.sample_count > 1) nvg_blit_copy_texture(c, src, ss, sm, o, size, dst, ds, dm, o);
    else nvg_blit_convert(c, src, ss, sm, dst, ds, dm, w, h);
}
int nvg_render_tile_begin(struct nvg_cmd *c, uint32_t samples, uint32_t *width, uint32_t *height, struct nvg_texture *tex[8], char *why, size_t why_len)
{
    nvg_say(why, why_len, "ok");
    struct rcmd *x = enc(c, "dispatchThreadsPerTile");
    if (!x || c->error) REFUSE("dispatchThreadsPerTile: no render encoder");
    if (x->layers > 1) REFUSE("dispatchThreadsPerTile on a layered pass");
    for (uint32_t i = 0; i < 8; i++)
        if (i < x->ncolor && x->color[i].tex && x->color[i].tex->desc.sample_count != samples)
            REFUSE("dispatchThreadsPerTile: colour attachment %u has %u sample(s), the tile pipeline was made for %u",
                   i, x->color[i].tex->desc.sample_count, samples);
    /* the first segment has not begun its pass: end it even with no draws, so its load action (a clear) is applied */
    if (x->seg || x->segment == 0) segment_end(x, 0);
    if (c->error) REFUSE("dispatchThreadsPerTile: the pass so far failed");
    *width = x->extent.width; *height = x->extent.height;
    x->tile_twins = 0;
    for (uint32_t i = 0; i < 8; i++) {
        tex[i] = NULL;
        if (i >= x->ncolor || !x->color[i].tex) continue;
        struct att *a = &x->color[i];
        if (!a->level && !a->base && nvg_texture_is_storage && nvg_texture_is_storage(a->tex)) { tex[i] = a->tex; continue; }
        if (!nvg_texture_create || !nvg_blit_convert || !nvg_texture_is_storage) REFUSE("dispatchThreadsPerTile: no textures package");
        uint32_t w = a->tex->desc.width >> a->level, h = a->tex->desc.height >> a->level;
        w = w ? w : 1; h = h ? h : 1;
        struct nvg_texture *t = x->tscratch[i];
        if (t && (t->desc.width != w || t->desc.height != h || t->desc.sample_count != samples ||
                  (x->color_vk[i] != t->format && t->desc.pixel_format != 115))) { nvg_texture_destroy(c->d, t); x->tscratch[i] = t = NULL; }
        if (!t) {
            struct nvg_texture_desc td = { samples > 1 ? NVG_TEX_2D_MS : NVG_TEX_2D, a->tex->desc.pixel_format, w, h, 1, 1, 1, samples,
                                           NVG_TEX_USAGE_READ | NVG_TEX_USAGE_WRITE,
                                           NVG_STORAGE_PRIVATE, 0 };
            char twhy[160] = "";
            if (nvg_texture_create(c->d, &td, &t, twhy, sizeof twhy)) t = NULL;
            if (samples > 1 && (!t || !nvg_texture_is_storage(t))) {
                /* a multisampled image converts only through a shader: not carried */
                if (t) nvg_texture_destroy(c->d, t);
                REFUSE("dispatchThreadsPerTile: a multisampled colour attachment whose format shaders cannot write (sRGB and the like): %s", twhy);
            }
            if (!t || !nvg_texture_is_storage(t)) {   /* sRGB and the like: values travel as linear half floats */
                if (t) nvg_texture_destroy(c->d, t);
                t = NULL;
                td.pixel_format = 115;   /* MTLPixelFormatRGBA16Float */
                if (nvg_texture_create(c->d, &td, &t, twhy, sizeof twhy)) t = NULL;
            }
            if (!t) REFUSE("dispatchThreadsPerTile: no storage twin for colour attachment %u: %s", i, twhy);
            x->tscratch[i] = t;
        }
        tile_copy(c, a->tex, a->base, a->level, t, 0, 0, w, h);
        x->tile_twins |= 1u << i;
        tex[i] = t;
    }
    if (c->error) REFUSE("dispatchThreadsPerTile: copying the attachments failed");
    tile_barrier(c);
    if (nvg_compute_begin(c)) REFUSE("dispatchThreadsPerTile: a compute encoder is open");
    return 0;
}
void nvg_render_tile_end(struct nvg_cmd *c)
{
    struct rcmd *x = enc(c, "dispatchThreadsPerTile");
    if (!x || !c->in_compute) return;
    /* the kernel's bindings end with it; not nvg_compute_end, which would also drop the render encoder's useResource */
    if (nvg_stage_set_texture) for (uint32_t i = 0; i < NVG_BIND_TEXTURE_COUNT; i++) nvg_stage_set_texture(c, NVG_LAYOUT_COMPUTE, i, NULL);
    c->in_compute = 0; c->kernel = NULL; c->bound = VK_NULL_HANDLE;
    tile_barrier(c);
    for (uint32_t i = 0; i < 8; i++) {
        if (!(x->tile_twins >> i & 1)) continue;
        struct att *a = &x->color[i];
        tile_copy(c, x->tscratch[i], 0, 0, a->tex, a->base, a->level, x->tscratch[i]->desc.width, x->tscratch[i]->desc.height);
    }
    x->tile_twins = 0;
    x->fetch_valid = 0;   /* [[color(n)]] copies are stale now */
    tile_barrier(c);
}

/* a sub-encoder of a parallel render encoder starts as a new encoder does: Metal's default state and no bindings,
 * in the same pass (and segment) as the one before it */
void nvg_render_reset_state(struct nvg_cmd *c)
{
    struct rcmd *x = enc(c, "renderCommandEncoder (parallel)");
    if (!x) return;
    visibility_end(x);
    state_defaults(x);
    x->dyn_dirty = DYN_ALL; x->fc_rec = UINT32_MAX;   /* fill and clip too (caps.dyn_fill_clamp) */
    nvg_draw_cache_reset(&x->dc);
    for (int s = 0; s < NSTAGES; s++) x->s[s].bind_dirty = 1;
    nvg_cmd_args_encoder_end(c);   /* textures, samplers, useResource/useHeap of the packages: per encoder */
}
void nvg_render_end(struct nvg_cmd *c)
{
    struct rcmd *x = enc(c, "endEncoding");
    if (!x) return;
    segment_end(x, 1);
    x->active = 0;
    x->pipe = NULL;
    nvg_cmd_args_encoder_end(c);
    struct vis_gpu *g = x->vis_gpu;
    x->vis_gpu = NULL;
    if (g) visibility_gpu_sum(c, g);
}

/* ---- state -------------------------------------------------------------------------------------------------------------- */
void nvg_render_set_pipeline(struct nvg_cmd *c, struct nvg_render_pipeline *p)
{
    struct rcmd *x = enc(c, "setRenderPipelineState");
    if (!x) return;
    if (x->pipe != p) x->pipe_checked = 0;
    x->pipe = p;
}
void nvg_render_set_depth_stencil(struct nvg_cmd *c, const struct nvg_depth_stencil_desc *ds)
{
    struct rcmd *x = enc(c, "setDepthStencilState");
    if (!x) return;
    if (ds) x->ds = *ds; else nvg_depth_stencil_default(&x->ds);
    x->dyn_dirty |= DYN_DS;
}
void nvg_render_set_viewports(struct nvg_cmd *c, const double *v, uint32_t n)
{
    struct rcmd *x = enc(c, "setViewports");
    if (!x) return;
    /* Metal takes a negative height (Apple's GL renderer flips y with it, Chess on K1 12-dic): its mapping
     * y = originY + (1 - ndc) * height / 2 holds for either sign, and the record's flip below (y + height, -height) gives
     * Vulkan the same mapping, a positive height for a negative one (VK_KHR_maintenance1 allows both).
     * A zero width or height is legal in Metal and draws nothing; Vulkan wants width > 0 and height != 0, so a 1x1
     * viewport is recorded and the draws get an empty scissor (vp_empty) until a real viewport comes. znear/zfar outside
     * [0, 1] (Apple GPUs take any value) are clamped as Vulkan requires; NaN takes Metal's defaults (0, 1). Negative
     * widths (a mirrored x, which Vulkan cannot express) and non-finite values are still refused with the reason.
     * Several viewports (setViewports:count:) go to the pipelines whose vertex function picks one ([[viewport_array_index]]);
     * the others draw with the first, as on Apple's GPUs. */
    if (!n || n > NVG_RENDER_VIEWPORTS) { nvg_cmd_fail(c, -1, "setViewports with %u viewports (Metal takes 1 to %u)", n, NVG_RENDER_VIEWPORTS); return; }
    VkViewport nv[NVG_RENDER_VIEWPORTS]; uint32_t empty = 0;
    for (uint32_t i = 0; i < n; i++) {
        double vx = v[6 * i], vy = v[6 * i + 1], w = v[6 * i + 2], h = v[6 * i + 3], zn = v[6 * i + 4], zf = v[6 * i + 5];
        if (!(w >= 0) || !isfinite(w) || !isfinite(h) || !isfinite(vx) || !isfinite(vy)) {
            nvg_cmd_fail(c, -1, "setViewport %u with width %g and height %g", i, w, h); return;
        }
        if (w == 0 || h == 0) { w = 1; h = 1; empty |= 1u << i; }
        if (!(zn >= 0)) zn = 0; else if (zn > 1) zn = 1;
        if (!(zf >= 0)) zf = isnan(zf) ? 1 : 0; else if (zf > 1) zf = 1;
        nv[i] = (VkViewport){ (float)vx, (float)vy, (float)w, (float)h, (float)zn, (float)zf };
    }
    if (empty != x->vp_empty) { x->vp_empty = empty; x->dyn_dirty |= DYN_SCISSOR; }
    if (n != x->nvp || memcmp(nv, x->viewport, n * sizeof *nv)) { memcpy(x->viewport, nv, n * sizeof *nv); x->nvp = n; x->dyn_dirty |= DYN_VIEWPORT; }
}
void nvg_render_set_viewport(struct nvg_cmd *c, double vx, double vy, double w, double h, double zn, double zf)
{
    const double v[6] = { vx, vy, w, h, zn, zf };
    nvg_render_set_viewports(c, v, 1);
}
void nvg_render_set_scissors(struct nvg_cmd *c, const uint32_t *r, uint32_t n)
{
    struct rcmd *x = enc(c, "setScissorRects");
    if (!x) return;
    /* Metal's validation layer refuses a rectangle that leaves the render target; its drivers, without the layer, keep
     * the part inside, which is what the draws get here (an empty rectangle when nothing is inside). */
    if (!n || n > NVG_RENDER_VIEWPORTS) { nvg_cmd_fail(c, -1, "setScissorRects with %u rectangles (Metal takes 1 to %u)", n, NVG_RENDER_VIEWPORTS); return; }
    VkRect2D ns[NVG_RENDER_VIEWPORTS];
    for (uint32_t i = 0; i < n; i++) {
        uint32_t sx = r[4 * i], sy = r[4 * i + 1], w = r[4 * i + 2], h = r[4 * i + 3];
        if (sx > x->extent.width) sx = x->extent.width;
        if (sy > x->extent.height) sy = x->extent.height;
        if ((uint64_t)sx + w > x->extent.width) w = x->extent.width - sx;
        if ((uint64_t)sy + h > x->extent.height) h = x->extent.height - sy;
        ns[i] = (VkRect2D){ { (int32_t)sx, (int32_t)sy }, { w, h } };
    }
    if (n != x->nsc || memcmp(ns, x->scissor, n * sizeof *ns)) { memcpy(x->scissor, ns, n * sizeof *ns); x->nsc = n; x->dyn_dirty |= DYN_SCISSOR; }
}
void nvg_render_set_scissor(struct nvg_cmd *c, uint32_t sx, uint32_t sy, uint32_t w, uint32_t h)
{
    const uint32_t r[4] = { sx, sy, w, h };
    nvg_render_set_scissors(c, r, 1);
}
void nvg_render_set_cull(struct nvg_cmd *c, uint32_t m)
{
    struct rcmd *x = enc(c, "setCullMode");
    if (!x) return;
    if (m > NVG_CULL_BACK) { nvg_cmd_fail(c, -1, "setCullMode %u", m); return; }
    x->cull = m; x->dyn_dirty |= DYN_RASTER;
}
/* MTLRenderCommandEncoderSPI setPrimitiveRestartEnabled:index: (Apple's GL renderer: off, GL's default, at each pass):
 * Metal restarts strips at the all-ones index always; Vulkan only at that index too, so the index itself is not ours */
void nvg_render_set_primitive_restart(struct nvg_cmd *c, int on)
{
    struct rcmd *x = enc(c, "setPrimitiveRestartEnabled");
    if (!x) return;
    x->restart_off = !on;
}
void nvg_render_set_vertex_stride(struct nvg_cmd *c, uint32_t index, uint32_t stride)
{
    struct rcmd *x = enc(c, "attributeStride");
    if (!x) return;
    if (index >= NVG_ADDRESS_TABLE_ENTRIES) { nvg_cmd_fail(c, -1, "attributeStride: buffer index %u", index); return; }
    x->s[0].vstride[index] = stride;
}
void nvg_render_set_winding(struct nvg_cmd *c, uint32_t w)
{
    struct rcmd *x = enc(c, "setFrontFacingWinding");
    if (!x) return;
    if (w > NVG_WINDING_COUNTER_CLOCKWISE) { nvg_cmd_fail(c, -1, "setFrontFacingWinding %u", w); return; }
    x->winding = w; x->dyn_dirty |= DYN_RASTER;
}
void nvg_render_set_fill(struct nvg_cmd *c, uint32_t m)
{
    struct rcmd *x = enc(c, "setTriangleFillMode");
    if (!x) return;
    if (m == NVG_FILL_LINES && !c->d->caps.fill_mode_non_solid) { nvg_cmd_fail(c, -1, "setTriangleFillMode Lines: the device has no fillModeNonSolid feature"); return; }
    if (m > NVG_FILL_LINES) { nvg_cmd_fail(c, -1, "setTriangleFillMode %u", m); return; }
    x->fill = m;
}
void nvg_render_set_depth_clip(struct nvg_cmd *c, uint32_t m)
{
    struct rcmd *x = enc(c, "setDepthClipMode");
    if (!x) return;
    if (m == NVG_DEPTH_CLAMP && !c->d->caps.depth_clamp) { nvg_cmd_fail(c, -1, "setDepthClipMode Clamp: the device has no depthClamp feature"); return; }
    if (m > NVG_DEPTH_CLAMP) { nvg_cmd_fail(c, -1, "setDepthClipMode %u", m); return; }
    x->clip = m;
}
void nvg_render_set_depth_bias(struct nvg_cmd *c, float bias, float slope, float clamp)
{
    struct rcmd *x = enc(c, "setDepthBias");
    if (!x) return;
    if (clamp != 0 && !c->d->caps.depth_bias_clamp) { nvg_cmd_fail(c, -1, "setDepthBias with clamp %g: the device has no depthBiasClamp feature", clamp); return; }
    x->bias = bias; x->slope = slope; x->bias_clamp = clamp; x->dyn_dirty |= DYN_RASTER;
}
void nvg_render_set_blend_color(struct nvg_cmd *c, float r, float g, float b, float a)
{
    struct rcmd *x = enc(c, "setBlendColor");
    if (!x) return;
    x->blend[0] = r; x->blend[1] = g; x->blend[2] = b; x->blend[3] = a; x->dyn_dirty |= DYN_BLEND;
}
void nvg_render_set_stencil_ref(struct nvg_cmd *c, uint32_t front, uint32_t back)
{
    struct rcmd *x = enc(c, "setStencilReferenceValue");
    if (!x) return;
    x->ref_front = front; x->ref_back = back; x->dyn_dirty |= DYN_REF;
}

static int stage_index(struct nvg_cmd *c, uint32_t stage)
{
    if (stage == NVG_RENDER_STAGE_VERTEX) return 0;
    if (stage == NVG_RENDER_STAGE_FRAGMENT) return 1;
    if (stage == NVG_RENDER_STAGE_OBJECT) return 2;
    nvg_cmd_fail(c, -1, "render stage %u", stage);
    return -1;
}
void nvg_render_set_buffer(struct nvg_cmd *c, uint32_t stage, uint32_t i, const struct nvg_buffer *b, uint64_t offset)
{
    struct rcmd *x = enc(c, "setBuffer");
    int s = x ? stage_index(c, stage) : -1;
    if (s < 0) return;
    if (i >= NVG_ADDRESS_TABLE_ENTRIES) { nvg_cmd_fail(c, -1, "buffer index %u is past the table (%u entries)", i, NVG_ADDRESS_TABLE_ENTRIES); return; }
    struct stage *st = &x->s[s];
    st->buf[i] = b; st->off[i] = offset; st->bytes_buf[i] = VK_NULL_HANDLE;
    st->addr[i] = b ? b->address + offset : 0;
    st->table_dirty = st->uses_dirty = 1;
}
/* M12 phase 2: what an execution of a GPU-encoded ICB asks of a candidate pipeline */
/* a descriptor with attributes (Metal's descriptor always has a vertexDescriptor object, often empty) */
int nvg_render_pipeline_has_vertex_descriptor(const struct nvg_render_pipeline *p)
{
    if (!p || !p->desc.has_vertex_descriptor) return 0;
    for (int i = 0; i < 31; i++) if (p->desc.attr[i].format) return 1;
    return 0;
}
uint32_t nvg_render_pipeline_topology_class(const struct nvg_render_pipeline *p) { return p ? p->desc.topology_class : 0; }
/* M12 phase 2: a stage's address table as the next draw would bind it (unbound entries filled, entry 31 the levels table) */
int nvg_render_stage_table(struct nvg_cmd *c, uint32_t stage, uint64_t out[NVG_ADDRESS_TABLE_ENTRIES + 1])
{
    struct rcmd *x = enc(c, "executeCommandsInBuffer");
    int s = x ? stage_index(c, stage) : -1;
    if (s < 0) return -1;
    struct stage *st = &x->s[s];
    uint64_t lva = 0;
    if (nvg_texture_levels_gen && nvg_texture_levels_gen(c, stage_layout[s]) && nvg_texture_levels_table(c, stage_layout[s], &lva)) return -1;
    memcpy(out, st->addr, sizeof st->addr);
    nvg_table_fill_unbound(c, out, &x->st.unbound);
    out[NVG_ADDRESS_TABLE_ENTRIES] = lva;
    return c->error ? -1 : 0;
}
/* the next draws of the stage read their table at off in buf (TABLE_BYTES, ubo-aligned) instead of the encoder's; any
 * later setBuffer, or nvg_render_stage_table_release, makes the encoder's again */
void nvg_render_stage_table_at(struct nvg_cmd *c, uint32_t stage, VkBuffer buf, uint64_t off, VkDeviceAddress va)
{
    struct rcmd *x = enc(c, "executeCommandsInBuffer");
    int s = x ? stage_index(c, stage) : -1;
    if (s < 0) return;
    struct stage *st = &x->s[s];
    if (buf != st->set_buffer) { st->set_buffer = buf; st->set = VK_NULL_HANDLE; }
    st->dyn_off = (uint32_t)off; st->table_va = va;
    st->table_dirty = 0; st->bind_dirty = 1;
}
void nvg_render_stage_table_release(struct nvg_cmd *c, uint32_t stage)
{
    struct rcmd *x = enc(c, "executeCommandsInBuffer");
    int s = x ? stage_index(c, stage) : -1;
    if (s >= 0) x->s[s].table_dirty = 1;
}
void nvg_render_set_offset(struct nvg_cmd *c, uint32_t stage, uint32_t i, uint64_t offset)
{
    struct rcmd *x = enc(c, "setBufferOffset");
    int s = x ? stage_index(c, stage) : -1;
    if (s < 0) return;
    struct stage *st = &x->s[s];
    if (i >= NVG_ADDRESS_TABLE_ENTRIES || !st->buf[i]) { nvg_cmd_fail(c, -1, "setBufferOffset on index %u with no buffer", i); return; }
    st->off[i] = offset; st->addr[i] = st->buf[i]->address + offset;
    st->table_dirty = 1;
}
int nvg_render_set_bytes(struct nvg_cmd *c, uint32_t stage, uint32_t i, const void *data, size_t len)
{
    struct rcmd *x = enc(c, "setBytes");
    int s = x ? stage_index(c, stage) : -1;
    if (s < 0) return -1;
    if (i >= NVG_ADDRESS_TABLE_ENTRIES || len > MAX_BYTES_ARG) { nvg_cmd_fail(c, -1, "setBytes of %zu bytes at index %u", len, i); return -1; }
    /* 0 bytes is legal in Metal (WindowServer sends it while rotated, K1 14-dic): a zeroed 16-byte slot, never a failed CB */
    void *cpu; VkBuffer vb; uint64_t off; VkDeviceAddress va;
    int r = nvg_cmd_upload(c, len ? (uint32_t)len : 16u, 16, &cpu, &vb, &off, &va);
    if (r) { nvg_cmd_fail(c, r, "upload memory for setBytes: %d", r); return -1; }
    if (len) memcpy(cpu, data, len); else memset(cpu, 0, 16);
    struct stage *st = &x->s[s];
    st->buf[i] = NULL; st->off[i] = 0; st->addr[i] = va;
    st->bytes_buf[i] = vb; st->bytes_off[i] = off;
    st->table_dirty = 1;
    return 0;
}
/* ---- saved state (indirect command buffers) -------------------------------------------------------------------------- */
struct nvg_render_saved {
    struct nvg_render_pipeline *pipe;
    struct nvg_depth_stencil_desc ds;   /* the raster state an indirect command may set (M12) */
    uint32_t cull, winding, fill, clip;
    float bias, slope, bias_clamp;
    uint32_t otg[NVG_TG_SLOTS];         /* setObjectThreadgroupMemoryLength (an indirect mesh command may set it) */
    struct saved_stage {
        uint64_t addr[NVG_ADDRESS_TABLE_ENTRIES];
        const struct nvg_buffer *buf[NVG_ADDRESS_TABLE_ENTRIES];
        uint64_t off[NVG_ADDRESS_TABLE_ENTRIES];
        VkBuffer bytes_buf[NVG_ADDRESS_TABLE_ENTRIES];
        uint64_t bytes_off[NVG_ADDRESS_TABLE_ENTRIES];
    } s[NSTAGES];
    uint32_t vstride[NVG_ADDRESS_TABLE_ENTRIES];   /* the vertex stage's attributeStride (an indirect command may set it) */
};
struct nvg_render_saved *nvg_render_save(struct nvg_cmd *c)
{
    struct rcmd *x = enc(c, "executeCommandsInBuffer");
    if (!x) return NULL;
    struct nvg_render_saved *v = malloc(sizeof *v);
    if (!v) { nvg_cmd_fail(c, VK_ERROR_OUT_OF_HOST_MEMORY, "saving the render encoder's state"); return NULL; }
    v->pipe = x->pipe;
    v->ds = x->ds; v->cull = x->cull; v->winding = x->winding; v->fill = x->fill; v->clip = x->clip;
    v->bias = x->bias; v->slope = x->slope; v->bias_clamp = x->bias_clamp;
    memcpy(v->otg, x->otg, sizeof v->otg);
    memcpy(v->vstride, x->s[0].vstride, sizeof v->vstride);
    for (int i = 0; i < NSTAGES; i++) {
        const struct stage *st = &x->s[i];
        memcpy(v->s[i].addr, st->addr, sizeof st->addr);
        memcpy(v->s[i].buf, st->buf, sizeof st->buf);
        memcpy(v->s[i].off, st->off, sizeof st->off);
        memcpy(v->s[i].bytes_buf, st->bytes_buf, sizeof st->bytes_buf);
        memcpy(v->s[i].bytes_off, st->bytes_off, sizeof st->bytes_off);
    }
    return v;
}
void nvg_render_restore(struct nvg_cmd *c, struct nvg_render_saved *v)
{
    if (!v) return;
    struct rcmd *x = enc(c, "executeCommandsInBuffer");
    if (x) {
        if (x->pipe != v->pipe) x->pipe_checked = 0;
        x->pipe = v->pipe;
        if (memcmp(&x->ds, &v->ds, sizeof v->ds)) { x->ds = v->ds; x->dyn_dirty |= DYN_DS; }
        if (x->cull != v->cull || x->winding != v->winding || x->bias != v->bias || x->slope != v->slope || x->bias_clamp != v->bias_clamp) {
            x->cull = v->cull; x->winding = v->winding; x->bias = v->bias; x->slope = v->slope; x->bias_clamp = v->bias_clamp;
            x->dyn_dirty |= DYN_RASTER;
        }
        x->fill = v->fill; x->clip = v->clip;   /* pipeline variant keys, read at the next draw */
        memcpy(x->otg, v->otg, sizeof x->otg);  /* likewise (the object variant's threadgroup lengths) */
        memcpy(x->s[0].vstride, v->vstride, sizeof v->vstride);   /* read at the next draw, as the encoder's own */
        for (int i = 0; i < NSTAGES; i++) {
            struct stage *st = &x->s[i];
            if (!memcmp(st->addr, v->s[i].addr, sizeof st->addr) && !memcmp(st->buf, v->s[i].buf, sizeof st->buf) &&
                !memcmp(st->bytes_buf, v->s[i].bytes_buf, sizeof st->bytes_buf) &&
                !memcmp(st->bytes_off, v->s[i].bytes_off, sizeof st->bytes_off) && !memcmp(st->off, v->s[i].off, sizeof st->off))
                continue;   /* unchanged: the table already bound stays */
            memcpy(st->addr, v->s[i].addr, sizeof st->addr);
            memcpy(st->buf, v->s[i].buf, sizeof st->buf);
            memcpy(st->off, v->s[i].off, sizeof st->off);
            memcpy(st->bytes_buf, v->s[i].bytes_buf, sizeof st->bytes_buf);
            memcpy(st->bytes_off, v->s[i].bytes_off, sizeof st->bytes_off);
            st->table_dirty = st->uses_dirty = 1;
        }
    }
    free(v);
}

/* ---- draws -------------------------------------------------------------------------------------------------------------- */
/* The set with the packages' bindings for the stage: the last one when their writes (asked without a set: the hooks
 * only describe what is bound) and the table's chunk are what they were, else a new one (nvg_cmd_args_set). */
static VkDescriptorSet extra_set(struct rcmd *x, struct stage *st, int L, int also)
{
    struct nvg_cmd *c = x->c;
    struct nvg_device *d = c->d;
    struct wsig sig[NVG_ARGS_BINDINGS];
    VkWriteDescriptorSet w[NVG_ARGS_BINDINGS];
    uint32_t n = 0;
    int known = 1;   /* every write described (one descriptor each, an image, sampler or buffer) */
    for (int i = 0; i < 2 * NVG_EXT_SLOTS && known; i++) {   /* L's writes, then also's (the merged set) */
        const struct nvg_args_hook *h = &d->args_hook[i % NVG_EXT_SLOTS];
        const int ls = i < NVG_EXT_SLOTS ? L : also;
        if (ls < 0 || !h->bound || !h->writes || !h->bound(c, ls)) continue;
        int k = h->writes(c, ls, VK_NULL_HANDLE, w, NVG_ARGS_BINDINGS);
        if (k < 0) return VK_NULL_HANDLE;
        for (int j = 0; j < k && known; j++) {
            if (n == NVG_ARGS_BINDINGS || w[j].descriptorCount != 1 || w[j].dstArrayElement) { known = 0; break; }
            struct wsig g = { w[j].dstBinding | (ls != L ? 0x80000000u : 0), (uint32_t)w[j].descriptorType, 0, 0, 0 };
            if (w[j].pImageInfo) { g.a = (uint64_t)w[j].pImageInfo->sampler; g.b = (uint64_t)w[j].pImageInfo->imageView; g.c = (uint64_t)w[j].pImageInfo->imageLayout; }
            else if (w[j].pBufferInfo) { g.a = (uint64_t)w[j].pBufferInfo->buffer; g.b = w[j].pBufferInfo->offset; g.c = w[j].pBufferInfo->range; }
            else if (w[j].pTexelBufferView) g.a = (uint64_t)w[j].pTexelBufferView[0];
            else { known = 0; break; }
            sig[n++] = g;
        }
    }
    if (known && st->xset && st->xset_buffer == st->set_buffer && n == st->nsig && !memcmp(sig, st->sig, n * sizeof *sig)) {
        x->st.sets_reused++;
        return st->xset;
    }
    VkDescriptorSet set = nvg_cmd_args_set_merged(c, L, st->set_buffer, also);
    if (!set) return VK_NULL_HANDLE;
    x->st.sets++;
    st->xset = known ? set : VK_NULL_HANDLE;
    st->xset_buffer = st->set_buffer;
    st->nsig = n;
    memcpy(st->sig, sig, n * sizeof *sig);
    return set;
}

/* the stage's table and argument set, bound in the segment, and the uses of what the stage may touch */
static int stage_bind(struct rcmd *x, int s, VkCommandBuffer cb)
{
    struct nvg_cmd *c = x->c;
    struct nvg_device *d = c->d;
    struct stage *st = &x->s[s];
    int L = stage_layout[s];
    int extra = nvg_cmd_args_bound(c, L);   /* textures, samplers ... that another package keeps for this stage */
    /* a mesh stage with an object function: the driver gives the task stage the mesh's set 0 descriptors (ronda 63), so
     * the object's textures and samplers go into the mesh's set too, at the indices the mesh leaves free */
    const int also = !s && x->pipe && x->pipe->desc.mesh && x->pipe->desc.object ? NVG_LAYOUT_OBJECT : -1;
    if (also >= 0 && nvg_cmd_args_bound(c, also)) extra = 1;
    const uint32_t lv = nvg_texture_levels_gen ? nvg_texture_levels_gen(c, L) : 0;
    if (lv != st->lv_gen) { st->lv_gen = lv; st->table_dirty = 1; }
    if (st->table_dirty) {
        void *cpu; VkBuffer buf; uint64_t off, lva = 0;
        if (lv && nvg_texture_levels_table(c, L, &lva)) return -1;
        int r = nvg_cmd_upload(c, TABLE_BYTES, (uint32_t)d->ubo_align, &cpu, &buf, &off, &st->table_va);
        if (r) { nvg_cmd_fail(c, r, "upload memory for the address table: %d", r); return -1; }
        memcpy(cpu, st->addr, sizeof st->addr);
        nvg_table_fill_unbound(c, (uint64_t *)cpu, &x->st.unbound);
        ((uint64_t *)cpu)[NVG_ADDRESS_TABLE_ENTRIES] = lva;   /* entry 31: the levels table, or 0 */
        if (buf != st->set_buffer) { st->set_buffer = buf; st->set = VK_NULL_HANDLE; }
        st->dyn_off = (uint32_t)off;
        st->table_dirty = 0; st->bind_dirty = 1;
    }
    VkDescriptorSet want;
    if (extra) {
        /* the packages' bindings (they keep no version): the last set if they are the same, else a new one */
        if (!(want = extra_set(x, st, L, also))) return -1;
    } else {
        if (!st->set) {
            if (!(st->set = nvg_cmd_args_set(c, L, st->set_buffer))) return -1;
            x->st.sets++;
        }
        want = st->set;
    }
    if (st->bind_dirty || want != st->bound) {   /* a new table offset (dynamic), a new segment or another set */
        d->vk.CmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, x->lay, stage_set[s], 1, &want, 1, &st->dyn_off);
        st->bound = want;
        st->bind_dirty = 0;
        if (L == NVG_LAYOUT_OBJECT) {   /* the object function reads its table by these words, not by set 3 */
            const VkPushConstantRange *pr = NULL;
            nvg_device_object_layout(d, NULL, &pr);
            const uint32_t w[2] = { (uint32_t)st->table_va, (uint32_t)(st->table_va >> 32) };
            d->vk.CmdPushConstants(cb, x->lay, pr->stageFlags, 4 * NVG_OBJECT_PUSH_TABLE, sizeof w, w);
        }
    }
    if (nvg_cmd_args_prepare(c, L, cb, x->lay, VK_PIPELINE_BIND_POINT_GRAPHICS)) return -1;
    if (st->uses_dirty) {   /* what the stage's shader may touch through its table */
        uint64_t stage_bit = s == 2 ? NVG_STAGE_TASK_SHADER : s ? NVG_STAGE_FRAGMENT_SHADER : NVG_STAGE_VERTEX_SHADER;
        if (!s && x->pipe && x->pipe->desc.tess.control_points) stage_bit |= NVG_STAGE_TESS_EVAL_SHADER;
        if (!s && x->pipe && x->pipe->desc.mesh) stage_bit = NVG_STAGE_MESH_SHADER;
        for (uint32_t i = 0; i < NVG_ADDRESS_TABLE_ENTRIES; i++) {
            if (!st->buf[i]) continue;
            struct nvg_hz_use u = { st->buf[i]->rid, 0, 0, 0, 0, stage_bit, NVG_ACCESS_SHADER_READ | NVG_ACCESS_SHADER_WRITE | (st->buf[i]->accel ? NVG_ACCESS_AS_READ : 0), 0 };
            if (use_add(x, &u)) goto oom;
        }
        st->uses_dirty = 0;
    }
    {   /* what the packages bound for the stage, and what the encoder declared (useResource/useHeap): every draw */
        struct nvg_hz_use *u = nvg_cmd_uses(c);
        int n = u ? nvg_cmd_args_uses(c, L, u, 0, NVG_CMD_USES) : -1;
        if (n < 0) return -1;
        /* a mesh pipeline reads set 0 in its mesh stage: the packages say vertex (K1 15-dic, mesh-resources: a texture the
         * mesh function wrote read back before the write, the barrier waited on the vertex stage) */
        const int mesh = !s && x->pipe && x->pipe->desc.mesh;
        for (int i = 0; i < n; i++) {
            if (mesh && (u[i].stages & NVG_STAGE_VERTEX_SHADER)) u[i].stages = (u[i].stages & ~NVG_STAGE_VERTEX_SHADER) | NVG_STAGE_MESH_SHADER;
            if (use_add(x, &u[i])) goto oom;
        }
    }
    return 0;
oom:
    nvg_cmd_fail(c, VK_ERROR_OUT_OF_HOST_MEMORY, "render encoder uses");
    return -1;
}

static void dynamic_state(struct rcmd *x, VkCommandBuffer cb)
{
    struct rdev *r = x->r;
    uint32_t g = x->dyn_dirty;
    /* the bound pipeline's count (pipeline_viewports): viewports past the ones set repeat the first, scissor rectangles past
     * the ones set are the whole target (Metal's default); a shader index past the count is undefined in Metal too */
    const uint32_t n = x->vp_recorded;
    if (g & DYN_VIEWPORT) {
        /* Metal's clip space has y up: the viewport is flipped (negative height, Vulkan 1.1) so the image is Metal's */
        VkViewport v[NVG_RENDER_VIEWPORTS];
        for (uint32_t i = 0; i < n; i++) {
            v[i] = x->viewport[i < x->nvp ? i : 0];
            v[i].y += v[i].height;
            v[i].height = -v[i].height;
        }
        r->CmdSetViewport(cb, 0, n, v);
    }
    if (g & DYN_SCISSOR) {
        VkRect2D sc[NVG_RENDER_VIEWPORTS];
        for (uint32_t i = 0; i < n; i++) {
            uint32_t vi = i < x->nvp ? i : 0;
            if (x->vp_empty >> vi & 1) sc[i] = (VkRect2D){ { 0, 0 }, { 0, 0 } };   /* a zero-size viewport draws nothing */
            else sc[i] = i < x->nsc ? x->scissor[i] : (VkRect2D){ { 0, 0 }, x->extent };
        }
        r->CmdSetScissor(cb, 0, n, sc);
    }
    if (g & DYN_RASTER) {
        r->CmdSetCullMode(cb, (VkCullModeFlags)x->cull);
        /* Metal's winding is the one seen in its y-up clip space, which the flipped viewport keeps on screen */
        r->CmdSetFrontFace(cb, x->winding == NVG_WINDING_CLOCKWISE ? VK_FRONT_FACE_CLOCKWISE : VK_FRONT_FACE_COUNTER_CLOCKWISE);
        int bias = x->bias != 0 || x->slope != 0 || x->bias_clamp != 0;
        r->CmdSetDepthBiasEnable(cb, bias ? VK_TRUE : VK_FALSE);
        if (bias) r->CmdSetDepthBias(cb, x->bias, x->bias_clamp, x->slope);
    }
    if (g & DYN_BLEND) r->CmdSetBlendConstants(cb, x->blend);
    if (g & DYN_DS) {
        const struct nvg_depth_stencil_desc *ds = &x->ds;
        int dt = ds->depth_compare != 7 || ds->depth_write;
        r->CmdSetDepthTestEnable(cb, dt ? VK_TRUE : VK_FALSE);
        r->CmdSetDepthWriteEnable(cb, ds->depth_write ? VK_TRUE : VK_FALSE);
        r->CmdSetDepthCompareOp(cb, (VkCompareOp)(ds->depth_compare & 7));
        int stencil = ds->front_enabled || ds->back_enabled;
        r->CmdSetStencilTestEnable(cb, stencil ? VK_TRUE : VK_FALSE);
        const struct nvg_stencil_desc *f = &ds->front, *b = &ds->back;
        struct nvg_stencil_desc def = { 7, 0, 0, 0, 0xff, 0xff };
        if (!ds->front_enabled) f = &def;
        if (!ds->back_enabled) b = &def;
        r->CmdSetStencilOp(cb, VK_STENCIL_FACE_FRONT_BIT, (VkStencilOp)(f->stencil_fail & 7), (VkStencilOp)(f->pass & 7),
                           (VkStencilOp)(f->depth_fail & 7), (VkCompareOp)(f->compare & 7));
        r->CmdSetStencilOp(cb, VK_STENCIL_FACE_BACK_BIT, (VkStencilOp)(b->stencil_fail & 7), (VkStencilOp)(b->pass & 7),
                           (VkStencilOp)(b->depth_fail & 7), (VkCompareOp)(b->compare & 7));
        r->CmdSetStencilCompareMask(cb, VK_STENCIL_FACE_FRONT_BIT, f->read_mask);
        r->CmdSetStencilCompareMask(cb, VK_STENCIL_FACE_BACK_BIT, b->read_mask);
        r->CmdSetStencilWriteMask(cb, VK_STENCIL_FACE_FRONT_BIT, f->write_mask);
        r->CmdSetStencilWriteMask(cb, VK_STENCIL_FACE_BACK_BIT, b->write_mask);
    }
    if (g & DYN_REF) {
        r->CmdSetStencilReference(cb, VK_STENCIL_FACE_FRONT_BIT, x->ref_front);
        r->CmdSetStencilReference(cb, VK_STENCIL_FACE_BACK_BIT, x->ref_back);
    }
    x->dyn_dirty = 0;
}

static const VkPrimitiveTopology prim_topo[5] = { VK_PRIMITIVE_TOPOLOGY_POINT_LIST, VK_PRIMITIVE_TOPOLOGY_LINE_LIST,
    VK_PRIMITIVE_TOPOLOGY_LINE_STRIP, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP };
static const uint8_t prim_class[5] = { NVG_TOPO_POINT, NVG_TOPO_LINE, NVG_TOPO_LINE, NVG_TOPO_TRIANGLE, NVG_TOPO_TRIANGLE };

/* Framebuffer fetch ([[color(n)]]) by copies, as the reference driver does it (written here, not taken from it): a draw whose fragment
 * function reads attachments ends the segment, so what was drawn is in them, copies each to a scratch image of its own and
 * binds that at the fragment texture slot the shader reads it at (air2nvvm turns [[color(n)]] into a texel load at the
 * pixel's position, layer = the fragment's layer). The scratch images live as long as the command buffer; the copies
 * are made again only when a draw was recorded since the last ones. The slot is the encoder's binding from here on. */
/* Framebuffer fetch without copies (caps.fetch_local, NVG_FETCH_LOCAL=1; docs/ADAPTADORES.md): the same texel load reads a 2D array
 * view of the attachment itself (its level and slices), which the segment then holds in GENERAL (the tracker sees the attachment
 * read as a texture too); the pipeline has the feedback loop as dynamic state and the draw turns it on; a draw recorded since
 * the last fetch is made visible by a by-region barrier inside the pass (dynamic_rendering_local_read), so the pass is never
 * split and nothing is copied. 1 done, 0 when this draw has to take the copies (no view of that attachment), -1 failed. */
static int fetch_local(struct rcmd *x, const struct nvg_render_pipeline *p)
{
    struct nvg_cmd *c = x->c;
    if (!c->d->caps.fetch_local || !nvg_texture_create_view || !nvg_texture_sampled_view || !x->r->CmdSetAttachmentFeedbackLoopEnableEXT || !x->r->CmdPipelineBarrier2)
        return 0;
    for (uint32_t m = p->desc.fetch_mask; m; m &= m - 1) {
        uint32_t n = (uint32_t)__builtin_ctz(m);
        struct att *a = &x->color[n];
        /* no such attachment or a multisample one: fetch_prepare refuses the draw with the reason; a stand-in (its contents
         * go back to the linear texture at the end) keeps the copies */
        if (n >= x->ncolor || !a->tex || a->tex->desc.sample_count > 1 || a->linear) return 0;
        if (x->fview[n] && x->fview_of[n] == a->view) continue;
        if (x->fview[n]) { nvg_texture_destroy(c->d, x->fview[n]); x->fview[n] = NULL; x->fview_of[n] = VK_NULL_HANDLE; }
        char why[160];
        struct nvg_texture *v = NULL;
        if (nvg_texture_create_view(c->d, a->tex, a->tex->desc.pixel_format, NVG_TEX_2D_ARRAY, a->level, 1, a->base, a->nlay, 0, &v, why, sizeof why))
            return 0;
        if (!nvg_texture_sampled_view(v)) { nvg_texture_destroy(c->d, v); return 0; }   /* a format the device cannot sample */
        x->fview[n] = v; x->fview_of[n] = a->view;
    }
    for (uint32_t m = p->desc.fetch_mask; m; m &= m - 1) {
        uint32_t n = (uint32_t)__builtin_ctz(m);
        nvg_stage_set_texture(c, NVG_LAYOUT_FRAGMENT, p->desc.fetch_slot[n], x->fview[n]);
    }
    return c->error ? -1 : 1;
}

static uint64_t fetch_copy_draws, fetch_local_draws;   /* nvg_render_fetch_counts */
void nvg_render_fetch_counts(uint64_t *copies, uint64_t *local)
{
    *copies = __atomic_load_n(&fetch_copy_draws, __ATOMIC_RELAXED);
    *local = __atomic_load_n(&fetch_local_draws, __ATOMIC_RELAXED);
}

/* in the pass, before a draw that reads its attachments themselves: what earlier draws (or the load) wrote is visible to it */
static void fetch_local_record(struct rcmd *x, VkCommandBuffer cb)
{
    if (!x->floop_valid) {
        VkMemoryBarrier2 mb = { VK_STRUCTURE_TYPE_MEMORY_BARRIER_2, NULL, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                                VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                                VK_ACCESS_2_SHADER_SAMPLED_READ_BIT };
        VkDependencyInfo di = { VK_STRUCTURE_TYPE_DEPENDENCY_INFO, NULL,
                                VK_DEPENDENCY_BY_REGION_BIT | (VkDependencyFlags)0x8 /* VK_DEPENDENCY_FEEDBACK_LOOP_BIT_EXT */,
                                1, &mb, 0, NULL, 0, NULL };
        x->r->CmdPipelineBarrier2(cb, &di);
        x->floop_valid = 1;
    }
    x->r->CmdSetAttachmentFeedbackLoopEnableEXT(cb, VK_IMAGE_ASPECT_COLOR_BIT);
}

static int fetch_prepare(struct rcmd *x, const struct nvg_render_pipeline *p)
{
    struct nvg_cmd *c = x->c;
    if (!nvg_texture_create || !nvg_blit_copy_texture || !nvg_stage_set_texture) {
        nvg_cmd_fail(c, -1, "framebuffer fetch needs the textures package");
        return -1;
    }
    for (uint32_t m = p->desc.fetch_mask; m; m &= m - 1) {
        uint32_t n = (uint32_t)__builtin_ctz(m);
        if (n >= x->ncolor || !x->color[n].tex) {
            nvg_cmd_fail(c, -1, "the fragment function reads [[color(%u)]] and the pass has no colour attachment %u", n, n);
            return -1;
        }
        if (x->color[n].tex->desc.sample_count > 1) {
            nvg_cmd_fail(c, -1, "[[color(%u)]] of a multisample attachment: framebuffer fetch is not emulated for it", n);
            return -1;
        }
    }
    if (!x->fetch_valid) {
        /* the first segment has not begun its pass: end it even with no draws, so its load action (a clear) is applied */
        if (x->seg || x->segment == 0) {
            segment_end(x, 0);
            if (c->error) return -1;
        }
        for (uint32_t m = p->desc.fetch_mask; m; m &= m - 1) {
            uint32_t n = (uint32_t)__builtin_ctz(m);
            struct att *a = &x->color[n];
            uint32_t w = a->tex->desc.width >> a->level, h = a->tex->desc.height >> a->level;
            w = w ? w : 1; h = h ? h : 1;
            struct nvg_texture *sc = x->fscratch[n];
            if (sc && (sc->desc.width != w || sc->desc.height != h || sc->desc.array_length != a->nlay ||
                       sc->desc.pixel_format != a->tex->desc.pixel_format)) {
                nvg_texture_destroy(c->d, sc);
                x->fscratch[n] = sc = NULL;
            }
            if (!sc) {
                struct nvg_texture_desc td = { NVG_TEX_2D_ARRAY, a->tex->desc.pixel_format, w, h, 1, 1, a->nlay, 1, 0, NVG_STORAGE_PRIVATE, 0 };
                char why[160];
                int r = nvg_texture_create(c->d, &td, &sc, why, sizeof why);
                if (r) { nvg_cmd_fail(c, r, "framebuffer fetch copy of [[color(%u)]]: %s", n, r == -1 ? why : "no memory or a Vulkan error"); return -1; }
                x->fscratch[n] = sc;
            }
            const uint32_t origin[3] = { 0, 0, 0 }, size[3] = { w, h, 1 };
            for (uint32_t l = 0; l < a->nlay; l++) {
                nvg_blit_copy_texture(c, a->tex, a->base + l, a->level, origin, size, sc, l, 0, origin);
                if (c->error) return -1;
            }
        }
        x->fetch_valid = 1;
    }
    for (uint32_t m = p->desc.fetch_mask; m; m &= m - 1) {
        uint32_t n = (uint32_t)__builtin_ctz(m);
        nvg_stage_set_texture(c, NVG_LAYOUT_FRAGMENT, p->desc.fetch_slot[n], x->fscratch[n]);
    }
    return c->error ? -1 : 0;
}

static VkCommandBuffer prepare(struct nvg_cmd *c, uint32_t prim, const struct nvg_buffer *ib, uint64_t ib_off, uint32_t itype,
                               const uint32_t *mesh_local);
VkCommandBuffer nvg_render_prepare_draw(struct nvg_cmd *c, uint32_t prim, const struct nvg_buffer *ib, uint64_t ib_off, uint32_t itype)
{
    return prepare(c, prim, ib, ib_off, itype, NULL);
}

/* mesh_local: a mesh draw's threadsPerMesh/ObjectThreadgroup (mesh_sizes: six words; prim and the index buffer unused), NULL for the other draws */
static VkCommandBuffer prepare(struct nvg_cmd *c, uint32_t prim, const struct nvg_buffer *ib, uint64_t ib_off, uint32_t itype,
                               const uint32_t *mesh_local)
{
    struct rcmd *x = enc(c, "draw");
    if (!x || c->error) return VK_NULL_HANDLE;
    struct nvg_render_pipeline *p = x->pipe;
    if (!p) { nvg_cmd_fail(c, -1, "draw with no render pipeline"); return VK_NULL_HANDLE; }
    const int mesh = mesh_local != NULL;
    if (mesh != (p->desc.mesh != 0)) {
        nvg_cmd_fail(c, -1, mesh ? "drawMeshThreadgroups with a pipeline that has no mesh function" : "a vertex draw with a mesh pipeline (drawMeshThreadgroups draws it)");
        return VK_NULL_HANDLE;
    }
    if (mesh && p->desc.object && !mesh_local[3]) {
        nvg_cmd_fail(c, -1, "a mesh draw with an object function and no threadsPerObjectThreadgroup (indirect command buffers: not yet)");
        return VK_NULL_HANDLE;
    }
    if (mesh) prim = NVG_PRIM_TRIANGLE;
    if (prim > NVG_PRIM_PATCH) { nvg_cmd_fail(c, -1, "draw with primitive type %u", prim); return VK_NULL_HANDLE; }
    const int tess = p->desc.tess.control_points != 0;
    if (tess != (prim == NVG_PRIM_PATCH)) {
        nvg_cmd_fail(c, -1, tess ? "a tessellated pipeline draws patches only (drawPatches), not primitive type %u" : "drawPatches with a pipeline that is not tessellated (primitive type %u)", prim);
        return VK_NULL_HANDLE;
    }
    if (tess && !x->tess_buf) { nvg_cmd_fail(c, -1, "drawPatches with no tessellation factor buffer (setTessellationFactorBuffer)"); return VK_NULL_HANDLE; }
    if (tess && ((ib != NULL) != (p->desc.tess.cp_index_type != NVG_TESS_CP_INDEX_NONE))) {
        nvg_cmd_fail(c, -1, ib ? "drawPatches with a control point index buffer but a pipeline with no control point index type" : "drawPatches with no control point index buffer but a pipeline with a control point index type");
        return VK_NULL_HANDLE;
    }
    if (!x->pipe_checked) {
        /* the sample count must be the pass's; attachment formats that are not the pass's (RGBA8 on a BGRA8 target, a depth
         * format the pass does not have) draw into the pass's attachments, as Apple's GPUs do: a variant for them (C-081, C-099) */
        if ((uint32_t)p->samples != x->samples) { nvg_cmd_fail(c, -1, "the pipeline's sample count %u is not the pass's %u", (unsigned)p->samples, x->samples); return VK_NULL_HANDLE; }
        struct rfmt f;
        memcpy(f.color, x->pass_fmt, sizeof f.color); f.depth = x->pass_depth_fmt; f.stencil = x->pass_stencil_fmt;
        x->pipe_fkey = fmt_key(p, &f);
        if (x->pipe_fkey == UINT64_MAX) { nvg_cmd_fail(c, VK_ERROR_OUT_OF_HOST_MEMORY, "render pipeline: no memory for the pass's formats"); return VK_NULL_HANDLE; }
        x->pipe_checked = 1;
        x->last_vp = VK_NULL_HANDLE;   /* the remembered variant was another pipeline's or pass's */
    }
    if (p->view_mask != x->view_mask) {   /* the pass's view mask is the pipeline's (one pipeline, one amplification count) */
        nvg_cmd_fail(c, -1, x->view_mask ? "the encoder's vertex amplification count is not the one the pipeline was made for (maxVertexAmplificationCount)"
                                         : "the pipeline amplifies vertices (maxVertexAmplificationCount %u) and the encoder's count is 1",
                     (unsigned)__builtin_popcount(p->view_mask));
        return VK_NULL_HANDLE;
    }
    uint32_t cls = tess || mesh ? NVG_TOPO_TRIANGLE : prim_class[prim];
    uint32_t mk = 0;
    if (mesh && !(mk = mesh_key(p, mesh_local))) { nvg_cmd_fail(c, VK_ERROR_TOO_MANY_OBJECTS, "mesh pipeline: too many threadgroup sizes"); return VK_NULL_HANDLE; }
    if (!tess && !mesh && p->desc.topology_class && p->desc.topology_class != cls) {
        nvg_cmd_fail(c, -1, "primitive type %u is not of the pipeline's topology class %u", prim, p->desc.topology_class);
        return VK_NULL_HANDLE;
    }
    char why[160];
    VkPipeline vp;
    const int dfc = c->d->caps.dyn_fill_clamp && x->r->CmdSetPolygonModeEXT && x->r->CmdSetDepthClampEnableEXT;   /* PA8 */
    uint64_t vkey = x->pipe_fkey | cls | (dfc ? 0 : (uint64_t)x->fill << 2 | (uint64_t)x->clip << 3) | mk | (x->nsloc ? NVG_KEY_SLOC : 0);
    unsigned gen = __atomic_load_n(&p->gen, __ATOMIC_ACQUIRE);
    if (x->last_vp && x->last_key == vkey && x->last_gen == gen) vp = x->last_vp;   /* same state as the last draw (PA8) */
    else {
        VkResult res = variant(p, vkey, &vp, why, sizeof why);
        if (res) { nvg_cmd_fail(c, res, "render pipeline variant: %s", why); return VK_NULL_HANDLE; }
        x->last_key = vkey; x->last_vp = vp; x->last_gen = gen;
    }
    int local = 0;
    if (p->desc.fetch_mask) {
        local = fetch_local(x, p);
        if (local < 0 || (!local && fetch_prepare(x, p))) return VK_NULL_HANDLE;
        __atomic_add_fetch(local ? &fetch_local_draws : &fetch_copy_draws, 1, __ATOMIC_RELAXED);
    }
    VkCommandBuffer cb = segment(x);
    if (!cb) return VK_NULL_HANDLE;
    if (local) fetch_local_record(x, cb);
    x->fetch_valid = 0; x->floop_valid = 0;   /* this draw writes the attachments */
    struct nvg_device *d = c->d;
    struct rdev *r = x->r;
    if (vp != x->bound) {
        d->vk.CmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, vp); x->bound = vp;
        if (x->nsloc) {   /* VkSampleLocationsInfoEXT: one pixel's grid, the pass's positions */
            struct { VkStructureType sType; const void *pNext; VkSampleCountFlagBits per; VkExtent2D grid; uint32_t n; const float *loc; }
                li = { (VkStructureType)1000143000, NULL, (VkSampleCountFlagBits)x->samples, { 1, 1 }, x->nsloc, &x->sloc[0][0] };
            r->CmdSetSampleLocationsEXT(cb, &li);
        }
    }
    {   /* a pipeline with another viewport count needs them all again */
        uint32_t n = pipeline_viewports(p);
        if (n != x->vp_recorded) { x->vp_recorded = n; x->dyn_dirty |= DYN_VIEWPORT | DYN_SCISSOR; }
    }
    if (x->dyn_dirty) dynamic_state(x, cb);
    if (dfc) {
        const uint32_t fc = x->fill << 1 | x->clip;
        if (fc != x->fc_rec) {
            r->CmdSetPolygonModeEXT(cb, x->fill ? VK_POLYGON_MODE_LINE : VK_POLYGON_MODE_FILL);
            r->CmdSetDepthClampEnableEXT(cb, x->clip ? VK_TRUE : VK_FALSE);
            x->fc_rec = fc;
        }
    }
    if (tess) {   /* topology and restart are the pipeline's; the control stage gets the factors' address and the scale by push words */
        const VkPushConstantRange *pr = NULL;
        nvg_device_graphics_layout(d, NULL, &pr);
        uint32_t w[NVG_PUSH_CONSTANT_BYTES / 4];
        memset(w, 0, sizeof w);
        const float scale = x->tess_scale_set ? x->tess_scale : 1.0f;
        memcpy(&w[NVG_TESS_PUSH_SCALE], &scale, sizeof scale);
        uint64_t fa = x->tess_buf->address + x->tess_off;
        w[NVG_TESS_PUSH_FACTORS] = (uint32_t)fa; w[NVG_TESS_PUSH_FACTORS + 1] = (uint32_t)(fa >> 32);
        d->vk.CmdPushConstants(cb, x->r->layout, pr->stageFlags, 0, sizeof w, w);
        struct nvg_hz_use fu = { x->tess_buf->rid, 0, 0, 0, 0, NVG_STAGE_TESS_CONTROL_SHADER, NVG_ACCESS_SHADER_READ, 0 };
        if (use_add(x, &fu)) { nvg_cmd_fail(c, VK_ERROR_OUT_OF_HOST_MEMORY, "render encoder uses"); return VK_NULL_HANDLE; }
    } else if (!mesh) {
    int er;
    uint32_t restart = ib && !x->restart_off && (prim == NVG_PRIM_LINE_STRIP || prim == NVG_PRIM_TRIANGLE_STRIP);   /* Metal: always on for strips */
    if (nvg_draw_cache_topology(&x->dc, prim_topo[prim], restart, &er)) r->CmdSetPrimitiveTopology(cb, prim_topo[prim]);
    else x->st.binds_skipped++;
    if (er) r->CmdSetPrimitiveRestartEnable(cb, restart ? VK_TRUE : VK_FALSE);
    }
    {   /* an object pipeline binds with the object layout (other push range: not compatible with the graphics one), so a
         * switch binds every set again */
        const VkPipelineLayout want = p->desc.object ? r->olayout : r->layout;
        if (want != x->lay) { x->lay = want; for (int s = 0; s < NSTAGES; s++) x->s[s].bind_dirty = 1; }
    }
    for (int s = 0; s < NSTAGES; s++) if ((s < 2 || p->desc.object) && stage_bind(x, s, cb)) return VK_NULL_HANDLE;
    /* vertex buffers the vertex descriptor reads: the vertex stage's [[buffer(n)]] */
    struct stage *vs = &x->s[0];
    for (uint32_t m = p->vb_mask; m; m &= m - 1) {
        uint32_t b = (uint32_t)__builtin_ctz(m);
        VkBuffer vb; uint64_t off;
        if (vs->buf[b]) { vb = vs->buf[b]->buffer; off = vs->off[b]; }
        else if (vs->bytes_buf[b]) {
            vb = vs->bytes_buf[b]; off = vs->bytes_off[b];
        } else { nvg_cmd_fail(c, -1, "the vertex descriptor reads buffer %u, which is not set", b); return VK_NULL_HANDLE; }
        if (p->desc.dynamic_stride_mask) {   /* the state is dynamic for every binding: each takes its stride with it */
            VkDeviceSize st = 0;
            if (p->desc.dynamic_stride_mask & (1u << b)) st = vs->vstride[b];
            else for (uint32_t k = 0; k < p->nvb; k++) if (p->vb[k].binding == b) st = p->vb[k].stride;
            if (st % 4) { nvg_cmd_fail(c, -1, "vertex buffer %u: attributeStride %llu is not a multiple of 4", b, (unsigned long long)st); return VK_NULL_HANDLE; }
            nvg_draw_cache_vertex(&x->dc, b, (uint64_t)vb, off, 1);
            r->CmdBindVertexBuffers2(cb, b, 1, &vb, &off, NULL, &st);
        } else if (nvg_draw_cache_vertex(&x->dc, b, (uint64_t)vb, off, 0)) r->CmdBindVertexBuffers(cb, b, 1, &vb, &off);
        else x->st.binds_skipped++;
        if (vs->buf[b]) {
            struct nvg_hz_use u = { vs->buf[b]->rid, 0, 0, 0, 0, NVG_STAGE_VERTEX_INPUT, NVG_ACCESS_VERTEX_ATTRIBUTE_READ, 0 };
            if (use_add(x, &u)) { nvg_cmd_fail(c, VK_ERROR_OUT_OF_HOST_MEMORY, "render encoder uses"); return VK_NULL_HANDLE; }
        }
    }
    if (ib) {
        VkIndexType it = itype == NVG_INDEX_UINT32 ? VK_INDEX_TYPE_UINT32 : VK_INDEX_TYPE_UINT16;
        if (nvg_draw_cache_index(&x->dc, (uint64_t)ib->buffer, ib_off, it)) r->CmdBindIndexBuffer(cb, ib->buffer, ib_off, it);
        else x->st.binds_skipped++;
        struct nvg_hz_use u = { ib->rid, 0, 0, 0, 0, NVG_STAGE_VERTEX_INPUT, NVG_ACCESS_INDEX_READ, 0 };
        if (use_add(x, &u)) { nvg_cmd_fail(c, VK_ERROR_OUT_OF_HOST_MEMORY, "render encoder uses"); return VK_NULL_HANDLE; }
    }
    x->st.draws++;
    return cb;
}

/* [[stencil]] export without VK_EXT_shader_stencil_export (NVIDIA offers none): as the reference driver and Blender
 * do where it is missing. The fragment drops itself where (value & word) == 0 with a non-zero push word
 * NVG_STENCIL_PUSH_WORD. The draw runs once with word 0 and reference 0 (colour, depth, and the write-masked stencil
 * bits cleared where the stencil op replaces), then once per write-mask bit b with only b writable, reference b, word b
 * and no depth writes (the depth test made EQUAL where the first pass wrote depth), and the encoder's state back.
 * Exact for Replace ops with an Always compare; a blended pipeline gets its colour blended once per pass (logged). */
static int semu_pass(struct nvg_cmd *c, struct rcmd *x, VkCommandBuffer cb, unsigned pass)
{
    const struct nvg_render_pipeline *p = x->pipe;
    if (!p || !p->desc.stencil_export) return pass == 0;
    struct nvg_device *d = c->d;
    const struct nvg_depth_stencil_desc *ds = &x->ds;
    const uint32_t wf = ds->front_enabled ? ds->front.write_mask : 0, wb = ds->back_enabled ? ds->back.write_mask : 0, m = (wf | wb) & 0xffu;
    const VkPushConstantRange *pr = NULL;
    const VkPipelineLayout pl = pipe_layout(d, &p->desc, &pr);
    uint32_t bit = 0;
    if (pass) {   /* the pass'th set bit of the write mask */
        unsigned k = 0;
        for (uint32_t b = 1; b <= 0x80u; b <<= 1) if ((m & b) && ++k == pass) { bit = b; break; }
        if (!bit) {   /* past the last bit: the encoder's state back, and no more passes */
            if (pass > 1) {
                x->r->CmdSetStencilWriteMask(cb, VK_STENCIL_FACE_FRONT_BIT, ds->front_enabled ? ds->front.write_mask : 0xff);
                x->r->CmdSetStencilWriteMask(cb, VK_STENCIL_FACE_BACK_BIT, ds->back_enabled ? ds->back.write_mask : 0xff);
                x->r->CmdSetDepthWriteEnable(cb, ds->depth_write ? VK_TRUE : VK_FALSE);
                x->r->CmdSetDepthCompareOp(cb, (VkCompareOp)(ds->depth_compare & 7));
            }
            x->r->CmdSetStencilReference(cb, VK_STENCIL_FACE_FRONT_BIT, x->ref_front);
            x->r->CmdSetStencilReference(cb, VK_STENCIL_FACE_BACK_BIT, x->ref_back);
            return 0;
        }
    }
    if (pass == 0) {
        static int said;
        int blends = 0;
        for (uint32_t i = 0; i < 8; i++) blends |= p->desc.color[i].pixel_format && p->desc.color[i].blending;
        if (!said++ && (blends || (ds->front_enabled && ds->front.compare != 7) || (ds->back_enabled && ds->back.compare != 7)))
            fprintf(stderr, "nvg: [[stencil]] export is drawn once per write-mask bit (no VK_EXT_shader_stencil_export): "
                            "exact only for an Always stencil compare without blending\n");
    } else if (pass == 1) {
        x->r->CmdSetDepthWriteEnable(cb, VK_FALSE);
        if (ds->depth_write) x->r->CmdSetDepthCompareOp(cb, VK_COMPARE_OP_EQUAL);
    }
    d->vk.CmdPushConstants(cb, pl, pr->stageFlags, 4 * NVG_STENCIL_PUSH_WORD, 4, &bit);
    if (pass) {
        x->r->CmdSetStencilWriteMask(cb, VK_STENCIL_FACE_FRONT_BIT, wf & bit);
        x->r->CmdSetStencilWriteMask(cb, VK_STENCIL_FACE_BACK_BIT, wb & bit);
    }
    x->r->CmdSetStencilReference(cb, VK_STENCIL_FACE_FRONT_AND_BACK, bit);
    return 1;
}
#define SEMU_DRAW(x, cb, DRAW) do { for (unsigned semu_ = 0; semu_pass(c, (x), (cb), semu_); semu_++) { DRAW; } } while (0)

int nvg_render_draw(struct nvg_cmd *c, uint32_t prim, uint32_t start, uint32_t count, uint32_t instances, uint32_t base_instance)
{
    if (!count || !instances) return 0;   /* Metal draws nothing */
    VkCommandBuffer cb = nvg_render_prepare_draw(c, prim, NULL, 0, 0);
    if (!cb) return -1;
    struct rcmd *x = nvg_cmd_ext(c, NVG_EXT_RENDER, NULL, NULL);
    SEMU_DRAW(x, cb, x->r->CmdDraw(cb, count, instances, start, base_instance));
    return 0;
}

/* a mesh draw's threadgroup sizes, each >= 1: mesh in l[0..2], object in l[3..5] (0 without an object function), checked
 * against the device; the object function's threadgroup memory in l[6..] (the encoder's setObjectThreadgroupMemoryLength,
 * only with an object function); -1 when refused */
static int mesh_sizes(struct nvg_cmd *c, const uint32_t mesh_local[3], const uint32_t *object_local, uint32_t l[NVG_MESH_KEY_WORDS])
{
    const struct nvg_device_caps *cp = &c->d->caps;
    memset(l, 0, NVG_MESH_KEY_WORDS * sizeof *l);
    for (int i = 0; i < 3; i++) { l[i] = mesh_local[i] ? mesh_local[i] : 1; l[3 + i] = object_local ? (object_local[i] ? object_local[i] : 1) : 0; }
    if ((uint64_t)l[0] * l[1] * l[2] > cp->max_mesh_invocations) {
        nvg_cmd_fail(c, -1, "threadsPerMeshThreadgroup %ux%ux%u past the device's %u threads", l[0], l[1], l[2], cp->max_mesh_invocations);
        return -1;
    }
    if (object_local && (uint64_t)l[3] * l[4] * l[5] > cp->max_task_invocations) {
        nvg_cmd_fail(c, -1, "threadsPerObjectThreadgroup %ux%ux%u past the device's %u threads", l[3], l[4], l[5], cp->max_task_invocations);
        return -1;
    }
    struct rcmd *x = nvg_cmd_ext(c, NVG_EXT_RENDER, NULL, NULL);
    if (object_local && x) memcpy(l + 6, x->otg, sizeof x->otg);
    return 0;
}
/* the object threadgroup size goes with the pipeline: Metal ignores it without an object function */
static const uint32_t *object_size(struct nvg_cmd *c, const uint32_t *object_local)
{
    struct rcmd *x = nvg_cmd_ext(c, NVG_EXT_RENDER, NULL, NULL);
    return x && x->pipe && x->pipe->desc.object ? object_local : NULL;
}

int nvg_render_set_object_threadgroup_bytes(struct nvg_cmd *c, uint32_t i, uint32_t len)
{
    struct rcmd *x = enc(c, "setObjectThreadgroupMemoryLength");
    if (!x) return -1;
    if (i >= NVG_TG_SLOTS) { nvg_cmd_fail(c, -1, "setObjectThreadgroupMemoryLength: index %u (the device has %u)", i, NVG_TG_SLOTS); return -1; }
    uint32_t v = (uint32_t)(((uint64_t)len + 15) & ~(uint64_t)15), sum = 0;
    for (uint32_t k = 0; k < NVG_TG_SLOTS; k++) sum += k == i ? v : x->otg[k];
    if (sum > c->d->caps.max_task_shared) {
        nvg_cmd_fail(c, -1, "setObjectThreadgroupMemoryLength: %u bytes of object threadgroup memory, the device has %u", sum, c->d->caps.max_task_shared);
        return -1;
    }
    x->otg[i] = v;
    return 0;
}

int nvg_render_draw_mesh(struct nvg_cmd *c, const uint32_t groups[3], const uint32_t mesh_local[3], const uint32_t object_local[3])
{
    if (!groups[0] || !groups[1] || !groups[2]) return 0;   /* Metal draws nothing */
    if (!enc(c, "drawMeshThreadgroups")) return -1;
    const uint32_t *ol = object_size(c, object_local);
    uint32_t l[NVG_MESH_KEY_WORDS];
    if (mesh_sizes(c, mesh_local, ol, l)) return -1;
    const struct nvg_device_caps *cp = &c->d->caps;
    const uint32_t *gmax = ol ? cp->max_task_groups : cp->max_mesh_groups;   /* with an object function the grid is object threadgroups */
    for (int i = 0; i < 3; i++)
        if (groups[i] > gmax[i]) { nvg_cmd_fail(c, -1, "%u %s threadgroups in dimension %d past the device's %u", groups[i], ol ? "object" : "mesh", i, gmax[i]); return -1; }
    VkCommandBuffer cb = prepare(c, 0, NULL, 0, 0, l);
    if (!cb) return -1;
    struct rcmd *x = nvg_cmd_ext(c, NVG_EXT_RENDER, NULL, NULL);
    x->r->CmdDrawMeshTasksEXT(cb, groups[0], groups[1], groups[2]);
    return 0;
}

__attribute__((weak)) struct nvg_hz_use nvg_args_indirect_use(const struct nvg_buffer *b);
/* drawMeshThreadgroupsWithIndirectBuffer: (M11): Metal's MTLDispatchThreadgroupsIndirectArguments (three uint32) is
 * VkDrawMeshTasksIndirectCommandEXT (object threadgroups when the pipeline has an object function, as in Metal) */
int nvg_render_draw_mesh_indirect(struct nvg_cmd *c, const struct nvg_buffer *b, uint64_t off, const uint32_t mesh_local[3],
                                  const uint32_t object_local[3])
{
    if (!enc(c, "drawMeshThreadgroupsWithIndirectBuffer")) return -1;
    if (!b) { nvg_cmd_fail(c, -1, "an indirect mesh draw without an indirect buffer"); return -1; }
    if (off % 4 || off > b->length || b->length - off < 12) {
        nvg_cmd_fail(c, -1, "drawMeshThreadgroupsWithIndirectBuffer: offset %llu of a %llu-byte buffer", (unsigned long long)off, (unsigned long long)b->length);
        return -1;
    }
    uint32_t l[NVG_MESH_KEY_WORDS];
    if (mesh_sizes(c, mesh_local, object_size(c, object_local), l)) return -1;
    struct nvg_hz_use u = nvg_args_indirect_use(b);
    if (nvg_render_use(c, &u, 1)) return -1;
    VkCommandBuffer cb = prepare(c, 0, NULL, 0, 0, l);
    if (!cb) return -1;
    struct rcmd *x = nvg_cmd_ext(c, NVG_EXT_RENDER, NULL, NULL);
    if (!x->r->CmdDrawMeshTasksIndirectEXT) { nvg_cmd_fail(c, -1, "drawMeshThreadgroupsWithIndirectBuffer: no entry point"); return -1; }
    x->r->CmdDrawMeshTasksIndirectEXT(cb, b->buffer, off, 1, 12);
    return 0;
}

int nvg_render_set_tess_factors(struct nvg_cmd *c, const struct nvg_buffer *b, uint64_t offset, uint64_t instance_stride)
{
    struct rcmd *x = enc(c, "setTessellationFactorBuffer");
    if (!x) return -1;
    if (b && (offset % 2 || offset > b->length)) { nvg_cmd_fail(c, -1, "tessellation factor buffer offset %llu (half factors, buffer of %llu bytes)", (unsigned long long)offset, (unsigned long long)b->length); return -1; }
    if (instance_stride) { nvg_cmd_fail(c, -1, "tessellation factor instance stride %llu: per-instance factors are not supported", (unsigned long long)instance_stride); return -1; }
    x->tess_buf = b; x->tess_off = offset; x->tess_stride = instance_stride;
    return 0;
}
void nvg_render_set_tess_factor_scale(struct nvg_cmd *c, float scale)
{
    struct rcmd *x = enc(c, "setTessellationFactorScale");
    if (!x) return;
    x->tess_scale = scale; x->tess_scale_set = 1;
}

int nvg_render_draw_patches(struct nvg_cmd *c, uint32_t patch_start, uint32_t patch_count, const struct nvg_buffer *patch_index,
                            const struct nvg_buffer *cp_index, uint64_t cp_index_offset, uint32_t instances, uint32_t base_instance)
{
    struct rcmd *x = enc(c, "drawPatches");
    if (!x) return -1;
    struct nvg_render_pipeline *p = x->pipe;
    if (!p || !p->desc.tess.control_points) { nvg_cmd_fail(c, -1, "drawPatches with %s", p ? "a pipeline that is not tessellated" : "no render pipeline"); return -1; }
    if (patch_index) { nvg_cmd_fail(c, -1, "drawPatches with a patch index buffer: not supported"); return -1; }
    if (patch_start) { nvg_cmd_fail(c, -1, "drawPatches with patchStart %u: the patch numbering of a start other than 0 is not measured", patch_start); return -1; }
    const uint32_t n = p->desc.tess.control_points;
    if (patch_count > 0xffffffffu / n) { nvg_cmd_fail(c, -1, "drawPatches: %u patches of %u control points overflow", patch_count, n); return -1; }
    uint32_t isz = p->desc.tess.cp_index_type == NVG_TESS_CP_INDEX_UINT32 ? 4 : 2;
    if (cp_index) {
        if (cp_index_offset % isz) { nvg_cmd_fail(c, -1, "control point index buffer offset %llu is not a multiple of %u", (unsigned long long)cp_index_offset, isz); return -1; }
        if (cp_index_offset > cp_index->length || (uint64_t)patch_count * n > (cp_index->length - cp_index_offset) / isz) {
            nvg_cmd_fail(c, -1, "%u patches of control point indices at offset %llu read past the index buffer", patch_count, (unsigned long long)cp_index_offset);
            return -1;
        }
    }
    if (!patch_count || !instances) return 0;
    VkCommandBuffer cb = nvg_render_prepare_draw(c, NVG_PRIM_PATCH, cp_index, cp_index_offset,
                                                 p->desc.tess.cp_index_type == NVG_TESS_CP_INDEX_UINT32 ? NVG_INDEX_UINT32 : NVG_INDEX_UINT16);
    if (!cb) return -1;
    if (cp_index) x->r->CmdDrawIndexed(cb, patch_count * n, instances, 0, 0, base_instance);
    else x->r->CmdDraw(cb, patch_count * n, instances, 0, base_instance);
    return 0;
}

int nvg_render_draw_indexed(struct nvg_cmd *c, uint32_t prim, uint32_t count, uint32_t itype, const struct nvg_buffer *ib,
                            uint64_t ib_off, uint32_t instances, int32_t base_vertex, uint32_t base_instance)
{
    if (!ib) { nvg_cmd_fail(c, -1, "drawIndexedPrimitives with no index buffer"); return -1; }
    if (itype > NVG_INDEX_UINT32) { nvg_cmd_fail(c, -1, "index type %u", itype); return -1; }
    uint32_t isz = itype == NVG_INDEX_UINT32 ? 4 : 2;
    if (ib_off % isz) { nvg_cmd_fail(c, -1, "index buffer offset %llu is not a multiple of %u", (unsigned long long)ib_off, isz); return -1; }
    /* Subtraction avoids wrapping the offset plus the index span. */
    if (ib_off > ib->length || (uint64_t)count > (ib->length - ib_off) / isz) { nvg_cmd_fail(c, -1, "%u indices at offset %llu read past the index buffer", count, (unsigned long long)ib_off); return -1; }
    if (!count || !instances) return 0;
    VkCommandBuffer cb = nvg_render_prepare_draw(c, prim, ib, ib_off, itype);
    if (!cb) return -1;
    struct rcmd *x = nvg_cmd_ext(c, NVG_EXT_RENDER, NULL, NULL);
    SEMU_DRAW(x, cb, x->r->CmdDrawIndexed(cb, count, instances, 0, base_vertex, base_instance));
    return 0;
}

struct nvg_render_stats nvg_render_stats(struct nvg_cmd *c)
{
    struct rcmd *x = nvg_cmd_ext(c, NVG_EXT_RENDER, NULL, NULL);
    struct nvg_render_stats s = { 0 };
    return x ? x->st : s;
}

/* ---- indirect draws (the arguments package records them: nvg_args.h) ------------------------------------------------ */
/* Until nvg_args.c is linked, these weak definitions stand in: the use is the one an indirect buffer has, the draws fail
 * the command buffer with the reason (never a draw that silently does nothing). nvg_args.c's own replace them. */
__attribute__((weak)) struct nvg_hz_use nvg_args_indirect_use(const struct nvg_buffer *b);
__attribute__((weak)) int nvg_args_draw_indirect(struct nvg_cmd *c, VkCommandBuffer cb, const struct nvg_buffer *b, uint64_t off);
__attribute__((weak)) int nvg_args_draw_indexed_indirect(struct nvg_cmd *c, VkCommandBuffer cb, const struct nvg_buffer *b, uint64_t off);
__attribute__((weak)) struct nvg_hz_use nvg_args_indirect_use(const struct nvg_buffer *b)
{
    return (struct nvg_hz_use){ b->rid, 0, 0, 0, 0, NVG_STAGE_DRAW_INDIRECT, NVG_ACCESS_INDIRECT_COMMAND_READ, 0 };
}
__attribute__((weak)) int nvg_args_draw_indirect(struct nvg_cmd *c, VkCommandBuffer cb, const struct nvg_buffer *b, uint64_t off)
{
    (void)cb; (void)b; (void)off;
    nvg_cmd_fail(c, -1, "drawPrimitives:indirectBuffer: needs the arguments package (nvg_args.c), not linked");
    return -1;
}
__attribute__((weak)) int nvg_args_draw_indexed_indirect(struct nvg_cmd *c, VkCommandBuffer cb, const struct nvg_buffer *b, uint64_t off)
{
    (void)cb; (void)b; (void)off;
    nvg_cmd_fail(c, -1, "drawIndexedPrimitives:indirectBuffer: needs the arguments package (nvg_args.c), not linked");
    return -1;
}
__attribute__((weak)) int nvg_args_draw_indirect_n(struct nvg_cmd *c, VkCommandBuffer cb, const struct nvg_buffer *b, uint64_t off,
                                                 uint32_t count, uint32_t stride, int indexed);
__attribute__((weak)) int nvg_args_draw_indirect_n(struct nvg_cmd *c, VkCommandBuffer cb, const struct nvg_buffer *b, uint64_t off,
                                                 uint32_t count, uint32_t stride, int indexed)
{
    (void)cb; (void)b; (void)off; (void)count; (void)stride; (void)indexed;
    nvg_cmd_fail(c, -1, "executeCommandsInBuffer (GPU-encoded) needs the arguments package (nvg_args.c), not linked");
    return -1;
}
static int indirect_draw(struct nvg_cmd *c, uint32_t prim, uint32_t itype, const struct nvg_buffer *ib, uint64_t ib_off,
                         const struct nvg_buffer *b, uint64_t off)
{
    if (!enc(c, ib ? "drawIndexedPrimitives:indirectBuffer:" : "drawPrimitives:indirectBuffer:")) return -1;
    if (!b) { nvg_cmd_fail(c, -1, "an indirect draw without an indirect buffer"); return -1; }
    struct nvg_hz_use u = nvg_args_indirect_use(b);
    if (nvg_render_use(c, &u, 1)) return -1;
    VkCommandBuffer cb = nvg_render_prepare_draw(c, prim, ib, ib_off, itype);
    if (!cb) return -1;
    struct rcmd *x = nvg_cmd_ext(c, NVG_EXT_RENDER, NULL, NULL);
    int rc = 0;
    SEMU_DRAW(x, cb, if ((rc = ib ? nvg_args_draw_indexed_indirect(c, cb, b, off) : nvg_args_draw_indirect(c, cb, b, off))) return rc);
    return rc;
}
int nvg_render_draw_indirect_n(struct nvg_cmd *c, uint32_t prim, uint32_t itype, const struct nvg_buffer *ib, const struct nvg_buffer *b,
                               uint64_t off, uint32_t count, uint32_t stride)
{
    if (!enc(c, "executeCommandsInBuffer")) return -1;
    if (!b) { nvg_cmd_fail(c, -1, "an indirect draw without an indirect buffer"); return -1; }
    if (!count) return 0;
    struct nvg_hz_use u = nvg_args_indirect_use(b);
    if (nvg_render_use(c, &u, 1)) return -1;
    VkCommandBuffer cb = nvg_render_prepare_draw(c, prim, ib, 0, itype);
    if (!cb) return -1;
    struct rcmd *x = nvg_cmd_ext(c, NVG_EXT_RENDER, NULL, NULL);
    int rc = 0;
    SEMU_DRAW(x, cb, if ((rc = nvg_args_draw_indirect_n(c, cb, b, off, count, stride, ib != NULL))) return rc);
    return rc;
}
int nvg_render_draw_indirect(struct nvg_cmd *c, uint32_t primitive, const struct nvg_buffer *indirect, uint64_t offset)
{
    return indirect_draw(c, primitive, 0, NULL, 0, indirect, offset);
}
int nvg_render_draw_indexed_indirect(struct nvg_cmd *c, uint32_t primitive, uint32_t index_type, const struct nvg_buffer *index_buffer,
                                     uint64_t index_offset, const struct nvg_buffer *indirect, uint64_t offset)
{
    if (!index_buffer) { nvg_cmd_fail(c, -1, "drawIndexedPrimitives:indirectBuffer: without an index buffer"); return -1; }
    /* Indirect counts are GPU data; the binding itself still has a statically checkable type and range. */
    if (index_type > NVG_INDEX_UINT32) { nvg_cmd_fail(c, -1, "index type %u", index_type); return -1; }
    const uint32_t isz = index_type == NVG_INDEX_UINT32 ? 4 : 2;
    if (index_offset % isz) { nvg_cmd_fail(c, -1, "index buffer offset %llu is not a multiple of %u", (unsigned long long)index_offset, isz); return -1; }
    if (index_offset >= index_buffer->length || index_buffer->length - index_offset < isz) {
        nvg_cmd_fail(c, -1, "indirect index binding reads past the index buffer"); return -1;
    }
    return indirect_draw(c, primitive, index_type, index_buffer, index_offset, indirect, offset);
}

/* setVertexAmplificationCount:viewMappings: (M10) as a multiview pass: view i to slice i of every attachment and
 * viewport 0 (mappings NULL is Metal's default for that). Another routing is refused, as is a count past the pass's
 * slices. The draws recorded so far keep their own view mask (their segment ends). */
void nvg_render_set_amplification(struct nvg_cmd *c, uint32_t count, const uint32_t (*map)[2])
{
    struct rcmd *x = enc(c, "setVertexAmplificationCount");
    if (!x) return;
    uint32_t mask = 0;
    if (count > 1) {
        if (!c->d->caps.multiview || count > c->d->caps.multiview) { nvg_cmd_fail(c, -1, "vertex amplification %u: the device has %u views", count, c->d->caps.multiview); return; }
        for (uint32_t i = 0; map && i < count; i++)
            if (map[i][0] != i || map[i][1] != 0) {
                nvg_cmd_fail(c, -1, "vertex amplification view %u: render target offset %u, viewport offset %u (only view i to slice i and viewport 0 map to multiview)",
                             i, map[i][0], map[i][1]);
                return;
            }
        if (count > (x->layers ? x->layers : 1)) { nvg_cmd_fail(c, -1, "vertex amplification %u: the pass has %u slices (renderTargetArrayLength)", count, x->layers); return; }
        mask = count == 32 ? 0xffffffffu : (1u << count) - 1u;
    }
    if (mask == x->view_mask) return;
    if (x->seg) segment_end(x, 0);
    x->view_mask = mask;
}
