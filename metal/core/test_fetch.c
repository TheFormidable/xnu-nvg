/* SPDX-License-Identifier: GPL-3.0-only */
#define _GNU_SOURCE
/* Host test of nvg_render's framebuffer fetch ([[color(n)]]) by copies, on Mesa lavapipe with the textures package and
 * the argument package linked (test_pkg_fetch.sh). A pipeline whose descriptor says it reads colour attachment 0 at
 * fragment texture slot 3 gets, before each draw, a copy of the attachment bound there (fetch_frag.frag reads it at the
 * pixel and writes half of it). Checked: the clear that has not been drawn yet is what the first fetch sees; what an
 * earlier draw wrote is what the next fetch sees; a second fetch sees the first one's result; a pass without the
 * attachment refuses the draw. */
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
#include "testdata/test_render_spv.h"
#include "testdata/test_fetch_spv.h"

static struct nvg_device *D;
static PFN_vkGetDeviceProcAddr gdpa;
#define DF(name) ((PFN_vk##name)gdpa(nvg_device_vk(D), "vk" #name))
#define DIE(...) do { fprintf(stderr, "test_fetch: " __VA_ARGS__); fputc('\n', stderr); exit(1); } while (0)
static int checks, fails;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

#define W 64
#define H 64
static VkShaderModule vert, color, fetch;
static VkResult build(void *ctx, const VkGraphicsPipelineCreateInfo *ci, const struct nvg_render_state *rs, VkPipeline *out,
                      char *why, size_t why_len)
{
    (void)rs;
    VkShaderModule frag = *(VkShaderModule *)ctx;
    VkPipelineShaderStageCreateInfo st[2] = {
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_VERTEX_BIT, vert, "main", NULL },
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_FRAGMENT_BIT, frag, "main", NULL } };
    VkGraphicsPipelineCreateInfo c = *ci;
    c.stageCount = 2; c.pStages = st;
    VkResult r = DF(CreateGraphicsPipelines)(nvg_device_vk(D), VK_NULL_HANDLE, 1, &c, NULL, out);
    if (r) snprintf(why, why_len, "vkCreateGraphicsPipelines %d", r);
    return r;
}
static uint32_t split_depth;   /* t_split_ds: the next pipeline renders to Depth32Float + Stencil8 */
static struct nvg_render_pipeline *mk_pipeline(VkShaderModule *frag, uint32_t fetch_mask, uint8_t slot)
{
    struct nvg_render_pipeline_desc p;
    memset(&p, 0, sizeof p);
    p.color[0] = (struct nvg_render_color_desc){ 80, 0xf, 0, 0, 0, 1, 0, 1, 0 };   /* BGRA8, no blending */
    p.samples = 1; p.rasterization = 1; p.has_fragment = 1;
    p.has_vertex_descriptor = 1;
    p.attr[0] = (struct nvg_vertex_attribute_desc){ 31, 0, 0 };
    p.attr[1] = (struct nvg_vertex_attribute_desc){ 31, 16, 0 };
    p.attr[2] = (struct nvg_vertex_attribute_desc){ 29, 0, 1 };
    p.layout[0] = (struct nvg_vertex_layout_desc){ 32, NVG_STEP_PER_VERTEX, 1 };
    p.layout[1] = (struct nvg_vertex_layout_desc){ 8, NVG_STEP_CONSTANT, 0 };
    p.fetch_mask = fetch_mask;
    if (split_depth) { p.depth_format = 252; p.stencil_format = 253; }
    memset(p.fetch_slot, 0, sizeof p.fetch_slot);
    p.fetch_slot[0] = slot; p.fetch_slot[1] = (uint8_t)(slot + 1);
    struct nvg_render_pipeline *rp = NULL;
    char why[256];
    if (nvg_render_pipeline_create(D, &p, build, frag, &rp, why, sizeof why)) DIE("pipeline: %s", why);
    return rp;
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

struct scene { struct nvg_cq *q; struct nvg_texture *rt; struct nvg_buffer *vb, *zero, *px;
               struct nvg_render_pipeline *col, *fet, *fet1; };
/* one pass: clear, optionally a red left half (the colour pipeline, tint 1,0,0,1), then `fetches` full-screen fetch draws */
struct job { struct scene *s; int red; int fetches; int refuse_pipe; };
static const float SCALE = 1.0f, RED[4] = { 1, 0, 0, 1 };
static void rec_pass(struct nvg_cmd *c, void *arg)
{
    struct job *j = arg;
    struct scene *s = j->s;
    struct nvg_render_pass_desc pd;
    memset(&pd, 0, sizeof pd);
    pd.color[0].texture = s->rt; pd.color[0].load = NVG_LOAD_CLEAR; pd.color[0].store = NVG_STORE_STORE;
    pd.color[0].clear[0] = 0.4; pd.color[0].clear[1] = 0.6; pd.color[0].clear[2] = 0.8; pd.color[0].clear[3] = 1;
    char why[256];
    if (nvg_render_begin(c, &pd, why, sizeof why)) DIE("render begin: %s", why);
    nvg_render_set_viewport(c, 0, 0, W, H, 0, 1);
    nvg_render_set_buffer(c, NVG_RENDER_STAGE_VERTEX, 1, s->zero, 0);
    nvg_render_set_bytes(c, NVG_RENDER_STAGE_VERTEX, 2, &SCALE, sizeof SCALE);
    if (j->red) {
        nvg_render_set_pipeline(c, s->col);
        nvg_render_set_buffer(c, NVG_RENDER_STAGE_VERTEX, 0, s->vb, 0);               /* quad 0: x in [-1, 0] */
        nvg_render_set_bytes(c, NVG_RENDER_STAGE_FRAGMENT, 0, RED, sizeof RED);
        if (nvg_render_draw(c, NVG_PRIM_TRIANGLE, 0, 6, 1, 0)) DIE("draw: %s", nvg_cmd_error_text(c));
    }
    nvg_render_set_pipeline(c, j->refuse_pipe ? s->fet1 : s->fet);
    nvg_render_set_buffer(c, NVG_RENDER_STAGE_VERTEX, 0, s->vb, 6 * 32);               /* the full-screen quad */
    for (int i = 0; i < j->fetches; i++) {
        int r = nvg_render_draw(c, NVG_PRIM_TRIANGLE, 0, 6, 1, 0);
        if (j->refuse_pipe) { CHECK(r != 0); return; }
        if (r) DIE("fetch draw %d: %s", i, nvg_cmd_error_text(c));
    }
    nvg_render_end(c);
}
struct fill { struct nvg_texture *t; struct nvg_buffer *b; };

static void rec_read(struct nvg_cmd *c, void *arg)
{
    struct fill *f = arg;
    const uint32_t o[3] = { 0, 0, 0 }, sz[3] = { W, H, 1 };
    nvg_blit_texture_to_buffer(c, f->t, 0, 0, o, sz, f->b, 0, W * 4, W * H * 4);
}
static int near(uint32_t got, uint32_t want, int tol)   /* BGRA8 words, each byte within tol */
{
    for (int i = 0; i < 4; i++) {
        int a = (int)(got >> (8 * i) & 0xff), b = (int)(want >> (8 * i) & 0xff);
        if (a - b > tol || b - a > tol) return 0;
    }
    return 1;
}
static uint32_t px_at(struct scene *s, int x, int y)
{
    struct fill f = { s->rt, s->px };
    run_once(s->q, rec_read, &f);
    return ((uint32_t *)s->px->contents)[y * W + x];
}
#define BGRA(r, g, b) (0xff000000u | (uint32_t)(r) << 16 | (uint32_t)(g) << 8 | (uint32_t)(b))

/* a multisample pass resolved into a texture that does not declare RenderTarget, as MapsUI does on macOS 26 (the pass was
 * refused, "no view of the resolve texture"), at level 0 and at a further level and slice */
struct msaa { struct nvg_texture *ms, *rt; uint32_t level, slice; struct nvg_buffer *out; };
static void rec_resolve(struct nvg_cmd *c, void *arg)
{
    struct msaa *k = arg;
    struct nvg_render_pass_desc pd;
    memset(&pd, 0, sizeof pd);
    pd.color[0].texture = k->ms; pd.color[0].load = NVG_LOAD_CLEAR; pd.color[0].store = NVG_STORE_RESOLVE;
    pd.color[0].clear[0] = 0.4; pd.color[0].clear[1] = 0.6; pd.color[0].clear[2] = 0.8; pd.color[0].clear[3] = 1;
    pd.color[0].resolve = k->rt; pd.color[0].resolve_level = k->level; pd.color[0].resolve_slice = k->slice;
    char why[256];
    if (nvg_render_begin(c, &pd, why, sizeof why)) { nvg_cmd_fail(c, -1, "%s", why); return; }
    nvg_render_end(c);
    const uint32_t o[3] = { 0, 0, 0 }, sz[3] = { W >> k->level, H >> k->level, 1 };
    nvg_blit_texture_to_buffer(c, k->rt, k->slice, k->level, o, sz, k->out, 0, W * 4, W * H * 4);
}
static void t_resolve(struct scene *s, uint32_t usage, uint32_t level, uint32_t slice)
{
    const uint32_t size = 1u << level;
    struct nvg_texture_desc md = { NVG_TEX_2D_MS, 80, W >> level, H >> level, 1, 1, 1, 4, NVG_TEX_USAGE_RENDER_TARGET, NVG_STORAGE_PRIVATE, 0, 0 };
    struct nvg_texture_desc rd = { slice ? NVG_TEX_2D_ARRAY : NVG_TEX_2D, 80, W, H, 1, level + 1, slice + 1, 1, usage, NVG_STORAGE_PRIVATE, 0, 0 };
    struct msaa k = { NULL, NULL, level, slice, s->px };
    char why[256];
    if (nvg_texture_create(D, &md, &k.ms, why, sizeof why) || nvg_texture_create(D, &rd, &k.rt, why, sizeof why)) DIE("resolve textures: %s", why);
    memset(s->px->contents, 0, W * H * 4);
    run_once(s->q, rec_resolve, &k);
    const uint32_t *px = s->px->contents;
    CHECK(near(px[0], BGRA(102, 153, 204), 2) && near(px[(H / size - 1) * W + W / size - 1], BGRA(102, 153, 204), 2));
    nvg_texture_destroy(D, k.ms); nvg_texture_destroy(D, k.rt);
}

/* depth and stencil in two textures (Depth32Float + Stencil8): one stand-in; what each pass loads and stores is its own */
struct split { struct scene *s; struct nvg_render_pipeline *p; struct nvg_texture *dt, *st; struct nvg_buffer *db, *sb; int second; };
static void rec_split(struct nvg_cmd *c, void *arg)
{
    struct split *k = arg;
    struct nvg_render_pass_desc pd;
    memset(&pd, 0, sizeof pd);
    pd.color[0].texture = k->s->rt; pd.color[0].load = NVG_LOAD_CLEAR; pd.color[0].store = NVG_STORE_STORE; pd.color[0].clear[3] = 1;
    pd.depth.texture = k->dt; pd.depth.store = NVG_STORE_STORE;
    pd.stencil.texture = k->st; pd.stencil.store = NVG_STORE_STORE;
    if (k->second) { pd.depth.load = NVG_LOAD_LOAD; pd.stencil.load = NVG_LOAD_LOAD; }
    else { pd.depth.load = NVG_LOAD_CLEAR; pd.depth.clear[0] = 0.25; pd.stencil.load = NVG_LOAD_CLEAR; pd.stencil.clear_stencil = 7; }
    char why[256];
    if (nvg_render_begin(c, &pd, why, sizeof why)) DIE("render begin (split): %s", why);
    nvg_render_set_viewport(c, 0, 0, W, H, 0, 1);
    nvg_render_set_pipeline(c, k->p);
    nvg_render_set_buffer(c, NVG_RENDER_STAGE_VERTEX, 1, k->s->zero, 0);
    nvg_render_set_bytes(c, NVG_RENDER_STAGE_VERTEX, 2, &SCALE, sizeof SCALE);
    nvg_render_set_bytes(c, NVG_RENDER_STAGE_FRAGMENT, 0, RED, sizeof RED);
    struct nvg_depth_stencil_desc ds;
    nvg_depth_stencil_default(&ds);
    ds.front_enabled = ds.back_enabled = 1;
    if (!k->second) {   /* the left half: depth 0.5, stencil 9 */
        ds.depth_compare = 7; ds.depth_write = 1;
        ds.front.compare = ds.back.compare = 7; ds.front.pass = ds.back.pass = 2;   /* Always, Replace */
        nvg_render_set_stencil_ref(c, 9, 9);
        nvg_render_set_buffer(c, NVG_RENDER_STAGE_VERTEX, 0, k->s->vb, 0);
    } else {            /* everywhere: where the depth loaded is below 0.5 and the stencil 7, depth 0.5 and stencil 8 */
        ds.depth_compare = 4; ds.depth_write = 1;                                      /* Greater */
        ds.front.compare = ds.back.compare = 2; ds.front.pass = ds.back.pass = 3;      /* Equal, IncrementClamp */
        nvg_render_set_stencil_ref(c, 7, 7);
        nvg_render_set_buffer(c, NVG_RENDER_STAGE_VERTEX, 0, k->s->vb, 6 * 32);
    }
    nvg_render_set_depth_stencil(c, &ds);
    if (nvg_render_draw(c, NVG_PRIM_TRIANGLE, 0, 6, 1, 0)) DIE("draw (split): %s", nvg_cmd_error_text(c));
    nvg_render_end(c);
    const uint32_t o[3] = { 0, 0, 0 }, sz[3] = { W, H, 1 };
    nvg_blit_texture_to_buffer(c, k->dt, 0, 0, o, sz, k->db, 0, W * 4, W * H * 4);
    nvg_blit_texture_to_buffer(c, k->st, 0, 0, o, sz, k->sb, 0, W, W * H);
    nvg_blit_texture_to_buffer(c, k->s->rt, 0, 0, o, sz, k->s->px, 0, W * 4, W * H * 4);
}
/* dispatchThreadsPerTile: without a kernel: the pass splits, the attachment goes to its twin (or is bound itself when
 * shaders can write it) and comes back, and the draws after it see the content */
struct tile { struct scene *s; struct nvg_texture *rt; int direct; uint32_t samples; };
static void rec_tile(struct nvg_cmd *c, void *arg)
{
    struct tile *k = arg;
    struct nvg_render_pass_desc pd;
    memset(&pd, 0, sizeof pd);
    pd.color[0].texture = k->rt; pd.color[0].load = NVG_LOAD_CLEAR; pd.color[0].store = NVG_STORE_STORE;
    pd.color[0].clear[0] = 0.4; pd.color[0].clear[1] = 0.6; pd.color[0].clear[2] = 0.8; pd.color[0].clear[3] = 1;
    char why[256];
    if (nvg_render_begin(c, &pd, why, sizeof why)) DIE("render begin (tile): %s", why);
    for (int i = 0; i < 2; i++) {   /* twice: the twin is reused */
        uint32_t w = 0, h = 0;
        struct nvg_texture *tex[8];
        if (nvg_render_tile_begin(c, k->rt->desc.sample_count, &w, &h, tex, why, sizeof why)) DIE("tile begin: %s", why);
        CHECK(w == W && h == H && tex[0] && !tex[1]);
        CHECK(k->direct ? tex[0] == k->rt : tex[0] != k->rt);
        CHECK(nvg_texture_is_storage(tex[0]));
        nvg_render_tile_end(c);
    }
    nvg_render_end(c);
    if (k->samples > 1) return;
    const uint32_t o[3] = { 0, 0, 0 }, sz[3] = { W, H, 1 };
    nvg_blit_texture_to_buffer(c, k->rt, 0, 0, o, sz, k->s->px, 0, W * 4, W * H * 4);
}
static void t_tile(struct scene *s, uint32_t format, uint32_t samples, uint32_t usage, int direct, uint32_t want)
{
    struct nvg_texture_desc td = { samples > 1 ? NVG_TEX_2D_MS : NVG_TEX_2D, format, W, H, 1, 1, 1, samples, usage, NVG_STORAGE_PRIVATE, 0, 0 };
    struct tile k = { s, NULL, direct, samples };
    char why[160];
    if (nvg_texture_create(D, &td, &k.rt, why, sizeof why)) DIE("tile target %u: %s", format, why);
    run_once(s->q, rec_tile, &k);
    if (samples == 1) CHECK(near(((uint32_t *)s->px->contents)[5 * W + 7], want, 1));
    nvg_texture_destroy(D, k.rt);
}

int main(void)
{
    (void)dlopen("libvulkan_lvp.so", RTLD_NOW | RTLD_NODELETE);
    char why[256];
    struct nvg_device_info info = { vkGetInstanceProcAddr, 0, 0, "test_fetch", NULL, 0 };
    if (!(D = nvg_device_create(&info, why, sizeof why))) { printf("test_fetch: no Vulkan 1.3 device (%s)\n", why); return 0; }
    gdpa = nvg_device_gdpa(D);
    if (nvg_texture_package_init(D)) DIE("textures package");
    nvg_args_attach(D);
    VkShaderModuleCreateInfo mi = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, NULL, 0, sizeof render_vert_spv, render_vert_spv };
    if (DF(CreateShaderModule)(nvg_device_vk(D), &mi, NULL, &vert)) DIE("shader");
    mi.codeSize = sizeof render_color_spv; mi.pCode = render_color_spv;
    if (DF(CreateShaderModule)(nvg_device_vk(D), &mi, NULL, &color)) DIE("shader");
    mi.codeSize = sizeof fetch_frag_spv; mi.pCode = fetch_frag_spv;
    if (DF(CreateShaderModule)(nvg_device_vk(D), &mi, NULL, &fetch)) DIE("shader");

    struct scene s;
    memset(&s, 0, sizeof s);
    VkResult vr;
    if (!(s.q = nvg_cq_create(nvg_device_queue(D), 0, &vr))) DIE("queue %d", vr);
    s.col = mk_pipeline(&color, 0, 0);
    s.fet = mk_pipeline(&fetch, 1, 3);       /* reads [[color(0)]] at slot 3 */
    s.fet1 = mk_pipeline(&fetch, 2, 3);      /* reads [[color(1)]], which the pass does not have */
    struct nvg_texture_desc td = { NVG_TEX_2D, 80, W, H, 1, 1, 1, 1, NVG_TEX_USAGE_RENDER_TARGET | NVG_TEX_USAGE_READ, NVG_STORAGE_PRIVATE, 0, 0 };
    if (nvg_texture_create(D, &td, &s.rt, why, sizeof why)) DIE("texture: %s", why);
    if (nvg_buffer_create(D, 2 * 6 * 32, NVG_STORAGE_SHARED, &s.vb) || nvg_buffer_create(D, 16, NVG_STORAGE_SHARED, &s.zero) ||
        nvg_buffer_create(D, W * H * 4, NVG_STORAGE_SHARED, &s.px)) DIE("buffers");
    memset(s.zero->contents, 0, 16);
    const float quads[2][4] = { { -1, 0, 1, -1 }, { -1, 1, 1, -1 } };   /* x0, x1, top, bottom */
    for (int q = 0; q < 2; q++) {
        const float v[6][2] = { { quads[q][0], quads[q][2] }, { quads[q][1], quads[q][2] }, { quads[q][1], quads[q][3] },
                                { quads[q][0], quads[q][2] }, { quads[q][1], quads[q][3] }, { quads[q][0], quads[q][3] } };
        for (int k = 0; k < 6; k++) {
            float *o = (float *)s.vb->contents + (q * 6 + k) * 8;
            o[0] = v[k][0]; o[1] = v[k][1]; o[2] = 0.5f; o[3] = 1; o[4] = o[5] = o[6] = o[7] = 1;
        }
    }
    /* the clear (0.4, 0.6, 0.8) is (102, 153, 204): the first fetch sees it though no draw has run in the pass yet */
    struct job a = { &s, 0, 1, 0 };
    run_once(s.q, rec_pass, &a);
    CHECK(near(px_at(&s, 8, 8), BGRA(51, 76, 102), 2));
    CHECK(near(px_at(&s, 56, 56), BGRA(51, 76, 102), 2));
    /* a red left half, then a fetch: the left half is half red, the right half half the clear */
    struct job b = { &s, 1, 1, 0 };
    run_once(s.q, rec_pass, &b);
    CHECK(near(px_at(&s, 8, 32), BGRA(127, 0, 0), 2));
    CHECK(near(px_at(&s, 56, 32), BGRA(51, 76, 102), 2));
    /* two fetches: the second sees the first one's result */
    struct job c2 = { &s, 1, 2, 0 };
    run_once(s.q, rec_pass, &c2);
    CHECK(near(px_at(&s, 8, 32), BGRA(64, 0, 0), 2));
    CHECK(near(px_at(&s, 56, 32), BGRA(25, 38, 51), 2));
    /* three: the copies are made again after every draw */
    struct job d3 = { &s, 1, 3, 0 };
    run_once(s.q, rec_pass, &d3);
    CHECK(near(px_at(&s, 8, 32), BGRA(32, 0, 0), 2));
    /* a pipeline that reads [[color(1)]] in a pass with one attachment: the draw is refused with the reason */
    {
        struct nvg_cmd *c = nvg_cmd_create(D, s.q);
        struct job r = { &s, 0, 1, 1 };
        rec_pass(c, &r);
        CHECK(nvg_cmd_error(c) != 0);
        CHECK(nvg_cmd_error_text(c) && strstr(nvg_cmd_error_text(c), "[[color(1)]]"));
        nvg_cmd_release(c);
    }
    /* which way the draws went: without copies when the device took the feedback loop (NVG_FETCH_LOCAL=1), copies otherwise */
    {
        uint64_t copies, local;
        nvg_render_fetch_counts(&copies, &local);
        const int fl = nvg_device_caps(D)->fetch_local;
        CHECK(fl ? (local > 0 && copies == 0) : (copies > 0 && local == 0));
        printf("test_fetch: fetch %s (%llu draws by copies, %llu without)\n", fl ? "without copies" : "by copies",
               (unsigned long long)copies, (unsigned long long)local);
    }
    {   /* depth and stencil in two textures */
        split_depth = 1;
        struct split k = { &s, mk_pipeline(&color, 0, 0), NULL, NULL, NULL, NULL, 0 };
        split_depth = 0;
        struct nvg_texture_desc dd = { NVG_TEX_2D, 252, W, H, 1, 1, 1, 1, NVG_TEX_USAGE_RENDER_TARGET, NVG_STORAGE_PRIVATE, 0, 0 };
        struct nvg_texture_desc sd = { NVG_TEX_2D, 253, W, H, 1, 1, 1, 1, NVG_TEX_USAGE_RENDER_TARGET, NVG_STORAGE_PRIVATE, 0, 0 };
        if (nvg_texture_create(D, &dd, &k.dt, why, sizeof why) || nvg_texture_create(D, &sd, &k.st, why, sizeof why)) DIE("depth/stencil: %s", why);
        if (nvg_buffer_create(D, W * H * 4, NVG_STORAGE_SHARED, &k.db) || nvg_buffer_create(D, W * H, NVG_STORAGE_SHARED, &k.sb)) DIE("buffers");
        run_once(s.q, rec_split, &k);
        const float *dv = k.db->contents; const uint8_t *sv = k.sb->contents;
        CHECK(dv[32 * W + 8] == 0.5f && dv[32 * W + 56] == 0.25f);
        CHECK(sv[32 * W + 8] == 9 && sv[32 * W + 56] == 7);
        k.second = 1;
        run_once(s.q, rec_split, &k);
        CHECK(dv[32 * W + 8] == 0.5f && dv[32 * W + 56] == 0.5f);
        CHECK(sv[32 * W + 8] == 9 && sv[32 * W + 56] == 8);
        CHECK(near(px_at(&s, 8, 32), BGRA(0, 0, 0), 2) && near(px_at(&s, 56, 32), BGRA(255, 0, 0), 2));
        printf("test_fetch: depth and stencil in two textures: %s\n", fails ? "FAIL" : "ok");
        nvg_buffer_destroy(D, k.db); nvg_buffer_destroy(D, k.sb);
        nvg_texture_destroy(D, k.dt); nvg_texture_destroy(D, k.st);
        nvg_render_pipeline_destroy(D, k.p);
    }
    t_resolve(&s, NVG_TEX_USAGE_RENDER_TARGET, 0, 0);
    t_resolve(&s, NVG_TEX_USAGE_READ, 0, 0);
    t_resolve(&s, NVG_TEX_USAGE_READ, 1, 1);
    /* tile dispatch: clear (102, 153, 204) through the twin (no ShaderWrite), directly (ShaderWrite), and through the
     * half-float twin of an sRGB target (81: the clear is stored encoded, and comes back so) */
    t_tile(&s, 80, 1, NVG_TEX_USAGE_RENDER_TARGET | NVG_TEX_USAGE_READ, 0, BGRA(102, 153, 204));
    t_tile(&s, 80, 1, NVG_TEX_USAGE_RENDER_TARGET | NVG_TEX_USAGE_WRITE, 1, BGRA(102, 153, 204));
    t_tile(&s, 81, 1, NVG_TEX_USAGE_RENDER_TARGET, 0, BGRA(170, 203, 231));
    t_tile(&s, 80, 4, NVG_TEX_USAGE_RENDER_TARGET, 0, 0);   /* multisampled: copied per sample, validation only */
    t_tile(&s, 80, 4, NVG_TEX_USAGE_RENDER_TARGET | NVG_TEX_USAGE_WRITE, 1, 0);
    printf("test_fetch: %d checks, %d failures\n", checks, fails);
    nvg_buffer_destroy(D, s.vb); nvg_buffer_destroy(D, s.zero); nvg_buffer_destroy(D, s.px);
    nvg_texture_destroy(D, s.rt);
    nvg_render_pipeline_destroy(D, s.col); nvg_render_pipeline_destroy(D, s.fet); nvg_render_pipeline_destroy(D, s.fet1);
    nvg_cq_destroy(s.q);
    DF(DeviceWaitIdle)(nvg_device_vk(D));
    nvg_device_collect(D);
    DF(DestroyShaderModule)(nvg_device_vk(D), vert, NULL);
    DF(DestroyShaderModule)(nvg_device_vk(D), color, NULL);
    DF(DestroyShaderModule)(nvg_device_vk(D), fetch, NULL);
    nvg_device_destroy(D);
    return fails != 0;
}
