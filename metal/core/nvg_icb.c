/* SPDX-License-Identifier: Apache-2.0 */
#define _POSIX_C_SOURCE 200809L   /* clock_gettime (nvg_queue.h) */
/* nvg-core, package "argumentos": indirect command buffers (nvg_icb.h). */
#include "nvg_icb.h"
#include "nvg_device_internal.h"
#include "nvg_render.h"
#include "nvg_icb_gpu.h"
#include "nvg_args.h"
#include <stdio.h>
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

/* ---- GPU-visible memory (M12 phase 2, nvg_icb_gpu.h) ----------------------------------------------------------------- */
static uint8_t *rec_at(const struct nvg_icb *icb, uint32_t i) { return (uint8_t *)icb->gpu->contents + nvg_icbg_record(i); }
static void put32(uint8_t *r, uint32_t off, uint32_t v) { memcpy(r + off, &v, 4); }
static void put64(uint8_t *r, uint32_t off, uint64_t v) { memcpy(r + off, &v, 8); }
/* command i as the record a kernel would have written (a CPU write, or a blit's, on an ICB kernels can reach) */
static void mirror(struct nvg_icb *icb, uint32_t i)
{
    if (!icb->gpu || i >= icb->desc.count) return;
    const struct nvg_icb_cmd *x = &icb->cmd[i];
    uint8_t *r = rec_at(icb, i);
    memset(r, 0, NVG_ICBG_REC);
    uint32_t f = 0;
    if (x->kind == NVG_ICB_K_DRAW) {
        f |= NVG_ICBG_F_ARMED;
        put32(r, NVG_ICBG_DRAW, x->vertex_count); put32(r, NVG_ICBG_DRAW + 4, x->instance_count);
        put32(r, NVG_ICBG_DRAW + 8, x->vertex_start); put32(r, NVG_ICBG_DRAW + 12, x->base_instance);
    } else if (x->kind == NVG_ICB_K_DRAW_INDEXED) {
        f |= NVG_ICBG_F_ARMED | NVG_ICBG_F_INDEXED | (x->index_type == NVG_INDEX_UINT32 ? NVG_ICBG_F_INDEX32 : 0);
        put32(r, NVG_ICBG_DRAW, x->index_count); put32(r, NVG_ICBG_DRAW + 4, x->instance_count);
        put32(r, NVG_ICBG_DRAW + 12, (uint32_t)x->base_vertex); put32(r, NVG_ICBG_DRAW + 16, x->base_instance);
        put64(r, NVG_ICBG_INDEX, x->index_buffer ? x->index_buffer->address + x->index_offset : 0);
    } else if (x->kind == NVG_ICB_K_GROUPS || x->kind == NVG_ICB_K_THREADS) {
        f |= NVG_ICBG_F_ARMED | (x->kind == NVG_ICB_K_THREADS ? NVG_ICBG_F_THREADS : 0);
        for (int k = 0; k < 3; k++) { put32(r, NVG_ICBG_GRID + 4 * k, x->size[k]); put32(r, NVG_ICBG_TG + 4 * k, x->tg[k]); }
    }   /* a mesh draw stays a CPU command: kernels cannot encode one in Metal 3 */
    if (x->barrier) f |= NVG_ICBG_F_BARRIER;
    if (x->pipeline) { f |= NVG_ICBG_F_PSO; put64(r, NVG_ICBG_PSO, (uint64_t)(uintptr_t)x->pipeline); }
    put32(r, NVG_ICBG_FLAGS, f); put32(r, NVG_ICBG_PRIM, x->primitive);
    for (uint32_t t = 0; t < NVG_ICBG_TGLEN_N; t++) put32(r, NVG_ICBG_TGLEN + 4 * t, x->tg_len[t]);
    for (uint32_t s = 0; s < 2; s++) {
        const struct nvg_icb_bind *bb = binds(icb, i, s);
        uint32_t set = 0;
        for (uint32_t m = x->set[s]; m; m &= m - 1) {
            uint32_t j = (uint32_t)__builtin_ctz(m);
            if (!bb[j].b) continue;
            put64(r, (s ? NVG_ICBG_FBUF : NVG_ICBG_VBUF) + 8 * j, bb[j].b->address + bb[j].off); set |= 1u << j;
        }
        put32(r, s ? NVG_ICBG_FSET : NVG_ICBG_VSET, set);
    }
}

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
    if (icb->gpu) nvg_buffer_destroy(icb->gd, icb->gpu);
    free(icb->cmd); free(icb->bind); free(icb);
}

uint64_t nvg_icb_gpu_address(const struct nvg_icb *icb) { return icb && icb->gpu ? icb->gpu->address : 0; }
int nvg_icb_gpu_enable(struct nvg_device *d, struct nvg_icb *icb, uint64_t *address, char *why, size_t why_len)
{
    if (icb->gpu) { *address = icb->gpu->address; return 0; }
    *address = 0;
    if (icb->desc.types & (NVG_ICB_DRAW_MESH | NVG_ICB_DRAW_MESH_THREADS)) { nvg_say(why, why_len, "mesh draws are encoded by the CPU only"); return -1; }
    struct nvg_buffer *b = NULL;
    int r = nvg_buffer_create(d, nvg_icbg_bytes(icb->desc.count), NVG_STORAGE_SHARED, &b);
    if (r || !b || !b->contents) { if (b) nvg_buffer_destroy(d, b); nvg_say(why, why_len, "the memory of %u commands: %d", icb->desc.count, r); return r ? r : -1; }
    uint8_t *h = b->contents;
    put32(h, 0, NVG_ICBG_MAGIC); put32(h, NVG_ICBG_H_COUNT, icb->desc.count);
    put32(h, 8, icb->desc.types & NVG_ICB_COMPUTE_TYPES ? 2 : 1); put32(h, 12, NVG_ICBG_REC);
    icb->gd = d; icb->gpu = b;
    for (uint32_t i = 0; i < icb->desc.count; i++) mirror(icb, i);
    *address = b->address;
    return 0;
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
    wrote(icb); mirror(icb, i);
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
    wrote(icb); mirror(icb, i);
    return 0;
}
int nvg_icb_set_pipeline(struct nvg_icb *icb, uint32_t i, void *p, char *why, size_t why_len)
{
    AT(i);
    if (icb->desc.inherit_pipeline) { nvg_say(why, why_len, "the indirect command buffer inherits its pipeline: commands set none"); return -1; }
    icb->cmd[i].pipeline = p;
    wrote(icb); mirror(icb, i);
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
    wrote(icb); mirror(icb, i);
    return 0;
}
int nvg_icb_set_vertex_stride(struct nvg_icb *icb, uint32_t i, uint32_t index, uint32_t stride, char *why, size_t why_len)
{
    AT(i);
    if (!(icb->desc.types & NVG_ICB_RENDER_TYPES)) { nvg_say(why, why_len, "attributeStride in a compute indirect command buffer"); return -1; }
    if (index >= 31) { nvg_say(why, why_len, "attributeStride: buffer index %u", index); return -1; }
    icb->cmd[i].vstride[index] = stride;
    icb->cmd[i].vstride_set |= 1u << index;
    wrote(icb); mirror(icb, i);
    return 0;
}
int nvg_icb_set_barrier(struct nvg_icb *icb, uint32_t i, uint32_t on)
{
    if (i >= icb->desc.count) return -1;
    icb->cmd[i].barrier = on != 0;
    wrote(icb); mirror(icb, i);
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
    wrote(icb); mirror(icb, i);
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
    wrote(icb); mirror(icb, i);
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
    wrote(icb); mirror(icb, i);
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
    wrote(icb); mirror(icb, i);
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
    wrote(icb); mirror(icb, i);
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
    if (icb->gpu && n) {   /* in the command buffer's order: the GPU zeroes the records when it gets here */
        if (nvg_blit_fill_buffer(c, icb->gpu, nvg_icbg_record(first), (uint64_t)n * NVG_ICBG_REC, 0)) return -1;
    }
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
        if (dst->gpu && !src->gpu) mirror(dst, dst_first + j);
    }
    if (dst->gpu && src->gpu && n) {   /* what kernels wrote goes along, on the GPU and in order */
        const uint64_t so = nvg_icbg_record(first), dof = nvg_icbg_record(dst_first), len = (uint64_t)n * NVG_ICBG_REC;
        if (src->gpu == dst->gpu && so != dof) {   /* overlapping copies within one ICB: one record at a time, in the safe order */
            for (uint32_t k = 0; k < n; k++) {
                uint32_t j = dst_first > first ? n - 1 - k : k;
                if (nvg_blit_copy_buffer(c, src->gpu, nvg_icbg_record(first + j), dst->gpu, nvg_icbg_record(dst_first + j), NVG_ICBG_REC)) return -1;
            }
        } else if (so != dof || src != dst) {
            if (nvg_blit_copy_buffer(c, src->gpu, so, dst->gpu, dof, len)) return -1;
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

/* ---- executions of a GPU-encoded ICB (M12 phase 2) ------------------------------------------------------------------- */
#define GATHER_PRIMS 5u              /* MTLPrimitiveType point, line, line strip, triangle, triangle strip */
#define GATHER_MAX_DRAWS 262144u     /* records one execution may draw (slots x candidates x types x kinds) */
#define GATHER_INDEX_BUDGET (256ull << 20)
struct gather_tmp { struct nvg_device *d; struct nvg_buffer *args, *idx, *desc, *tables; };
static void gather_free(void *ctx, struct nvg_cb *cb)
{
    (void)cb;
    struct gather_tmp *g = ctx;
    nvg_buffer_destroy(g->d, g->args); nvg_buffer_destroy(g->d, g->idx); nvg_buffer_destroy(g->d, g->desc);
    if (g->tables) nvg_buffer_destroy(g->d, g->tables);
    free(g);
}
/* MTLPrimitiveType t in a pipeline of inputPrimitiveTopology cls (0: any) */
static int prim_fits(uint32_t cls, uint32_t t) { return !cls || (cls == 1 ? t == 0 : cls == 2 ? (t == 1 || t == 2) : (t == 3 || t == 4)); }
static uint32_t index_cap(uint32_t n)
{
    static uint32_t want;
    if (!want) {
        const char *e = getenv("NVG_ICB_INDEX_CAP");
        long v = e ? strtol(e, NULL, 10) : 0;
        want = v > 0 && v <= (1L << 26) ? (uint32_t)v : 65536u;
    }
    uint64_t fit = n ? GATHER_INDEX_BUDGET / 4 / n : want;
    return fit < want ? (uint32_t)fit : want;
}
static int render_gpu(struct nvg_cmd *c, struct nvg_icb *icb, uint32_t first, uint32_t n, const struct nvg_buffer *range,
                      uint64_t range_off, void *const *cands, uint32_t ncand);
int nvg_icb_execute_render_gpu(struct nvg_cmd *c, struct nvg_icb *icb, uint32_t first, uint32_t n, void *const *cands, uint32_t ncand)
{
    return render_gpu(c, icb, first, n, NULL, 0, cands, ncand);
}
int nvg_icb_execute_render_gpu_range(struct nvg_cmd *c, struct nvg_icb *icb, const struct nvg_buffer *range, uint64_t range_off,
                                     void *const *cands, uint32_t ncand)
{
    if (!range || (range_off & 3) || range_off > range->length || 8 > range->length - range_off) {
        nvg_cmd_fail(c, -1, "executeCommandsInBuffer:indirectBuffer: the range (8 bytes at %llu) is not inside the buffer, or the "
                     "offset is not a multiple of 4", (unsigned long long)range_off);
        return -1;
    }
    if (icb && !icb->gpu) {   /* a CPU-encoded ICB: its records, mirrored, go the gather's way, which carries draws and buffers only */
        for (uint32_t i = 0; i < icb->desc.count; i++) {
            const struct nvg_icb_cmd *x = &icb->cmd[i];
            if (x->kind == NVG_ICB_K_NONE) continue;
            if (x->rset || x->vstride_set || (x->kind != NVG_ICB_K_DRAW && x->kind != NVG_ICB_K_DRAW_INDEXED)) {
                nvg_cmd_fail(c, -1, "executeCommandsInBuffer:indirectBuffer: command %u sets raster state, attribute strides or draws a "
                             "mesh, which a range the GPU reads does not carry; use withRange:", i);
                return -1;
            }
        }
        char why[160] = "";
        if (nvg_icb_gpu_enable(c->d, icb, NULL, why, sizeof why)) { nvg_cmd_fail(c, -1, "executeCommandsInBuffer:indirectBuffer: %s", why); return -1; }
    }
    return render_gpu(c, icb, 0, icb ? icb->desc.count : 0, range, range_off, cands, ncand);
}
static int render_gpu(struct nvg_cmd *c, struct nvg_icb *icb, uint32_t first, uint32_t n, const struct nvg_buffer *range,
                      uint64_t range_off, void *const *cands, uint32_t ncand)
{
    if (!exec_ok(c, icb, first, n, NVG_ICB_RENDER_TYPES, "render")) return -1;
    if (!icb->gpu) return nvg_icb_execute_render(c, icb, first, n);
    if (!n) return 0;
    struct nvg_kernel *k = c->d->icb_gather_kernel;
    if (!k) { nvg_cmd_fail(c, -1, "executeCommandsInBuffer of an ICB kernels encode: the device has no nvg_icb_gather kernel"); return -1; }
    void *const none = NULL;
    if (icb->desc.inherit_pipeline) { cands = &none; ncand = 1; }   /* records carry no pipeline: the encoder's draws them all */
    if (!ncand) { nvg_cmd_fail(c, -1, "executeCommandsInBuffer: no pipeline made with supportIndirectCommandBuffers"); return -1; }
    /* a command's own buffers (inheritBuffers NO): each slot draws with its own address tables, which the kernel writes;
     * a vertex descriptor's attributes would still come from the encoder's vertex buffers, so that is refused */
    const int own = !icb->desc.inherit_buffers;
    for (uint32_t q = 0; own && q < ncand; q++)
        if (cands[q] && nvg_render_pipeline_has_vertex_descriptor(cands[q])) {
            nvg_cmd_fail(c, -1, "executeCommandsInBuffer: a kernel-encoded command's own buffers with a pipeline that has a vertex "
                         "descriptor (its attributes are fetched from the encoder's vertex buffers); use inheritBuffers or vertex pulling");
            return -1;
        }
    const int want_ix = (icb->desc.types & NVG_ICB_DRAW_INDEXED) != 0, want_draw = (icb->desc.types & NVG_ICB_DRAW) != 0;
    const uint32_t kinds = (uint32_t)want_ix + (uint32_t)want_draw;
    /* the combinations, candidate then kind (non-indexed first) then primitive type, as the kernel numbers them */
    uint32_t ncomb = 0;
    for (uint32_t q = 0; q < ncand; q++)
        for (uint32_t t = 0; t < GATHER_PRIMS; t++) ncomb += prim_fits(nvg_render_pipeline_topology_class(cands[q]), t) ? kinds : 0;
    if (!kinds || !ncomb || (uint64_t)ncomb * n > GATHER_MAX_DRAWS) {
        nvg_cmd_fail(c, -1, "executeCommandsInBuffer: %u commands x %u candidates is over the %u indirect draws one execution records",
                     n, ncomb, GATHER_MAX_DRAWS);
        return -1;
    }
    const uint32_t cap = want_ix ? index_cap(n) : 0;
    const uint64_t ts = c->d->ubo_align > TABLE_BYTES ? (c->d->ubo_align + TABLE_BYTES - 1) / c->d->ubo_align * c->d->ubo_align : TABLE_BYTES;
    struct gather_tmp *g = calloc(1, sizeof *g);
    if (!g) { nvg_cmd_fail(c, VK_ERROR_OUT_OF_HOST_MEMORY, "executeCommandsInBuffer"); return -1; }
    g->d = c->d;
    const uint64_t hdr = 32 + 2 * 32 * 8;
    if (nvg_buffer_create(c->d, (uint64_t)ncomb * n * 20, NVG_STORAGE_PRIVATE, &g->args) ||
        nvg_buffer_create(c->d, want_ix && cap ? (uint64_t)n * cap * 4 : 4, NVG_STORAGE_PRIVATE, &g->idx) ||
        nvg_buffer_create(c->d, own ? 2 * (uint64_t)n * ts : 256, NVG_STORAGE_PRIVATE, &g->tables) ||
        nvg_buffer_create_staging(c->d, hdr + 16ull * ncomb, &g->desc)) {
        gather_free(g, NULL); nvg_cmd_fail(c, VK_ERROR_OUT_OF_DEVICE_MEMORY, "executeCommandsInBuffer: scratch"); return -1;
    }
    uint8_t *w = g->desc->contents;
    memset(w, 0, hdr);
    put32(w, 0, first); put32(w, 4, n); put32(w, 8, ncomb); put32(w, 12, cap); put32(w, 16, (uint32_t)ts); put32(w, 20, (uint32_t)own);
    put64(w, 24, range ? range->address + range_off : 0);
    if (own && (nvg_render_stage_table(c, NVG_RENDER_STAGE_VERTEX, (uint64_t *)(w + 32)) ||
                nvg_render_stage_table(c, NVG_RENDER_STAGE_FRAGMENT, (uint64_t *)(w + 32 + 256)))) { gather_free(g, NULL); return -1; }
    uint32_t m = 0;
    for (uint32_t q = 0; q < ncand; q++)
        for (uint32_t ix = want_draw ? 0 : 1; ix <= (uint32_t)want_ix; ix++)
            for (uint32_t t = 0; t < GATHER_PRIMS; t++) {
                if (!prim_fits(nvg_render_pipeline_topology_class(cands[q]), t)) continue;
                put64(w, hdr + 16 * m, (uint64_t)(uintptr_t)cands[q]); put32(w, hdr + 8 + 16 * m, t); put32(w, hdr + 12 + 16 * m, ix);
                m++;
            }
    if (nvg_render_break(c, "executeCommandsInBuffer")) { gather_free(g, NULL); return -1; }
    const struct nvg_buffer *bufs[5] = { icb->gpu, g->args, g->idx, g->desc, g->tables };
    const uint32_t threads[3] = { ncomb * n, 1, 1 }, tg[3] = { 64, 1, 1 };
    if (nvg_cmd_builtin_dispatch(c, k, bufs, 5, threads, tg, 1) || nvg_cb_on_completed(c->cb, gather_free, g)) {
        if (!c->error) nvg_cmd_fail(c, VK_ERROR_OUT_OF_HOST_MEMORY, "executeCommandsInBuffer");
        gather_free(g, NULL); return -1;   /* deferred destroys: the GPU may still read them */
    }
    struct nvg_render_saved *saved = icb->desc.inherit_pipeline ? NULL : nvg_render_save(c);
    if (!icb->desc.inherit_pipeline && !saved) return -1;
    if (own) {   /* the tables are read as a uniform buffer from the vertex and fragment stages */
        struct nvg_hz_use u = { g->tables->rid, 0, 0, 0, 0, NVG_STAGE_VERTEX_SHADER | NVG_STAGE_FRAGMENT_SHADER, NVG_ACCESS_UNIFORM_READ, 0 };
        if (nvg_render_use(c, &u, 1)) { if (saved) nvg_render_restore(c, saved); return -1; }
    }
    int e = 0;
    m = 0;
    for (uint32_t q = 0; q < ncand && !e; q++) {
        if (cands[q]) nvg_render_set_pipeline(c, cands[q]);
        for (uint32_t ix = want_draw ? 0 : 1; ix <= (uint32_t)want_ix && !e; ix++)
            for (uint32_t t = 0; t < GATHER_PRIMS && !e; t++) {
                if (!prim_fits(nvg_render_pipeline_topology_class(cands[q]), t)) continue;
                const uint64_t base = (uint64_t)m * n * 20;
                if (!own) e = nvg_render_draw_indirect_n(c, t, ix ? NVG_INDEX_UINT32 : 0, ix ? g->idx : NULL, g->args, base, n, 20);
                for (uint32_t j = 0; own && j < n && !e; j++) {
                    nvg_render_stage_table_at(c, NVG_RENDER_STAGE_VERTEX, g->tables->buffer, j * ts, g->tables->address + j * ts);
                    nvg_render_stage_table_at(c, NVG_RENDER_STAGE_FRAGMENT, g->tables->buffer, (n + j) * ts, g->tables->address + (n + j) * ts);
                    e = nvg_render_draw_indirect_n(c, t, ix ? NVG_INDEX_UINT32 : 0, ix ? g->idx : NULL, g->args, base + 20ull * j, 1, 20);
                }
                m++;
            }
    }
    if (own) { nvg_render_stage_table_release(c, NVG_RENDER_STAGE_VERTEX); nvg_render_stage_table_release(c, NVG_RENDER_STAGE_FRAGMENT); }
    if (saved) nvg_render_restore(c, saved);
    return e || c->error ? -1 : 0;
}

__attribute__((weak)) int nvg_args_dispatch_indirect_table(struct nvg_cmd *c, const struct nvg_buffer *b, uint64_t off, const uint32_t tg[3],
                                                          const struct nvg_buffer *table, uint64_t toff)
{
    (void)b; (void)off; (void)tg; (void)table; (void)toff;
    nvg_cmd_fail(c, -1, "executeCommandsInBuffer (GPU-encoded, compute) needs the arguments package (nvg_args.c), not linked");
    return -1;
}
/* ---- compute executions of a GPU-encoded ICB --------------------------------------------------------------------- */
#define CSHAPES_MAX 16u              /* shapes one candidate runs at */
struct cshape { void *pso; uint32_t tg[3], tglen[NVG_ICBG_TGLEN_N]; };
struct cgather_tmp { struct nvg_device *d; struct nvg_buffer *args, *desc, *tables; };
static void cgather_free(void *ctx, struct nvg_cb *cb)
{
    (void)cb;
    struct cgather_tmp *g = ctx;
    nvg_buffer_destroy(g->d, g->args); nvg_buffer_destroy(g->d, g->desc);
    if (g->tables) nvg_buffer_destroy(g->d, g->tables);
    free(g);
}
static int tg_ok(const uint32_t tg[3]) { return tg[0] && tg[1] && tg[2] && (uint64_t)tg[0] * tg[1] * tg[2] <= 1024; }
static int add_shape(struct cshape *sh, uint32_t *n, uint32_t cap, void *pso, const uint32_t tg[3], const uint32_t *tglen)
{
    if (!tg_ok(tg)) return 0;
    for (uint32_t i = 0; i < *n; i++)
        if (sh[i].pso == pso && !memcmp(sh[i].tg, tg, 12) && !memcmp(sh[i].tglen, tglen, sizeof sh[i].tglen)) return 0;
    if (*n >= cap) return -1;
    sh[*n].pso = pso; memcpy(sh[*n].tg, tg, 12); memcpy(sh[*n].tglen, tglen, sizeof sh[*n].tglen);
    (*n)++;
    return 0;
}
int nvg_icb_execute_compute_gpu(struct nvg_cmd *c, struct nvg_icb *icb, uint32_t first, uint32_t n, const struct nvg_buffer *range,
                                uint64_t range_off, struct nvg_kernel *const *cands, const uint32_t (*shapes)[3],
                                const uint32_t *nshapes, uint32_t ncand)
{
    if (!c->in_compute) { nvg_cmd_fail(c, -1, "executeCommandsInBuffer outside a compute encoder"); return -1; }
    if (range) { first = 0; n = icb ? icb->desc.count : 0; }
    if (!exec_ok(c, icb, first, n, NVG_ICB_COMPUTE_TYPES, "compute")) return -1;
    if (range && ((range_off & 3) || range_off > range->length || 8 > range->length - range_off)) {
        nvg_cmd_fail(c, -1, "executeCommandsInBuffer:indirectBuffer: the range (8 bytes at %llu) is not inside the buffer, or the "
                     "offset is not a multiple of 4", (unsigned long long)range_off);
        return -1;
    }
    if (!icb->gpu && !range) return nvg_icb_execute_compute(c, icb, first, n);
    if (!icb->gpu) {   /* a CPU-encoded ICB with a range the GPU wrote: its records, mirrored, go the same way */
        char why[160] = "";
        if (nvg_icb_gpu_enable(c->d, icb, NULL, why, sizeof why)) { nvg_cmd_fail(c, -1, "executeCommandsInBuffer:indirectBuffer: %s", why); return -1; }
    }
    if (!n) return 0;
    struct nvg_kernel *gk = c->d->icb_gather_compute_kernel;
    if (!gk) { nvg_cmd_fail(c, -1, "executeCommandsInBuffer of a compute ICB kernels encode: the device has no nvg_icb_gather_compute kernel"); return -1; }
    struct nvg_kernel *const enc_k = c->kernel;
    const int inherit = icb->desc.inherit_pipeline != 0;
    uint32_t enc_shapes = 0;
    if (inherit) {   /* records carry no kernel: the encoder's runs them all, at the shapes given for it if it is a candidate */
        if (!enc_k) { nvg_cmd_fail(c, -1, "executeCommandsInBuffer: an ICB that inherits its pipeline, with no compute pipeline set"); return -1; }
        uint32_t at = 0;
        for (uint32_t q = 0; q < ncand; q++) { if (cands[q] == enc_k) { shapes += at; enc_shapes = nshapes[q]; break; } at += nshapes[q]; }
        static const uint32_t warp[1][3] = { { 32, 1, 1 } };   /* not a candidate: a warp, and what the records hold */
        if (!enc_shapes) { shapes = warp; enc_shapes = 1; }
        cands = &enc_k; nshapes = &enc_shapes; ncand = 1;
    }
    if (!ncand) { nvg_cmd_fail(c, -1, "executeCommandsInBuffer: no compute pipeline made with supportIndirectCommandBuffers"); return -1; }
    uint32_t etglen[NVG_ICBG_TGLEN_N];   /* the encoder's threadgroup memory lengths: a command that sets none uses them */
    for (uint32_t t = 0; t < NVG_ICBG_TGLEN_N; t++) etglen[t] = c->tg_len[t];
    /* the shapes: the frontal's for each candidate, then every one the records of the range hold now (Shared memory:
     * what earlier executions' kernels encoded), each candidate's in its own block */
    struct cshape *sh = calloc((size_t)ncand * CSHAPES_MAX, sizeof *sh);
    uint32_t *nsh = calloc(ncand, sizeof *nsh);
    if (!sh || !nsh) { free(sh); free(nsh); nvg_cmd_fail(c, VK_ERROR_OUT_OF_HOST_MEMORY, "executeCommandsInBuffer"); return -1; }
    uint32_t over = 0, at = 0;
    for (uint32_t q = 0; q < ncand; q++) {
        void *tok = inherit ? NULL : (void *)cands[q];
        for (uint32_t j = 0; j < nshapes[q]; j++) over |= (uint32_t)add_shape(sh + q * CSHAPES_MAX, &nsh[q], CSHAPES_MAX, tok, shapes[at + j], etglen) != 0;
        at += nshapes[q];
    }
    for (uint32_t s = 0; s < n; s++) {
        const uint8_t *r = rec_at(icb, first + s);
        uint32_t f, tg[3], tl[NVG_ICBG_TGLEN_N]; uint64_t pso;
        memcpy(&f, r + NVG_ICBG_FLAGS, 4);
        if (!(f & NVG_ICBG_F_ARMED)) continue;
        memcpy(&pso, r + NVG_ICBG_PSO, 8); memcpy(tg, r + NVG_ICBG_TG, 12); memcpy(tl, r + NVG_ICBG_TGLEN, sizeof tl);
        for (uint32_t t = 0; t < NVG_ICBG_TGLEN_N; t++) if (!tl[t]) tl[t] = etglen[t];
        for (uint32_t q = 0; q < ncand; q++)
            if (inherit || pso == (uint64_t)(uintptr_t)cands[q])
                over |= (uint32_t)add_shape(sh + q * CSHAPES_MAX, &nsh[q], CSHAPES_MAX, inherit ? NULL : (void *)cands[q], tg, tl) != 0;
    }
    uint32_t ncomb = 0;
    for (uint32_t q = 0; q < ncand; q++) ncomb += nsh[q];
    if (over) { static int said; if (!said++) fprintf(stderr, "nvg: executeCommandsInBuffer (compute, GPU-encoded): more than %u threadgroup shapes for one kernel; commands of the others do not run\n", CSHAPES_MAX); }
    if (!ncomb || (uint64_t)ncomb * n > GATHER_MAX_DRAWS) {
        free(sh); free(nsh);
        if (!ncomb) return remember(c, icb);   /* no candidate has a shape: nothing can run (no command is armed) */
        nvg_cmd_fail(c, -1, "executeCommandsInBuffer: %u commands x %u kernel shapes is over the %u indirect dispatches one execution records",
                     n, ncomb, GATHER_MAX_DRAWS);
        return -1;
    }
    const int own = !icb->desc.inherit_buffers;
    const uint64_t ts = c->d->ubo_align > TABLE_BYTES ? (c->d->ubo_align + TABLE_BYTES - 1) / c->d->ubo_align * c->d->ubo_align : TABLE_BYTES;
    struct cgather_tmp *g = calloc(1, sizeof *g);
    if (!g) { free(sh); free(nsh); nvg_cmd_fail(c, VK_ERROR_OUT_OF_HOST_MEMORY, "executeCommandsInBuffer"); return -1; }
    g->d = c->d;
    const uint64_t hdr = 32 + 32 + 32 * 8, crec = 56;
    if (nvg_buffer_create(c->d, (uint64_t)ncomb * n * 12, NVG_STORAGE_PRIVATE, &g->args) ||
        nvg_buffer_create(c->d, own ? (uint64_t)n * ts : 256, NVG_STORAGE_PRIVATE, &g->tables) ||
        nvg_buffer_create_staging(c->d, hdr + crec * ncomb, &g->desc)) {
        free(sh); free(nsh); cgather_free(g, NULL); nvg_cmd_fail(c, VK_ERROR_OUT_OF_DEVICE_MEMORY, "executeCommandsInBuffer: scratch"); return -1;
    }
    uint8_t *w = g->desc->contents;
    memset(w, 0, hdr + crec * ncomb);
    put32(w, 0, first); put32(w, 4, n); put32(w, 8, ncomb); put32(w, 12, (uint32_t)ts); put32(w, 16, (uint32_t)own);
    put64(w, 24, range ? range->address + range_off : 0);
    for (uint32_t t = 0; t < NVG_ICBG_TGLEN_N; t++) put32(w, 32 + 4 * t, etglen[t]);
    if (own) {
        uint64_t *kt = (uint64_t *)(w + 64);
        memcpy(kt, c->addr, sizeof c->addr);
        nvg_table_fill_unbound(c, kt, NULL);
    }
    uint32_t m = 0;
    for (uint32_t q = 0; q < ncand; q++)
        for (uint32_t j = 0; j < nsh[q]; j++, m++) {
            const struct cshape *x = &sh[q * CSHAPES_MAX + j];
            uint8_t *e = w + hdr + crec * m;
            put64(e, 0, (uint64_t)(uintptr_t)x->pso);
            for (int k = 0; k < 3; k++) put32(e, 8 + 4 * k, x->tg[k]);
            for (uint32_t t = 0; t < NVG_ICBG_TGLEN_N; t++) put32(e, 20 + 4 * t, x->tglen[t]);
        }
    const struct nvg_buffer *bufs[4] = { icb->gpu, g->args, g->desc, g->tables };
    const uint32_t threads[3] = { ncomb * n, 1, 1 }, gtg[3] = { 64, 1, 1 };
    if (nvg_cmd_builtin_dispatch(c, gk, bufs, 4, threads, gtg, 1) || nvg_cb_on_completed(c->cb, cgather_free, g)) {
        if (!c->error) nvg_cmd_fail(c, VK_ERROR_OUT_OF_HOST_MEMORY, "executeCommandsInBuffer");
        free(sh); free(nsh); cgather_free(g, NULL); return -1;
    }
    /* the dispatches, slot by slot (each slot: every candidate shape, all but one of them empty), so that the commands
     * run in their order; a command's own buffers are addresses the tracker does not see, so with them a memory barrier
     * follows each slot */
    uint32_t tg_len[NVG_TG_SLOTS];
    memcpy(tg_len, c->tg_len, sizeof tg_len);
    PFN_vkCmdPipelineBarrier2 pb = own ? (PFN_vkCmdPipelineBarrier2)c->d->gdpa(c->d->dev, "vkCmdPipelineBarrier2") : NULL;
    int e = 0;
    for (uint32_t s = 0; s < n && !e; s++) {
        m = 0;
        for (uint32_t q = 0; q < ncand && !e; q++) {
            c->kernel = cands[q];
            for (uint32_t j = 0; j < nsh[q] && !e; j++, m++) {
                const struct cshape *x = &sh[q * CSHAPES_MAX + j];
                for (uint32_t t = 0; t < NVG_ICBG_TGLEN_N; t++) c->tg_len[t] = (x->tglen[t] + 15) & ~15u;
                e = nvg_args_dispatch_indirect_table(c, g->args, ((uint64_t)m * n + s) * 12, x->tg, own ? g->tables : NULL, own ? s * ts : 0);
            }
        }
        if (pb && !e) {
            VkMemoryBarrier2 mb = { VK_STRUCTURE_TYPE_MEMORY_BARRIER_2, NULL, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT,
                                    VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT };
            VkDependencyInfo di = { VK_STRUCTURE_TYPE_DEPENDENCY_INFO, NULL, 0, 1, &mb, 0, NULL, 0, NULL };
            pb(nvg_cb_vk(c->cb), &di);
        }
    }
    c->kernel = enc_k;
    memcpy(c->tg_len, tg_len, sizeof tg_len);
    free(sh); free(nsh);
    if (e || c->error) return -1;
    return remember(c, icb);
}
