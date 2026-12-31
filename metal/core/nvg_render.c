/* SPDX-License-Identifier: GPL-3.0-only */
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
    /* the pool of render temporaries (stand-ins, tile-function twins, framebuffer-fetch copies) that the GPU is done with
     * (rcmd_free), kept for the next command buffer: an app that draws to its drawable beside a depth needs one every
     * frame, and with VRAM full a new one each frame is refused (No Man's Sky, reinicio21: a 1280x720 stand-in refused,
     * its command buffer failed and the game stopped) */
#define NVG_RENDER_TMP 8
    struct nvg_texture *spare[NVG_RENDER_TMP]; uint32_t nspare;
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
    PFN_vkCmdSetDepthBounds CmdSetDepthBounds; PFN_vkCmdSetDepthBoundsTestEnable CmdSetDepthBoundsTestEnable;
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
    RPA(CmdSetDepthBias); RPA(CmdSetDepthBiasEnable); RPA(CmdSetDepthBounds); RPA(CmdSetDepthBoundsTestEnable); RPA(CmdSetBlendConstants); RPA(CmdSetStencilReference);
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
/* the pool of render temporaries: a parked image whose whole description is the one asked for, or NULL */
static struct nvg_texture *tmp_take(struct rdev *r, const struct nvg_texture_desc *want)
{
    struct nvg_texture *k = NULL;
    pthread_mutex_lock(&r->mu);
    for (uint32_t i = r->nspare; i-- > 0;) {   /* newest first: what the app draws now */
        if (memcmp(&r->spare[i]->desc, want, sizeof *want)) continue;
        k = r->spare[i];
        memmove(&r->spare[i], &r->spare[i + 1], (r->nspare - i - 1) * sizeof *r->spare);
        r->nspare--;
        break;
    }
    pthread_mutex_unlock(&r->mu);
    return k;
}
/* an image the GPU is done with goes back; with the pool full the oldest one is freed */
static void tmp_give(struct nvg_device *d, struct rdev *r, struct nvg_texture *t)
{
    if (!t || !nvg_texture_destroy) return;
    struct nvg_texture *old = NULL;
    pthread_mutex_lock(&r->mu);
    if (r->nspare == NVG_RENDER_TMP) {
        old = r->spare[0];
        memmove(r->spare, r->spare + 1, (NVG_RENDER_TMP - 1) * sizeof *r->spare);
        r->nspare--;
    }
    r->spare[r->nspare++] = t;
    pthread_mutex_unlock(&r->mu);
    if (old) nvg_texture_destroy(d, old);
}
/* a temporary of exactly `want`: from the pool, else a new one (0, or the textures package's answer with its why) */
static int tmp_get(struct nvg_device *d, struct rdev *r, const struct nvg_texture_desc *want, struct nvg_texture **out,
                   char *why, size_t n)
{
    if ((*out = tmp_take(r, want))) return 0;
    if (!nvg_texture_create) { snprintf(why, n, "the textures package is not linked"); return -1; }
    return nvg_texture_create(d, want, out, why, n);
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

#include "nvg_render_pipeline.inc"
/* ---- per command buffer ------------------------------------------------------------------------------------------------ */
struct stage {
    uint64_t addr[NVG_ADDRESS_TABLE_ENTRIES];
    const struct nvg_buffer *buf[NVG_ADDRESS_TABLE_ENTRIES];
    uint64_t off[NVG_ADDRESS_TABLE_ENTRIES];
    VkBuffer bytes_buf[NVG_ADDRESS_TABLE_ENTRIES];   /* setBytes: the upload chunk and offset (vertex fetch) */
    uint64_t bytes_off[NVG_ADDRESS_TABLE_ENTRIES];
    uint32_t vstride[NVG_ADDRESS_TABLE_ENTRIES];      /* attributeStride: of the vertex stage's buffers (dynamic-stride layouts) */
    int table_dirty, bind_dirty, uses_dirty;
    /* what the packages' uses of the stage were last added for: the segment (rcmd useg), mesh or not, the hooks' stamps */
    uint64_t useg; int umesh;
    uint64_t ustamp[NVG_EXT_SLOTS];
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
enum { DYN_VIEWPORT = 1u, DYN_SCISSOR = 2u, DYN_RASTER = 4u, DYN_BLEND = 8u, DYN_DS = 16u, DYN_REF = 32u, DYN_BOUNDS = 64u, DYN_ALL = 127u };
struct att {   /* one attachment of the pass as Vulkan begins it */
    struct nvg_texture *tex, *res;
    VkImageView view, res_view;
    uint32_t load, store;
    VkClearValue clear;
    VkResolveModeFlagBits mode;
    struct nvg_hz_use use, res_use;
    uint32_t level, base, nlay;   /* the level and slices of the texture the pass renders to (framebuffer fetch copies them) */
    /* a linear colour attachment, or a resolve target that is linear or has no attachment view, drawn through a
     * stand-in (tex / res): the texture to copy back to, and the level and slice (3D: depth plane) of the resolve one */
    struct nvg_texture *linear, *res_linear;
    uint32_t res_level, res_slice;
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
    uint64_t useg;                    /* the barrier segment of uses: changes with each uses_reset, never 0 after one */
    /* state */
    struct nvg_render_pipeline *pipe;
    VkPipeline bound;
    int pipe_checked;
    uint64_t pipe_fkey;            /* fmt_key of the pipeline for this pass (valid with pipe_checked) */
    uint8_t mapped, cmap[8];   /* setColorAttachmentMap */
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
    float bounds_min, bounds_max;   /* the depth bounds test; [0, 1] is off (Metal's default) */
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
    /* the GPU is done with them: images of their own go back to the pool, views of the attachments are let go */
    for (int i = 0; i < 8; i++) tmp_give(d, r, x->tscratch[i]);
    for (int i = 0; i < 8; i++) tmp_give(d, r, x->fscratch[i]);
    for (int i = 0; i < 8; i++) if (x->fview[i] && nvg_texture_destroy) nvg_texture_destroy(d, x->fview[i]);
    for (size_t i = 0; i < x->nstandins; i++) tmp_give(d, r, x->standins[i].t);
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
    /* a new segment starts with no uses: each stage adds its own again at its next draw */
    x->useg++;
    for (int s = 0; s < NSTAGES; s++) x->s[s].uses_dirty = 1;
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

#include "nvg_render_pass.inc"
#include "nvg_render_state.inc"
#include "nvg_render_draw.inc"
