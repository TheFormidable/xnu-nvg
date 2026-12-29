/* SPDX-License-Identifier: GPL-3.0-only */
#define _POSIX_C_SOURCE 200809L
/* Host test of nvg_rt on a CPU Vulkan implementation that has VK_KHR_acceleration_structure and VK_KHR_ray_query (Mesa
 * lavapipe 25+). A scene of three bottom-level structures (two indexed triangles with padded vertices, one triangle with
 * Float2 vertices and a transformation matrix, one bounding box) and a top-level structure of four instances (rotation,
 * translation, masks, user ids, SBT offsets, opaque and winding options) is built through nvg_rt from Metal-shaped
 * descriptors; a compute kernel (testdata/rt_kernel.comp, reading the structure's address from the argument table, as
 * the production design does) casts 384 rays with ray queries and every answer is compared with a CPU ray tracer:
 * type, distance, instance, user id, primitive, geometry, SBT offset (which checks the conversion kernel, also from a
 * Private instance buffer written by the GPU). Then: compaction, refit, copy and every refusal with its reason. Without such a device the test says so and passes. */
#include "nvg_rt.h"
#include "nvg_device_internal.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vulkan/vulkan.h>
#include "testdata/test_rt_spv.h"

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

static struct nvg_device *D;
static struct nvg_cq *Q;

/* ---- pure: matrix layout and descriptor sizes ----------------------------------------------------------------------------- */
static void conversion(void)
{
    /* Metal column-major packed 4x3: columns (1,2,3) (4,5,6) (7,8,9) (10,11,12) -> Vulkan rows (1 4 7 10) (2 5 8 11) (3 6 9 12) */
    const float m[12] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12 }, rows[12] = { 1, 4, 7, 10, 2, 5, 8, 11, 3, 6, 9, 12 };
    float v[12];
    nvg_as_convert_matrix(m, 0, v);
    CHECK(!memcmp(v, rows, sizeof v));
    nvg_as_convert_matrix(rows, 1, v);
    CHECK(!memcmp(v, rows, sizeof v));
    CHECK(nvg_as_instance_size(NVG_AS_INSTANCE_DEFAULT) == 64 && nvg_as_instance_size(NVG_AS_INSTANCE_USER_ID) == 68);
    CHECK(nvg_as_instance_size(NVG_AS_INSTANCE_MOTION) == 44 && nvg_as_instance_size(NVG_AS_INSTANCE_INDIRECT) == 72);
    CHECK(nvg_as_instance_size(NVG_AS_INSTANCE_INDIRECT_MOTION) == 48 && nvg_as_instance_size(5) == 0);
}

/* ---- harness ------------------------------------------------------------------------------------------------------------ */
struct build_ctx { struct nvg_device *d; VkShaderModule module; };
static VkResult build_kernel(void *ctx, VkPipelineLayout layout, const uint32_t local[3], const uint32_t tg[NVG_TG_SLOTS], VkPipeline *out)
{
    struct build_ctx *b = ctx;
    (void)tg;
    VkDevice dev = nvg_device_vk(b->d);
    PFN_vkCreateComputePipelines create = (PFN_vkCreateComputePipelines)nvg_device_gdpa(b->d)(dev, "vkCreateComputePipelines");
    VkSpecializationMapEntry me[3] = { { 0, 0, 4 }, { 1, 4, 4 }, { 2, 8, 4 } };
    VkSpecializationInfo si = { 3, me, 12, local };
    VkComputePipelineCreateInfo ci = { VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO, NULL, 0,
                                       { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_COMPUTE_BIT,
                                         b->module, "main", &si }, layout, VK_NULL_HANDLE, 0 };
    return create(dev, VK_NULL_HANDLE, 1, &ci, NULL, out);
}
static struct nvg_buffer *mk(uint64_t len, uint32_t storage, const void *data)
{
    struct nvg_buffer *b = NULL;
    CHECK(nvg_buffer_create(D, len, storage, &b) == 0 && b);
    if (b && data && b->contents) memcpy(b->contents, data, len);
    return b;
}
static struct nvg_cmd *begin(void) { struct nvg_cmd *c = nvg_cmd_create(D, Q); CHECK(c != NULL); return c; }
static int finish(struct nvg_cmd *c)
{
    int e = nvg_cmd_error(c);
    if (e) fprintf(stderr, "  command buffer error: %s\n", nvg_cmd_error_text(c));
    CHECK(e == 0);
    CHECK(nvg_cmd_commit_hooks(c) == 0);
    struct nvg_cb *cb = nvg_cmd_cb(c);
    nvg_cb_retain(cb);
    CHECK(nvg_cb_commit(cb) == 0);
    nvg_cmd_release(c);
    nvg_cb_wait_completed(cb);
    int ok = nvg_cb_status(cb) == NVG_CB_COMPLETED;
    nvg_cb_release(cb);
    CHECK(ok);
    return ok && !e;
}
/* a command buffer that must refuse: the reason has to contain want, and nothing is submitted */
static void refused(struct nvg_cmd *c, const char *want)
{
    const char *t = nvg_cmd_error_text(c);
    checks++;
    if (!nvg_cmd_error(c) || !t || !strstr(t, want)) { failures++; fprintf(stderr, "FAIL %s:%d wanted a refusal with \"%s\", got \"%s\"\n", __FILE__, __LINE__, want, t ? t : "none"); }
    nvg_cmd_release(c);
}

/* ---- the scene ---------------------------------------------------------------------------------------------------------- */
struct vtx16 { float x, y, z, pad; };
static const struct vtx16 QUAD[4] = { { -1, -1, 0, 0 }, { 1, -1, 0, 0 }, { 1, 1, 0, 0 }, { -1, 1, 0, 0 } };
static const uint16_t QUAD_IDX[6] = { 0, 1, 2, 0, 2, 3 };
static const float TRI2[6] = { 0, 0, 1, 0, 0, 1 };              /* Float2 xy, z = 0 until the geometry's matrix moves it to -2 */
static const float TRI_XF[12] = { 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, -2 };
static const float BOX[8] = { -0.5f, -0.5f, -0.5f, 0.5f, 0.5f, 0.5f, 0, 0 };   /* min, max, padding to the 32-byte stride */
#define NINST 4
struct inst_def { int blas; float m[12]; uint32_t options, mask, ift, user; };
static struct inst_def INST[NINST] = {
    { 0, { 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0 }, 0, 0xff, 3, 7 },
    { 0, { 0, 1, 0, -1, 0, 0, 0, 0, 1, 8, 0, 0 }, NVG_AS_INST_FRONT_CCW, 0x2, 4, 9 },
    { 1, { 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 5, 0 }, NVG_AS_INST_OPAQUE, 0xff, 5, 11 },
    { 2, { 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, -5, 0 }, 0, 0xff, 6, 13 },
};
static void fill_instances(uint8_t *dst, int row_major, int userid)
{
    size_t sz = userid ? 68 : 64;
    for (int i = 0; i < NINST; i++) {
        uint8_t *p = dst + (size_t)i * sz;
        memset(p, 0, sz);
        float rows[12];
        if (row_major) nvg_as_convert_matrix(INST[i].m, 0, rows);   /* the same transform, laid out as rows */
        memcpy(p, row_major ? rows : INST[i].m, 48);
        uint32_t idx = (uint32_t)INST[i].blas;
        memcpy(p + 48, &INST[i].options, 4); memcpy(p + 52, &INST[i].mask, 4); memcpy(p + 56, &INST[i].ift, 4); memcpy(p + 60, &idx, 4);
        if (userid) memcpy(p + 64, &INST[i].user, 4);
    }
}

struct scene {
    struct nvg_buffer *quad, *qidx, *tri, *xf, *box, *scratch, *inst, *compact;
    struct nvg_as *blas[3], *tlas;
    struct nvg_as_geometry gq, gt, gb;
};
static void geometries(struct scene *s)
{
    s->gq = (struct nvg_as_geometry){ .kind = NVG_AS_GEOM_TRIANGLES, .count = 2, .opaque = 1, .allow_duplicate = 1, .ift_offset = 0,
        .vertex = s->quad, .vertex_stride = 16, .vertex_format = NVG_AS_VF_FLOAT3, .vertex_count = 4,
        .index = s->qidx, .index_type = 0 };
    s->gt = (struct nvg_as_geometry){ .kind = NVG_AS_GEOM_TRIANGLES, .count = 1, .opaque = 0, .allow_duplicate = 1,
        .vertex = s->tri, .vertex_stride = 0, .vertex_format = NVG_AS_VF_FLOAT2, .transform = s->xf };
    s->gb = (struct nvg_as_geometry){ .kind = NVG_AS_GEOM_BOXES, .count = 1, .opaque = 0, .allow_duplicate = 1,
        .boxes = s->box, .boxes_stride = 32 };
}
static struct nvg_as_desc prim(const struct nvg_as_geometry *g, uint32_t usage)
{
    return (struct nvg_as_desc){ .type = NVG_AS_PRIMITIVE, .usage = usage, .geom = g, .ngeom = 1 };
}
static struct nvg_as_desc top(struct scene *s, struct nvg_as *const *blas, uint32_t usage, int userid, int row_major)
{
    return (struct nvg_as_desc){ .type = NVG_AS_INSTANCE, .usage = usage, .ninstances = NINST, .instances = s->inst,
        .instance_stride = 0, .instance_type = userid ? NVG_AS_INSTANCE_USER_ID : NVG_AS_INSTANCE_DEFAULT, .matrix_row_major = (uint32_t)row_major,
        .blas = blas, .nblas = 3 };
}
static struct nvg_as *mk_as(const struct nvg_as_desc *d, struct nvg_as_sizes *sz)
{
    char why[200];
    CHECK(nvg_as_sizes(D, d, sz, why, sizeof why) == 0);
    CHECK(sz->as_size > 0 && sz->build_scratch > 0);
    struct nvg_as *a = NULL;
    CHECK(nvg_as_create(D, sz->as_size, &a, why, sizeof why) == 0 && a);
    return a;
}

/* ---- CPU ray tracer ----------------------------------------------------------------------------------------------------- */
struct ray { float o[3], tmin, d[3], tmax; uint32_t mask, flags; };
struct hit { uint32_t type; float t; uint32_t inst, user, prim, geom, ift; };
static void sub(const double *a, const double *b, double *r) { for (int i = 0; i < 3; i++) r[i] = a[i] - b[i]; }
static void cross(const double *a, const double *b, double *r) { r[0] = a[1]*b[2]-a[2]*b[1]; r[1] = a[2]*b[0]-a[0]*b[2]; r[2] = a[0]*b[1]-a[1]*b[0]; }
static double dot(const double *a, const double *b) { return a[0]*b[0] + a[1]*b[1] + a[2]*b[2]; }
static void xform(const float *m, const double *p, double *r) { for (int i = 0; i < 3; i++) r[i] = m[0 + i] * p[0] + m[3 + i] * p[1] + m[6 + i] * p[2] + m[9 + i]; }
static int tri_hit(const struct ray *ray, const double *a, const double *b, const double *c, double *t)
{
    double o[3] = { ray->o[0], ray->o[1], ray->o[2] }, d[3] = { ray->d[0], ray->d[1], ray->d[2] };
    double e1[3], e2[3], p[3], s[3], q[3];
    sub(b, a, e1); sub(c, a, e2); cross(d, e2, p);
    double det = dot(e1, p);
    if (fabs(det) < 1e-12) return 0;
    sub(o, a, s);
    double u = dot(s, p) / det;
    cross(s, e1, q);
    double v = dot(d, q) / det;
    if (u < 0 || v < 0 || u + v > 1) return 0;
    *t = dot(e2, q) / det;
    return *t > ray->tmin && *t < ray->tmax;
}
static struct hit cpu_trace(const struct ray *ray)
{
    struct hit best = { 0, 1e30f, 0, 0, 0, 0, 0 };
    for (int i = 0; i < NINST; i++) {
        if (!(ray->mask & INST[i].mask)) continue;
        const float *m = INST[i].m;
        double t;
        if (INST[i].blas == 0) {
            for (int p = 0; p < 2; p++) {
                double v[3][3];
                for (int k = 0; k < 3; k++) { double q[3] = { QUAD[QUAD_IDX[p * 3 + k]].x, QUAD[QUAD_IDX[p * 3 + k]].y, 0 }; xform(m, q, v[k]); }
                if (tri_hit(ray, v[0], v[1], v[2], &t) && t < best.t) best = (struct hit){ 1, (float)t, (uint32_t)i, INST[i].user, (uint32_t)p, 0, INST[i].ift };
            }
        } else if (INST[i].blas == 1) {
            double v[3][3];
            for (int k = 0; k < 3; k++) { double q[3] = { TRI2[2 * k], TRI2[2 * k + 1], 0 }, q2[3]; xform(TRI_XF, q, q2); xform(m, q2, v[k]); }
            if (tri_hit(ray, v[0], v[1], v[2], &t) && t < best.t) best = (struct hit){ 1, (float)t, (uint32_t)i, INST[i].user, 0, 0, INST[i].ift };
        } else {   /* the box, translation only */
            double lo[3], hi[3], tn = ray->tmin, tf = 1e30;
            for (int k = 0; k < 3; k++) { lo[k] = BOX[k] + m[9 + k]; hi[k] = BOX[3 + k] + m[9 + k]; }
            int ok = 1;
            for (int k = 0; k < 3 && ok; k++) {
                double a = (lo[k] - ray->o[k]) / ray->d[k], b = (hi[k] - ray->o[k]) / ray->d[k];
                double n = a < b ? a : b, f = a < b ? b : a;
                if (n > tn) tn = n;
                if (f < tf) tf = f;
            }
            if (ok && tn <= tf && tn < ray->tmax && tn < best.t) best = (struct hit){ 2, (float)tn, (uint32_t)i, INST[i].user, 0, 0, INST[i].ift };
        }
    }
    return best;
}

#define NRAYS 384
static struct ray RAYS[NRAYS];
static uint32_t lcg(uint32_t *st) { *st = *st * 1664525u + 1013904223u; return *st >> 8; }
static float frand(uint32_t *st, float lo, float hi) { return lo + (hi - lo) * ((float)(lcg(st) & 0xffffff) / 16777216.0f); }
/* dense grids over each target, then scattered rays; every third ray only sees instances with mask bit 1 */
static void make_rays(void)
{
    struct { float x0, x1, y0, y1; int nx, ny; } g[5] = { { -1.2f, 1.2f, -1.2f, 1.2f, 8, 6 }, { 6.8f, 9.2f, -1.2f, 1.2f, 8, 6 },
        { -0.1f, 1.1f, 4.9f, 6.1f, 6, 6 }, { 2.9f, 4.1f, 4.9f, 6.1f, 6, 6 }, { -0.8f, 0.8f, -5.8f, -4.2f, 6, 6 } };
    int n = 0;
    uint32_t st = 12345;
    for (int k = 0; k < 5; k++)
        for (int iy = 0; iy < g[k].ny; iy++)
            for (int ix = 0; ix < g[k].nx; ix++, n++) {
                float x = g[k].x0 + (g[k].x1 - g[k].x0) * (ix + 0.37f) / g[k].nx, y = g[k].y0 + (g[k].y1 - g[k].y0) * (iy + 0.41f) / g[k].ny;
                RAYS[n] = (struct ray){ { x, y, 10 }, 0.001f, { 0.013f, 0.007f, -1 }, 100, n % 3 == 0 ? 0x2u : 0xffu, 0 };
            }
    for (; n < NRAYS; n++)
        RAYS[n] = (struct ray){ { frand(&st, -3, 10), frand(&st, -7, 7), 10 }, 0.001f, { 0.013f, 0.007f, -1 }, 100, n % 3 == 0 ? 0x2u : 0xffu, 0 };
}

/* runs the kernel for every ray against structure as; returns the hits the GPU path gave */
static struct nvg_kernel *KERNEL;
static struct nvg_buffer *RAYBUF, *RMBUF, *BOXBUF;
static void cast(const struct nvg_as *as, struct hit *out, uint32_t *words /* NRAYS x 16, optional */)
{
    struct nvg_buffer *o = mk(NRAYS * 16 * 4, NVG_STORAGE_SHARED, NULL);
    struct nvg_cmd *c = begin();
    CHECK(nvg_compute_begin(c) == 0);
    nvg_compute_set_kernel(c, KERNEL);
    nvg_compute_set_buffer(c, 0, nvg_as_query_storage(as), NVG_AS_HEADER);
    nvg_compute_set_buffer(c, 1, RAYBUF, 0);
    nvg_compute_set_buffer(c, 2, RMBUF, 0);
    nvg_compute_set_buffer(c, 3, o, 0);
    nvg_compute_set_buffer(c, 4, BOXBUF, 0);
    uint32_t th[3] = { NRAYS, 1, 1 }, tg[3] = { 32, 1, 1 };
    CHECK(nvg_compute_dispatch_threads(c, th, tg) == 0);
    nvg_compute_end(c);
    CHECK(finish(c));
    const uint32_t *w = o->contents;
    for (int i = 0; i < NRAYS; i++) {
        const uint32_t *k = w + 16 * i;
        float t; memcpy(&t, &k[1], 4);
        out[i] = (struct hit){ k[0], t, k[2], k[3], k[4], k[5], k[8] };
        if (words) memcpy(words + 16 * i, k, 64);
    }
    nvg_buffer_destroy(D, o);
}
static int same(const struct hit *a, const struct hit *b)
{
    if (a->type != b->type) return 0;
    if (!a->type) return 1;
    return fabsf(a->t - b->t) <= 1e-3f * (1.0f + fabsf(b->t)) && a->inst == b->inst && a->user == b->user && a->prim == b->prim && a->geom == b->geom && a->ift == b->ift;
}
static int compare(const struct hit *got, const char *what)
{
    int bad = 0, hits[3] = { 0, 0, 0 };
    for (int i = 0; i < NRAYS; i++) {
        struct hit want = cpu_trace(&RAYS[i]);
        hits[want.type]++;
        if (!same(&got[i], &want)) {
            if (bad++ < 5)
                fprintf(stderr, "  %s ray %d: got type %u t %.4f inst %u user %u prim %u geom %u ift %u, want type %u t %.4f inst %u user %u prim %u ift %u\n", what, i,
                        got[i].type, got[i].t, got[i].inst, got[i].user, got[i].prim, got[i].geom, got[i].ift, want.type, want.t, want.inst, want.user, want.prim, want.ift);
        }
    }
    printf("  %s: %d rays, %d misses, %d triangle hits, %d box hits, %d mismatches\n", what, NRAYS, hits[0], hits[1], hits[2], bad);
    CHECK(bad == 0);
    CHECK(hits[1] > 20 && hits[2] > 5 && hits[0] > 20);
    return bad == 0;
}

static void scene_tests(void)
{
    struct scene s = { 0 };
    char why[200];
    s.quad = mk(sizeof QUAD, NVG_STORAGE_SHARED, QUAD);
    s.qidx = mk(sizeof QUAD_IDX, NVG_STORAGE_SHARED, QUAD_IDX);
    s.tri = mk(sizeof TRI2, NVG_STORAGE_PRIVATE, NULL);          /* GPU-only geometry is fine: only descriptors need the CPU */
    s.xf = mk(sizeof TRI_XF, NVG_STORAGE_SHARED, TRI_XF);
    s.box = mk(sizeof BOX, NVG_STORAGE_SHARED, BOX);
    {   /* fill the Private vertex buffer through a blit from a Shared one */
        struct nvg_buffer *st = mk(sizeof TRI2, NVG_STORAGE_SHARED, TRI2);
        struct nvg_cmd *c = begin();
        CHECK(nvg_blit_copy_buffer(c, st, 0, s.tri, 0, sizeof TRI2) == 0);
        CHECK(finish(c));
        nvg_buffer_destroy(D, st);
    }
    geometries(&s);
    struct nvg_as_desc pd[3] = { prim(&s.gq, NVG_AS_USAGE_PREFER_FAST_BUILD), prim(&s.gt, 0), prim(&s.gb, 0) };
    struct nvg_as_sizes sz[3];
    uint64_t scratch_need = 0;
    for (int i = 0; i < 3; i++) {
        s.blas[i] = mk_as(&pd[i], &sz[i]);
        if (sz[i].build_scratch > scratch_need) scratch_need = sz[i].build_scratch;
        CHECK(nvg_as_type(s.blas[i]) == 0 && nvg_as_handle(s.blas[i]) == VK_NULL_HANDLE);
        CHECK(nvg_as_address(s.blas[i]) == nvg_as_storage(s.blas[i])->address + NVG_AS_HEADER && nvg_as_size(s.blas[i]) >= sz[i].as_size);
    }
    printf("  sizes: quad %llu/%llu, triangle %llu/%llu, box %llu/%llu bytes (structure/scratch)\n", (unsigned long long)sz[0].as_size,
           (unsigned long long)sz[0].build_scratch, (unsigned long long)sz[1].as_size, (unsigned long long)sz[1].build_scratch,
           (unsigned long long)sz[2].as_size, (unsigned long long)sz[2].build_scratch);
    s.scratch = mk(scratch_need * 4 + 4096, NVG_STORAGE_PRIVATE, NULL);
    uint64_t al = nvg_device_caps(D)->as_scratch_align;
    uint64_t soff = (scratch_need + al - 1) / al * al;
    {   /* the three bottom-level structures in one command buffer, two of them sharing a scratch range (serialised by the hazard tracker) */
        struct nvg_cmd *c = begin();
        CHECK(nvg_as_build(c, s.blas[0], &pd[0], s.scratch, 0) == 0);
        CHECK(nvg_as_build(c, s.blas[1], &pd[1], s.scratch, 0) == 0);
        CHECK(nvg_as_build(c, s.blas[2], &pd[2], s.scratch, soff) == 0);
        CHECK(finish(c));
    }
    CHECK(nvg_as_type(s.blas[0]) == NVG_AS_PRIMITIVE && nvg_as_handle(s.blas[0]) != VK_NULL_HANDLE);

    /* the top level: user id descriptors (68 bytes), refit allowed */
    s.inst = mk(NINST * 68, NVG_STORAGE_SHARED, NULL);
    fill_instances(s.inst->contents, 0, 1);
    struct nvg_as_desc td = top(&s, s.blas, NVG_AS_USAGE_REFIT, 1, 0);
    struct nvg_as_sizes tsz;
    s.tlas = mk_as(&td, &tsz);
    uint64_t tscr = (tsz.build_scratch + al - 1) / al * al;
    struct nvg_buffer *tscratch = mk(tscr + tsz.refit_scratch + 4096, NVG_STORAGE_PRIVATE, NULL);
    {
        struct nvg_cmd *c = begin();
        CHECK(nvg_as_build(c, s.tlas, &td, tscratch, 0) == 0);
        CHECK(finish(c));
    }
    CHECK(nvg_as_type(s.tlas) == NVG_AS_INSTANCE);

    /* kernel and rays */
    make_rays();
    RAYBUF = mk(sizeof RAYS[0] * NRAYS, NVG_STORAGE_SHARED, NULL);
    float *rf = RAYBUF->contents;
    uint32_t *rm;
    for (int i = 0; i < NRAYS; i++) {
        memcpy(rf + 8 * i, RAYS[i].o, 12); rf[8 * i + 3] = RAYS[i].tmin; memcpy(rf + 8 * i + 4, RAYS[i].d, 12); rf[8 * i + 7] = RAYS[i].tmax;
    }
    RMBUF = mk(NRAYS * 8, NVG_STORAGE_SHARED, NULL);
    rm = RMBUF->contents;
    for (int i = 0; i < NRAYS; i++) { rm[2 * i] = RAYS[i].mask; rm[2 * i + 1] = RAYS[i].flags; }
    BOXBUF = mk(sizeof BOX, NVG_STORAGE_SHARED, BOX);
    PFN_vkCreateShaderModule csm = (PFN_vkCreateShaderModule)nvg_device_gdpa(D)(nvg_device_vk(D), "vkCreateShaderModule");
    PFN_vkDestroyShaderModule dsm = (PFN_vkDestroyShaderModule)nvg_device_gdpa(D)(nvg_device_vk(D), "vkDestroyShaderModule");
    struct build_ctx bc = { D, VK_NULL_HANDLE };
    VkShaderModuleCreateInfo mi = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, NULL, 0, sizeof rt_kernel_spv, rt_kernel_spv };
    CHECK(csm(nvg_device_vk(D), &mi, NULL, &bc.module) == VK_SUCCESS);
    KERNEL = nvg_kernel_create(D, build_kernel, &bc, 0);
    CHECK(KERNEL != NULL);

    static struct hit got[NRAYS], again[NRAYS];
    static uint32_t words[NRAYS * 16];
    cast(s.tlas, got, words);
    compare(got, "ray query against the built scene");
    {   /* front-facing: instance 0 (default) and instance 1 (front counter-clockwise option) see the same winding differently */
        int f0 = -1, f1 = -1;
        for (int i = 0; i < NRAYS; i++) {
            if (got[i].type == 1 && got[i].inst == 0 && f0 < 0) f0 = (int)words[16 * i + 9];
            if (got[i].type == 1 && got[i].inst == 1 && f1 < 0) f1 = (int)words[16 * i + 9];
        }
        printf("  front face seen from +Z, quad counter-clockwise from there: default %d, FrontFacingWindingCounterClockwise %d\n", f0, f1);
        CHECK(f0 >= 0 && f1 >= 0 && f0 != f1);
        CHECK(f0 == 0 && f1 == 1);   /* Metal's default winding is clockwise: a quad counter-clockwise from the ray origin is its back */
        int boxes = 0;
        for (int i = 0; i < NRAYS; i++) if (got[i].type == 2) boxes += words[16 * i + 10] > 0;
        CHECK(boxes > 0);
    }

    /* a row-major, default (64 byte) descriptor array builds the same scene */
    {
        struct nvg_buffer *inst2 = mk(NINST * 64, NVG_STORAGE_SHARED, NULL);
        fill_instances(inst2->contents, 1, 0);
        struct nvg_as_desc d2 = top(&s, s.blas, 0, 0, 1);
        d2.instances = inst2;
        struct nvg_as_sizes z2;
        struct nvg_as *t2 = mk_as(&d2, &z2);
        struct nvg_cmd *c = begin();
        CHECK(nvg_as_build(c, t2, &d2, s.scratch, 0) == 0);
        CHECK(finish(c));
        cast(t2, again, NULL);
        for (int i = 0; i < NRAYS; i++) {
            struct hit w = got[i];
            w.user = 0;   /* the default descriptor has no user id */
            struct hit g = again[i];
            CHECK(g.type == w.type && (!g.type || (g.inst == w.inst && g.prim == w.prim && fabsf(g.t - w.t) < 1e-4f)));
        }
        nvg_as_destroy(D, t2);
        nvg_buffer_destroy(D, inst2);
    }

    /* the same descriptors in a Private buffer the GPU writes in the same command buffer (a mask above 8 bits keeps its
     * low byte, an index outside the list is an inactive instance) */
    {
        struct nvg_buffer *pinst = mk(NINST * 68, NVG_STORAGE_PRIVATE, NULL);
        struct nvg_as_desc d3 = td;
        d3.usage = 0; d3.instances = pinst;
        struct nvg_as_sizes z3;
        struct nvg_as *t3 = mk_as(&d3, &z3);
        struct nvg_cmd *c = begin();
        CHECK(nvg_blit_copy_buffer(c, s.inst, 0, pinst, 0, NINST * 68) == 0);
        CHECK(nvg_as_build(c, t3, &d3, s.scratch, 0) == 0);
        CHECK(finish(c));
        cast(t3, again, NULL);
        for (int i = 0; i < NRAYS; i++)
            CHECK(again[i].type == got[i].type && (!got[i].type || (again[i].inst == got[i].inst && again[i].user == got[i].user && again[i].prim == got[i].prim)));
        nvg_as_destroy(D, t3);
        nvg_buffer_destroy(D, pinst);
    }

    /* indirect descriptors: structures named by resource id, the instance count read by the GPU */
    {
        struct nvg_buffer *ii = mk(NINST * 72 + 72, NVG_STORAGE_SHARED, NULL), *cnt = mk(4, NVG_STORAGE_SHARED, NULL);
        const uint8_t *src = s.inst->contents;
        for (int i = 0; i < NINST + 1; i++) {   /* the extra one is past the count */
            const uint8_t *m = src + 68 * (i % NINST);
            uint8_t *o = (uint8_t *)ii->contents + 72 * i;
            uint32_t index;
            memcpy(&index, m + 60, 4);
            memcpy(o, m, 60); memcpy(o + 60, m + 64, 4);
            uint64_t id = nvg_as_query_address(s.blas[index]);
            memcpy(o + 64, &id, 8);
        }
        *(uint32_t *)cnt->contents = NINST;
        struct nvg_as_desc d4 = td;
        d4.usage = 0; d4.instances = ii; d4.instance_type = NVG_AS_INSTANCE_INDIRECT; d4.ninstances = NINST + 1;
        d4.blas = NULL; d4.nblas = 0; d4.count = cnt;
        struct nvg_as_sizes z4;
        struct nvg_as *t4 = mk_as(&d4, &z4);
        struct nvg_cmd *c = begin();
        CHECK(nvg_as_build(c, t4, &d4, s.scratch, 0) == 0);
        CHECK(finish(c));
        cast(t4, again, NULL);
        for (int i = 0; i < NRAYS; i++)
            CHECK(again[i].type == got[i].type && (!got[i].type || (again[i].inst == got[i].inst && again[i].user == got[i].user && again[i].prim == got[i].prim)));
        nvg_as_destroy(D, t4);
        nvg_buffer_destroy(D, ii); nvg_buffer_destroy(D, cnt);
    }

    /* a curve geometry: one box per segment written by the kernel, the structure built over them */
    {
        const float cp[12] = { 0, 0, 0,  1, 0, 0,  2, 1, 0,  3, 1, 0 }, rad[4] = { 0.1f, 0.2f, 0.2f, 0.1f };
        const uint16_t first[1] = { 0 };
        struct nvg_as_geometry g = { .kind = NVG_AS_GEOM_CURVES, .count = 1, .opaque = 1,
            .points = mk(sizeof cp, NVG_STORAGE_SHARED, cp), .radii = mk(sizeof rad, NVG_STORAGE_SHARED, rad),
            .index = mk(4, NVG_STORAGE_SHARED, NULL), .curve_flags = NVG_AS_CURVE_FLAGS(0, 4, 0, 2, 0, 0, 0) };
        memcpy(g.index->contents, first, sizeof first);
        struct nvg_as_desc cd = { .type = NVG_AS_PRIMITIVE, .geom = &g, .ngeom = 1 };
        struct nvg_as_sizes z;
        struct nvg_as *a = mk_as(&cd, &z);
        struct nvg_cmd *c = begin();
        CHECK(nvg_as_build(c, a, &cd, s.scratch, 0) == 0);
        CHECK(finish(c));
        CHECK(nvg_as_type(a) == NVG_AS_PRIMITIVE && nvg_as_curve_table(a) != 0);
        nvg_as_destroy(D, a);
        nvg_buffer_destroy(D, (struct nvg_buffer *)g.points); nvg_buffer_destroy(D, (struct nvg_buffer *)g.radii);
        nvg_buffer_destroy(D, (struct nvg_buffer *)g.index);
    }

    /* compaction: size written by the GPU, a new structure of that size, the same answers from a top level built over it */
    {
        struct nvg_buffer *cs = mk(16, NVG_STORAGE_SHARED, NULL);
        struct nvg_cmd *c = begin();
        CHECK(nvg_as_write_compacted_size(c, s.blas[0], cs, 4) == 0);
        CHECK(nvg_as_write_compacted_size(c, s.blas[1], cs, 8) == 0);
        CHECK(finish(c));
        const uint32_t *w = cs->contents;
        printf("  compacted sizes: quad %u (from %llu), triangle %u\n", w[1], (unsigned long long)sz[0].as_size, w[2]);
        CHECK(w[1] > 0 && w[2] > 0 && w[0] == 0 && w[3] == 0);   /* Vulkan promises no smaller size, only one that fits */
        struct nvg_as *cq = NULL, *ct = NULL;
        CHECK(nvg_as_create(D, w[1], &cq, why, sizeof why) == 0 && nvg_as_create(D, w[2], &ct, why, sizeof why) == 0);
        c = begin();
        CHECK(nvg_as_compact(c, s.blas[0], cq) == 0);
        CHECK(nvg_as_compact(c, s.blas[1], ct) == 0);
        CHECK(finish(c));
        CHECK(nvg_as_type(cq) == NVG_AS_PRIMITIVE && nvg_as_type(ct) == NVG_AS_PRIMITIVE);
        struct nvg_as *cb3[3] = { cq, ct, s.blas[2] };
        struct nvg_as_desc d3 = top(&s, cb3, 0, 1, 0);
        struct nvg_as_sizes z3;
        struct nvg_as *t3 = mk_as(&d3, &z3);
        c = begin();
        CHECK(nvg_as_build(c, t3, &d3, s.scratch, 0) == 0);
        CHECK(finish(c));
        cast(t3, again, NULL);
        compare(again, "top level over compacted structures");
        /* a primitive structure traced directly (Metal's intersect() on primitive_acceleration_structure): the query goes
         * through its one-instance wrapper, so hits come back as instance 0, user id 0 */
        {
            struct hit prim[NRAYS];
            cast(cq, prim, NULL);
            int hits = 0, bad = 0;
            for (int i = 0; i < NRAYS; i++) if (prim[i].type) { hits++; if (prim[i].type != 1 || prim[i].inst || prim[i].user) bad++; }
            CHECK(hits > 0 && !bad);
            CHECK(nvg_as_query_storage(cq) != nvg_as_storage(cq) && nvg_as_query_storage(t3) == nvg_as_storage(t3));
            printf("  primitive structure traced through its wrapper: %d triangle hits, %d wrong\n", hits, bad);
        }
        nvg_as_destroy(D, t3); nvg_as_destroy(D, cq); nvg_as_destroy(D, ct);
        nvg_buffer_destroy(D, cs);
    }

    /* copy: a clone answers like the original */
    {
        struct nvg_as *cl = NULL;
        CHECK(nvg_as_create(D, nvg_as_size(s.tlas), &cl, why, sizeof why) == 0);
        struct nvg_cmd *c = begin();
        CHECK(nvg_as_copy(c, s.tlas, cl) == 0);
        CHECK(finish(c));
        CHECK(nvg_as_type(cl) == NVG_AS_INSTANCE);
        cast(cl, again, NULL);
        compare(again, "clone of the top level");
        nvg_as_destroy(D, cl);
    }

    /* refit in place: instance 2 (the triangle) moves to x+3; the CPU reference moves with it */
    {
        INST[2].m[9] = 3.0f;
        fill_instances(s.inst->contents, 0, 1);
        struct nvg_cmd *c = begin();
        CHECK(nvg_as_refit(c, s.tlas, &td, NULL, tscratch, tscr) == 0);
        CHECK(finish(c));
        cast(s.tlas, again, NULL);
        compare(again, "top level after a refit");
        INST[2].m[9] = 0.0f;
    }

    /* refusals, each with its reason */
    {
        struct nvg_cmd *c = begin();
        struct nvg_as_desc bad = pd[0];
        struct nvg_as_geometry g = s.gq;
        g.vertex_format = 31;   /* Half3 */
        bad.geom = &g;
        CHECK(nvg_as_build(c, s.blas[0], &bad, s.scratch, 0) == -1);
        refused(c, "vertex format 31");
        c = begin();
        CHECK(nvg_as_build(c, s.blas[0], &pd[0], s.scratch, 1) == (al > 1 ? -1 : 0));   /* not aligned to the scratch alignment */
        if (al > 1) refused(c, "aligned"); else nvg_cmd_release(c);
        c = begin();
        struct nvg_buffer *small = mk(16, NVG_STORAGE_PRIVATE, NULL);
        CHECK(nvg_as_build(c, s.blas[0], &pd[0], small, 0) == -1);
        refused(c, "scratch buffer too small");
        nvg_buffer_destroy(D, small);
        c = begin();
        CHECK(nvg_as_refit(c, s.blas[0], &pd[0], NULL, s.scratch, 0) == -1);   /* built without the Refit usage */
        refused(c, "Refit usage");
        c = begin();
        struct nvg_as *never = NULL;
        CHECK(nvg_as_create(D, 4096, &never, why, sizeof why) == 0);
        CHECK(nvg_as_copy(c, never, s.blas[0]) == -1);
        refused(c, "never built");
        nvg_as_destroy(D, never);
        c = begin();
        struct nvg_as_desc motion = td;
        motion.instance_type = NVG_AS_INSTANCE_MOTION; motion.ntransforms = 1;   /* a motion transform, and no buffer that holds it */
        CHECK(nvg_as_build(c, s.tlas, &motion, tscratch, 0) == -1);
        refused(c, "motion transforms");
        c = begin();
        motion.instance_type = 5;
        CHECK(nvg_as_build(c, s.tlas, &motion, tscratch, 0) == -1);
        refused(c, "instance descriptor type 5");
        c = begin();
        struct nvg_as_desc inst_bad = td;
        struct nvg_as *notbuilt[3] = { s.blas[0], s.blas[1], NULL };
        inst_bad.blas = notbuilt;
        CHECK(nvg_as_build(c, s.tlas, &inst_bad, tscratch, 0) == -1);
        refused(c, "not a built primitive structure");
    }

    dsm(nvg_device_vk(D), bc.module, NULL);
    nvg_kernel_destroy(D, KERNEL);
    nvg_buffer_destroy(D, RAYBUF); nvg_buffer_destroy(D, RMBUF); nvg_buffer_destroy(D, BOXBUF);
    nvg_as_destroy(D, s.tlas);
    for (int i = 0; i < 3; i++) nvg_as_destroy(D, s.blas[i]);
    nvg_buffer_destroy(D, tscratch);
    nvg_buffer_destroy(D, s.quad); nvg_buffer_destroy(D, s.qidx); nvg_buffer_destroy(D, s.tri); nvg_buffer_destroy(D, s.xf);
    nvg_buffer_destroy(D, s.box); nvg_buffer_destroy(D, s.scratch); nvg_buffer_destroy(D, s.inst);
}

int main(void)
{
    conversion();
    char why[256];
    struct nvg_device_info info = { vkGetInstanceProcAddr, 0x10de, NVG_DEV_RAY_TRACING, "test_rt", NULL, 0 };
    D = nvg_device_create(&info, why, sizeof why);
    if (getenv("NVG_TEST_ANY_VENDOR") || !D) {
        if (D) nvg_device_destroy(D);
        info.require_vendor = 0;
        D = nvg_device_create(&info, why, sizeof why);
    }
    if (!D) { printf("test_rt: no Vulkan 1.3 device here (%s): device tests skipped, %d checks, %d failures\n", why, checks, failures); return failures != 0; }
    const struct nvg_device_caps *cp = nvg_device_caps(D);
    if (!nvg_rt_supported(D)) {
        printf("test_rt: %s has no acceleration structures and ray query: device tests skipped, %d checks, %d failures\n", cp->props.deviceName, checks, failures);
        nvg_device_destroy(D);
        return failures != 0;
    }
    printf("device: %s, scratch alignment %u, max geometries %u, primitives %llu, instances %llu\n", cp->props.deviceName, cp->as_scratch_align,
           cp->as_max_geometries, (unsigned long long)cp->as_max_primitives, (unsigned long long)cp->as_max_instances);
    VkResult vr;
    Q = nvg_cq_create(nvg_device_queue(D), 0, &vr);
    CHECK(Q != NULL);
    if (Q) { scene_tests(); nvg_cq_destroy(Q); }
    nvg_device_destroy(D);
    {   /* B5: an acceleration structure alive keeps a lost device lost (its bytes are the old device's build) */
        setenv("NVG_RECOVER", "1", 1); setenv("NVG_RECOVER_TEST", "1", 1);
        struct nvg_device *r = nvg_device_create(&info, why, sizeof why);
        unsetenv("NVG_RECOVER"); unsetenv("NVG_RECOVER_TEST");
        if (r && r->recover) {
            struct nvg_as *as = NULL;
            CHECK(nvg_as_create(r, 4096, &as, why, sizeof why) == 0 && as);
            nvg_pq_test_lose(nvg_device_queue(r));
            CHECK(nvg_device_rebuild(r, why, sizeof why) == -1 && strstr(why, "acceleration structures"));
            nvg_as_destroy(r, as);
            nvg_device_collect(r);
            CHECK(nvg_device_rebuild(r, why, sizeof why) == 0);
            if (strcmp(why, "ok")) fprintf(stderr, "  rebuild: %s\n", why);
            CHECK(nvg_as_create(r, 4096, &as, why, sizeof why) == 0 && as);   /* the package works on the new device */
            nvg_as_destroy(r, as);
        } else printf("test_rt: rebuild skipped\n");
        if (r) nvg_device_destroy(r);
    }
    /* a device made without the flag has none of it, with the reason */
    struct nvg_device_info off = { vkGetInstanceProcAddr, 0, 0, "test_rt", NULL, 0 };
    struct nvg_device *d2 = nvg_device_create(&off, why, sizeof why);
    if (d2) {
        CHECK(!nvg_rt_supported(d2) && !nvg_device_caps(d2)->accel_struct);
        struct nvg_as_desc nd = { .type = NVG_AS_PRIMITIVE };
        struct nvg_as_sizes z;
        CHECK(nvg_as_sizes(d2, &nd, &z, why, sizeof why) == -1 && strstr(why, "not enabled"));
        nvg_device_destroy(d2);
    }
    printf("test_rt: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
