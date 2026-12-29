/* SPDX-License-Identifier: GPL-3.0-only */
/* nvg-core, package "rt": acceleration structures over VK_KHR_acceleration_structure (nvg_rt.h, README-rt.md). */
#include "nvg_rt.h"
#include "nvg_as_convert_spv.h"
#include "nvg_as_curve_boxes_spv.h"
#include "nvg_as_motion_boxes_spv.h"
#include "nvg_device_internal.h"
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RT_POOL_QUERIES 64u

struct rt_dev {                     /* the device's entry points, loaded once */
    VkPipelineLayout conv_layout; VkPipeline conv, curve, motion;
    pthread_mutex_t list_mu; struct nvg_as *list;   /* every live structure: indirect descriptors name them by resource id */
    PFN_vkCmdBindPipeline Bind; PFN_vkCmdPushConstants Push; PFN_vkCmdDispatch Dispatch;
    PFN_vkCreateAccelerationStructureKHR Create;
    PFN_vkDestroyAccelerationStructureKHR Destroy;
    PFN_vkGetAccelerationStructureBuildSizesKHR Sizes;
    PFN_vkGetAccelerationStructureDeviceAddressKHR Address;
    PFN_vkCmdBuildAccelerationStructuresKHR Build;
    PFN_vkCmdCopyAccelerationStructureKHR Copy;
    PFN_vkCmdWriteAccelerationStructuresPropertiesKHR WriteProps;
    PFN_vkCreateQueryPool CreatePool;
    PFN_vkDestroyQueryPool DestroyPool;
    PFN_vkCmdResetQueryPool ResetPool;
    PFN_vkCmdCopyQueryPoolResults CopyResults;
    atomic_uint live;               /* acceleration structures alive (B5: their bytes are the lost device's builds) */
    atomic_int hooked;
};

struct nvg_as {
    struct nvg_device *d;
    struct nvg_buffer *storage;
    uint64_t size;
    pthread_mutex_t mu;
    VkAccelerationStructureKHR handle;
    uint32_t type;                  /* 0 none yet, NVG_AS_PRIMITIVE / NVG_AS_INSTANCE */
    uint32_t built_usage, ngeom;    /* of the last build: what a refit must match */
    uint64_t nprim;
    int built;
    /* a primitive structure's query wrapper: Vulkan's ray queries traverse a top-level structure only
     * (rayQueryInitializeEXT), Metal's intersect() takes a primitive one too. One instance, identity transform, mask
     * 0xff, Metal's default winding (the flip bit, as nvg_as_convert_instance), rebuilt after every write of the
     * primitive structure; shaders get its address (nvg_as_query_storage). */
    struct nvg_as *wrap;
    struct nvg_buffer *wrap_scratch, *wrap_inst;
    /* a primitive structure's geometry intersectionFunctionTableOffsets, added to the offset of every instance of it:
     * first geometry's offset | per-geometry step (0 or 1) << 23 (air2nvvm's intersectTable reads it back) */
    uint32_t geo;
    struct nvg_as *next, **prev;    /* rt_dev's list of live structures */
    /* curve geometries: the boxes the kernel writes (read by this and later refits) and the table intersection reads */
    struct nvg_buffer *curve_boxes, *curve_table, *curve_array, *data, *moving;   /* array: instance structures over curves
                                                                                   * or primitive data; moving: motion instances' list */
    uint32_t table_geoms;                                       /* geometries curve_table was built for */
};

struct convert_push { uint64_t src, dst, table, live, curves; uint32_t count, stride, mode, nblas, base, pad; uint64_t motion; };
struct curve_push { uint64_t points, radii, indices, boxes; uint32_t point_stride, radius_stride, flags, count; };
enum { CONV_ROW_MAJOR = 1, CONV_USER_ID = 2, CONV_MATRIX = 4, CONV_INDIRECT = 8, CONV_MOTION = 16, CONV_COMPONENT = 32 };
/* the conversion kernel (nvg_as_convert.comp): push constants only, every buffer by address */
static void convert_destroy(struct nvg_device *d, struct rt_dev *r)
{
    PFN_vkDestroyPipeline pipe = (PFN_vkDestroyPipeline)nvg_dev_proc(d, "vkDestroyPipeline");
    PFN_vkDestroyPipelineLayout lay = (PFN_vkDestroyPipelineLayout)nvg_dev_proc(d, "vkDestroyPipelineLayout");
    if (r->conv) pipe(d->dev, r->conv, NULL);
    if (r->curve) pipe(d->dev, r->curve, NULL);
    r->curve = VK_NULL_HANDLE;
    if (r->motion) pipe(d->dev, r->motion, NULL);
    r->motion = VK_NULL_HANDLE;
    if (r->conv_layout) lay(d->dev, r->conv_layout, NULL);
    r->conv = VK_NULL_HANDLE; r->conv_layout = VK_NULL_HANDLE;
}
static int convert_make(struct nvg_device *d, struct rt_dev *r)
{
    PFN_vkCreateShaderModule mod_make = (PFN_vkCreateShaderModule)nvg_dev_proc(d, "vkCreateShaderModule");
    PFN_vkDestroyShaderModule mod_free = (PFN_vkDestroyShaderModule)nvg_dev_proc(d, "vkDestroyShaderModule");
    PFN_vkCreatePipelineLayout lay = (PFN_vkCreatePipelineLayout)nvg_dev_proc(d, "vkCreatePipelineLayout");
    PFN_vkCreateComputePipelines make = (PFN_vkCreateComputePipelines)nvg_dev_proc(d, "vkCreateComputePipelines");
    if (!mod_make || !mod_free || !lay || !make) return -1;
    VkPushConstantRange pr = { VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(struct convert_push) };
    VkPipelineLayoutCreateInfo li = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, NULL, 0, 0, NULL, 1, &pr };
    if (lay(d->dev, &li, NULL, &r->conv_layout)) return -1;
    const struct { const uint32_t *code; size_t size; VkPipeline *out; } k[3] = {
        { nvg_as_convert_spv, sizeof nvg_as_convert_spv, &r->conv },
        { nvg_as_curve_boxes_spv, sizeof nvg_as_curve_boxes_spv, &r->curve },
        { nvg_as_motion_boxes_spv, sizeof nvg_as_motion_boxes_spv, &r->motion },
    };
    for (int n = 0; n < 3; n++) {
        VkShaderModuleCreateInfo mi = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, NULL, 0, k[n].size, k[n].code };
        VkShaderModule m;
        if (mod_make(d->dev, &mi, NULL, &m)) return -1;
        VkComputePipelineCreateInfo ci = { VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO, NULL, 0,
            { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_COMPUTE_BIT, m, "main", NULL },
            r->conv_layout, VK_NULL_HANDLE, 0 };
        VkResult res = make(d->dev, VK_NULL_HANDLE, 1, &ci, NULL, k[n].out);
        mod_free(d->dev, m, NULL);
        if (res) return -1;
    }
    return 0;
}
static int rt_fns(struct nvg_device *d, struct rt_dev *r)
{
#define L(f, n) (r->f = (PFN_vk##n)nvg_dev_proc(d, "vk" #n))
    L(Create, CreateAccelerationStructureKHR); L(Destroy, DestroyAccelerationStructureKHR);
    L(Sizes, GetAccelerationStructureBuildSizesKHR); L(Address, GetAccelerationStructureDeviceAddressKHR);
    L(Build, CmdBuildAccelerationStructuresKHR); L(Copy, CmdCopyAccelerationStructureKHR);
    L(WriteProps, CmdWriteAccelerationStructuresPropertiesKHR); L(CreatePool, CreateQueryPool);
    L(DestroyPool, DestroyQueryPool); L(ResetPool, CmdResetQueryPool); L(CopyResults, CmdCopyQueryPoolResults);
    L(Bind, CmdBindPipeline); L(Push, CmdPushConstants); L(Dispatch, CmdDispatch);
#undef L
    if (!r->Create || !r->Destroy || !r->Sizes || !r->Address || !r->Build || !r->Copy || !r->WriteProps || !r->CreatePool ||
        !r->DestroyPool || !r->ResetPool || !r->CopyResults ||
        !r->Bind || !r->Push || !r->Dispatch) return -1;
    return convert_make(d, r);
}
static void *rt_make(struct nvg_device *d)
{
    struct rt_dev *r = calloc(1, sizeof *r);
    if (!r) return NULL;
    if (rt_fns(d, r)) { convert_destroy(d, r); free(r); return NULL; }
    atomic_init(&r->live, 0); atomic_init(&r->hooked, 0);
    pthread_mutex_init(&r->list_mu, NULL);
    return r;
}
/* ---- B5: an acceleration structure is a build of the lost device (its layout in memory is the driver's, and Vulkan
 * gives no promise for another device's): a rebuild with one alive is refused, never assumed to work */
static int rb_can(struct nvg_device *d, void *p, char *why, size_t n)
{
    (void)d;
    struct rt_dev *r = p;
    unsigned k = atomic_load(&r->live);
    if (k) { snprintf(why, n, "%u acceleration structures (builds of the lost device)", k); return 0; }
    return 1;
}
static void rb_detach(struct nvg_device *d, void *p);
static int rb_attach(struct nvg_device *d, void *p) { return rt_fns(d, p); }
static void rt_free(struct nvg_device *d, void *p) { struct rt_dev *r = p; convert_destroy(d, r); pthread_mutex_destroy(&r->list_mu); free(r); }
static struct rt_dev *rt_get(struct nvg_device *d)
{
    if (!d->caps.accel_struct) return NULL;
    struct rt_dev *r = nvg_dev_ext(d, NVG_EXT_RT, rt_make, rt_free);
    if (r && !atomic_load(&r->hooked) && !atomic_exchange(&r->hooked, 1)) nvg_dev_ext_rebuild(d, NVG_EXT_RT, rb_can, rb_detach, rb_attach);
    return r;
}
int nvg_rt_supported(const struct nvg_device *d) { return d && d->caps.accel_struct && d->caps.ray_query; }

/* ---- pure helpers ---------------------------------------------------------------------------------------------------- */
size_t nvg_as_instance_size(uint32_t type) { return type == NVG_AS_INSTANCE_DEFAULT ? 64 : type == NVG_AS_INSTANCE_USER_ID ? 68 : type == NVG_AS_INSTANCE_INDIRECT ? 72 :
    type == NVG_AS_INSTANCE_MOTION ? 44 : type == NVG_AS_INSTANCE_INDIRECT_MOTION ? 48 : 0; }

void nvg_as_convert_matrix(const float *m, uint32_t row_major, float *vk)
{
    if (row_major) { memcpy(vk, m, 12 * sizeof(float)); return; }
    for (unsigned c = 0; c < 4; c++)
        for (unsigned r = 0; r < 3; r++) vk[r * 4 + c] = m[c * 3 + r];
}

/* ---- the command buffer's state: query pools ------------------------------------------------- */
struct rt_cmd {
    struct rt_dev *rt;
    VkQueryPool *pool; unsigned npools, cappools, used;   /* pools grow: no cap of our own */   /* used: queries taken in the last pool */
};

static void rb_detach(struct nvg_device *d, void *p)
{
    convert_destroy(d, p);
    pthread_mutex_lock(&d->mu);
    for (struct nvg_cmd *c = d->cmds; c; c = c->cnext) {   /* query pools of command buffers held across the loss */
        struct rt_cmd *x = c->ext[NVG_EXT_RT];
        if (!x) continue;
        for (unsigned i = 0; x->rt && i < x->npools; i++) x->rt->DestroyPool(d->dev, x->pool[i], NULL);
        x->npools = 0; x->used = 0;
    }
    pthread_mutex_unlock(&d->mu);
}
static void *rtc_make(struct nvg_cmd *c) { (void)c; return calloc(1, sizeof(struct rt_cmd)); }
static void rtc_release(struct nvg_cmd *c, void *p)
{
    struct rt_cmd *x = p;
    for (unsigned i = 0; x->rt && i < x->npools; i++) x->rt->DestroyPool(c->d->dev, x->pool[i], NULL);
    free(x->pool); free(x);
}
static struct rt_cmd *rtc_get(struct nvg_cmd *c)
{
    struct rt_cmd *x = nvg_cmd_ext(c, NVG_EXT_RT, rtc_make, rtc_release);
    if (!x) { nvg_cmd_fail(c, VK_ERROR_OUT_OF_HOST_MEMORY, "out of memory"); return NULL; }
    if (!x->rt && !(x->rt = rt_get(c->d))) { nvg_cmd_fail(c, -1, "ray tracing is not enabled on this device"); return NULL; }
    return x;
}
/* ---- descriptors to Vulkan's --------------------------------------------------------------------------------------- */
struct vkfmt { uint32_t metal; VkFormat vk; uint32_t bytes, comp; };
static const struct vkfmt vk_formats[] = {
    { NVG_AS_VF_FLOAT3, VK_FORMAT_R32G32B32_SFLOAT, 12, 4 }, { NVG_AS_VF_FLOAT2, VK_FORMAT_R32G32_SFLOAT, 8, 4 },
    { NVG_AS_VF_HALF4, VK_FORMAT_R16G16B16A16_SFLOAT, 8, 2 },
    { NVG_AS_VF_HALF3, VK_FORMAT_R16G16B16A16_SFLOAT, 6, 2 },   /* the hardware ignores w */ { NVG_AS_VF_HALF2, VK_FORMAT_R16G16_SFLOAT, 4, 2 },
    { NVG_AS_VF_SHORT4N, VK_FORMAT_R16G16B16A16_SNORM, 8, 2 }, { NVG_AS_VF_SHORT2N, VK_FORMAT_R16G16_SNORM, 4, 2 },
};
static const struct vkfmt *fmt_of(uint32_t metal)
{
    for (size_t i = 0; i < sizeof vk_formats / sizeof *vk_formats; i++) if (vk_formats[i].metal == metal) return &vk_formats[i];
    return NULL;
}

/* before the geometry table, one per geometry in reverse order: the structure's primitive data (lower_rt.cpp reads it) */
struct data_entry { uint64_t address; uint32_t stride, pad; };
struct geoms {
    int curves;               /* an instance build over structures with curves */
    struct curve_push *curve; size_t ncurve, capcurve;   /* boxes: offsets into the structure's box buffer */
    uint64_t curve_box_bytes; struct nvg_as_curve_entry *entry;
    /* primitive data: what to copy where in the structure's data buffer */
    struct data_copy { const struct nvg_buffer *src; uint64_t from, to, size; uint32_t geometry, stride;
                       struct motion_head { float start, end; uint32_t keys, key_bytes; } head; } *data;   /* src NULL: head */ size_t ndata, capdata;
    uint64_t data_bytes;
    struct convert_push *conv; size_t nconv, capconv;
    VkAccelerationStructureGeometryKHR *g;
    VkAccelerationStructureBuildRangeInfoKHR *range;
    uint32_t *prims;
    uint32_t n;
    uint64_t nprim;
    struct nvg_hz_use *use; size_t nuse, capuse;      /* the hazard uses of what the build reads */
    VkBuildAccelerationStructureFlagsKHR flags;
};
static void geoms_free(struct geoms *g) { free(g->g); free(g->range); free(g->prims); free(g->use); free(g->conv); free(g->curve); free(g->entry); free(g->data); memset(g, 0, sizeof *g); }
static int conv_add(struct geoms *g, struct convert_push p)
{
    if (g->nconv == g->capconv && nvg_grow((void **)&g->conv, &g->capconv, g->nconv + 1, sizeof *g->conv)) return -1;
    g->conv[g->nconv++] = p;
    return 0;
}
static void barrier_all(struct nvg_cmd *c, uint64_t stage, uint64_t access)
{
    VkMemoryBarrier2 mb = { VK_STRUCTURE_TYPE_MEMORY_BARRIER_2, NULL, stage, access, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
                            VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT };
    VkDependencyInfo di = { VK_STRUCTURE_TYPE_DEPENDENCY_INFO, NULL, 0, 1, &mb, 0, NULL, 0, NULL };
    c->d->qf.CmdPipelineBarrier2(nvg_cb_vk(c->cb), &di);
}
static void header_fill(struct nvg_cmd *c, const struct nvg_as *a, uint64_t curves, uint64_t moving)
{
    const uint32_t words[4] = { (uint32_t)curves, (uint32_t)(curves >> 32), (uint32_t)moving, (uint32_t)(moving >> 32) };
    for (uint32_t i = 0; i < 4; i++) c->d->vk.CmdFillBuffer(nvg_cb_vk(c->cb), a->storage->buffer, 4 * i, 4, words[i]);
}
/* records the conversions of a build; the build reads their results */
static void convert_record(struct nvg_cmd *c, struct rt_dev *rt, const struct geoms *g)
{
    if (!g->nconv) return;
    VkCommandBuffer cb = nvg_cb_vk(c->cb);
    rt->Bind(cb, VK_PIPELINE_BIND_POINT_COMPUTE, rt->conv);
    c->bound = VK_NULL_HANDLE;              /* the compute encoder binds its own again */
    const uint32_t most = 65535u * 64u;
    for (size_t i = 0; i < g->nconv; i++)
        for (uint32_t done = 0; done < g->conv[i].count; ) {
            struct convert_push p = g->conv[i];
            p.count = g->conv[i].count - done < most ? g->conv[i].count - done : most;
            p.base = done; p.src += (uint64_t)done * p.stride; p.dst += (uint64_t)done * 64u;
            rt->Push(cb, rt->conv_layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof p, &p);
            rt->Dispatch(cb, (p.count + 63u) / 64u, 1, 1);
            done += p.count;
        }
    VkMemoryBarrier2 mb = { VK_STRUCTURE_TYPE_MEMORY_BARRIER_2, NULL, NVG_STAGE_COMPUTE_SHADER, NVG_ACCESS_SHADER_WRITE,
                            NVG_STAGE_AS_BUILD, NVG_ACCESS_SHADER_READ | NVG_ACCESS_AS_READ };
    VkDependencyInfo di = { VK_STRUCTURE_TYPE_DEPENDENCY_INFO, NULL, 0, 1, &mb, 0, NULL, 0, NULL };
    c->d->qf.CmdPipelineBarrier2(cb, &di);
}
static int use_add(struct geoms *g, const struct nvg_buffer *b, uint64_t stages, uint64_t access)
{
    if (!b) return 0;
    if (g->nuse == g->capuse && nvg_grow((void **)&g->use, &g->capuse, g->nuse + 1, sizeof *g->use)) return -1;
    g->use[g->nuse++] = (struct nvg_hz_use){ b->rid, 0, 0, 0, 0, stages, access, 0 };
    return 0;
}
/* the structure's per-geometry table and its copy of the primitive data (curves or primitive data) */
static int table_prepare(struct nvg_cmd *c, struct nvg_as *a, struct geoms *g)
{
    if (a->curve_table && a->table_geoms != g->n) { nvg_buffer_destroy(c->d, a->curve_table); a->curve_table = NULL; }
    if (a->data && a->data->length < g->data_bytes) { nvg_buffer_destroy(c->d, a->data); a->data = NULL; }
    if (!g->data_bytes && a->data) { nvg_buffer_destroy(c->d, a->data); a->data = NULL; }
    if ((!a->curve_table && nvg_buffer_create(c->d, g->n * (sizeof(struct data_entry) + sizeof *g->entry), NVG_STORAGE_SHARED, &a->curve_table)) ||
        (g->data_bytes && !a->data && nvg_buffer_create(c->d, g->data_bytes, NVG_STORAGE_PRIVATE, &a->data))) {
        nvg_cmd_fail(c, VK_ERROR_OUT_OF_DEVICE_MEMORY, "geometry table and %llu bytes of primitive data", (unsigned long long)g->data_bytes);
        return -1;
    }
    a->table_geoms = (uint32_t)g->n;
    struct data_entry *end = (struct data_entry *)a->curve_table->contents + g->n;   /* geometry g: end[g.n - 1 - g] */
    memset(a->curve_table->contents, 0, g->n * sizeof *end);
    for (size_t i = 0; i < g->n; i++)   /* moving triangles: their offsets in the data buffer become addresses */
        if (g->entry[i].flags & NVG_AS_MOTION) {
            g->entry[i].points += a->data->address;
            if (g->entry[i].indices) g->entry[i].indices += a->data->address;
            if (g->entry[i].flags & NVG_AS_MOTION_CURVES) g->entry[i].radii += a->data->address;
        }
    for (size_t i = 0, k = 0; i < g->n; i++)
        if (g->entry[i].flags) {
            if (g->entry[i].flags & NVG_AS_MOTION) {
                g->curve[k].points = g->entry[i].points; g->curve[k].radii = g->entry[i].radii; g->curve[k].indices = g->entry[i].indices;
            }
            k++;
        }
    for (size_t i = 0; i < g->ndata; i++)
        if (g->data[i].geometry != UINT32_MAX)
            ((struct data_entry *)end)[-1 - (ptrdiff_t)g->data[i].geometry] = (struct data_entry){ a->data->address + g->data[i].to, g->data[i].stride, 0 };
    memcpy(end, g->entry, g->n * sizeof *g->entry);
    for (size_t i = 0; i < g->ndata; i++)
        if (use_add(g, g->data[i].src, VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT)) goto oom;
    if (g->ndata && use_add(g, a->data, VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT)) goto oom;
    return 0;
oom:
    nvg_cmd_fail(c, VK_ERROR_OUT_OF_HOST_MEMORY, "out of memory");
    return -1;
}
static void data_record(struct nvg_cmd *c, const struct nvg_as *a, const struct geoms *g)
{
    if (!g->ndata) return;
    VkCommandBuffer cb = nvg_cb_vk(c->cb);
    for (size_t i = 0; i < g->ndata; i++) {
        VkBufferCopy r = { g->data[i].from, g->data[i].to, g->data[i].size };
        VkBuffer src;
        if (g->data[i].src) src = g->data[i].src->buffer;
        else {   /* the header before a moving geometry's keyframes */
            void *cpu; VkDeviceAddress at; uint64_t off;
            if (nvg_cmd_upload(c, 16, 16, &cpu, &src, &off, &at)) { nvg_cmd_fail(c, VK_ERROR_OUT_OF_HOST_MEMORY, "upload memory"); return; }
            memcpy(cpu, &g->data[i].head, sizeof g->data[i].head);
            r.srcOffset = off;
        }
        c->d->vk.CmdCopyBuffer(cb, src, a->data->buffer, 1, &r);
    }
    VkMemoryBarrier2 mb = { VK_STRUCTURE_TYPE_MEMORY_BARRIER_2, NULL, VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                            VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT };
    VkDependencyInfo di = { VK_STRUCTURE_TYPE_DEPENDENCY_INFO, NULL, 0, 1, &mb, 0, NULL, 0, NULL };
    c->d->qf.CmdPipelineBarrier2(cb, &di);
}

/* the structure's box buffer; the dispatches and the build's box addresses point into it */
static int curve_prepare(struct nvg_cmd *c, struct nvg_as *a, struct geoms *g)
{
    if (a->curve_boxes && a->curve_boxes->length < g->curve_box_bytes) { nvg_buffer_destroy(c->d, a->curve_boxes); a->curve_boxes = NULL; }
    if (!a->curve_boxes && nvg_buffer_create(c->d, g->curve_box_bytes, NVG_STORAGE_PRIVATE, &a->curve_boxes)) {
        nvg_cmd_fail(c, VK_ERROR_OUT_OF_DEVICE_MEMORY, "curve boxes of %llu bytes", (unsigned long long)g->curve_box_bytes);
        return -1;
    }
    for (size_t i = 0, k = 0; i < g->n; i++)
        if (g->entry[i].flags) {
            g->g[i].geometry.aabbs.data.deviceAddress += a->curve_boxes->address;
            g->curve[k++].boxes += a->curve_boxes->address;
        }
    if (use_add(g, a->curve_boxes, NVG_STAGE_AS_BUILD | NVG_STAGE_COMPUTE_SHADER, NVG_ACCESS_SHADER_READ | NVG_ACCESS_SHADER_WRITE)) {
        nvg_cmd_fail(c, VK_ERROR_OUT_OF_HOST_MEMORY, "out of memory");
        return -1;
    }
    return 0;
}
static void curve_record(struct nvg_cmd *c, struct rt_dev *rt, const struct geoms *g)
{
    if (!g->ncurve) return;
    VkCommandBuffer cb = nvg_cb_vk(c->cb);
    c->bound = VK_NULL_HANDLE;
    for (size_t i = 0; i < g->ncurve; i++) {   /* segment counts are bounded by the device's maximum primitives */
        rt->Bind(cb, VK_PIPELINE_BIND_POINT_COMPUTE,
                 (g->curve[i].flags & (NVG_AS_MOTION | NVG_AS_MOTION_CURVES)) == NVG_AS_MOTION ? rt->motion : rt->curve);
        rt->Push(cb, rt->conv_layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof g->curve[i], &g->curve[i]);
        rt->Dispatch(cb, (g->curve[i].count + 63u) / 64u, 1, 1);
    }
    VkMemoryBarrier2 mb = { VK_STRUCTURE_TYPE_MEMORY_BARRIER_2, NULL, NVG_STAGE_COMPUTE_SHADER, NVG_ACCESS_SHADER_WRITE,
                            NVG_STAGE_AS_BUILD, NVG_ACCESS_SHADER_READ };
    VkDependencyInfo di = { VK_STRUCTURE_TYPE_DEPENDENCY_INFO, NULL, 0, 1, &mb, 0, NULL, 0, NULL };
    c->d->qf.CmdPipelineBarrier2(cb, &di);
}
VkDeviceAddress nvg_as_curve_table(const struct nvg_as *a)
{ return a->curve_table ? a->curve_table->address + a->table_geoms * sizeof(struct data_entry) : 0; }
static int in_buffer(const struct nvg_buffer *b, uint64_t off, uint64_t len) { return b && off <= b->length && len <= b->length - off; }

/* a curve geometry's basis and strides: 0 with the element sizes and strides, or -1 with why said */
static int curve_check(const struct nvg_as_geometry *s, uint32_t i, uint32_t *es, uint32_t *rs, uint32_t *ps, uint32_t *ss,
                       char *why, size_t n)
{
    const uint32_t fl = s->curve_flags, pts = fl >> 2 & 7u, basis = fl & 3u;
    *es = fl & 256u ? 2u : 4u; *rs = fl & 512u ? 2u : 4u;
    *ps = s->points_stride ? s->points_stride : 3 * *es; *ss = s->radii_stride ? s->radii_stride : *rs;
    if (pts < 2 || pts > 4 || (basis == 2 && pts != 2) || (basis != 2 && pts == 2) || (basis == 1 && pts != 4)) {
        nvg_say(why, n, "geometry %u: basis %u does not go with %u control points per segment", i, basis, pts); return -1;
    }
    if (*ps < 3 * *es || *ps % *es || *ss < *rs || *ss % *rs) { nvg_say(why, n, "geometry %u: curve strides %u and %u", i, *ps, *ss); return -1; }
    return 0;
}
/* a motion geometry (nvg_rt.h): a box per primitive, and for a build the copies of its keyframes and its table entry.
 * 0, or -1 with why said */
static int motion_geometry(struct geoms *o, const struct nvg_as_desc *desc, const struct nvg_as_geometry *s, uint32_t i, uint32_t ng,
                           int build, VkAccelerationStructureGeometryKHR *g, char *why, size_t n)
{
    g->geometryType = VK_GEOMETRY_TYPE_AABBS_KHR;
    if (s->kind != NVG_AS_GEOM_MOTION_BOXES) g->flags |= VK_GEOMETRY_NO_DUPLICATE_ANY_HIT_INVOCATION_BIT_KHR;
    g->geometry.aabbs = (VkAccelerationStructureGeometryAabbsDataKHR){
        VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_AABBS_DATA_KHR, NULL, { 0 }, 24 };
    if (!build) return 0;
    if (!s->count) { nvg_say(why, n, "geometry %u: no primitives", i); return -1; }
    if (s->keys < 2 || s->keys > 64 || !s->key_vertex || !s->key_offset) { nvg_say(why, n, "geometry %u: %u keyframes", i, s->keys); return -1; }
    uint32_t stride = 0, flags = NVG_AS_MOTION | (desc->motion_vanish & (NVG_AS_MOTION_VANISH_START | NVG_AS_MOTION_VANISH_END));
    uint32_t radius_stride = 0;
    uint64_t bytes = 0, radius_bytes = 0, index_bytes = 0, align = 4;
    if (s->kind == NVG_AS_GEOM_MOTION_TRIANGLES) {
        const struct vkfmt *f = fmt_of(s->vertex_format);
        const int half = s->vertex_format == NVG_AS_VF_HALF3 || s->vertex_format == NVG_AS_VF_HALF4;
        if (!f || (!half && s->vertex_format != NVG_AS_VF_FLOAT3)) { nvg_say(why, n, "geometry %u: moving triangles take Float3, Half3 or Half4 vertices", i); return -1; }
        stride = s->vertex_stride ? s->vertex_stride : f->bytes; align = f->comp;
        if (stride < f->bytes || stride % f->comp || s->index_type > 1) { nvg_say(why, n, "geometry %u: vertex stride %u or index type %u", i, stride, s->index_type); return -1; }
        /* Metal gives no vertex count for indexed geometry: what fits after every keyframe's offset (keyframes often
         * share one buffer, so one keyframe's room would take in the next ones) */
        uint64_t verts = s->vertex_count ? s->vertex_count : !s->index ? 3ull * s->count : UINT64_MAX;
        for (uint32_t k = 0; !s->vertex_count && s->index && k < s->keys; k++) {
            const struct nvg_buffer *b = s->key_vertex[k];
            const uint64_t fit = b && b->length >= s->key_offset[k] + f->bytes ? (b->length - s->key_offset[k] - f->bytes) / stride + 1 : 0;
            if (fit < verts) verts = fit;
        }
        if (!verts) { nvg_say(why, n, "geometry %u: no vertices", i); return -1; }
        bytes = (verts - 1) * stride + f->bytes;
        if (s->index) index_bytes = 3ull * s->count * (s->index_type ? 4 : 2);
        flags |= (half ? NVG_AS_MOTION_HALF : 0) | (s->index && s->index_type ? NVG_AS_MOTION_INDEX32 : 0) | (s->opaque ? NVG_AS_MOTION_OPAQUE : 0);
    } else if (s->kind == NVG_AS_GEOM_MOTION_BOXES) {
        stride = s->boxes_stride ? s->boxes_stride : 24; align = 8;
        if (stride < 24 || stride % 8) { nvg_say(why, n, "geometry %u: bounding box stride %u (a multiple of 8, at least 24)", i, stride); return -1; }
        bytes = (uint64_t)(s->count - 1) * stride + 24;
        flags |= NVG_AS_MOTION_BOXES;
    } else {
        uint32_t es, rs;
        if (curve_check(s, i, &es, &rs, &stride, &radius_stride, why, n)) return -1;
        if (!s->vertex_count || !s->key_radii || !s->radii_key_offset) { nvg_say(why, n, "geometry %u: moving curves need a control point count and radius keyframes", i); return -1; }
        bytes = (uint64_t)(s->vertex_count - 1) * stride + 3 * es;
        radius_bytes = (uint64_t)(s->vertex_count - 1) * radius_stride + rs;
        const uint32_t is = s->curve_flags & 1024u ? 4u : 2u;
        if (!s->index) { nvg_say(why, n, "geometry %u: curves without an index buffer", i); return -1; }
        index_bytes = (uint64_t)s->count * is;
        flags |= s->curve_flags | NVG_AS_MOTION_CURVES;
        align = es;
    }
    /* a keyframe's block in the structure's copy: points or vertices or boxes, then radii */
    const uint64_t radii_at = (bytes + 15) & ~15ull, key_bytes = radii_at + ((radius_bytes + 15) & ~15ull);
    if (key_bytes > UINT32_MAX) { nvg_say(why, n, "geometry %u: keyframes of %llu bytes", i, (unsigned long long)key_bytes); return -1; }
    if (!o->entry && !(o->entry = calloc(ng, sizeof *o->entry))) goto oom;
    if (nvg_grow((void **)&o->data, &o->capdata, o->ndata + 2 * s->keys + 3, sizeof *o->data)) goto oom;
    uint64_t head_at = o->data_bytes;
    if (s->kind == NVG_AS_GEOM_MOTION_TRIANGLES && s->transform) {   /* [matrix][header][keyframes] */
        if (!in_buffer(s->transform, s->transform_offset, 48) || (s->transform->address + s->transform_offset) & 3) {
            nvg_say(why, n, "geometry %u: transformation matrix outside its buffer or not aligned to 4", i); return -1;
        }
        o->data[o->ndata++] = (struct data_copy){ s->transform, s->transform_offset, head_at, 48, UINT32_MAX, 0, { 0, 0, 0, 0 } };
        flags |= NVG_AS_MOTION_TRANSFORM | (s->transform_row_major ? NVG_AS_MOTION_ROW_MAJOR : 0);
        head_at += 48;
    }
    const uint64_t keys_at = head_at + 16;
    o->data[o->ndata++] = (struct data_copy){ NULL, 0, head_at, 16, UINT32_MAX, 0,
                                              { desc->motion_start, desc->motion_end, s->keys, (uint32_t)key_bytes } };
    for (uint32_t k = 0; k < s->keys; k++) {
        if (!s->key_vertex[k] || !in_buffer(s->key_vertex[k], s->key_offset[k], bytes) || (s->key_vertex[k]->address + s->key_offset[k]) % align) {
            nvg_say(why, n, "geometry %u: keyframe %u outside its buffer or not aligned", i, k); return -1;
        }
        o->data[o->ndata++] = (struct data_copy){ s->key_vertex[k], s->key_offset[k], keys_at + k * key_bytes, bytes, UINT32_MAX, 0, { 0, 0, 0, 0 } };
        if (radius_bytes) {
            if (!s->key_radii[k] || !in_buffer(s->key_radii[k], s->radii_key_offset[k], radius_bytes)) { nvg_say(why, n, "geometry %u: radius keyframe %u outside its buffer", i, k); return -1; }
            o->data[o->ndata++] = (struct data_copy){ s->key_radii[k], s->radii_key_offset[k], keys_at + k * key_bytes + radii_at, radius_bytes, UINT32_MAX, 0, { 0, 0, 0, 0 } };
        }
    }
    uint64_t end = keys_at + s->keys * key_bytes, index_at = 0;
    if (index_bytes) {
        if (!in_buffer(s->index, s->index_offset, index_bytes)) { nvg_say(why, n, "geometry %u: indices outside their buffer", i); return -1; }
        index_at = end;
        o->data[o->ndata++] = (struct data_copy){ s->index, s->index_offset, index_at, index_bytes, UINT32_MAX, 0, { 0, 0, 0, 0 } };
        end += index_bytes;
    }
    o->data_bytes = (end + 255) & ~255ull;
    /* offsets until table_prepare adds the data buffer's address */
    if (s->kind == NVG_AS_GEOM_MOTION_CURVES) o->entry[i] = (struct nvg_as_curve_entry){ keys_at, keys_at + radii_at, index_at, stride, radius_stride, flags, s->count };
    else o->entry[i] = (struct nvg_as_curve_entry){ keys_at, key_bytes, index_at, stride, s->keys, flags, s->count };
    if (o->ncurve == o->capcurve && nvg_grow((void **)&o->curve, &o->capcurve, o->ncurve + 1, sizeof *o->curve)) goto oom;
    o->curve[o->ncurve++] = (struct curve_push){ keys_at, o->entry[i].radii, index_at, o->curve_box_bytes, stride, o->entry[i].radius_stride, flags, s->count };
    g->geometry.aabbs.data.deviceAddress = o->curve_box_bytes;   /* patched once the box buffer exists */
    o->curve_box_bytes += ((uint64_t)s->count * 24 + 255) & ~255ull;
    return 0;
oom:
    nvg_say(why, n, "out of memory");
    return -1;
}

/* c == NULL: a size query (no addresses, no conversions) */
/* indirect descriptors name a primitive structure by its resource id (the query address): the built ones alive now,
 * sorted by id, for the conversion kernel to search */
struct live { uint64_t id, address, curve; uint32_t geo, pad; };
static int live_cmp(const void *a, const void *b)
{
    const uint64_t x = ((const struct live *)a)->id, y = ((const struct live *)b)->id;
    return x < y ? -1 : x > y;
}
static int live_table(struct nvg_cmd *c, struct geoms *o, VkDeviceAddress *address, uint32_t *count, int *curves)
{
    struct rt_dev *rt = rt_get(c->d);
    uint32_t n = 0, k = 0;
    int rc = -1;
    pthread_mutex_lock(&rt->list_mu);
    for (struct nvg_as *a = rt->list; a; a = a->next) n += a->type == NVG_AS_PRIMITIVE && a->built && a->wrap;
    void *cpu; VkBuffer b; uint64_t off;
    if (nvg_cmd_upload(c, (n ? n : 1) * (uint32_t)sizeof(struct live), 16, &cpu, &b, &off, address)) goto done;
    struct live *t = cpu;
    for (struct nvg_as *a = rt->list; a && k < n; a = a->next) {
        if (!(a->type == NVG_AS_PRIMITIVE && a->built && a->wrap)) continue;
        t[k++] = (struct live){ nvg_as_query_address(a), nvg_as_address(a), nvg_as_curve_table(a), a->geo, 0 };
        if (a->curve_table) { *curves = 1; if (use_add(o, a->curve_table, NVG_STAGE_AS_BUILD, NVG_ACCESS_SHADER_READ)) goto done; }
        if (use_add(o, a->storage, NVG_STAGE_AS_BUILD, NVG_ACCESS_AS_READ)) goto done;
    }
    qsort(t, k, sizeof *t, live_cmp);
    *count = k;
    rc = 0;
done:
    pthread_mutex_unlock(&rt->list_mu);
    return rc;
}
static int geoms_make(struct nvg_cmd *c, struct nvg_device *d, const struct nvg_as_desc *desc, struct geoms *o, char *why, size_t n)
{
    memset(o, 0, sizeof *o);
    const struct nvg_device_caps *cap = &d->caps;
    o->flags = VK_BUILD_ACCELERATION_STRUCTURE_ALLOW_COMPACTION_BIT_KHR |
               (desc->usage & NVG_AS_USAGE_REFIT ? VK_BUILD_ACCELERATION_STRUCTURE_ALLOW_UPDATE_BIT_KHR : 0) |
               (desc->usage & NVG_AS_USAGE_PREFER_FAST_BUILD ? VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_BUILD_BIT_KHR
                                                             : VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR);
    if (desc->usage & ~7u) { nvg_say(why, n, "unknown acceleration structure usage 0x%x", desc->usage); return -1; }
    if (c && !rtc_get(c)) { nvg_say(why, n, "%s", nvg_cmd_error_text(c) ? nvg_cmd_error_text(c) : "command buffer state"); return -1; }
    uint32_t ng = desc->type == NVG_AS_INSTANCE ? 1 : desc->ngeom;
    if (desc->type != NVG_AS_PRIMITIVE && desc->type != NVG_AS_INSTANCE) { nvg_say(why, n, "acceleration structure type %u", desc->type); return -1; }
    if (!ng || (desc->type == NVG_AS_PRIMITIVE && !desc->geom)) { nvg_say(why, n, "no geometry"); return -1; }
    if (ng > cap->as_max_geometries) { nvg_say(why, n, "%u geometries, the device builds %u", ng, cap->as_max_geometries); return -1; }
    o->g = calloc(ng, sizeof *o->g); o->range = calloc(ng, sizeof *o->range); o->prims = calloc(ng, sizeof *o->prims);
    if (!o->g || !o->range || !o->prims) { nvg_say(why, n, "out of memory"); goto fail; }
    o->n = ng;
    if (desc->type == NVG_AS_INSTANCE) {
        size_t isz = nvg_as_instance_size(desc->instance_type);
        uint32_t stride = desc->instance_stride ? desc->instance_stride : (uint32_t)isz;
        if (!isz) { nvg_say(why, n, "instance descriptor type %u", desc->instance_type); goto fail; }
        if (stride < isz || (stride & 3)) { nvg_say(why, n, "instance descriptor stride %u", stride); goto fail; }
        if (desc->ninstances > cap->as_max_instances) { nvg_say(why, n, "%u instances, the device builds %llu", desc->ninstances, (unsigned long long)cap->as_max_instances); goto fail; }
        o->g[0].sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR;
        o->g[0].geometryType = VK_GEOMETRY_TYPE_INSTANCES_KHR;
        o->g[0].geometry.instances = (VkAccelerationStructureGeometryInstancesDataKHR){
            VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR, NULL, VK_FALSE, { 0 } };
        o->prims[0] = desc->ninstances;
        o->range[0].primitiveCount = desc->ninstances;
        o->nprim = desc->ninstances;
        if (c) {
            if (!desc->instances) { nvg_say(why, n, "no instance descriptor buffer"); goto fail; }
            if ((desc->instances->address + desc->instances_offset) & 3) { nvg_say(why, n, "instance descriptors are not aligned to 4"); goto fail; }
            const int indirect = desc->instance_type == NVG_AS_INSTANCE_INDIRECT || desc->instance_type == NVG_AS_INSTANCE_INDIRECT_MOTION,
                      motion = desc->instance_type == NVG_AS_INSTANCE_MOTION || desc->instance_type == NVG_AS_INSTANCE_INDIRECT_MOTION;
            const uint32_t tz = desc->transforms_component ? 64 : 48, ts = desc->transforms_stride ? desc->transforms_stride : tz;
            if (motion) {
                if (ts < tz || (ts & 3) || (desc->ntransforms && (!in_buffer(desc->transforms, desc->transforms_offset, (uint64_t)(desc->ntransforms - 1) * ts + tz) ||
                    ((desc->transforms->address + desc->transforms_offset) & 3)))) { nvg_say(why, n, "%u motion transforms every %u outside their buffer or unaligned", desc->ntransforms, ts); goto fail; }
                if ((uint64_t)desc->ntransforms * ts > 0x7fffffffu) { nvg_say(why, n, "%u motion transforms", desc->ntransforms); goto fail; }
                if (desc->ntransforms && use_add(o, desc->transforms, VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT)) goto oom;
            }
            if (indirect && (!in_buffer(desc->count, desc->count_offset, 4) || ((desc->count->address + desc->count_offset) & 3))) {
                nvg_say(why, n, "indirect instance count outside its buffer or unaligned"); goto fail;
            }
            if (!indirect && !desc->blas && desc->ninstances) { nvg_say(why, n, "no instanced acceleration structures"); goto fail; }
            uint64_t need = desc->ninstances ? (uint64_t)(desc->ninstances - 1) * stride + isz : 0;
            if (!in_buffer(desc->instances, desc->instances_offset, need)) { nvg_say(why, n, "instance descriptors outside their buffer"); goto fail; }
            for (uint32_t i = 0; !indirect && i < desc->nblas; i++)
                if (!desc->blas[i] || desc->blas[i]->type != NVG_AS_PRIMITIVE || !desc->blas[i]->built) {
                    nvg_say(why, n, "instanced acceleration structure %u is not a built primitive structure", i); goto fail;
                }
            VkDeviceAddress a; void *cpu; VkBuffer b; uint64_t off;
            if (desc->ninstances) {
                if (nvg_cmd_upload(c, desc->ninstances * 64u, 16, &cpu, &b, &off, &a)) { nvg_say(why, n, "upload memory for %u instances", desc->ninstances); goto fail; }
                o->g[0].geometry.instances.data.deviceAddress = a;
                VkDeviceAddress ta = 0, live = 0;
                uint32_t nt = desc->nblas;
                if (indirect) {
                    live = desc->count->address + desc->count_offset;
                    if (live_table(c, o, &ta, &nt, &o->curves)) { nvg_say(why, n, "upload memory for the live structures"); goto fail; }
                    if (use_add(o, desc->count, NVG_STAGE_COMPUTE_SHADER, NVG_ACCESS_SHADER_READ)) goto oom;
                } else {
                    void *tcpu;
                    if (nvg_cmd_upload(c, (nt ? nt : 1) * (uint32_t)sizeof(struct live), 16, &tcpu, &b, &off, &ta)) { nvg_say(why, n, "upload memory for %u instanced structures", nt); goto fail; }
                    struct live *t = tcpu;
                    for (uint32_t i = 0; i < nt; i++) {
                        const struct nvg_as *x2 = desc->blas[i];
                        t[i] = (struct live){ nvg_as_query_address(x2), nvg_as_address(x2), nvg_as_curve_table(x2), x2->geo, 0 };
                        if (x2->curve_table) o->curves = 1;
                    }
                }
                if (conv_add(o, (struct convert_push){ desc->instances->address + desc->instances_offset, a, ta, live, 0, desc->ninstances, stride,
                             (desc->matrix_row_major ? CONV_ROW_MAJOR : 0) | (desc->instance_type == NVG_AS_INSTANCE_USER_ID ? CONV_USER_ID : 0) |
                             (indirect ? CONV_INDIRECT : 0) | (motion ? CONV_MOTION : 0) | (motion && desc->transforms_component ? CONV_COMPONENT : 0), nt, 0, 0, 0 })) goto oom;
            }
            if (use_add(o, desc->instances, NVG_STAGE_AS_BUILD | NVG_STAGE_COMPUTE_SHADER, NVG_ACCESS_SHADER_READ)) goto oom;
            for (uint32_t i = 0; !indirect && i < desc->nblas; i++) if (use_add(o, desc->blas[i]->storage, NVG_STAGE_AS_BUILD, NVG_ACCESS_AS_READ)) goto oom;
        }
        return 0;
    }
    for (uint32_t i = 0; i < ng; i++) {
        const struct nvg_as_geometry *s = &desc->geom[i];
        VkAccelerationStructureGeometryKHR *g = &o->g[i];
        g->sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR;
        g->flags = (s->opaque ? VK_GEOMETRY_OPAQUE_BIT_KHR : 0) | (s->allow_duplicate ? 0 : VK_GEOMETRY_NO_DUPLICATE_ANY_HIT_INVOCATION_BIT_KHR);
        o->prims[i] = s->count; o->range[i].primitiveCount = s->count; o->nprim += s->count;
        if (s->count > cap->as_max_primitives) { nvg_say(why, n, "geometry %u has %u primitives, the device builds %llu", i, s->count, (unsigned long long)cap->as_max_primitives); goto fail; }
        if (s->kind == NVG_AS_GEOM_TRIANGLES) {
            const struct vkfmt *f = fmt_of(s->vertex_format);
            if (!f) { nvg_say(why, n, "geometry %u: vertex format %u cannot be built from (Float2, Float3, Half2, Half3, Half4, Short2Normalized, Short4Normalized)", i, s->vertex_format); goto fail; }
            uint32_t stride = s->vertex_stride ? s->vertex_stride : f->bytes;
            uint32_t comp = f->comp;
            if (stride < f->bytes || stride % comp) { nvg_say(why, n, "geometry %u: vertex stride %u", i, stride); goto fail; }
            if (s->index_type > 1) { nvg_say(why, n, "geometry %u: index type %u", i, s->index_type); goto fail; }
            VkAccelerationStructureGeometryTrianglesDataKHR *t = &g->geometry.triangles;
            g->geometryType = VK_GEOMETRY_TYPE_TRIANGLES_KHR;
            t->sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR;
            t->vertexFormat = f->vk; t->vertexStride = stride;
            t->indexType = !s->index ? VK_INDEX_TYPE_NONE_KHR : s->index_type ? VK_INDEX_TYPE_UINT32 : VK_INDEX_TYPE_UINT16;
            uint64_t verts = s->vertex_count ? s->vertex_count
                           : !s->index ? 3ull * s->count
                           : s->vertex && s->vertex->length > s->vertex_offset ? (s->vertex->length - s->vertex_offset + stride - f->bytes) / stride
                           : 3ull * s->count;
            if (!verts) { nvg_say(why, n, "geometry %u: no vertices", i); goto fail; }
            t->maxVertex = (uint32_t)(verts - 1);
            if (c) {
                uint64_t span = s->count ? (!s->index ? 3ull * s->count : verts) : 0;
                if (!s->count) { nvg_say(why, n, "geometry %u: no triangles", i); goto fail; }
                if (!in_buffer(s->vertex, s->vertex_offset, span ? (span - 1) * stride + f->bytes : 0)) { nvg_say(why, n, "geometry %u: vertices outside their buffer", i); goto fail; }
                if ((s->vertex->address + s->vertex_offset) % comp) { nvg_say(why, n, "geometry %u: vertex data is not aligned to %u", i, comp); goto fail; }
                t->vertexData.deviceAddress = s->vertex->address + s->vertex_offset;
                if (s->index) {
                    uint32_t isz = s->index_type ? 4 : 2;
                    if (!in_buffer(s->index, s->index_offset, 3ull * s->count * isz)) { nvg_say(why, n, "geometry %u: indices outside their buffer", i); goto fail; }
                    if ((s->index->address + s->index_offset) % isz) { nvg_say(why, n, "geometry %u: index data is not aligned to %u", i, isz); goto fail; }
                    t->indexData.deviceAddress = s->index->address + s->index_offset;
                    if (use_add(o, s->index, NVG_STAGE_AS_BUILD, NVG_ACCESS_SHADER_READ)) goto oom;
                }
                if (use_add(o, s->vertex, NVG_STAGE_AS_BUILD, NVG_ACCESS_SHADER_READ)) goto oom;
                if (s->transform) {
                    if ((s->transform->address + s->transform_offset) & 3) { nvg_say(why, n, "geometry %u: transformation matrix is not aligned to 4", i); goto fail; }
                    if (!in_buffer(s->transform, s->transform_offset, 48)) { nvg_say(why, n, "geometry %u: transformation matrix outside its buffer", i); goto fail; }
                    VkDeviceAddress a; void *cpu; VkBuffer b; uint64_t off;
                    if (nvg_cmd_upload(c, 48, 16, &cpu, &b, &off, &a)) { nvg_say(why, n, "upload memory for a transformation matrix"); goto fail; }
                    t->transformData.deviceAddress = a;
                    if (conv_add(o, (struct convert_push){ s->transform->address + s->transform_offset, a, 0, 0, 0, 1, 48,
                                 CONV_MATRIX | (s->transform_row_major ? CONV_ROW_MAJOR : 0), 0, 0, 0, 0 })) goto oom;
                    if (use_add(o, s->transform, NVG_STAGE_AS_BUILD | NVG_STAGE_COMPUTE_SHADER, NVG_ACCESS_SHADER_READ)) goto oom;
                }
            } else if (s->transform) t->transformData.deviceAddress = 16;   /* only "present" counts for a size query */
        } else if (s->kind == NVG_AS_GEOM_BOXES) {
            uint32_t stride = s->boxes_stride ? s->boxes_stride : 24;
            if (stride < 24 || stride % 8) { nvg_say(why, n, "geometry %u: bounding box stride %u (a multiple of 8, at least 24)", i, stride); goto fail; }
            g->geometryType = VK_GEOMETRY_TYPE_AABBS_KHR;
            g->geometry.aabbs = (VkAccelerationStructureGeometryAabbsDataKHR){
                VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_AABBS_DATA_KHR, NULL, { 0 }, stride };
            if (c) {
                if (!s->count) { nvg_say(why, n, "geometry %u: no bounding boxes", i); goto fail; }
                if (!in_buffer(s->boxes, s->boxes_offset, (uint64_t)(s->count - 1) * stride + 24)) { nvg_say(why, n, "geometry %u: bounding boxes outside their buffer", i); goto fail; }
                if ((s->boxes->address + s->boxes_offset) % 8) { nvg_say(why, n, "geometry %u: bounding box data is not aligned to 8", i); goto fail; }
                g->geometry.aabbs.data.deviceAddress = s->boxes->address + s->boxes_offset;
                if (use_add(o, s->boxes, NVG_STAGE_AS_BUILD, NVG_ACCESS_SHADER_READ)) goto oom;
            }
        } else if (s->kind == NVG_AS_GEOM_CURVES) {
            const uint32_t fl = s->curve_flags, is = fl & 1024u ? 4u : 2u;
            uint32_t es, rs, ps, ss;
            if (curve_check(s, i, &es, &rs, &ps, &ss, why, n)) goto fail;
            g->geometryType = VK_GEOMETRY_TYPE_AABBS_KHR;
            g->flags |= VK_GEOMETRY_NO_DUPLICATE_ANY_HIT_INVOCATION_BIT_KHR;
            g->geometry.aabbs = (VkAccelerationStructureGeometryAabbsDataKHR){
                VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_AABBS_DATA_KHR, NULL, { 0 }, 24 };
            if (c) {
                if (!s->count) { nvg_say(why, n, "geometry %u: no curve segments", i); goto fail; }
                if (!s->points || !s->radii || !s->index || s->points_offset >= s->points->length || s->radii_offset >= s->radii->length ||
                    !in_buffer(s->index, s->index_offset, (uint64_t)s->count * is)) { nvg_say(why, n, "geometry %u: curve data outside its buffers", i); goto fail; }
                if ((s->points->address + s->points_offset) % es || (s->radii->address + s->radii_offset) % rs ||
                    (s->index->address + s->index_offset) % is) { nvg_say(why, n, "geometry %u: curve data is not aligned", i); goto fail; }
                if (!o->entry && !(o->entry = calloc(ng, sizeof *o->entry))) goto oom;
                o->entry[i] = (struct nvg_as_curve_entry){ s->points->address + s->points_offset, s->radii->address + s->radii_offset,
                                                           s->index->address + s->index_offset, ps, ss, fl, s->count };
                if (o->ncurve == o->capcurve && nvg_grow((void **)&o->curve, &o->capcurve, o->ncurve + 1, sizeof *o->curve)) goto oom;
                o->curve[o->ncurve++] = (struct curve_push){ o->entry[i].points, o->entry[i].radii, o->entry[i].indices,
                                                             o->curve_box_bytes, ps, ss, fl, s->count };
                g->geometry.aabbs.data.deviceAddress = o->curve_box_bytes;   /* patched once the box buffer exists */
                o->curve_box_bytes += ((uint64_t)s->count * 24 + 255) & ~255ull;
                const uint64_t st = NVG_STAGE_COMPUTE_SHADER;
                if (use_add(o, s->points, st, NVG_ACCESS_SHADER_READ) || use_add(o, s->radii, st, NVG_ACCESS_SHADER_READ) ||
                    use_add(o, s->index, st, NVG_ACCESS_SHADER_READ)) goto oom;
            }
        } else if (s->kind == NVG_AS_GEOM_MOTION_TRIANGLES || s->kind == NVG_AS_GEOM_MOTION_BOXES || s->kind == NVG_AS_GEOM_MOTION_CURVES) {
            if (motion_geometry(o, desc, s, i, ng, c != NULL, g, why, n)) goto fail;
        } else { nvg_say(why, n, "geometry %u: kind %u", i, s->kind); goto fail; }
        if (c && s->data && s->count) {
            const uint64_t size = (uint64_t)(s->count - 1) * s->data_stride + s->data_size;
            if (!s->data_size || s->data_stride < s->data_size || !in_buffer(s->data, s->data_offset, size)) {
                nvg_say(why, n, "geometry %u: primitive data of %u bytes every %u is outside its buffer", i, s->data_size, s->data_stride); goto fail;
            }
            if (!o->entry && !(o->entry = calloc(ng, sizeof *o->entry))) goto oom;
            if (o->ndata == o->capdata && nvg_grow((void **)&o->data, &o->capdata, o->ndata + 1, sizeof *o->data)) goto oom;
            o->data[o->ndata++] = (struct data_copy){ s->data, s->data_offset, o->data_bytes, size, i, s->data_stride, { 0, 0, 0, 0 } };
            o->data_bytes += (size + 255) & ~255ull;
        }
    }
    return 0;
oom:
    nvg_say(why, n, "out of memory");
fail:
    geoms_free(o);
    return -1;
}

static VkAccelerationStructureTypeKHR vk_type(uint32_t t) { return t == NVG_AS_INSTANCE ? VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR : VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR; }

int nvg_as_sizes(struct nvg_device *d, const struct nvg_as_desc *desc, struct nvg_as_sizes *out, char *why, size_t n)
{
    struct rt_dev *rt = d ? rt_get(d) : NULL;
    if (!rt) { nvg_say(why, n, "ray tracing is not enabled on this device"); return -1; }
    struct geoms g;
    if (geoms_make(NULL, d, desc, &g, why, n)) return -1;
    VkAccelerationStructureBuildGeometryInfoKHR bi = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR, NULL,
        vk_type(desc->type), g.flags, VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR, VK_NULL_HANDLE, VK_NULL_HANDLE, g.n, g.g, NULL, { 0 } };
    VkAccelerationStructureBuildSizesInfoKHR si = { .sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR };
    rt->Sizes(d->dev, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &bi, g.prims, &si);
    out->as_size = si.accelerationStructureSize;
    out->build_scratch = si.buildScratchSize;
    out->refit_scratch = si.updateScratchSize;
    geoms_free(&g);
    return 0;
}

/* ---- the structure itself --------------------------------------------------------------------------------------------- */
int nvg_as_create(struct nvg_device *d, uint64_t size, struct nvg_as **out, char *why, size_t n)
{
    *out = NULL;
    struct rt_dev *rt = d ? rt_get(d) : NULL;
    if (!rt) { nvg_say(why, n, "ray tracing is not enabled on this device"); return -1; }
    if (!size) { nvg_say(why, n, "an acceleration structure of 0 bytes"); return -1; }
    struct nvg_as *a = calloc(1, sizeof *a);
    if (!a) { nvg_say(why, n, "out of memory"); return VK_ERROR_OUT_OF_HOST_MEMORY; }
    size = (size + 255) & ~255ull;
    int r = nvg_buffer_create(d, size + NVG_AS_HEADER, NVG_STORAGE_PRIVATE, &a->storage);
    if (r) { free(a); nvg_say(why, n, "storage for %llu bytes: %d", (unsigned long long)size, r); return r; }
    a->storage->accel = 1;
    a->d = d; a->size = size;
    atomic_fetch_add(&rt->live, 1);
    pthread_mutex_init(&a->mu, NULL);
    pthread_mutex_lock(&rt->list_mu);
    a->next = rt->list; a->prev = &rt->list;
    if (rt->list) rt->list->prev = &a->next;
    rt->list = a;
    pthread_mutex_unlock(&rt->list_mu);
    *out = a;
    return 0;
}
uint64_t nvg_as_size(const struct nvg_as *a) { return a->size; }
VkDeviceAddress nvg_as_address(const struct nvg_as *a) { return a->storage->address + NVG_AS_HEADER; }
const struct nvg_buffer *nvg_as_storage(const struct nvg_as *a) { return a->storage; }
const struct nvg_buffer *nvg_as_query_storage(const struct nvg_as *a) { return a->wrap ? a->wrap->storage : a->storage; }
VkDeviceAddress nvg_as_query_address(const struct nvg_as *a) { return nvg_as_query_storage(a)->address + NVG_AS_HEADER; }
VkAccelerationStructureKHR nvg_as_handle(const struct nvg_as *a) { return a->handle; }
uint32_t nvg_as_type(const struct nvg_as *a) { return a->type; }
nvg_rid nvg_as_rid(const struct nvg_as *a) { return a->storage->rid; }

struct as_dead { struct nvg_as *a; VkAccelerationStructureKHR h; };
static void as_dead_fn(struct nvg_device *d, void *p)
{
    struct as_dead *x = p;
    struct rt_dev *rt = rt_get(d);
    if (rt && x->h) rt->Destroy(d->dev, x->h, NULL);
    if (rt) atomic_fetch_sub(&rt->live, 1);
    nvg_buffer_destroy(d, x->a->storage);
    pthread_mutex_destroy(&x->a->mu);
    free(x->a); free(x);
}
void nvg_as_destroy(struct nvg_device *d, struct nvg_as *a)
{
    if (!a) return;
    if (a->wrap) { nvg_as_destroy(d, a->wrap); a->wrap = NULL; }
    if (a->wrap_scratch) { nvg_buffer_destroy(d, a->wrap_scratch); a->wrap_scratch = NULL; }
    if (a->wrap_inst) { nvg_buffer_destroy(d, a->wrap_inst); a->wrap_inst = NULL; }
    if (a->curve_boxes) { nvg_buffer_destroy(d, a->curve_boxes); a->curve_boxes = NULL; }
    if (a->curve_table) { nvg_buffer_destroy(d, a->curve_table); a->curve_table = NULL; }
    if (a->data) { nvg_buffer_destroy(d, a->data); a->data = NULL; }
    if (a->curve_array) { nvg_buffer_destroy(d, a->curve_array); a->curve_array = NULL; }
    if (a->moving) { nvg_buffer_destroy(d, a->moving); a->moving = NULL; }
    struct rt_dev *lr = rt_get(d);
    if (lr && a->prev) {
        pthread_mutex_lock(&lr->list_mu);
        *a->prev = a->next;
        if (a->next) a->next->prev = a->prev;
        a->prev = NULL;
        pthread_mutex_unlock(&lr->list_mu);
    }
    struct as_dead *x = malloc(sizeof *x);
    if (x) { x->a = a; x->h = a->handle; if (!nvg_dev_defer_fn(d, as_dead_fn, x)) return; }
    /* no memory to defer it: the handle is destroyed now (the caller's rule: no GPU work in flight uses it) */
    struct rt_dev *rt = rt_get(d);
    if (rt && a->handle) rt->Destroy(d->dev, a->handle, NULL);
    if (rt) atomic_fetch_sub(&rt->live, 1);
    nvg_buffer_destroy(d, a->storage);
    pthread_mutex_destroy(&a->mu);
    free(a); free(x);
}

/* the VkAccelerationStructureKHR on the storage, made when the type is known */
static int as_ensure(struct nvg_cmd *c, struct nvg_as *a, uint32_t type)
{
    struct rt_dev *rt = rt_get(a->d);
    int rc = 0;
    pthread_mutex_lock(&a->mu);
    if (a->handle) {
        if (a->type != type) { nvg_cmd_fail(c, -1, "an acceleration structure already built as %s is built as %s",
                                            a->type == NVG_AS_INSTANCE ? "instance" : "primitive", type == NVG_AS_INSTANCE ? "instance" : "primitive"); rc = -1; }
        goto out;
    }
    VkAccelerationStructureCreateInfoKHR ci = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR, NULL, 0, a->storage->buffer, NVG_AS_HEADER,
                                                a->size, vk_type(type), 0 };
    VkResult r = rt->Create(a->d->dev, &ci, NULL, &a->handle);
    if (r) { a->handle = VK_NULL_HANDLE; nvg_cmd_fail(c, r, "vkCreateAccelerationStructureKHR: %d", r); rc = -1; goto out; }
    VkAccelerationStructureDeviceAddressInfoKHR ai = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR, NULL, a->handle };
    VkDeviceAddress addr = rt->Address(a->d->dev, &ai);
    if (addr != nvg_as_address(a)) {
        rt->Destroy(a->d->dev, a->handle, NULL); a->handle = VK_NULL_HANDLE;
        nvg_cmd_fail(c, -1, "the driver gives an acceleration structure the address 0x%llx, not its storage's 0x%llx",
                     (unsigned long long)addr, (unsigned long long)a->storage->address);
        rc = -1; goto out;
    }
    a->type = type;
out:
    pthread_mutex_unlock(&a->mu);
    return rc;
}

/* ---- commands --------------------------------------------------------------------------------------------------------- */
static int scratch_ok(struct nvg_cmd *c, const struct nvg_buffer *s, uint64_t off, uint64_t need)
{
    if (!s) { nvg_cmd_fail(c, -1, "no scratch buffer"); return -1; }
    if (!in_buffer(s, off, need)) { nvg_cmd_fail(c, -1, "scratch buffer too small: %llu bytes needed at offset %llu of %llu", (unsigned long long)need, (unsigned long long)off, (unsigned long long)s->length); return -1; }
    uint32_t al = c->d->caps.as_scratch_align;
    if ((s->address + off) % al) { nvg_cmd_fail(c, -1, "scratch address is not aligned to %u", al); return -1; }
    return 0;
}

static int build_common(struct nvg_cmd *c, struct nvg_as *src, struct nvg_as *dst, const struct nvg_as_desc *desc, const struct nvg_buffer *scratch,
                        uint64_t scratch_off, int update)
{
    if (c->error) return -1;
    struct nvg_device *d = c->d;
    struct rt_dev *rt = rt_get(d);
    if (!rt) { nvg_cmd_fail(c, -1, "ray tracing is not enabled on this device"); return -1; }
    if (!dst || !desc) { nvg_cmd_fail(c, -1, "no acceleration structure or descriptor"); return -1; }
    uint32_t geo = 0;
    if (desc->type == NVG_AS_PRIMITIVE && desc->ngeom) {
        const uint32_t o0 = desc->geom[0].ift_offset, step = desc->ngeom > 1 ? desc->geom[1].ift_offset - o0 : 0;
        for (uint32_t i = 0; i < desc->ngeom; i++)
            if (step > 1 || desc->geom[i].ift_offset != o0 + i * step || o0 >= 0x800000u) {
                nvg_cmd_fail(c, -1, "geometry intersectionFunctionTableOffsets other than a constant or consecutive ones are not supported");
                return -1;
            }
        geo = o0 | step << 23;
    }
    char why[200];
    struct geoms g;
    if (geoms_make(c, d, desc, &g, why, sizeof why)) { if (!c->error) nvg_cmd_fail(c, -1, "%s", why); return -1; }
    int rc = -1;
    VkAccelerationStructureBuildGeometryInfoKHR bi = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR, NULL,
        vk_type(desc->type), g.flags, update ? VK_BUILD_ACCELERATION_STRUCTURE_MODE_UPDATE_KHR : VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR,
        VK_NULL_HANDLE, VK_NULL_HANDLE, g.n, g.g, NULL, { 0 } };
    VkAccelerationStructureBuildSizesInfoKHR si = { .sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR };
    rt->Sizes(d->dev, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &bi, g.prims, &si);
    if (si.accelerationStructureSize > dst->size) {
        nvg_cmd_fail(c, -1, "acceleration structure of %llu bytes, the descriptor needs %llu", (unsigned long long)dst->size, (unsigned long long)si.accelerationStructureSize);
        goto done;
    }
    if (scratch_ok(c, scratch, scratch_off, update ? si.updateScratchSize : si.buildScratchSize)) goto done;
    if (update) {
        if (!src->built || !(src->built_usage & NVG_AS_USAGE_REFIT)) { nvg_cmd_fail(c, -1, "refit of a structure that was not built with the Refit usage"); goto done; }
        if (src->type != desc->type || src->ngeom != g.n || src->nprim != g.nprim) { nvg_cmd_fail(c, -1, "refit descriptor does not match the structure's build (type, geometry or primitive counts)"); goto done; }
        if (dst != src && dst->size < src->size) { nvg_cmd_fail(c, -1, "refit destination is smaller than its source"); goto done; }
    }
    if (g.ncurve && curve_prepare(c, dst, &g)) goto done;
    if (g.entry && table_prepare(c, dst, &g)) goto done;
    if (!g.entry && desc->type == NVG_AS_PRIMITIVE) {   /* rebuilt without curves or data */
        if (dst->curve_table) { nvg_buffer_destroy(d, dst->curve_table); dst->curve_table = NULL; }
        if (dst->data) { nvg_buffer_destroy(d, dst->data); dst->data = NULL; }
    }
    VkDeviceAddress curves = 0;
    if (desc->type == NVG_AS_INSTANCE && g.curves) {
        const uint64_t need = (desc->ninstances ? desc->ninstances : 1) * 8ull;
        if (dst->curve_array && dst->curve_array->length < need) { nvg_buffer_destroy(d, dst->curve_array); dst->curve_array = NULL; }
        if (!dst->curve_array && nvg_buffer_create(d, need, NVG_STORAGE_PRIVATE, &dst->curve_array)) { nvg_cmd_fail(c, VK_ERROR_OUT_OF_DEVICE_MEMORY, "curve table array"); goto done; }
        curves = dst->curve_array->address;
        for (size_t i = 0; i < g.nconv; i++) g.conv[i].curves = curves;
        if (use_add(&g, dst->curve_array, NVG_STAGE_COMPUTE_SHADER, NVG_ACCESS_SHADER_WRITE)) { nvg_cmd_fail(c, VK_ERROR_OUT_OF_HOST_MEMORY, "out of memory"); goto done; }
    }
    const int motion = desc->type == NVG_AS_INSTANCE && desc->ninstances &&
                       (desc->instance_type == NVG_AS_INSTANCE_MOTION || desc->instance_type == NVG_AS_INSTANCE_INDIRECT_MOTION);
    const uint32_t tz = desc->transforms_component ? 64 : 48, ts = desc->transforms_stride ? desc->transforms_stride : tz;
    const uint64_t at_transforms = 16ull + (uint64_t)desc->ninstances * 48, transform_bytes = motion && desc->ntransforms ? (uint64_t)(desc->ntransforms - 1) * ts + tz : 0;
    if (desc->type == NVG_AS_INSTANCE) {
        const uint64_t need = at_transforms + transform_bytes;
        if (dst->moving && (!motion || dst->moving->length < need)) { nvg_buffer_destroy(d, dst->moving); dst->moving = NULL; }
        if (motion) {
            if (!dst->moving && nvg_buffer_create(d, need, NVG_STORAGE_PRIVATE, &dst->moving)) { nvg_cmd_fail(c, VK_ERROR_OUT_OF_DEVICE_MEMORY, "motion instance list of %llu bytes", (unsigned long long)need); goto done; }
            for (size_t i = 0; i < g.nconv; i++) g.conv[i].motion = dst->moving->address;
            if (use_add(&g, dst->moving, NVG_STAGE_COMPUTE_SHADER | VK_PIPELINE_STAGE_2_TRANSFER_BIT,
                        NVG_ACCESS_SHADER_READ | NVG_ACCESS_SHADER_WRITE | VK_ACCESS_2_TRANSFER_WRITE_BIT)) { nvg_cmd_fail(c, VK_ERROR_OUT_OF_HOST_MEMORY, "out of memory"); goto done; }
        }
    }
    if (as_ensure(c, dst, desc->type)) goto done;
    bi.dstAccelerationStructure = dst->handle;
    if (update) bi.srcAccelerationStructure = src->handle;
    bi.scratchData.deviceAddress = scratch->address + scratch_off;
    if (use_add(&g, dst->storage, NVG_STAGE_AS_BUILD | (desc->type == NVG_AS_INSTANCE ? VK_PIPELINE_STAGE_2_TRANSFER_BIT : 0),
                NVG_ACCESS_AS_READ | NVG_ACCESS_AS_WRITE | (desc->type == NVG_AS_INSTANCE ? VK_ACCESS_2_TRANSFER_WRITE_BIT : 0)) ||
        use_add(&g, scratch, NVG_STAGE_AS_BUILD, NVG_ACCESS_AS_READ | NVG_ACCESS_AS_WRITE) ||
        (update && src != dst && use_add(&g, src->storage, NVG_STAGE_AS_BUILD, NVG_ACCESS_AS_READ))) {
        nvg_cmd_fail(c, VK_ERROR_OUT_OF_HOST_MEMORY, "out of memory"); goto done;
    }
    if (nvg_cmd_point(c, g.use, g.nuse)) goto done;
    const VkAccelerationStructureBuildRangeInfoKHR *pr = g.range;
    if (motion) {   /* the list's header and transforms, then the conversion appends the moving instances */
        const uint32_t head[4] = { 0, (uint32_t)at_transforms, ts, desc->ntransforms };
        void *cpu; VkBuffer from; uint64_t off; VkDeviceAddress at;
        if (nvg_cmd_upload(c, sizeof head, 16, &cpu, &from, &off, &at)) { nvg_cmd_fail(c, VK_ERROR_OUT_OF_HOST_MEMORY, "upload memory"); goto done; }
        memcpy(cpu, head, sizeof head);
        VkBufferCopy h = { off, 0, sizeof head };
        c->d->vk.CmdCopyBuffer(nvg_cb_vk(c->cb), from, dst->moving->buffer, 1, &h);
        if (transform_bytes) {
            VkBufferCopy r = { desc->transforms_offset, at_transforms, transform_bytes };
            c->d->vk.CmdCopyBuffer(nvg_cb_vk(c->cb), desc->transforms->buffer, dst->moving->buffer, 1, &r);
        }
        barrier_all(c, VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
    }
    convert_record(c, rt, &g);
    if (motion) barrier_all(c, NVG_STAGE_COMPUTE_SHADER, NVG_ACCESS_SHADER_WRITE);   /* trace shaders read the list */
    data_record(c, dst, &g);      /* before the boxes: moving triangles' boxes read the copies */
    curve_record(c, rt, &g);
    if (desc->type == NVG_AS_INSTANCE) header_fill(c, dst, curves, dst->moving ? dst->moving->address : 0);
    rt->Build(nvg_cb_vk(c->cb), 1, &bi, &pr);
    dst->built = 1; dst->built_usage = desc->usage; dst->ngeom = g.n; dst->nprim = g.nprim;
    if (desc->type == NVG_AS_PRIMITIVE) dst->geo = geo;
    rc = 0;
done:
    geoms_free(&g);
    return rc;
}

/* the wrapper's instance descriptor, storage and scratch; c: where a failure is recorded (may be NULL) */
static int wrap_alloc(struct nvg_cmd *c, struct nvg_device *d, struct nvg_as *prim)
{
    struct nvg_as *blas[1] = { prim };
    struct nvg_as_desc desc = { .type = NVG_AS_INSTANCE, .ninstances = 1, .instance_type = NVG_AS_INSTANCE_DEFAULT,
                                .blas = blas, .nblas = 1 };
    if (!prim->wrap_inst) {
        /* Metal's default instance: identity (column major 4x3), options 0, mask 0xff, structure 0 */
        uint8_t m[64] = { 0 };
        const float id[12] = { 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0 };
        const uint32_t mask = 0xff;
        memcpy(m, id, 48); memcpy(m + 52, &mask, 4);
        if (nvg_buffer_create(d, sizeof m, NVG_STORAGE_SHARED, &prim->wrap_inst)) {
            if (c) nvg_cmd_fail(c, -1, "query wrapper: instance buffer");
            return -1;
        }
        memcpy(prim->wrap_inst->contents, m, sizeof m);
    }
    desc.instances = prim->wrap_inst;
    if (!prim->wrap) {
        struct nvg_as_sizes si;
        char why[160];
        if (nvg_as_sizes(d, &desc, &si, why, sizeof why) || nvg_as_create(d, si.as_size, &prim->wrap, why, sizeof why)) {
            if (c) nvg_cmd_fail(c, -1, "query wrapper: %s", why);
            return -1;
        }
        uint64_t sc = (si.build_scratch + d->caps.as_scratch_align + 255) & ~255ull;
        if (nvg_buffer_create(d, sc, NVG_STORAGE_PRIVATE, &prim->wrap_scratch)) {
            nvg_as_destroy(d, prim->wrap); prim->wrap = NULL;
            if (c) nvg_cmd_fail(c, -1, "query wrapper: scratch of %llu bytes", (unsigned long long)sc);
            return -1;
        }
    }
    return 0;
}

int nvg_as_prepare_primitive(struct nvg_device *d, struct nvg_as *as)
{
    pthread_mutex_lock(&as->mu);
    int r = wrap_alloc(NULL, d, as);
    pthread_mutex_unlock(&as->mu);
    return r;
}

/* the query wrapper of a primitive structure just written by a build, refit, copy or compaction (see struct nvg_as): the
 * same path as an application's one-instance structure (its descriptor converted by the kernel) */
static int wrap_build(struct nvg_cmd *c, struct nvg_as *prim)
{
    if (c->error || prim->type != NVG_AS_PRIMITIVE) return c->error ? -1 : 0;
    struct nvg_device *d = c->d;
    struct nvg_as *blas[1] = { prim };
    struct nvg_as_desc desc = { .type = NVG_AS_INSTANCE, .ninstances = 1, .instance_type = NVG_AS_INSTANCE_DEFAULT,
                                .blas = blas, .nblas = 1 };
    if (!prim->wrap_inst) {
        /* Metal's default instance: identity (column major 4x3), options 0, mask 0xff, structure 0 */
        uint8_t m[64] = { 0 };
        const float id[12] = { 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0 };
        const uint32_t mask = 0xff;
        memcpy(m, id, 48); memcpy(m + 52, &mask, 4);
        if (nvg_buffer_create(d, sizeof m, NVG_STORAGE_SHARED, &prim->wrap_inst)) { nvg_cmd_fail(c, -1, "query wrapper: instance buffer"); return -1; }
        memcpy(prim->wrap_inst->contents, m, sizeof m);
    }
    desc.instances = prim->wrap_inst;
    if (wrap_alloc(c, d, prim)) return -1;
    /* the structure just written is complete before the wrapper reads it */
    VkMemoryBarrier2 mb = { VK_STRUCTURE_TYPE_MEMORY_BARRIER_2, NULL, NVG_STAGE_AS_BUILD, NVG_ACCESS_AS_WRITE,
                            NVG_STAGE_AS_BUILD, NVG_ACCESS_AS_READ | NVG_ACCESS_AS_WRITE };
    VkDependencyInfo di = { VK_STRUCTURE_TYPE_DEPENDENCY_INFO, NULL, 0, 1, &mb, 0, NULL, 0, NULL };
    d->qf.CmdPipelineBarrier2(nvg_cb_vk(c->cb), &di);
    uint32_t al = d->caps.as_scratch_align ? d->caps.as_scratch_align : 256;
    uint64_t off = ((prim->wrap_scratch->address + al - 1) / al) * al - prim->wrap_scratch->address;
    return build_common(c, NULL, prim->wrap, &desc, prim->wrap_scratch, off, 0);
}

int nvg_as_build(struct nvg_cmd *c, struct nvg_as *dst, const struct nvg_as_desc *desc, const struct nvg_buffer *scratch, uint64_t off)
{
    return build_common(c, NULL, dst, desc, scratch, off, 0) || wrap_build(c, dst) ? -1 : 0;
}
int nvg_as_refit(struct nvg_cmd *c, struct nvg_as *src, const struct nvg_as_desc *desc, struct nvg_as *dst, const struct nvg_buffer *scratch, uint64_t off)
{
    if (!src) { nvg_cmd_fail(c, -1, "refit of no acceleration structure"); return -1; }
    return build_common(c, src, dst ? dst : src, desc, scratch, off, 1) || wrap_build(c, dst ? dst : src) ? -1 : 0;
}

/* an instance structure's header (its per-instance curve tables): the copy gets its own array */
static int header_copy(struct nvg_cmd *c, struct nvg_as *src, struct nvg_as *dst)
{
    struct nvg_device *d = c->d;
    struct nvg_buffer **to[2] = { &dst->curve_array, &dst->moving };
    struct nvg_buffer *from[2] = { src->curve_array, src->moving };
    struct nvg_hz_use u[5] = { { dst->storage->rid, 0, 0, 0, 0, VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, 0 } };
    size_t n = 1;
    for (int k = 0; k < 2; k++) {
        if (*to[k]) { nvg_buffer_destroy(d, *to[k]); *to[k] = NULL; }
        if (!from[k]) continue;
        if (nvg_buffer_create(d, from[k]->length, NVG_STORAGE_PRIVATE, to[k])) {
            nvg_cmd_fail(c, VK_ERROR_OUT_OF_DEVICE_MEMORY, "instance structure's tables"); return -1;
        }
        u[n++] = (struct nvg_hz_use){ from[k]->rid, 0, 0, 0, 0, VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT, 0 };
        u[n++] = (struct nvg_hz_use){ (*to[k])->rid, 0, 0, 0, 0, VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, 0 };
    }
    if (nvg_cmd_point(c, u, n)) return -1;
    header_fill(c, dst, dst->curve_array ? dst->curve_array->address : 0, dst->moving ? dst->moving->address : 0);
    for (int k = 0; k < 2; k++)
        if (from[k]) {
            VkBufferCopy r = { 0, 0, from[k]->length };
            d->vk.CmdCopyBuffer(nvg_cb_vk(c->cb), from[k]->buffer, (*to[k])->buffer, 1, &r);
        }
    barrier_all(c, VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
    return 0;
}
/* a primitive structure's copy gets its own primitive data and a table that points into it */
static int table_copy(struct nvg_cmd *c, struct nvg_as *src, struct nvg_as *dst)
{
    struct nvg_device *d = c->d;
    if (dst->curve_table) { nvg_buffer_destroy(d, dst->curve_table); dst->curve_table = NULL; }
    if (dst->data) { nvg_buffer_destroy(d, dst->data); dst->data = NULL; }
    if (!src->curve_table) return 0;
    const size_t n = src->table_geoms;
    if (nvg_buffer_create(d, src->curve_table->length, NVG_STORAGE_SHARED, &dst->curve_table) ||
        (src->data && nvg_buffer_create(d, src->data->length, NVG_STORAGE_PRIVATE, &dst->data))) {
        nvg_cmd_fail(c, VK_ERROR_OUT_OF_DEVICE_MEMORY, "geometry table of the copy"); return -1;
    }
    dst->table_geoms = (uint32_t)n;
    memcpy(dst->curve_table->contents, src->curve_table->contents, n * (sizeof(struct data_entry) + sizeof(struct nvg_as_curve_entry)));
    if (!src->data) return 0;
    struct data_entry *e = dst->curve_table->contents;
    for (size_t i = 0; i < n; i++)
        if (e[i].address) e[i].address = dst->data->address + (e[i].address - src->data->address);
    struct nvg_as_curve_entry *m = (struct nvg_as_curve_entry *)(e + n);
    for (size_t i = 0; i < n; i++)   /* moving triangles read their keyframes from the structure's own copy too */
        if (m[i].flags & NVG_AS_MOTION) {
            m[i].points += dst->data->address - src->data->address;
            if (m[i].indices) m[i].indices += dst->data->address - src->data->address;
            if (m[i].flags & NVG_AS_MOTION_CURVES) m[i].radii += dst->data->address - src->data->address;
        }
    struct nvg_hz_use u[2] = { { src->data->rid, 0, 0, 0, 0, VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT, 0 },
                               { dst->data->rid, 0, 0, 0, 0, VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, 0 } };
    if (nvg_cmd_point(c, u, 2)) return -1;
    VkBufferCopy r = { 0, 0, src->data->length };
    d->vk.CmdCopyBuffer(nvg_cb_vk(c->cb), src->data->buffer, dst->data->buffer, 1, &r);
    VkMemoryBarrier2 mb = { VK_STRUCTURE_TYPE_MEMORY_BARRIER_2, NULL, VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                            VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT };
    VkDependencyInfo di = { VK_STRUCTURE_TYPE_DEPENDENCY_INFO, NULL, 0, 1, &mb, 0, NULL, 0, NULL };
    d->qf.CmdPipelineBarrier2(nvg_cb_vk(c->cb), &di);
    return 0;
}
static int copy_common(struct nvg_cmd *c, struct nvg_as *src, struct nvg_as *dst, VkCopyAccelerationStructureModeKHR mode)
{
    if (c->error) return -1;
    struct rt_dev *rt = rt_get(c->d);
    if (!rt) { nvg_cmd_fail(c, -1, "ray tracing is not enabled on this device"); return -1; }
    if (!src || !dst || src == dst) { nvg_cmd_fail(c, -1, "copy needs two different acceleration structures"); return -1; }
    if (!src->built) { nvg_cmd_fail(c, -1, "copy of an acceleration structure that was never built"); return -1; }
    if (mode == VK_COPY_ACCELERATION_STRUCTURE_MODE_CLONE_KHR && dst->size < src->size) { nvg_cmd_fail(c, -1, "copy destination is smaller than its source"); return -1; }
    if (as_ensure(c, dst, src->type)) return -1;
    if (src->type == NVG_AS_INSTANCE && header_copy(c, src, dst)) return -1;
    if (src->type == NVG_AS_PRIMITIVE && table_copy(c, src, dst)) return -1;
    /* rayTracingMaintenance1 is not enabled: the copy runs in the BUILD stage (the COPY stage needs that extension) */
    struct nvg_hz_use u[2] = { { src->storage->rid, 0, 0, 0, 0, NVG_STAGE_AS_BUILD, NVG_ACCESS_AS_READ, 0 },
                               { dst->storage->rid, 0, 0, 0, 0, NVG_STAGE_AS_BUILD, NVG_ACCESS_AS_WRITE | NVG_ACCESS_AS_READ, 0 } };
    if (nvg_cmd_point(c, u, 2)) return -1;
    VkCopyAccelerationStructureInfoKHR ci = { VK_STRUCTURE_TYPE_COPY_ACCELERATION_STRUCTURE_INFO_KHR, NULL, src->handle, dst->handle, mode };
    rt->Copy(nvg_cb_vk(c->cb), &ci);
    dst->built = 1; dst->built_usage = src->built_usage; dst->ngeom = src->ngeom; dst->nprim = src->nprim; dst->geo = src->geo;
    return 0;
}
int nvg_as_copy(struct nvg_cmd *c, struct nvg_as *src, struct nvg_as *dst)
{ return copy_common(c, src, dst, VK_COPY_ACCELERATION_STRUCTURE_MODE_CLONE_KHR) || wrap_build(c, dst) ? -1 : 0; }
int nvg_as_compact(struct nvg_cmd *c, struct nvg_as *src, struct nvg_as *dst)
{ return copy_common(c, src, dst, VK_COPY_ACCELERATION_STRUCTURE_MODE_COMPACT_KHR) || wrap_build(c, dst) ? -1 : 0; }

int nvg_as_write_compacted_size(struct nvg_cmd *c, struct nvg_as *as, const struct nvg_buffer *dst, uint64_t off)
{
    if (c->error) return -1;
    struct nvg_device *d = c->d;
    struct rt_dev *rt = rt_get(d);
    if (!rt) { nvg_cmd_fail(c, -1, "ray tracing is not enabled on this device"); return -1; }
    if (!as || !as->built) { nvg_cmd_fail(c, -1, "compacted size of an acceleration structure that was never built"); return -1; }
    if (!dst || (off & 3) || !in_buffer(dst, off, 4)) { nvg_cmd_fail(c, -1, "compacted size destination: outside the buffer or not a multiple of 4"); return -1; }
    struct rt_cmd *x = rtc_get(c);
    if (!x) return -1;
    if (!x->npools || x->used == RT_POOL_QUERIES) {
        if (x->npools == x->cappools) {
            unsigned cap = x->cappools ? x->cappools * 2 : 8;
            VkQueryPool *np = realloc(x->pool, cap * sizeof *np);
            if (!np) { nvg_cmd_fail(c, VK_ERROR_OUT_OF_HOST_MEMORY, "no memory for a query pool"); return -1; }
            x->pool = np; x->cappools = cap;
        }
        VkQueryPoolCreateInfo qi = { VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO, NULL, 0, VK_QUERY_TYPE_ACCELERATION_STRUCTURE_COMPACTED_SIZE_KHR, RT_POOL_QUERIES, 0 };
        VkResult r = rt->CreatePool(d->dev, &qi, NULL, &x->pool[x->npools]);
        if (r) { nvg_cmd_fail(c, r, "vkCreateQueryPool: %d", r); return -1; }
        x->npools++; x->used = 0;
    }
    VkQueryPool pool = x->pool[x->npools - 1];
    uint32_t q = x->used++;
    struct nvg_hz_use u[2] = { { as->storage->rid, 0, 0, 0, 0, NVG_STAGE_AS_BUILD, NVG_ACCESS_AS_READ, 0 },
                               { dst->rid, 0, 0, 0, 0, NVG_STAGE_TRANSFER, NVG_ACCESS_TRANSFER_WRITE, 0 } };
    if (nvg_cmd_point(c, u, 2)) return -1;
    VkCommandBuffer cb = nvg_cb_vk(c->cb);
    VkMemoryBarrier2 mb = { VK_STRUCTURE_TYPE_MEMORY_BARRIER_2, NULL, NVG_STAGE_TRANSFER, 0, NVG_STAGE_AS_BUILD, 0 };
    VkDependencyInfo di = { VK_STRUCTURE_TYPE_DEPENDENCY_INFO, NULL, 0, 1, &mb, 0, NULL, 0, NULL };
    rt->ResetPool(cb, pool, q, 1);
    d->qf.CmdPipelineBarrier2(cb, &di);
    rt->WriteProps(cb, 1, &as->handle, VK_QUERY_TYPE_ACCELERATION_STRUCTURE_COMPACTED_SIZE_KHR, pool, q);
    mb = (VkMemoryBarrier2){ VK_STRUCTURE_TYPE_MEMORY_BARRIER_2, NULL, NVG_STAGE_AS_BUILD, 0, NVG_STAGE_TRANSFER, 0 };
    d->qf.CmdPipelineBarrier2(cb, &di);
    rt->CopyResults(cb, pool, q, 1, dst->buffer, off, 4, VK_QUERY_RESULT_WAIT_BIT);   /* 32-bit results: the uint32 Metal writes */
    return 0;
}

int nvg_as_use(struct nvg_cmd *c, struct nvg_as *as)
{
    if (c->error) return -1;
    if (!as) { nvg_cmd_fail(c, -1, "no acceleration structure"); return -1; }
    uint64_t st = NVG_STAGE_COMPUTE_SHADER | NVG_STAGE_FRAGMENT_SHADER | NVG_STAGE_VERTEX_SHADER;
    struct nvg_hz_use u[2] = { { as->storage->rid, 0, 0, 0, 0, st, NVG_ACCESS_AS_READ, 0 },
                               { as->wrap ? as->wrap->storage->rid : 0, 0, 0, 0, 0, st, NVG_ACCESS_AS_READ, 0 } };
    return nvg_cmd_point(c, u, as->wrap ? 2 : 1);
}
