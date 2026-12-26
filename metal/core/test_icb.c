/* SPDX-License-Identifier: GPL-3.0-only */
/* Host test of nvg_icb (indirect command buffers) on Mesa lavapipe: render ICBs (draws and indexed draws with their own
 * pipeline and buffers, inherited state, reset commands skipped, barriers, ranges, the encoder's state put back),
 * compute ICBs (threadgroup and thread dispatches, threadgroup memory, state put back), the blit encoder's reset, copy
 * and optimize, every refusal with its reason, and a CPU write after an encoded execution failing the commit.
 * It reuses the render test's harness (textures, shaders, readback) and the device test's kernel. */
#define main test_render_main
#include "test_render.c"
#undef main
#include "nvg_icb.h"
#include "nvg_icb_gpu.h"
#include "testdata/test_device_spv.h"

static int contains(const char *s, const char *w) { return s && strstr(s, w) != NULL; }

/* a command buffer that ran the commit hooks (as the frontal's -commit does) and completed */
static int run_hooks(struct nvg_cmd *c)
{
    CHECK(nvg_cmd_commit_hooks(c) == 0);
    return run(c);
}

/* ---- render ------------------------------------------------------------------------------------------------------- */
struct rfix {
    struct nvg_texture *rt;
    struct nvg_render_pipeline *p;
    struct build_ctx bc;
    struct nvg_buffer *vb, *ib, *scale, *tint, *top;
};
/* vb: 0..5 left-bottom quadrant red, 6..11 right-bottom quadrant green, 12..17 full screen blue (never drawn), 18..21
 * the right-bottom quadrant's corners (for the indexed draw, green); top: the top half white (the encoder's own draw) */
static void rfix_make(struct rfix *f)
{
    char why[200];
    f->rt = mk_tex(RGBA8, VK_FORMAT_R8G8B8A8_UNORM, 1, NVG_TEX_USAGE_RENDER_TARGET);
    f->bc = (struct build_ctx){ SH.color, 0, { 0 } };
    struct nvg_render_pipeline_desc pd = color_desc(RGBA8);
    CHECK(nvg_render_pipeline_create(D, &pd, build, &f->bc, &f->p, why, sizeof why) == 0 && f->p);
    struct vtx v[22];
    rect(v, -1, -1, 0, 0, 0.5f, 1, 0, 0, 1);
    rect(v + 6, 0, -1, 1, 0, 0.5f, 0, 1, 0, 1);
    rect(v + 12, -1, -1, 1, 1, 0.5f, 0, 0, 1, 1);
    /* the green quadrant again as 4 corners: x0y1, x1y1, x1y0, x0y0 (clockwise as rect's) */
    struct vtx q[4] = { { 0, 0, 0.5f, 1, 0, 1, 0, 1 }, { 1, 0, 0.5f, 1, 0, 1, 0, 1 }, { 1, -1, 0.5f, 1, 0, 1, 0, 1 }, { 0, -1, 0.5f, 1, 0, 1, 0, 1 } };
    memcpy(v + 18, q, sizeof q);
    f->vb = mkbuf(v, sizeof v);
    const uint16_t idx[6] = { 0, 1, 2, 0, 2, 3 };
    f->ib = mkbuf(idx, sizeof idx);
    f->scale = mkbuf(&SCALE1, sizeof SCALE1);
    f->tint = mkbuf(ONE, sizeof ONE);
    struct vtx t[6];
    rect(t, -1, 0, 1, 1, 0.5f, 1, 1, 1, 1);
    f->top = mkbuf(t, sizeof t);
}
static void rfix_free(struct rfix *f)
{
    nvg_buffer_destroy(D, f->vb); nvg_buffer_destroy(D, f->ib); nvg_buffer_destroy(D, f->scale);
    nvg_buffer_destroy(D, f->tint); nvg_buffer_destroy(D, f->top);
    nvg_render_pipeline_destroy(D, f->p);
}
/* the buffers a command of the fixture sets: vertices at 0 (with base), zero at 1, scale at 2, tint at fragment 0 */
static void icb_bind(struct nvg_icb *icb, uint32_t i, const struct rfix *f, struct nvg_buffer *zero)
{
    char why[200];
    CHECK(nvg_icb_set_buffer(icb, i, NVG_ICB_STAGE_VERTEX, 0, f->vb, 0, why, sizeof why) == 0);
    CHECK(nvg_icb_set_buffer(icb, i, NVG_ICB_STAGE_VERTEX, 1, zero, 0, why, sizeof why) == 0);
    CHECK(nvg_icb_set_buffer(icb, i, NVG_ICB_STAGE_VERTEX, 2, f->scale, 0, why, sizeof why) == 0);
    CHECK(nvg_icb_set_buffer(icb, i, NVG_ICB_STAGE_FRAGMENT, 0, f->tint, 0, why, sizeof why) == 0);
}
static void check_quadrants(struct nvg_texture *rt, uint32_t tl, uint32_t tr, uint32_t bl, uint32_t br)
{
    uint32_t px[W * H];
    readback(rt, px);
    CHECK_PX(px, 16, 16, tl); CHECK_PX(px, 48, 16, tr); CHECK_PX(px, 16, 48, bl); CHECK_PX(px, 48, 48, br);
}

/* 1. commands with their own pipeline and buffers; a reset command skipped; the encoder's state put back */
static void t_icb_render(struct nvg_buffer *zero)
{
    char why[200];
    struct rfix f;
    rfix_make(&f);
    struct nvg_icb_desc d = { NVG_ICB_DRAW | NVG_ICB_DRAW_INDEXED, 0, 0, 3, 1, 0, 4, 0 };
    struct nvg_icb *icb = NULL;
    CHECK(nvg_icb_create(&d, &icb, why, sizeof why) == 0 && icb);
    if (!icb) { rfix_free(&f); return; }
    /* 0: left-bottom red; 1: full blue, then reset; 2: right-bottom green, indexed with base vertex 18; 3: never set */
    CHECK(nvg_icb_set_pipeline(icb, 0, f.p, why, sizeof why) == 0);
    icb_bind(icb, 0, &f, zero);
    CHECK(nvg_icb_draw(icb, 0, NVG_PRIM_TRIANGLE, 0, 6, 1, 0, why, sizeof why) == 0);
    CHECK(nvg_icb_set_pipeline(icb, 1, f.p, why, sizeof why) == 0);
    icb_bind(icb, 1, &f, zero);
    CHECK(nvg_icb_draw(icb, 1, NVG_PRIM_TRIANGLE, 12, 6, 1, 0, why, sizeof why) == 0);
    CHECK(nvg_icb_reset_command(icb, 1) == 0 && icb->cmd[1].kind == NVG_ICB_K_NONE && icb->cmd[1].set[0] == 0);
    CHECK(nvg_icb_set_pipeline(icb, 2, f.p, why, sizeof why) == 0);
    icb_bind(icb, 2, &f, zero);
    CHECK(nvg_icb_set_barrier(icb, 2, 1) == 0);
    CHECK(nvg_icb_draw_indexed(icb, 2, NVG_PRIM_TRIANGLE, 6, NVG_INDEX_UINT16, f.ib, 0, 1, 18, 0, why, sizeof why) == 0);

    /* the encoder binds the top half (and setBytes for scale and tint), runs the ICB, then draws with its own state */
    struct nvg_cmd *c = nvg_cmd_create(D, Q);
    struct nvg_render_pass_desc pp = pass1(f.rt, NVG_LOAD_CLEAR, CLEAR_BLACK);
    CHECK(nvg_render_begin(c, &pp, why, sizeof why) == 0);
    nvg_render_set_pipeline(c, f.p);
    bind_common(c, f.top, zero);
    CHECK(nvg_icb_execute_render(c, icb, 0, 4) == 0);
    CHECK(nvg_render_draw(c, NVG_PRIM_TRIANGLE, 0, 6, 1, 0) == 0);
    nvg_render_end(c);
    run_hooks(c);
    check_quadrants(f.rt, WHITE, WHITE, RED, GREEN);

    /* 2. a range: only command 2 (the first two are outside it) */
    c = nvg_cmd_create(D, Q);
    CHECK(nvg_render_begin(c, &pp, why, sizeof why) == 0);
    CHECK(nvg_icb_execute_render(c, icb, 2, 1) == 0);
    nvg_render_end(c);
    run_hooks(c);
    check_quadrants(f.rt, BLACK, BLACK, BLACK, GREEN);

    /* the same ICB twice in one pass, and in two command buffers in flight at once */
    struct nvg_cmd *c1 = nvg_cmd_create(D, Q), *c2 = nvg_cmd_create(D, Q);
    CHECK(nvg_render_begin(c1, &pp, why, sizeof why) == 0);
    CHECK(nvg_icb_execute_render(c1, icb, 0, 1) == 0 && nvg_icb_execute_render(c1, icb, 0, 4) == 0);
    nvg_render_end(c1);
    struct nvg_render_pass_desc keep = pass1(f.rt, NVG_LOAD_LOAD, NULL);
    CHECK(nvg_render_begin(c2, &keep, why, sizeof why) == 0);
    nvg_render_set_pipeline(c2, f.p);
    bind_common(c2, f.top, zero);
    CHECK(nvg_icb_execute_render(c2, icb, 2, 2) == 0);
    CHECK(nvg_render_draw(c2, NVG_PRIM_TRIANGLE, 0, 6, 1, 0) == 0);
    nvg_render_end(c2);
    run_hooks(c1); run_hooks(c2);
    check_quadrants(f.rt, WHITE, WHITE, RED, GREEN);
    nvg_icb_destroy(icb);
    rfix_free(&f);
}

/* 2b. supportDynamicAttributeStride: a command's attributeStride (48 bytes) is replayed, the encoder's own (32) put back */
static void t_icb_stride(struct nvg_buffer *zero)
{
    char why[200];
    struct rfix f;
    rfix_make(&f);
    struct nvg_render_pipeline_desc pd = color_desc(RGBA8);
    pd.layout[0].stride = 0; pd.dynamic_stride_mask = 1u;
    struct nvg_render_pipeline *dp = NULL;
    CHECK(nvg_render_pipeline_create(D, &pd, build, &f.bc, &dp, why, sizeof why) == 0 && dp);
    struct nvg_icb_desc d = { NVG_ICB_DRAW, 0, 0, 3, 1, 0, 1, 0 };
    struct nvg_icb *icb = NULL;
    CHECK(nvg_icb_create(&d, &icb, why, sizeof why) == 0 && icb);
    if (!icb || !dp) { if (icb) nvg_icb_destroy(icb); if (dp) nvg_render_pipeline_destroy(D, dp); rfix_free(&f); return; }
    struct vtx v[6];
    rect(v, -1, -1, 0, 0, 0.5f, 1, 0, 0, 1);   /* left-bottom red, laid out at 48 bytes a vertex */
    uint8_t wide[6 * 48];
    memset(wide, 0x7f, sizeof wide);
    for (int k = 0; k < 6; k++) memcpy(wide + 48 * k, &v[k], sizeof v[k]);
    struct nvg_buffer *wb = mkbuf(wide, sizeof wide);
    CHECK(nvg_icb_set_pipeline(icb, 0, dp, why, sizeof why) == 0);
    icb_bind(icb, 0, &f, zero);
    CHECK(nvg_icb_set_buffer(icb, 0, NVG_ICB_STAGE_VERTEX, 0, wb, 0, why, sizeof why) == 0);
    CHECK(nvg_icb_set_vertex_stride(icb, 0, 0, 48, why, sizeof why) == 0);
    CHECK(nvg_icb_draw(icb, 0, NVG_PRIM_TRIANGLE, 0, 6, 1, 0, why, sizeof why) == 0);
    struct nvg_cmd *c = nvg_cmd_create(D, Q);
    struct nvg_render_pass_desc pp = pass1(f.rt, NVG_LOAD_CLEAR, CLEAR_BLACK);
    CHECK(nvg_render_begin(c, &pp, why, sizeof why) == 0);
    nvg_render_set_pipeline(c, dp);
    bind_common(c, f.top, zero);
    nvg_render_set_vertex_stride(c, 0, (uint32_t)sizeof(struct vtx));
    CHECK(nvg_icb_execute_render(c, icb, 0, 1) == 0);
    CHECK(nvg_render_draw(c, NVG_PRIM_TRIANGLE, 0, 6, 1, 0) == 0);   /* the encoder's own stride again */
    nvg_render_end(c);
    run_hooks(c);
    check_quadrants(f.rt, WHITE, WHITE, RED, BLACK);
    CHECK(nvg_icb_set_vertex_stride(icb, 0, 31, 4, why, sizeof why) == -1);
    nvg_buffer_destroy(D, wb);
    nvg_icb_destroy(icb);
    nvg_render_pipeline_destroy(D, dp);
    rfix_free(&f);
}

/* 3. inherited pipeline and buffers: the commands only draw */
static void t_icb_inherit(struct nvg_buffer *zero)
{
    char why[200];
    struct rfix f;
    rfix_make(&f);
    struct nvg_icb_desc d = { NVG_ICB_DRAW, 1, 1, 0, 0, 0, 2, 0 };
    struct nvg_icb *icb = NULL;
    CHECK(nvg_icb_create(&d, &icb, why, sizeof why) == 0 && icb && icb->nbind[0] == 0 && icb->bind == NULL);
    if (!icb) { rfix_free(&f); return; }
    CHECK(nvg_icb_set_pipeline(icb, 0, f.p, why, sizeof why) == -1 && contains(why, "inherits its pipeline"));
    CHECK(nvg_icb_set_buffer(icb, 0, 0, 0, f.vb, 0, why, sizeof why) == -1 && contains(why, "inherits its buffers"));
    CHECK(nvg_icb_draw(icb, 0, NVG_PRIM_TRIANGLE, 0, 6, 1, 0, why, sizeof why) == 0);
    CHECK(nvg_icb_draw(icb, 1, NVG_PRIM_TRIANGLE, 6, 6, 1, 0, why, sizeof why) == 0);
    struct nvg_cmd *c = nvg_cmd_create(D, Q);
    struct nvg_render_pass_desc pp = pass1(f.rt, NVG_LOAD_CLEAR, CLEAR_BLACK);
    CHECK(nvg_render_begin(c, &pp, why, sizeof why) == 0);
    nvg_render_set_pipeline(c, f.p);
    bind_common(c, f.vb, zero);
    CHECK(nvg_icb_execute_render(c, icb, 0, 2) == 0);
    nvg_render_end(c);
    run_hooks(c);
    check_quadrants(f.rt, BLACK, BLACK, RED, GREEN);

    /* a command that draws without a pipeline: the ICB sets pipelines but command 0 has none */
    struct nvg_icb_desc d2 = { NVG_ICB_DRAW, 0, 1, 0, 0, 0, 1, 0 };
    struct nvg_icb *np = NULL;
    CHECK(nvg_icb_create(&d2, &np, why, sizeof why) == 0 && np);
    CHECK(nvg_icb_draw(np, 0, NVG_PRIM_TRIANGLE, 0, 6, 1, 0, why, sizeof why) == 0);
    c = nvg_cmd_create(D, Q);
    CHECK(nvg_render_begin(c, &pp, why, sizeof why) == 0);
    nvg_render_set_pipeline(c, f.p);
    bind_common(c, f.vb, zero);
    CHECK(nvg_icb_execute_render(c, np, 0, 1) == -1);
    CHECK(nvg_cmd_error(c) != 0 && contains(nvg_cmd_error_text(c), "without a render pipeline state"));
    nvg_render_end(c);
    nvg_cmd_release(c);
    nvg_icb_destroy(np);
    nvg_icb_destroy(icb);
    rfix_free(&f);
}

/* ---- compute ------------------------------------------------------------------------------------------------------ */
struct kctx { VkShaderModule module; unsigned builds; };
static VkResult kbuild(void *ctx, VkPipelineLayout layout, const uint32_t local[3], const uint32_t tg[NVG_TG_SLOTS], VkPipeline *out)
{
    struct kctx *b = ctx;
    (void)tg;
    VkSpecializationMapEntry me[3] = { { 0, 0, 4 }, { 1, 4, 4 }, { 2, 8, 4 } };
    VkSpecializationInfo si = { 3, me, 12, local };
    VkComputePipelineCreateInfo ci = { VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO, NULL, 0,
                                       { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_COMPUTE_BIT,
                                         b->module, "main", &si }, layout, VK_NULL_HANDLE, 0 };
    b->builds++;
    return DF(CreateComputePipelines)(nvg_device_vk(D), VK_NULL_HANDLE, 1, &ci, NULL, out);
}

/* 4. dispatches with their own kernel and buffers, threadgroup memory, a reset command, the encoder's state put back */
static void t_icb_compute(void)
{
    char why[200];
    struct kctx kc = { VK_NULL_HANDLE, 0 };
    VkShaderModuleCreateInfo mi = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, NULL, 0, sizeof device_kernel_spv, device_kernel_spv };
    CHECK(DF(CreateShaderModule)(nvg_device_vk(D), &mi, NULL, &kc.module) == VK_SUCCESS);
    struct nvg_kernel *k1 = nvg_kernel_create(D, kbuild, &kc, 0), *k2 = nvg_kernel_create(D, kbuild, &kc, 0);
    CHECK(k1 && k2);
    enum { N = 1000 };
    uint32_t src[N];
    for (uint32_t i = 0; i < N; i++) src[i] = i;
    const uint32_t a0[2] = { 2, 1 }, a1[2] = { 3, 0 }, a2[2] = { 5, 7 }, ae[2] = { 1, 100 };
    struct nvg_buffer *in = mkbuf(src, sizeof src), *o[4], *arg0 = mkbuf(a0, 8), *arg1 = mkbuf(a1, 8), *arg2 = mkbuf(a2, 8), *arge = mkbuf(ae, 8);
    for (int i = 0; i < 4; i++) { o[i] = mkbuf(NULL, sizeof src); memset(o[i]->contents, 0xee, sizeof src); }

    struct nvg_icb_desc d = { NVG_ICB_DISPATCH | NVG_ICB_DISPATCH_THREADS, 0, 0, 0, 0, 4, 3, 0 };
    struct nvg_icb *icb = NULL;
    CHECK(nvg_icb_create(&d, &icb, why, sizeof why) == 0 && icb && icb->nbind[0] == 4 && icb->nbind[1] == 0);
    if (!icb) return;
    const uint32_t groups[3] = { 1000 / 8, 1, 1 }, tg8[3] = { 8, 1, 1 }, threads[3] = { N, 1, 1 }, tg64[3] = { 64, 1, 1 };
    /* 0: groups, k1, out0 = in*2+1, threadgroup memory 64 at slot 0 */
    CHECK(nvg_icb_set_pipeline(icb, 0, k1, why, sizeof why) == 0);
    CHECK(nvg_icb_set_buffer(icb, 0, NVG_ICB_STAGE_KERNEL, 0, in, 0, why, sizeof why) == 0);
    CHECK(nvg_icb_set_buffer(icb, 0, NVG_ICB_STAGE_KERNEL, 1, o[0], 0, why, sizeof why) == 0);
    CHECK(nvg_icb_set_buffer(icb, 0, NVG_ICB_STAGE_KERNEL, 2, arg0, 0, why, sizeof why) == 0);
    CHECK(nvg_icb_set_threadgroup_length(icb, 0, 0, 64, why, sizeof why) == 0);
    CHECK(nvg_icb_dispatch(icb, 0, 0, groups, tg8, why, sizeof why) == 0);
    /* 1: threads with an edge group, k2, out1 = in*3 */
    CHECK(nvg_icb_set_pipeline(icb, 1, k2, why, sizeof why) == 0);
    CHECK(nvg_icb_set_buffer(icb, 1, NVG_ICB_STAGE_KERNEL, 0, in, 0, why, sizeof why) == 0);
    CHECK(nvg_icb_set_buffer(icb, 1, NVG_ICB_STAGE_KERNEL, 1, o[1], 0, why, sizeof why) == 0);
    CHECK(nvg_icb_set_buffer(icb, 1, NVG_ICB_STAGE_KERNEL, 2, arg1, 0, why, sizeof why) == 0);
    CHECK(nvg_icb_set_barrier(icb, 1, 1) == 0);
    CHECK(nvg_icb_dispatch(icb, 1, 1, threads, tg64, why, sizeof why) == 0);
    /* 2: out2 = in*5+7, then reset: out2 stays untouched */
    CHECK(nvg_icb_set_pipeline(icb, 2, k1, why, sizeof why) == 0);
    CHECK(nvg_icb_set_buffer(icb, 2, NVG_ICB_STAGE_KERNEL, 1, o[2], 0, why, sizeof why) == 0);
    CHECK(nvg_icb_set_buffer(icb, 2, NVG_ICB_STAGE_KERNEL, 2, arg2, 0, why, sizeof why) == 0);
    CHECK(nvg_icb_dispatch(icb, 2, 1, threads, tg64, why, sizeof why) == 0);
    CHECK(nvg_icb_reset_command(icb, 2) == 0);

    struct nvg_cmd *c = nvg_cmd_create(D, Q);
    CHECK(nvg_compute_begin(c) == 0);
    nvg_compute_set_kernel(c, k2);
    nvg_compute_set_buffer(c, 0, in, 0);
    nvg_compute_set_buffer(c, 1, o[3], 0);
    nvg_compute_set_buffer(c, 2, arge, 0);
    CHECK(nvg_icb_execute_compute(c, icb, 0, 3) == 0);
    /* the encoder's own kernel, buffers and threadgroup memory are back */
    CHECK(c->kernel == k2 && c->buf[1] == o[3] && c->buf[2] == arge && c->tg_len[0] == 0);
    CHECK(nvg_compute_dispatch_threads(c, threads, tg64) == 0);
    nvg_compute_end(c);
    run_hooks(c);
    const uint32_t *r0 = o[0]->contents, *r1 = o[1]->contents, *r2 = o[2]->contents, *r3 = o[3]->contents;
    int ok0 = 1, ok1 = 1, ok2 = 1, ok3 = 1;
    for (uint32_t i = 0; i < N; i++) {
        ok0 &= r0[i] == i * 2 + 1; ok1 &= r1[i] == i * 3; ok2 &= r2[i] == 0xeeeeeeeeu; ok3 &= r3[i] == i + 100;
    }
    CHECK(ok0); CHECK(ok1); CHECK(ok2); CHECK(ok3);

    /* inherited kernel and buffers */
    struct nvg_icb_desc di = { NVG_ICB_DISPATCH_THREADS, 1, 1, 0, 0, 0, 1, 0 };
    struct nvg_icb *inh = NULL;
    CHECK(nvg_icb_create(&di, &inh, why, sizeof why) == 0 && inh);
    CHECK(nvg_icb_dispatch(inh, 0, 0, groups, tg8, why, sizeof why) == -1 && contains(why, "concurrentDispatchThreadgroups"));
    CHECK(nvg_icb_dispatch(inh, 0, 1, threads, tg64, why, sizeof why) == 0);
    c = nvg_cmd_create(D, Q);
    CHECK(nvg_compute_begin(c) == 0);
    nvg_compute_set_kernel(c, k1);
    nvg_compute_set_buffer(c, 0, in, 0);
    nvg_compute_set_buffer(c, 1, o[2], 0);
    nvg_compute_set_buffer(c, 2, arg2, 0);
    CHECK(nvg_icb_execute_compute(c, inh, 0, 1) == 0);
    nvg_compute_end(c);
    run_hooks(c);
    ok2 = 1;
    for (uint32_t i = 0; i < N; i++) ok2 &= r2[i] == i * 5 + 7;
    CHECK(ok2);

    /* a render ICB in a compute encoder, a compute ICB outside one */
    struct nvg_icb_desc dr = { NVG_ICB_DRAW, 1, 1, 0, 0, 0, 1, 0 };
    struct nvg_icb *ricb = NULL;
    CHECK(nvg_icb_create(&dr, &ricb, why, sizeof why) == 0 && ricb);
    c = nvg_cmd_create(D, Q);
    CHECK(nvg_compute_begin(c) == 0);
    CHECK(nvg_icb_execute_compute(c, ricb, 0, 1) == -1 && contains(nvg_cmd_error_text(c), "of other commands"));
    nvg_compute_end(c);
    nvg_cmd_release(c);
    c = nvg_cmd_create(D, Q);
    CHECK(nvg_icb_execute_compute(c, icb, 0, 1) == -1 && contains(nvg_cmd_error_text(c), "outside a compute encoder"));
    nvg_cmd_release(c);

    nvg_icb_destroy(ricb); nvg_icb_destroy(inh); nvg_icb_destroy(icb);
    nvg_buffer_destroy(D, in); nvg_buffer_destroy(D, arg0); nvg_buffer_destroy(D, arg1); nvg_buffer_destroy(D, arg2);
    nvg_buffer_destroy(D, arge);
    for (int i = 0; i < 4; i++) nvg_buffer_destroy(D, o[i]);
    nvg_kernel_destroy(D, k1); nvg_kernel_destroy(D, k2);
    DF(DestroyShaderModule)(nvg_device_vk(D), kc.module, NULL);
}

/* ---- blit encoder ------------------------------------------------------------------------------------------------- */
/* 5. reset, copy (overlapping too) and optimize, in the command buffer's order with the executions */
static void t_icb_blit(struct nvg_buffer *zero)
{
    char why[200];
    struct rfix f;
    rfix_make(&f);
    struct nvg_icb_desc d = { NVG_ICB_DRAW, 0, 0, 3, 1, 0, 4, 0 };
    struct nvg_icb *a = NULL, *b = NULL, *other = NULL;
    CHECK(nvg_icb_create(&d, &a, why, sizeof why) == 0 && nvg_icb_create(&d, &b, why, sizeof why) == 0);
    struct nvg_icb_desc d2 = d; d2.inherit_buffers = 1;
    CHECK(nvg_icb_create(&d2, &other, why, sizeof why) == 0);
    if (!a || !b || !other) { nvg_icb_destroy(a); nvg_icb_destroy(b); nvg_icb_destroy(other); rfix_free(&f); return; }
    /* a: 0 red (left-bottom), 1 green (right-bottom) */
    for (uint32_t i = 0; i < 2; i++) {
        CHECK(nvg_icb_set_pipeline(a, i, f.p, why, sizeof why) == 0);
        icb_bind(a, i, &f, zero);
        CHECK(nvg_icb_draw(a, i, NVG_PRIM_TRIANGLE, 6 * i, 6, 1, 0, why, sizeof why) == 0);
    }
    uint64_t v = a->version;
    struct nvg_cmd *c = nvg_cmd_create(D, Q);
    /* copy a[0..2) to b[2..4), optimize b, execute b (both), reset b[2], execute b again: the second sees only green */
    CHECK(nvg_icb_blit_copy(c, a, 0, 2, b, 2) == 0);
    CHECK(nvg_icb_blit_optimize(c, b, 0, 4) == 0);
    CHECK(b->cmd[2].kind == NVG_ICB_K_DRAW && b->cmd[3].vertex_start == 6 && b->cmd[0].kind == NVG_ICB_K_NONE);
    struct nvg_render_pass_desc pp = pass1(f.rt, NVG_LOAD_CLEAR, CLEAR_BLACK);
    CHECK(nvg_render_begin(c, &pp, why, sizeof why) == 0);
    CHECK(nvg_icb_execute_render(c, b, 0, 4) == 0);
    nvg_render_end(c);
    CHECK(nvg_icb_blit_reset(c, b, 2, 1) == 0 && b->cmd[2].kind == NVG_ICB_K_NONE && b->cmd[2].set[0] == 0);
    struct nvg_render_pass_desc pc = pass1(f.rt, NVG_LOAD_CLEAR, CLEAR_BLACK);
    CHECK(nvg_render_begin(c, &pc, why, sizeof why) == 0);
    CHECK(nvg_icb_execute_render(c, b, 0, 4) == 0);
    nvg_render_end(c);
    CHECK(a->version == v);   /* the blit encoder's writes are not CPU writes: the commit goes through */
    run_hooks(c);
    check_quadrants(f.rt, BLACK, BLACK, BLACK, GREEN);

    /* an overlapping copy within one ICB (memmove): a[0..2) to a[1..3) gives red, red, green */
    c = nvg_cmd_create(D, Q);
    CHECK(nvg_icb_blit_copy(c, a, 0, 2, a, 1) == 0);
    CHECK(a->cmd[0].vertex_start == 0 && a->cmd[1].vertex_start == 0 && a->cmd[2].vertex_start == 6);
    CHECK(nvg_icb_blit_copy(c, a, 1, 2, a, 0) == 0);   /* back: red, green, green */
    CHECK(a->cmd[0].vertex_start == 0 && a->cmd[1].vertex_start == 6 && a->cmd[2].vertex_start == 6);
    run_hooks(c);

    /* refusals: ranges and different descriptors */
    c = nvg_cmd_create(D, Q);
    CHECK(nvg_icb_blit_reset(c, a, 3, 2) == -1 && contains(nvg_cmd_error_text(c), "commands 3..5"));
    nvg_cmd_release(c);
    c = nvg_cmd_create(D, Q);
    CHECK(nvg_icb_blit_copy(c, a, 0, 1, other, 0) == -1 && contains(nvg_cmd_error_text(c), "different descriptors"));
    nvg_cmd_release(c);
    c = nvg_cmd_create(D, Q);
    CHECK(nvg_icb_blit_optimize(c, a, 0, 5) == -1 && contains(nvg_cmd_error_text(c), "optimizeIndirectCommandBuffer"));
    nvg_cmd_release(c);
    nvg_icb_destroy(a); nvg_icb_destroy(b); nvg_icb_destroy(other);
    rfix_free(&f);
}

/* ---- refusals and the CPU write after encoding ---------------------------------------------------------------------- */
static void t_icb_refusals(struct nvg_buffer *zero)
{
    char why[200];
    struct nvg_icb *icb = NULL;
    struct { struct nvg_icb_desc d; const char *want; } bad[] = {
        { { NVG_ICB_DRAW | NVG_ICB_DISPATCH, 0, 0, 1, 1, 1, 1, 0 }, "not both" },
        { { NVG_ICB_DRAW_PATCHES, 0, 0, 1, 1, 0, 1, 0 }, "patch draws" },
        { { NVG_ICB_DRAW_INDEXED_PATCHES, 0, 0, 1, 1, 0, 1, 0 }, "patch draws" },
        { { 0, 0, 0, 1, 1, 0, 1, 0 }, "not Metal's" },
        { { 16, 0, 0, 1, 1, 0, 1, 0 }, "not Metal's" },
        { { NVG_ICB_DRAW, 0, 0, 1, 1, 0, 0, 0 }, "0 commands" },
        { { NVG_ICB_DRAW, 0, 0, 32, 1, 0, 1, 0 }, "more than 31 buffers" },
        { { NVG_ICB_DISPATCH, 0, 0, 0, 0, 32, 1, 0 }, "more than 31 buffers" },
        { { NVG_ICB_DRAW_MESH, 0, 0, 1, 1, 0, 1, 32 }, "more than 31 buffers" },
    };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        why[0] = 0;
        int r = nvg_icb_create(&bad[i].d, &icb, why, sizeof why);
        CHECK(r == -1 && icb == NULL);
        if (!contains(why, bad[i].want)) { failures++; fprintf(stderr, "FAIL refusal %zu: \"%s\"\n", i, why); }
        checks++;
    }
    {   /* mesh draws (M11): accepted, recorded as a mesh command; a draw command in that ICB is not */
        struct nvg_icb_desc md = { NVG_ICB_DRAW_MESH, 0, 0, 1, 1, 0, 1, 1 };
        struct nvg_icb *mi = NULL;
        CHECK(nvg_icb_create(&md, &mi, why, sizeof why) == 0 && mi);
        const uint32_t g[3] = { 2, 1, 1 }, l[3] = { 32, 1, 1 };
        CHECK(mi && nvg_icb_draw_mesh(mi, 0, g, l, NULL, why, sizeof why) == 0 && mi->cmd[0].kind == NVG_ICB_K_MESH && mi->cmd[0].size[0] == 2);
        CHECK(mi && nvg_icb_draw(mi, 0, 0, 0, 3, 1, 0, why, sizeof why) == -1);
        /* the object function of a mesh draw (M11): its buffer, threadgroup size and threadgroup memory */
        const uint32_t ol[3] = { 4, 1, 1 };
        CHECK(mi && nvg_icb_draw_mesh(mi, 0, g, l, ol, why, sizeof why) == 0 && mi->cmd[0].olocal[0] == 4);
        CHECK(mi && nvg_icb_set_buffer(mi, 0, NVG_ICB_STAGE_OBJECT, 0, zero, 0, why, sizeof why) == 0);
        CHECK(mi && nvg_icb_set_buffer(mi, 0, NVG_ICB_STAGE_OBJECT, 1, zero, 0, why, sizeof why) == -1);
        CHECK(mi && nvg_icb_set_threadgroup_length(mi, 0, 0, 64, why, sizeof why) == 0);
        if (mi) nvg_icb_destroy(mi);
        struct nvg_icb_desc dd = { NVG_ICB_DRAW, 0, 0, 1, 1, 0, 1, 1 };
        struct nvg_icb *di2 = NULL;
        CHECK(nvg_icb_create(&dd, &di2, why, sizeof why) == 0 && di2);
        CHECK(di2 && nvg_icb_set_buffer(di2, 0, NVG_ICB_STAGE_OBJECT, 0, zero, 0, why, sizeof why) == -1);
        CHECK(di2 && nvg_icb_set_threadgroup_length(di2, 0, 0, 64, why, sizeof why) == -1);
        if (di2) nvg_icb_destroy(di2);
    }
    struct nvg_icb_desc d = { NVG_ICB_DRAW, 0, 0, 2, 1, 0, 2, 0 };
    CHECK(nvg_icb_create(&d, &icb, why, sizeof why) == 0 && icb);
    if (!icb) return;
    CHECK(nvg_icb_draw(icb, 2, NVG_PRIM_TRIANGLE, 0, 3, 1, 0, why, sizeof why) == -1 && contains(why, "command 2 of"));
    CHECK(nvg_icb_draw_indexed(icb, 0, NVG_PRIM_TRIANGLE, 3, 0, zero, 0, 1, 0, 0, why, sizeof why) == -1 &&
          contains(why, "MTLIndirectCommandTypeDrawIndexed"));
    CHECK(nvg_icb_set_buffer(icb, 0, NVG_ICB_STAGE_VERTEX, 2, zero, 0, why, sizeof why) == -1 && contains(why, "allows 2"));
    CHECK(nvg_icb_set_buffer(icb, 0, NVG_ICB_STAGE_FRAGMENT, 1, zero, 0, why, sizeof why) == -1 && contains(why, "allows 1"));
    CHECK(nvg_icb_set_threadgroup_length(icb, 0, 0, 16, why, sizeof why) == -1 && contains(why, "render indirect"));
    const uint32_t g[3] = { 1, 1, 1 };
    CHECK(nvg_icb_dispatch(icb, 0, 0, g, g, why, sizeof why) == -1);
    /* setting a buffer to nil clears it */
    CHECK(nvg_icb_set_buffer(icb, 0, NVG_ICB_STAGE_VERTEX, 1, zero, 0, why, sizeof why) == 0 && icb->cmd[0].set[0] == 2);
    CHECK(nvg_icb_set_buffer(icb, 0, NVG_ICB_STAGE_VERTEX, 1, NULL, 0, why, sizeof why) == 0 && icb->cmd[0].set[0] == 0);

    struct nvg_texture *rt = mk_tex(RGBA8, VK_FORMAT_R8G8B8A8_UNORM, 1, NVG_TEX_USAGE_RENDER_TARGET);
    struct nvg_render_pass_desc pp = pass1(rt, NVG_LOAD_CLEAR, CLEAR_BLACK);
    /* a range past the end, an execution of more than Metal's limit */
    struct nvg_cmd *c = nvg_cmd_create(D, Q);
    CHECK(nvg_render_begin(c, &pp, why, sizeof why) == 0);
    CHECK(nvg_icb_execute_render(c, icb, 1, 2) == -1 && contains(nvg_cmd_error_text(c), "commands 1..3"));
    nvg_render_end(c);
    nvg_cmd_release(c);
    struct nvg_icb_desc big = { NVG_ICB_DRAW, 1, 1, 0, 0, 0, NVG_ICB_MAX_EXECUTE + 1, 0 };
    struct nvg_icb *bicb = NULL;
    CHECK(nvg_icb_create(&big, &bicb, why, sizeof why) == 0 && bicb);
    c = nvg_cmd_create(D, Q);
    CHECK(nvg_render_begin(c, &pp, why, sizeof why) == 0);
    CHECK(nvg_icb_execute_render(c, bicb, 0, NVG_ICB_MAX_EXECUTE + 1) == -1 && contains(nvg_cmd_error_text(c), "Metal's limit"));
    nvg_render_end(c);
    nvg_cmd_release(c);
    nvg_icb_destroy(bicb);
    /* a compute ICB in a render encoder */
    struct nvg_icb_desc dc = { NVG_ICB_DISPATCH, 1, 1, 0, 0, 0, 1, 0 };
    struct nvg_icb *cicb = NULL;
    CHECK(nvg_icb_create(&dc, &cicb, why, sizeof why) == 0 && cicb);
    c = nvg_cmd_create(D, Q);
    CHECK(nvg_render_begin(c, &pp, why, sizeof why) == 0);
    CHECK(nvg_icb_execute_render(c, cicb, 0, 1) == -1 && contains(nvg_cmd_error_text(c), "render encoder"));
    nvg_render_end(c);
    nvg_cmd_release(c);
    nvg_icb_destroy(cicb);

    /* 6. a CPU write after an execution was encoded and before the commit: the commit fails with the reason */
    struct nvg_icb_desc di = { NVG_ICB_DRAW, 1, 1, 0, 0, 0, 2, 0 };
    struct nvg_icb *w = NULL;
    CHECK(nvg_icb_create(&di, &w, why, sizeof why) == 0 && w);
    CHECK(nvg_icb_draw(w, 0, NVG_PRIM_TRIANGLE, 0, 3, 1, 0, why, sizeof why) == 0);
    struct nvg_buffer *vb = mkbuf(TRI, sizeof TRI);
    struct build_ctx bc = { SH.color, 0, { 0 } };
    struct nvg_render_pipeline_desc pd = color_desc(RGBA8);
    struct nvg_render_pipeline *p = NULL;
    CHECK(nvg_render_pipeline_create(D, &pd, build, &bc, &p, why, sizeof why) == 0 && p);
    c = nvg_cmd_create(D, Q);
    CHECK(nvg_render_begin(c, &pp, why, sizeof why) == 0);
    nvg_render_set_pipeline(c, p);
    bind_common(c, vb, zero);
    CHECK(nvg_icb_execute_render(c, w, 0, 2) == 0);
    nvg_render_end(c);
    CHECK(nvg_icb_draw(w, 1, NVG_PRIM_TRIANGLE, 0, 3, 1, 0, why, sizeof why) == 0);   /* the CPU writes command 1 */
    CHECK(nvg_cmd_commit_hooks(c) == -1);
    CHECK(nvg_cmd_error(c) != 0 && contains(nvg_cmd_error_text(c), "written by the CPU after an execution"));
    nvg_cmd_release(c);
    /* the same write before the encoding is fine, and so is one after the commit */
    c = nvg_cmd_create(D, Q);
    CHECK(nvg_render_begin(c, &pp, why, sizeof why) == 0);
    nvg_render_set_pipeline(c, p);
    bind_common(c, vb, zero);
    CHECK(nvg_icb_execute_render(c, w, 0, 2) == 0);
    nvg_render_end(c);
    CHECK(nvg_cmd_commit_hooks(c) == 0);
    struct nvg_cb *cb = nvg_cmd_cb(c);
    nvg_cb_retain(cb);
    CHECK(nvg_cb_commit(cb) == 0);
    CHECK(nvg_icb_reset_command(w, 1) == 0);
    nvg_cmd_release(c);
    nvg_cb_wait_completed(cb);
    CHECK(nvg_cb_status(cb) == NVG_CB_COMPLETED);
    nvg_cb_release(cb);
    uint32_t px[W * H];
    readback(rt, px);
    CHECK_PX(px, 32, 20, RED);
    nvg_render_pipeline_destroy(D, p);
    nvg_buffer_destroy(D, vb);
    nvg_icb_destroy(w);
    nvg_icb_destroy(icb);
}

/* M12 phase 2: the memory kernels write; CPU commands copied into it as records; executions without the gather kernel refused */
static void t_icb_gpu(struct nvg_buffer *zero)
{
    char why[200];
    struct nvg_icb_desc d = { NVG_ICB_DRAW | NVG_ICB_DRAW_INDEXED, 0, 0, 2, 2, 0, 4, 0 };
    struct nvg_icb *icb = NULL;
    CHECK(nvg_icb_create(&d, &icb, why, sizeof why) == 0 && icb);
    if (!icb) return;
    void *pipe = (void *)(uintptr_t)0x1234;
    CHECK(nvg_icb_set_pipeline(icb, 0, pipe, why, sizeof why) == 0);
    CHECK(nvg_icb_set_buffer(icb, 0, NVG_ICB_STAGE_VERTEX, 1, zero, 8, why, sizeof why) == 0);
    CHECK(nvg_icb_draw(icb, 0, 3, 5, 6, 2, 7, why, sizeof why) == 0);
    CHECK(nvg_icb_gpu_address(icb) == 0);
    uint64_t a = 0;
    CHECK(nvg_icb_gpu_enable(D, icb, &a, why, sizeof why) == 0 && a && a == nvg_icb_gpu_address(icb));
    const uint8_t *m = icb->gpu->contents;
    uint32_t u; uint64_t q;
    memcpy(&u, m, 4); CHECK(u == NVG_ICBG_MAGIC);
    memcpy(&u, m + NVG_ICBG_H_COUNT, 4); CHECK(u == 4);
    const uint8_t *r = m + nvg_icbg_record(0);
    memcpy(&u, r + NVG_ICBG_FLAGS, 4); CHECK(u == (NVG_ICBG_F_ARMED | NVG_ICBG_F_PSO));
    memcpy(&u, r + NVG_ICBG_PRIM, 4); CHECK(u == 3);
    uint32_t dw[5]; memcpy(dw, r + NVG_ICBG_DRAW, sizeof dw);
    CHECK(dw[0] == 6 && dw[1] == 2 && dw[2] == 5 && dw[3] == 7 && dw[4] == 0);
    memcpy(&q, r + NVG_ICBG_PSO, 8); CHECK(q == 0x1234);
    memcpy(&q, r + NVG_ICBG_VBUF + 8, 8); CHECK(q == zero->address + 8);
    memcpy(&u, r + NVG_ICBG_VSET, 4); CHECK(u == 2);
    /* a later CPU write lands in the records too */
    CHECK(nvg_icb_draw_indexed(icb, 1, 4, 9, NVG_INDEX_UINT32, zero, 4, 1, -3, 2, why, sizeof why) == 0);
    r = m + nvg_icbg_record(1);
    memcpy(&u, r + NVG_ICBG_FLAGS, 4); CHECK(u == (NVG_ICBG_F_ARMED | NVG_ICBG_F_INDEXED | NVG_ICBG_F_INDEX32));
    memcpy(dw, r + NVG_ICBG_DRAW, sizeof dw); CHECK(dw[0] == 9 && dw[1] == 1 && (int32_t)dw[3] == -3 && dw[4] == 2);
    memcpy(&q, r + NVG_ICBG_INDEX, 8); CHECK(q == zero->address + 4);
    CHECK(nvg_icb_reset_command(icb, 1) == 0);
    memcpy(&u, r + NVG_ICBG_FLAGS, 4); CHECK(u == 0);
    /* no gather kernel on this device: an execution is refused with the reason */
    struct rfix f;
    rfix_make(&f);
    struct nvg_cmd *c = nvg_cmd_create(D, Q);
    struct nvg_render_pass_desc pp = pass1(f.rt, NVG_LOAD_CLEAR, CLEAR_BLACK);
    CHECK(nvg_render_begin(c, &pp, why, sizeof why) == 0);
    CHECK(nvg_icb_execute_render_gpu(c, icb, 0, 2, &pipe, 1) == -1 && contains(nvg_cmd_error_text(c), "nvg_icb_gather"));
    nvg_render_end(c);
    nvg_cmd_release(c);
    rfix_free(&f);
    /* a compute ICB: dispatch records (threads: GRID counts threads), and its executions need nvg_icb_gather_compute */
    {
        struct nvg_icb_desc cd = { NVG_ICB_DISPATCH | NVG_ICB_DISPATCH_THREADS, 0, 0, 0, 0, 4, 2, 0 };
        struct nvg_icb *ci = NULL;
        CHECK(nvg_icb_create(&cd, &ci, why, sizeof why) == 0 && ci);
        const uint32_t sz[3] = { 100, 3, 1 }, tg3[3] = { 32, 1, 1 };
        void *k = (void *)(uintptr_t)0x5678;
        CHECK(ci && nvg_icb_set_pipeline(ci, 1, k, why, sizeof why) == 0 && nvg_icb_dispatch(ci, 1, 1, sz, tg3, why, sizeof why) == 0);
        CHECK(ci && nvg_icb_gpu_enable(D, ci, &a, why, sizeof why) == 0 && a);
        if (ci && ci->gpu) {
            const uint8_t *cr = (const uint8_t *)ci->gpu->contents + nvg_icbg_record(1);
            uint32_t g3[3], t3[3];
            memcpy(&u, cr + NVG_ICBG_FLAGS, 4); CHECK(u == (NVG_ICBG_F_ARMED | NVG_ICBG_F_THREADS | NVG_ICBG_F_PSO));
            memcpy(g3, cr + NVG_ICBG_GRID, 12); memcpy(t3, cr + NVG_ICBG_TG, 12);
            CHECK(g3[0] == 100 && g3[1] == 3 && g3[2] == 1 && t3[0] == 32 && t3[1] == 1 && t3[2] == 1);
            memcpy(&q, cr + NVG_ICBG_PSO, 8); CHECK(q == 0x5678);
            struct nvg_cmd *cc = nvg_cmd_create(D, Q);
            CHECK(nvg_compute_begin(cc) == 0);
            struct nvg_kernel *kk = k;
            const uint32_t sh[1][3] = { { 32, 1, 1 } }, one = 1;
            CHECK(nvg_icb_execute_compute_gpu(cc, ci, 0, 2, NULL, 0, &kk, sh, &one, 1) == -1 &&
                  contains(nvg_cmd_error_text(cc), "nvg_icb_gather_compute"));
            nvg_compute_end(cc);
            nvg_cmd_release(cc);
            /* a range the GPU writes must be inside its buffer */
            cc = nvg_cmd_create(D, Q);
            CHECK(nvg_compute_begin(cc) == 0);
            CHECK(nvg_icb_execute_compute_gpu(cc, ci, 0, 0, zero, zero->length - 4, &kk, sh, &one, 1) == -1 &&
                  contains(nvg_cmd_error_text(cc), "not inside"));
            nvg_compute_end(cc);
            nvg_cmd_release(cc);
        }
        nvg_icb_destroy(ci);
    }
    /* mesh ICBs stay CPU-encoded */
    struct nvg_icb_desc md = { NVG_ICB_DRAW_MESH, 0, 0, 2, 2, 0, 2, 0 };
    struct nvg_icb *mi = NULL;
    CHECK(nvg_icb_create(&md, &mi, why, sizeof why) == 0 && mi && nvg_icb_gpu_enable(D, mi, &a, why, sizeof why) == -1 && contains(why, "mesh"));
    nvg_icb_destroy(mi);
    nvg_icb_destroy(icb);
}

int main(void)
{
    char why[256];
    (void)dlopen("libvulkan_lvp.so", RTLD_NOW | RTLD_NODELETE);   /* as test_render's main: lavapipe's thread state */
    struct nvg_device_info info = { vkGetInstanceProcAddr, 0, 0, "test_icb", NULL, 0 };
    D = nvg_device_create(&info, why, sizeof why);
    if (!D) {
        printf("test_icb: no Vulkan 1.3 device here (%s): ICB tests skipped\n", why);
        return 0;
    }
    gdpa = nvg_device_gdpa(D);
    printf("test_icb: %s\n", nvg_device_caps(D)->props.deviceName);
    nvg_dev_set_args_hook(D, NVG_EXT_TEXTURE, &HOOK);
    nvg_pq_set_image_lookup(nvg_device_queue(D), lookup, NULL);
    VkResult vr;
    Q = nvg_cq_create(nvg_device_queue(D), 0, &vr);
    CHECK(Q != NULL);
    VkShaderModuleCreateInfo mi = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, NULL, 0, sizeof render_vert_spv, render_vert_spv };
    CHECK(DF(CreateShaderModule)(nvg_device_vk(D), &mi, NULL, &SH.vert) == VK_SUCCESS);
    mi.codeSize = sizeof render_color_spv; mi.pCode = render_color_spv;
    CHECK(DF(CreateShaderModule)(nvg_device_vk(D), &mi, NULL, &SH.color) == VK_SUCCESS);
    const float zeros[2] = { 0, 0 };
    struct nvg_buffer *zero = mkbuf(zeros, sizeof zeros);
    RB = mkbuf(NULL, W * H * 4);

    t_icb_render(zero);
    t_icb_stride(zero);
    t_icb_inherit(zero);
    t_icb_compute();
    t_icb_blit(zero);
    t_icb_refusals(zero);
    t_icb_gpu(zero);

    nvg_buffer_destroy(D, zero);
    nvg_buffer_destroy(D, RB);
    nvg_cq_destroy(Q);
    DF(DeviceWaitIdle)(nvg_device_vk(D));
    nvg_device_collect(D);
    free_texs();
    DF(DestroyShaderModule)(nvg_device_vk(D), SH.vert, NULL);
    DF(DestroyShaderModule)(nvg_device_vk(D), SH.color, NULL);
    nvg_device_destroy(D);
    printf("test_icb: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
