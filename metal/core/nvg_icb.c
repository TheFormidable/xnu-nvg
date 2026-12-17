/* SPDX-License-Identifier: Apache-2.0 */
#define _POSIX_C_SOURCE 200809L   /* clock_gettime (nvg_queue.h) */
/* nvg-core, package "argumentos": indirect command buffers (nvg_icb.h). */
#include "nvg_icb.h"
#include "nvg_device_internal.h"
#include "nvg_render.h"
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

static uint32_t stage_slots(const struct nvg_icb *icb, uint32_t s) { return s < 3 ? icb->nbind[s] : 0; }
static uint32_t all_slots(const struct nvg_icb *icb) { return icb->nbind[0] + icb->nbind[1] + icb->nbind[2]; }
static struct nvg_icb_bind *binds(const struct nvg_icb *icb, uint32_t i, uint32_t s)
{
    return icb->bind + (size_t)i * all_slots(icb) + (s > 0 ? icb->nbind[0] : 0) + (s > 1 ? icb->nbind[1] : 0);
}
static void wrote(struct nvg_icb *icb) { atomic_fetch_add((_Atomic uint64_t *)&icb->version, 1); }
static uint64_t version(const struct nvg_icb *icb) { return atomic_load((_Atomic uint64_t *)&icb->version); }

int nvg_icb_create(const struct nvg_icb_desc *d, struct nvg_icb **out, char *why, size_t why_len)
{
    *out = NULL;
    uint32_t t = d->types;
    int render = (t & NVG_ICB_RENDER_TYPES) != 0, compute = (t & NVG_ICB_COMPUTE_TYPES) != 0;
    if (!t || (t & ~(NVG_ICB_RENDER_TYPES | NVG_ICB_COMPUTE_TYPES))) { nvg_say(why, why_len, "command types 0x%x are not Metal's", t); return -1; }
    if (render && compute) { nvg_say(why, why_len, "an indirect command buffer holds render or compute commands, not both"); return -1; }
    if (t & (NVG_ICB_DRAW_PATCHES | NVG_ICB_DRAW_INDEXED_PATCHES)) { nvg_say(why, why_len, "patch draws in indirect command buffers are not supported (no tessellation)"); return -1; }
    /* mesh draws (M11): the mesh function's buffers are the vertex stage's slots (it reads set 0 as the vertex function does) */
    if (!d->count) { nvg_say(why, why_len, "an indirect command buffer of 0 commands"); return -1; }
    uint32_t a = render ? d->max_vertex_buffers : d->max_kernel_buffers, b = render ? d->max_fragment_buffers : 0;
    /* object buffers (M11): only an ICB of mesh draws runs object functions */
    uint32_t o = render && (t & (NVG_ICB_DRAW_MESH | NVG_ICB_DRAW_MESH_THREADS)) ? d->max_object_buffers : 0;
    if (a > NVG_ADDRESS_TABLE_ENTRIES || b > NVG_ADDRESS_TABLE_ENTRIES || o > NVG_ADDRESS_TABLE_ENTRIES) {
        nvg_say(why, why_len, "more than %u buffers per stage", NVG_ADDRESS_TABLE_ENTRIES); return -1;
    }
    if (d->inherit_buffers) a = b = o = 0;   /* the commands set none */
    struct nvg_icb *icb = calloc(1, sizeof *icb);
    if (!icb) { nvg_say(why, why_len, "out of memory"); return VK_ERROR_OUT_OF_HOST_MEMORY; }
    icb->desc = *d; icb->nbind[0] = a; icb->nbind[1] = b; icb->nbind[2] = o;
    icb->cmd = calloc(d->count, sizeof *icb->cmd);
    icb->bind = a + b + o ? calloc((size_t)d->count * (a + b + o), sizeof *icb->bind) : NULL;
    if (!icb->cmd || (a + b + o && !icb->bind)) { nvg_icb_destroy(icb); nvg_say(why, why_len, "out of memory for %u commands", d->count); return VK_ERROR_OUT_OF_HOST_MEMORY; }
    nvg_say(why, why_len, "ok");
    *out = icb;
    return 0;
}
void nvg_icb_destroy(struct nvg_icb *icb)
{
    if (!icb) return;
    free(icb->cmd); free(icb->bind); free(icb);
}

/* ---- CPU encoding --------------------------------------------------------------------------------------------------- */
static void reset_one(struct nvg_icb *icb, uint32_t i)
{
    memset(&icb->cmd[i], 0, sizeof icb->cmd[i]);
    uint32_t n = all_slots(icb);
    if (n) memset(binds(icb, i, 0), 0, n * sizeof *icb->bind);
}
#define AT(i) do { if ((i) >= icb->desc.count) { nvg_say(why, why_len, "command %u of an indirect command buffer of %u", (i), icb->desc.count); return -1; } } while (0)

int nvg_icb_reset_command(struct nvg_icb *icb, uint32_t i)
{
    if (i >= icb->desc.count) return -1;
    reset_one(icb, i);
    wrote(icb);
    return 0;
}
int nvg_icb_set_raster(struct nvg_icb *icb, uint32_t i, uint32_t what, const struct nvg_depth_stencil_desc *ds, uint32_t v,
                       const float f[3], char *why, size_t why_len)
{
    AT(i);
    if (!(icb->desc.types & NVG_ICB_RENDER_TYPES)) { nvg_say(why, why_len, "raster state in a compute indirect command buffer"); return -1; }
    struct nvg_icb_cmd *x = &icb->cmd[i];
    switch (what) {
    case NVG_ICB_R_DS: if (ds) x->ds = *ds; else nvg_depth_stencil_default(&x->ds); break;
    case NVG_ICB_R_BIAS: x->bias = f[0]; x->slope = f[1]; x->bias_clamp = f[2]; break;
    case NVG_ICB_R_CLIP: x->clip = v; break;
    case NVG_ICB_R_CULL: x->cull = v; break;
    case NVG_ICB_R_WINDING: x->winding = v; break;
    case NVG_ICB_R_FILL: x->fill = v; break;
    default: nvg_say(why, why_len, "raster state %u", what); return -1;
    }
    x->rset |= what;
    wrote(icb);
    return 0;
}
int nvg_icb_set_pipeline(struct nvg_icb *icb, uint32_t i, void *p, char *why, size_t why_len)
{
    AT(i);
    if (icb->desc.inherit_pipeline) { nvg_say(why, why_len, "the indirect command buffer inherits its pipeline: commands set none"); return -1; }
    icb->cmd[i].pipeline = p;
    wrote(icb);
    return 0;
}
int nvg_icb_set_buffer(struct nvg_icb *icb, uint32_t i, uint32_t s, uint32_t index, const struct nvg_buffer *b, uint64_t off,
                       char *why, size_t why_len)
{
    AT(i);
    if (icb->desc.inherit_buffers) { nvg_say(why, why_len, "the indirect command buffer inherits its buffers: commands set none"); return -1; }
    if (s > 2 || index >= stage_slots(icb, s)) {
        nvg_say(why, why_len, "buffer %u of stage %u: the descriptor allows %u", index, s, stage_slots(icb, s)); return -1;
    }
    binds(icb, i, s)[index] = (struct nvg_icb_bind){ b, off };
    if (b) icb->cmd[i].set[s] |= 1u << index; else icb->cmd[i].set[s] &= ~(1u << index);
    wrote(icb);
    return 0;
}
int nvg_icb_set_vertex_stride(struct nvg_icb *icb, uint32_t i, uint32_t index, uint32_t stride, char *why, size_t why_len)
{
    AT(i);
    if (!(icb->desc.types & NVG_ICB_RENDER_TYPES)) { nvg_say(why, why_len, "attributeStride in a compute indirect command buffer"); return -1; }
    if (index >= 31) { nvg_say(why, why_len, "attributeStride: buffer index %u", index); return -1; }
    icb->cmd[i].vstride[index] = stride;
    icb->cmd[i].vstride_set |= 1u << index;
    wrote(icb);
    return 0;
}
int nvg_icb_set_barrier(struct nvg_icb *icb, uint32_t i, uint32_t on)
{
    if (i >= icb->desc.count) return -1;
    icb->cmd[i].barrier = on != 0;
    wrote(icb);
    return 0;
}
int nvg_icb_set_threadgroup_length(struct nvg_icb *icb, uint32_t i, uint32_t slot, uint32_t length, char *why, size_t why_len)
{
    AT(i);
    /* a render ICB: the object function's threadgroup memory of its mesh draws (setObjectThreadgroupMemoryLength, M11) */
    if (!(icb->desc.types & (NVG_ICB_COMPUTE_TYPES | NVG_ICB_DRAW_MESH | NVG_ICB_DRAW_MESH_THREADS))) {
        nvg_say(why, why_len, "threadgroup memory in a render indirect command buffer without mesh draws"); return -1;
    }
    if (slot >= NVG_TG_SLOTS) { nvg_say(why, why_len, "threadgroup memory index %u (NVGMetal has %u)", slot, NVG_TG_SLOTS); return -1; }
    icb->cmd[i].tg_len[slot] = length;
    wrote(icb);
    return 0;
}
int nvg_icb_draw(struct nvg_icb *icb, uint32_t i, uint32_t primitive, uint32_t vertex_start, uint32_t vertex_count,
                 uint32_t instance_count, uint32_t base_instance, char *why, size_t why_len)
{
    AT(i);
    if (!(icb->desc.types & NVG_ICB_DRAW)) { nvg_say(why, why_len, "drawPrimitives in an indirect command buffer made without MTLIndirectCommandTypeDraw"); return -1; }
    struct nvg_icb_cmd *x = &icb->cmd[i];
    x->kind = NVG_ICB_K_DRAW; x->primitive = primitive; x->vertex_start = vertex_start; x->vertex_count = vertex_count;
    x->instance_count = instance_count; x->base_instance = base_instance;
    wrote(icb);
    return 0;
}
int nvg_icb_draw_mesh(struct nvg_icb *icb, uint32_t i, const uint32_t groups[3], const uint32_t mesh_local[3],
                      const uint32_t object_local[3], char *why, size_t why_len)
{
    AT(i);
    if (!(icb->desc.types & (NVG_ICB_DRAW_MESH | NVG_ICB_DRAW_MESH_THREADS))) {
        nvg_say(why, why_len, "a mesh draw in an indirect command buffer made without MTLIndirectCommandTypeDrawMeshThreadgroups"); return -1;
    }
    struct nvg_icb_cmd *x = &icb->cmd[i];
    x->kind = NVG_ICB_K_MESH;
    memcpy(x->size, groups, sizeof x->size); memcpy(x->tg, mesh_local, sizeof x->tg);
    if (object_local) memcpy(x->olocal, object_local, sizeof x->olocal); else memset(x->olocal, 0, sizeof x->olocal);
    wrote(icb);
    return 0;
}
int nvg_icb_draw_indexed(struct nvg_icb *icb, uint32_t i, uint32_t primitive, uint32_t index_count, uint32_t index_type,
                         const struct nvg_buffer *index_buffer, uint64_t index_offset, uint32_t instance_count,
                         int32_t base_vertex, uint32_t base_instance, char *why, size_t why_len)
{
    AT(i);
    if (!(icb->desc.types & NVG_ICB_DRAW_INDEXED)) { nvg_say(why, why_len, "drawIndexedPrimitives in an indirect command buffer made without MTLIndirectCommandTypeDrawIndexed"); return -1; }
    if (!index_buffer) { nvg_say(why, why_len, "drawIndexedPrimitives without an index buffer"); return -1; }
    struct nvg_icb_cmd *x = &icb->cmd[i];
    x->kind = NVG_ICB_K_DRAW_INDEXED; x->primitive = primitive; x->index_count = index_count; x->index_type = index_type;
    x->index_buffer = index_buffer; x->index_offset = index_offset; x->instance_count = instance_count;
    x->base_vertex = base_vertex; x->base_instance = base_instance;
    wrote(icb);
    return 0;
}
int nvg_icb_dispatch(struct nvg_icb *icb, uint32_t i, int threads, const uint32_t size[3], const uint32_t tg[3], char *why, size_t why_len)
{
    AT(i);
    uint32_t need = threads ? NVG_ICB_DISPATCH_THREADS : NVG_ICB_DISPATCH;
    if (!(icb->desc.types & need)) {
        nvg_say(why, why_len, "%s in an indirect command buffer made without its type", threads ? "concurrentDispatchThreads" : "concurrentDispatchThreadgroups");
        return -1;
    }
    struct nvg_icb_cmd *x = &icb->cmd[i];
    x->kind = threads ? NVG_ICB_K_THREADS : NVG_ICB_K_GROUPS;
    memcpy(x->size, size, sizeof x->size); memcpy(x->tg, tg, sizeof x->tg);
    wrote(icb);
    return 0;
}

/* ---- blit encoder -------------------------------------------------------------------------------------------------- */
static int range_ok(struct nvg_cmd *c, const struct nvg_icb *icb, uint32_t first, uint32_t n, const char *what)
{
    if (c->error) return 0;
    if (!icb || first > icb->desc.count || n > icb->desc.count - first) {
        nvg_cmd_fail(c, -1, "%s: commands %u..%u of an indirect command buffer of %u", what, first, first + n, icb ? icb->desc.count : 0);
        return 0;
    }
    return 1;
}
int nvg_icb_blit_reset(struct nvg_cmd *c, struct nvg_icb *icb, uint32_t first, uint32_t n)
{
    if (!range_ok(c, icb, first, n, "resetCommandsInBuffer")) return -1;
    for (uint32_t i = 0; i < n; i++) reset_one(icb, first + i);
    return 0;
}
int nvg_icb_blit_copy(struct nvg_cmd *c, const struct nvg_icb *src, uint32_t first, uint32_t n, struct nvg_icb *dst, uint32_t dst_first)
{
    if (!range_ok(c, src, first, n, "copyIndirectCommandBuffer (source)") || !range_ok(c, dst, dst_first, n, "copyIndirectCommandBuffer (destination)")) return -1;
    const struct nvg_icb_desc *a = &src->desc, *b = &dst->desc;
    if (a->types != b->types || a->inherit_pipeline != b->inherit_pipeline || a->inherit_buffers != b->inherit_buffers ||
        src->nbind[0] > dst->nbind[0] || src->nbind[1] > dst->nbind[1] || src->nbind[2] > dst->nbind[2]) {
        nvg_cmd_fail(c, -1, "copyIndirectCommandBuffer between indirect command buffers of different descriptors");
        return -1;
    }
    /* memmove semantics within one ICB: copy in the safe direction */
    int back = src == dst && dst_first > first;
    for (uint32_t k = 0; k < n; k++) {
        uint32_t j = back ? n - 1 - k : k;
        struct nvg_icb_cmd x = src->cmd[first + j];
        dst->cmd[dst_first + j] = x;
        for (uint32_t s = 0; s < 3; s++) {
            struct nvg_icb_bind *d = binds(dst, dst_first + j, s);
            if (dst->nbind[s]) memset(d, 0, dst->nbind[s] * sizeof *d);
            if (src->nbind[s]) memmove(d, binds(src, first + j, s), src->nbind[s] * sizeof *d);
        }
    }
    return 0;
}
int nvg_icb_blit_optimize(struct nvg_cmd *c, struct nvg_icb *icb, uint32_t first, uint32_t n)
{
    return range_ok(c, icb, first, n, "optimizeIndirectCommandBuffer") ? 0 : -1;
}

/* ---- executions ---------------------------------------------------------------------------------------------------- */
/* every execution encoded in a command buffer, checked at commit against later CPU writes */
struct exec_rec { const struct nvg_icb *icb; uint64_t version; };
struct icb_cmd { struct exec_rec *r; size_t n, cap; int hooked; };
static void *cmd_make(struct nvg_cmd *c) { (void)c; return calloc(1, sizeof(struct icb_cmd)); }
static void cmd_release(struct nvg_cmd *c, void *p) { (void)c; struct icb_cmd *x = p; free(x->r); free(x); }

static int at_commit(struct nvg_cmd *c, void *arg)
{
    (void)arg;
    struct icb_cmd *x = c->ext[NVG_EXT_ICB];
    for (size_t i = 0; x && i < x->n; i++)
        if (version(x->r[i].icb) != x->r[i].version) {
            nvg_cmd_fail(c, -1, "an indirect command buffer was written by the CPU after an execution of it was encoded in "
                         "this command buffer: NVGMetal records an ICB's commands when the execution is encoded, so they "
                         "would run stale");
            return -1;
        }
    return 0;
}
static int remember(struct nvg_cmd *c, const struct nvg_icb *icb)
{
    struct icb_cmd *x = nvg_cmd_ext(c, NVG_EXT_ICB, cmd_make, cmd_release);
    if (!x || nvg_grow((void **)&x->r, &x->cap, x->n + 1, sizeof *x->r)) { nvg_cmd_fail(c, VK_ERROR_OUT_OF_HOST_MEMORY, "indirect command buffer execution"); return -1; }
    x->r[x->n++] = (struct exec_rec){ icb, version(icb) };
    if (!x->hooked) {
        if (nvg_cmd_on_commit(c, at_commit, NULL)) return -1;
        x->hooked = 1;
    }
    return 0;
}
static int exec_ok(struct nvg_cmd *c, const struct nvg_icb *icb, uint32_t first, uint32_t n, uint32_t types, const char *enc)
{
    if (!range_ok(c, icb, first, n, "executeCommandsInBuffer")) return 0;
    if (n > NVG_ICB_MAX_EXECUTE) { nvg_cmd_fail(c, -1, "executeCommandsInBuffer of %u commands (Metal's limit is %u)", n, NVG_ICB_MAX_EXECUTE); return 0; }
    if (!(icb->desc.types & types)) { nvg_cmd_fail(c, -1, "executeCommandsInBuffer in a %s encoder of an indirect command buffer of other commands", enc); return 0; }
    return 1;
}

/* the render encoder's pipeline and buffers are saved and put back around a replay (nvg_render_save, nvg_render.h) */
int nvg_icb_execute_render(struct nvg_cmd *c, struct nvg_icb *icb, uint32_t first, uint32_t n)
{
    if (!exec_ok(c, icb, first, n, NVG_ICB_RENDER_TYPES, "render")) return -1;
    if (!n) return 0;
    struct nvg_render_saved *saved = NULL;
    int changes = !icb->desc.inherit_pipeline || !icb->desc.inherit_buffers;
    for (uint32_t k = 0; k < n && !changes; k++) {   /* raster state (M12), object threadgroup memory (M11) */
        const struct nvg_icb_cmd *x = &icb->cmd[first + k];
        changes = x->rset != 0 || x->vstride_set != 0;
        for (uint32_t t = 0; t < NVG_TG_SLOTS && !changes; t++) changes = x->kind == NVG_ICB_K_MESH && x->tg_len[t];
    }
    if (changes && !(saved = nvg_render_save(c))) return -1;
    static const uint32_t stage[3] = { NVG_RENDER_STAGE_VERTEX, NVG_RENDER_STAGE_FRAGMENT, NVG_RENDER_STAGE_OBJECT };
    int e = 0;
    for (uint32_t k = 0; k < n && !e; k++) {
        uint32_t i = first + k;
        const struct nvg_icb_cmd *x = &icb->cmd[i];
        if (x->kind == NVG_ICB_K_NONE) continue;   /* reset (or never encoded): nothing runs */
        if (x->barrier) nvg_render_memory_barrier(c);
        if (!icb->desc.inherit_pipeline) {
            if (!x->pipeline) { nvg_cmd_fail(c, -1, "indirect command %u draws without a render pipeline state", i); e = -1; break; }
            nvg_render_set_pipeline(c, x->pipeline);
        }
        for (uint32_t s = 0; s < 3; s++) {
            const struct nvg_icb_bind *bb = binds(icb, i, s);
            for (uint32_t m = x->set[s]; m; m &= m - 1) {
                uint32_t j = (uint32_t)__builtin_ctz(m);
                nvg_render_set_buffer(c, stage[s], j, bb[j].b, bb[j].off);
            }
        }
        for (uint32_t m = x->vstride_set; m; m &= m - 1) {   /* the command's attributeStride */
            uint32_t j = (uint32_t)__builtin_ctz(m);
            nvg_render_set_vertex_stride(c, j, x->vstride[j]);
        }
        if (x->rset & NVG_ICB_R_DS) nvg_render_set_depth_stencil(c, &x->ds);
        if (x->rset & NVG_ICB_R_BIAS) nvg_render_set_depth_bias(c, x->bias, x->slope, x->bias_clamp);
        if (x->rset & NVG_ICB_R_CLIP) nvg_render_set_depth_clip(c, x->clip);
        if (x->rset & NVG_ICB_R_CULL) nvg_render_set_cull(c, x->cull);
        if (x->rset & NVG_ICB_R_WINDING) nvg_render_set_winding(c, x->winding);
        if (x->rset & NVG_ICB_R_FILL) nvg_render_set_fill(c, x->fill);
        if (c->error) { e = -1; break; }
        if (x->kind == NVG_ICB_K_MESH) {
            for (uint32_t t = 0; t < NVG_TG_SLOTS && !e; t++)   /* the object function's threadgroup memory (M11) */
                if (x->tg_len[t]) e = nvg_render_set_object_threadgroup_bytes(c, t, x->tg_len[t]);
            if (!e) e = nvg_render_draw_mesh(c, x->size, x->tg, x->olocal[0] ? x->olocal : NULL);
        }
        else if (x->kind == NVG_ICB_K_DRAW)
            e = nvg_render_draw(c, x->primitive, x->vertex_start, x->vertex_count, x->instance_count, x->base_instance);
        else
            e = nvg_render_draw_indexed(c, x->primitive, x->index_count, x->index_type, x->index_buffer, x->index_offset,
                                        x->instance_count, x->base_vertex, x->base_instance);
    }
    if (saved) nvg_render_restore(c, saved);
    if (e || c->error) return -1;
    return remember(c, icb);
}

int nvg_icb_execute_compute(struct nvg_cmd *c, struct nvg_icb *icb, uint32_t first, uint32_t n)
{
    if (!c->in_compute) { nvg_cmd_fail(c, -1, "executeCommandsInBuffer outside a compute encoder"); return -1; }
    if (!exec_ok(c, icb, first, n, NVG_ICB_COMPUTE_TYPES, "compute")) return -1;
    if (!n) return 0;
    /* the encoder's state, put back afterwards */
    struct nvg_kernel *kernel = c->kernel;
    uint64_t addr[NVG_ADDRESS_TABLE_ENTRIES], off[NVG_ADDRESS_TABLE_ENTRIES];
    const struct nvg_buffer *buf[NVG_ADDRESS_TABLE_ENTRIES];
    uint32_t tg_len[NVG_TG_SLOTS];
    memcpy(addr, c->addr, sizeof addr); memcpy(off, c->off, sizeof off); memcpy(buf, c->buf, sizeof buf);
    memcpy(tg_len, c->tg_len, sizeof tg_len);
    int e = 0;
    for (uint32_t k = 0; k < n && !e; k++) {
        uint32_t i = first + k;
        const struct nvg_icb_cmd *x = &icb->cmd[i];
        if (x->kind == NVG_ICB_K_NONE) continue;
        /* setBarrier: every dispatch here is already a barrier point of everything it uses */
        if (!icb->desc.inherit_pipeline) {
            if (!x->pipeline) { nvg_cmd_fail(c, -1, "indirect command %u dispatches without a compute pipeline state", i); e = -1; break; }
            nvg_compute_set_kernel(c, x->pipeline);
        }
        const struct nvg_icb_bind *bb = binds(icb, i, 0);
        for (uint32_t m = x->set[0]; m; m &= m - 1) {
            uint32_t j = (uint32_t)__builtin_ctz(m);
            nvg_compute_set_buffer(c, j, bb[j].b, bb[j].off);
        }
        for (uint32_t s = 0; s < NVG_TG_SLOTS; s++)
            if (x->tg_len[s]) nvg_compute_set_threadgroup_bytes(c, s, x->tg_len[s]);
        e = x->kind == NVG_ICB_K_GROUPS ? nvg_compute_dispatch_groups(c, x->size, x->tg) : nvg_compute_dispatch_threads(c, x->size, x->tg);
    }
    c->kernel = kernel;
    memcpy(c->addr, addr, sizeof addr); memcpy(c->off, off, sizeof off); memcpy(c->buf, buf, sizeof buf);
    memcpy(c->tg_len, tg_len, sizeof tg_len);
    if (e || c->error) return -1;
    return remember(c, icb);
}
