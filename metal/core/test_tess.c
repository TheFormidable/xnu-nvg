/* SPDX-License-Identifier: Apache-2.0 */
#define _GNU_SOURCE
/* Host test of nvg_render's tessellation (drawPatches) on Mesa lavapipe with the textures and argument packages linked
 * (test_pkg_tess.sh): a quad patch pipeline (pass-through vertex stage, control stage reading Metal's half factor buffer and
 * scale from push words, evaluation stage = Metal's vertex function), a pass with two patches whose factors differ. The
 * fragment colour is the tessellation coordinate of each triangle's first vertex, so the number of distinct colours in a
 * patch's half of the image counts its tessellation grid: factor 1 gives at most 2, factor 4 at least 4. Also checked: the
 * factor scale, a control point index buffer, and the refusals. Not validated on the NVIDIA driver (that is pb50/pb51 + K1). */
#include "nvg_render.h"
#include "nvg_device_internal.h"
#include "nvg_texture.h"
#include "nvg_texture_ext.h"
#include "nvg_args.h"
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vulkan/vulkan.h>
#include "testdata/test_tess_spv.h"
#include "../../native/inproc/nvg_s3_tess.h"

static struct nvg_device *D;
static PFN_vkGetDeviceProcAddr gdpa;
#define DF(name) ((PFN_vk##name)gdpa(nvg_device_vk(D), "vk" #name))
#define DIE(...) do { fprintf(stderr, "test_tess: " __VA_ARGS__); fputc('\n', stderr); exit(1); } while (0)
static int checks, fails;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)
#define W 64
#define H 64
static VkShaderModule mod[4];   /* vert tesc tese frag */

static VkResult build(void *ctx, const VkGraphicsPipelineCreateInfo *ci, const struct nvg_render_state *rs, VkPipeline *out,
                      char *why, size_t why_len)
{
    (void)ctx;
    CHECK(rs->tess_control_points == 4 && rs->tess_domain == NVG_TESS_DOMAIN_QUAD && rs->tess_spacing == 0 && !rs->tess_ccw &&
          rs->tess_factor_step == 1 && rs->tess_max_factor == 16);
    CHECK(ci->pTessellationState && ci->pTessellationState->patchControlPoints == 4 &&
          ci->pInputAssemblyState->topology == VK_PRIMITIVE_TOPOLOGY_PATCH_LIST);
    int dynamic_topology = 0;
    for (uint32_t i = 0; i < ci->pDynamicState->dynamicStateCount; i++)
        dynamic_topology |= ci->pDynamicState->pDynamicStates[i] == VK_DYNAMIC_STATE_PRIMITIVE_TOPOLOGY ||
                            ci->pDynamicState->pDynamicStates[i] == VK_DYNAMIC_STATE_PRIMITIVE_RESTART_ENABLE;
    CHECK(!dynamic_topology);
    VkPipelineShaderStageCreateInfo st[4] = {
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_VERTEX_BIT, mod[0], "main", NULL },
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT, mod[1], "main", NULL },
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT, mod[2], "main", NULL },
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_FRAGMENT_BIT, mod[3], "main", NULL } };
    VkGraphicsPipelineCreateInfo c = *ci;
    c.stageCount = 4; c.pStages = st;
    VkResult r = DF(CreateGraphicsPipelines)(nvg_device_vk(D), VK_NULL_HANDLE, 1, &c, NULL, out);
    if (r) snprintf(why, why_len, "vkCreateGraphicsPipelines %d", r);
    return r;
}
static struct nvg_render_pipeline_desc base_desc(void)
{
    struct nvg_render_pipeline_desc p;
    memset(&p, 0, sizeof p);
    p.color[0] = (struct nvg_render_color_desc){ 80, 0xf, 0, 0, 0, 1, 0, 1, 0 };   /* BGRA8, no blending */
    p.samples = 1; p.rasterization = 1; p.has_fragment = 1; p.has_vertex_descriptor = 1;
    p.attr[0] = (struct nvg_vertex_attribute_desc){ 31, 0, 0 };                   /* float4 */
    p.layout[0] = (struct nvg_vertex_layout_desc){ 16, NVG_STEP_PER_PATCH_CONTROL_POINT, 1 };
    p.tess = (struct nvg_tess_desc){ 4, NVG_TESS_DOMAIN_QUAD, NVG_TESS_PARTITION_INTEGER, NVG_TESS_FACTOR_PER_PATCH, NVG_TESS_FACTOR_HALF,
                                     NVG_WINDING_CLOCKWISE, NVG_TESS_CP_INDEX_NONE, 0 };
    return p;
}
static int refused(struct nvg_render_pipeline_desc p, const char *text)
{
    struct nvg_render_pipeline *rp = NULL;
    char why[256] = "";
    int r = nvg_render_pipeline_create(D, &p, build, NULL, &rp, why, sizeof why);
    if (!r) nvg_render_pipeline_destroy(D, rp);
    if (r == 0 || !strstr(why, text)) { printf("expected a refusal with \"%s\", got %d \"%s\"\n", text, r, why); return 0; }
    return 1;
}
static void run_once(struct nvg_cq *q, void (*rec)(struct nvg_cmd *, void *), void *arg)
{
    struct nvg_cmd *c = nvg_cmd_create(D, q);
    if (!c) DIE("nvg_cmd_create");
    rec(c, arg);
    if (nvg_cmd_error(c)) DIE("one-off: %s", nvg_cmd_error_text(c));
    struct nvg_cb *cb = nvg_cmd_cb(c);
    nvg_cb_retain(cb);
    nvg_cmd_commit_hooks(c);
    if (nvg_cb_commit(cb)) DIE("commit");
    nvg_cmd_release(c);
    nvg_cb_wait_completed(cb);
    if (nvg_cb_status(cb) != NVG_CB_COMPLETED) DIE("one-off failed");
    nvg_cb_release(cb);
}
struct scene { struct nvg_cq *q; struct nvg_texture *rt; struct nvg_buffer *vb, *fac, *px, *idx; struct nvg_render_pipeline *pipe, *pipe_idx, *plain; };
struct job { struct scene *s; float scale; int use_scale, indexed; };
static void rec_pass(struct nvg_cmd *c, void *arg)
{
    struct job *j = arg;
    struct scene *s = j->s;
    struct nvg_render_pass_desc pd;
    memset(&pd, 0, sizeof pd);
    pd.color[0].texture = s->rt; pd.color[0].load = NVG_LOAD_CLEAR; pd.color[0].store = NVG_STORE_STORE;
    char why[256];
    if (nvg_render_begin(c, &pd, why, sizeof why)) DIE("render begin: %s", why);
    nvg_render_set_viewport(c, 0, 0, W, H, 0, 1);
    nvg_render_set_pipeline(c, j->indexed ? s->pipe_idx : s->pipe);
    nvg_render_set_buffer(c, NVG_RENDER_STAGE_VERTEX, 0, s->vb, 0);
    if (nvg_render_set_tess_factors(c, s->fac, 0, 0)) DIE("factors: %s", nvg_cmd_error_text(c));
    if (j->use_scale) nvg_render_set_tess_factor_scale(c, j->scale);
    int r = j->indexed ? nvg_render_draw_patches(c, 0, 2, NULL, s->idx, 0, 1, 0) : nvg_render_draw_patches(c, 0, 2, NULL, NULL, 0, 1, 0);
    if (r) DIE("drawPatches: %s", nvg_cmd_error_text(c));
    nvg_render_end(c);
}
struct fill { struct nvg_texture *t; struct nvg_buffer *b; };
static void rec_read(struct nvg_cmd *c, void *arg)
{
    struct fill *f = arg;
    const uint32_t o[3] = { 0, 0, 0 }, sz[3] = { W, H, 1 };
    nvg_blit_texture_to_buffer(c, f->t, 0, 0, o, sz, f->b, 0, W * 4, W * H * 4);
}
/* distinct red values among the drawn pixels (alpha 255) of the left (0) or right (1) half */
static int grid(struct scene *s, int half)
{
    struct fill f = { s->rt, s->px };
    run_once(s->q, rec_read, &f);
    const uint32_t *p = s->px->contents;
    uint8_t seen[256];
    memset(seen, 0, sizeof seen);
    int n = 0;
    for (int y = 0; y < H; y++)
        for (int x = half * W / 2; x < (half + 1) * W / 2; x++) {
            uint32_t v = p[y * W + x];
            if ((v >> 24) != 0xff) continue;
            uint8_t red = (uint8_t)(v >> 16);
            if (!seen[red]) { seen[red] = 1; n++; }
        }
    return n;
}
static int drawn(struct scene *s)
{
    const uint32_t *p = s->px->contents;
    int n = 0;
    for (int i = 0; i < W * H; i++) n += (p[i] >> 24) == 0xff;
    return n;
}

static void refuse_draw(struct scene *s, int which, const char *text)
{
    struct nvg_cmd *c = nvg_cmd_create(D, s->q);
    struct nvg_render_pass_desc pd;
    char w[256];
    memset(&pd, 0, sizeof pd);
    pd.color[0].texture = s->rt; pd.color[0].load = NVG_LOAD_LOAD; pd.color[0].store = NVG_STORE_STORE;
    if (nvg_render_begin(c, &pd, w, sizeof w)) DIE("begin: %s", w);
    nvg_render_set_viewport(c, 0, 0, W, H, 0, 1);
    nvg_render_set_pipeline(c, s->pipe);
    nvg_render_set_buffer(c, NVG_RENDER_STAGE_VERTEX, 0, s->vb, 0);
    if (which) nvg_render_set_tess_factors(c, s->fac, 0, which == 6 ? 8 : 0);
    switch (which) {
    case 0: case 1: nvg_render_draw_patches(c, which, 1, NULL, NULL, 0, 1, 0); break;
    case 2: nvg_render_draw_patches(c, 0, 1, s->idx, NULL, 0, 1, 0); break;
    case 3: nvg_render_draw(c, NVG_PRIM_TRIANGLE, 0, 6, 1, 0); break;
    case 4: nvg_render_draw_patches(c, 0, 1, NULL, s->idx, 0, 1, 0); break;
    default: break;
    }
    CHECK(nvg_cmd_error(c) != 0 && nvg_cmd_error_text(c) && strstr(nvg_cmd_error_text(c), text));
    nvg_cmd_release(c);
}

int main(void)
{
    (void)dlopen("libvulkan_lvp.so", RTLD_NOW | RTLD_NODELETE);
    setenv("NVG_TESSELLATION", "1", 1);
    char why[256];
    struct nvg_device_info info = { vkGetInstanceProcAddr, 0, 0, "test_tess", NULL, 0 };
    if (!(D = nvg_device_create(&info, why, sizeof why))) { printf("test_tess: no Vulkan 1.3 device (%s)\n", why); return 0; }
    if (!nvg_device_caps(D)->tess_layout) { printf("test_tess: no tessellationShader here: skipped\n"); nvg_device_destroy(D); return 0; }
    gdpa = nvg_device_gdpa(D);
    if (nvg_texture_package_init(D)) DIE("textures package");
    nvg_args_attach(D);
    const uint32_t *code[4] = { tess_vert_spv, tess_tesc_spv, tess_tese_spv, tess_frag_spv };
    const size_t size[4] = { sizeof tess_vert_spv, sizeof tess_tesc_spv, sizeof tess_tese_spv, sizeof tess_frag_spv };
    for (int i = 0; i < 4; i++) {
        VkShaderModuleCreateInfo mi = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, NULL, 0, size[i], code[i] };
        if (DF(CreateShaderModule)(nvg_device_vk(D), &mi, NULL, &mod[i])) DIE("shader %d", i);
    }
    /* the refusals */
    
    struct nvg_render_pipeline_desc p = base_desc();
    p.tess.partition = NVG_TESS_PARTITION_POW2;           CHECK(refused(p, "pow2"));
    p = base_desc(); p.tess.factor_step = NVG_TESS_FACTOR_PER_INSTANCE; CHECK(refused(p, "per-instance"));
    p = base_desc(); p.tess.domain = 3;                   CHECK(refused(p, "patch kind"));
    p = base_desc(); p.tess.control_points = 33;          CHECK(refused(p, "control points"));
    p = base_desc(); p.tess.max_factor = 65;              CHECK(refused(p, "maximum factor"));
    p = base_desc(); p.layout[0].step_function = NVG_STEP_PER_VERTEX; CHECK(refused(p, "per-vertex step function in a tessellated"));
    p = base_desc(); p.has_vertex_descriptor = 0;         CHECK(refused(p, "no vertex descriptor"));
    p = base_desc(); p.tess.control_points = 0;           CHECK(refused(p, "perPatchControlPoint in a pipeline that is not tessellated"));
    p = base_desc(); p.layout[0].step_function = NVG_STEP_PER_PATCH; CHECK(refused(p, "perPatch"));

    struct scene s;
    memset(&s, 0, sizeof s);
    VkResult vr;
    if (!(s.q = nvg_cq_create(nvg_device_queue(D), 0, &vr))) DIE("queue %d", vr);
    p = base_desc();
    if (nvg_render_pipeline_create(D, &p, build, NULL, &s.pipe, why, sizeof why)) DIE("pipeline: %s", why);
    p.tess.cp_index_type = NVG_TESS_CP_INDEX_UINT16;
    if (nvg_render_pipeline_create(D, &p, build, NULL, &s.pipe_idx, why, sizeof why)) DIE("pipeline (indexed): %s", why);
    struct nvg_texture_desc td = { NVG_TEX_2D, 80, W, H, 1, 1, 1, 1, NVG_TEX_USAGE_RENDER_TARGET | NVG_TEX_USAGE_READ, NVG_STORAGE_PRIVATE, 0 };
    if (nvg_texture_create(D, &td, &s.rt, why, sizeof why)) DIE("texture: %s", why);
    if (nvg_buffer_create(D, 8 * 16, NVG_STORAGE_SHARED, &s.vb) || nvg_buffer_create(D, 32, NVG_STORAGE_SHARED, &s.fac) ||
        nvg_buffer_create(D, W * H * 4, NVG_STORAGE_SHARED, &s.px) || nvg_buffer_create(D, 16, NVG_STORAGE_SHARED, &s.idx)) DIE("buffers");
    /* two patches: the left half of the image (x in [-1, 0]) and the right one, corners (0,0) (1,0) (1,1) (0,1) of the tessellation coordinate */
    const float quads[2][2] = { { -1, 0 }, { 0, 1 } };
    for (int q = 0; q < 2; q++) {
        const float x0 = quads[q][0], x1 = quads[q][1];
        const float c[4][2] = { { x0, -1 }, { x1, -1 }, { x1, 1 }, { x0, 1 } };
        for (int k = 0; k < 4; k++) {
            float *o = (float *)s.vb->contents + (q * 4 + k) * 4;
            o[0] = c[k][0]; o[1] = c[k][1]; o[2] = 0.5f; o[3] = 1;
        }
    }
    /* half factors: patch 0 all 1 (0x3c00), patch 1 all 4 (0x4400) */
    uint32_t *f = s.fac->contents;
    for (int i = 0; i < 3; i++) { f[i] = 0x3c003c00u; f[3 + i] = 0x44004400u; }
    /* control point indices: the same patches, listed in order */
    uint16_t *ix = s.idx->contents;
    for (int i = 0; i < 8; i++) ix[i] = (uint16_t)i;

    struct job a = { &s, 1, 0, 0 };
    run_once(s.q, rec_pass, &a);
    int g0 = grid(&s, 0), g1 = grid(&s, 1);
    printf("test_tess: distinct colours: factor 1 -> %d, factor 4 -> %d, %d pixels\n", g0, g1, drawn(&s));
    CHECK(drawn(&s) > W * H * 3 / 4);              /* both patches cover the image */
    CHECK(g0 >= 1 && g0 <= 2);
    CHECK(g1 >= 4);
    /* the scale multiplies the factors (push word 8): 4 on patch 0 makes its grid 4, patch 1's 16 */
    struct job b = { &s, 4, 1, 0 };
    run_once(s.q, rec_pass, &b);
    CHECK(grid(&s, 0) >= 4);
    CHECK(grid(&s, 1) >= 16);
    /* the control point index buffer draws the same */
    struct job ci = { &s, 1, 0, 1 };
    run_once(s.q, rec_pass, &ci);
    CHECK(grid(&s, 0) == g0 && grid(&s, 1) == g1);

    /* the same draws with the vertex and control stages generated as SPIR-V (nvg_s3_tess.c, what a donation compiles) */
    {
        struct nvg_s3_tess_spec ts = { 0 };
        ts.n_attrs = 1; ts.attr[0] = (struct nvg_s3_tess_attr){ 0, 4, NVG_S3_TWIN_F32, 15 };
        ts.domain = 2; ts.control_points = 4; ts.per_patch = 1;
        static uint32_t gen[2][4096];
        size_t gn[2] = { nvg_s3_tess_vs_spirv(&ts, gen[0], 4096), nvg_s3_tess_tcs_spirv(&ts, gen[1], 4096) };
        CHECK(gn[0] && gn[0] <= 4096 && gn[1] && gn[1] <= 4096);
        nvg_render_pipeline_destroy(D, s.pipe); nvg_render_pipeline_destroy(D, s.pipe_idx);
        DF(DeviceWaitIdle)(nvg_device_vk(D));
        nvg_device_collect(D);
        for (int i = 0; i < 2; i++) {
            DF(DestroyShaderModule)(nvg_device_vk(D), mod[i], NULL);
            VkShaderModuleCreateInfo mi = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, NULL, 0, gn[i] * 4, gen[i] };
            if (DF(CreateShaderModule)(nvg_device_vk(D), &mi, NULL, &mod[i])) DIE("generated stage %d", i);
        }
        p = base_desc();
        if (nvg_render_pipeline_create(D, &p, build, NULL, &s.pipe, why, sizeof why)) DIE("pipeline (generated): %s", why);
        p.tess.cp_index_type = NVG_TESS_CP_INDEX_UINT16;
        if (nvg_render_pipeline_create(D, &p, build, NULL, &s.pipe_idx, why, sizeof why)) DIE("pipeline (generated, indexed): %s", why);
        run_once(s.q, rec_pass, &a);
        int h0 = grid(&s, 0), h1 = grid(&s, 1);
        printf("test_tess: generated stages: factor 1 -> %d, factor 4 -> %d\n", h0, h1);
        CHECK(h0 == g0 && h1 == g1 && drawn(&s) > W * H * 3 / 4);
        run_once(s.q, rec_pass, &b);
        CHECK(grid(&s, 0) >= 4 && grid(&s, 1) >= 16);
        run_once(s.q, rec_pass, &ci);
        CHECK(grid(&s, 0) == g0 && grid(&s, 1) == g1);
    }

    /* encoder refusals: each leaves its reason in the command buffer */
    refuse_draw(&s, 0, "no tessellation factor buffer");
    refuse_draw(&s, 1, "patchStart");
    refuse_draw(&s, 2, "patch index buffer");
    refuse_draw(&s, 3, "draws patches only");
    refuse_draw(&s, 4, "no control point index type");
    refuse_draw(&s, 6, "instance stride");
    printf("test_tess: %d checks, %d failures\n", checks, fails);
    nvg_buffer_destroy(D, s.vb); nvg_buffer_destroy(D, s.fac); nvg_buffer_destroy(D, s.px); nvg_buffer_destroy(D, s.idx);
    nvg_texture_destroy(D, s.rt);
    nvg_render_pipeline_destroy(D, s.pipe); nvg_render_pipeline_destroy(D, s.pipe_idx);
    nvg_cq_destroy(s.q);
    DF(DeviceWaitIdle)(nvg_device_vk(D));
    nvg_device_collect(D);
    for (int i = 0; i < 4; i++) DF(DestroyShaderModule)(nvg_device_vk(D), mod[i], NULL);
    nvg_device_destroy(D);
    return fails != 0;
}
