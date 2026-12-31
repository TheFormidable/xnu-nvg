/* SPDX-License-Identifier: GPL-3.0-only */
#define _POSIX_C_SOURCE 200809L
/* Host test of nvg_render (package "render") on a CPU Vulkan implementation (Mesa lavapipe through the Khronos loader:
 * the test's choice; NVGMetal takes the driver's vkGetInstanceProcAddr). The shaders are SPIR-V stand-ins that read
 * what air2nvvm's functions read (testdata/render_*.{vert,frag}): attributes through the vertex input, [[buffer(n)]]
 * through each stage's address table, [[texture(0)]] and [[sampler(0)]] at the graphics layout's bindings.
 * Textures are made here behind nvg_texture.h (the textures package is built in parallel): VkImages registered in the
 * hazard tracker with the same shape rules, and nvg_texture_attachment_view as that interface states it.
 * Every image is read back and checked pixel by pixel against Metal's semantics: y up in clip space, clockwise front
 * faces by default, Less depth test, source-over blending, instance steps, constant attributes, base vertex and base
 * instance, MSAA resolve, stencil, load/store across memoryBarrier segments, texture sampling. */
#include "nvg_render.h"
#include "nvg_device_internal.h"
#include "nvg_texture.h"
#include "nvg_sync.h"
#include <dlfcn.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <vulkan/vulkan.h>
#include "testdata/test_render_spv.h"
#include "testdata/test_render_mesh_spv.h"
#include "testdata/test_render_task_spv.h"
#include "testdata/test_render_vis_spv.h"
#include "testdata/test_render_store_spv.h"

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

#define W 64
#define H 64
/* MTLPixelFormat */
enum { RGBA8 = 70, BGRA8 = 80, R32UINT = 53, D32F = 252, D32FS8 = 260 };

static struct nvg_device *D;
static PFN_vkGetDeviceProcAddr gdpa;
#define DF(name) ((PFN_vk##name)gdpa(nvg_device_vk(D), "vk" #name))

/* ---- textures behind nvg_texture.h (the textures package's stand-in) -------------------------------------------------- */
struct tview { uint32_t mip, base, n; VkImageView v; };
struct ttex { struct nvg_texture t; struct tview views[8]; int nviews; };
static struct ttex *texs[64]; static int ntex;
static pthread_mutex_t tex_mu = PTHREAD_MUTEX_INITIALIZER;

static int lookup(void *ctx, nvg_rid rid, VkImage *image, VkImageAspectFlags *aspect)
{
    (void)ctx;
    pthread_mutex_lock(&tex_mu);
    for (int i = 0; i < ntex; i++)
        if (texs[i] && texs[i]->t.rid == rid) { *image = texs[i]->t.image; *aspect = texs[i]->t.aspect; pthread_mutex_unlock(&tex_mu); return 0; }
    pthread_mutex_unlock(&tex_mu);
    return -1;
}

static struct nvg_texture *mk_tex(uint32_t mtl, VkFormat vf, uint32_t samples, uint32_t usage)
{
    struct ttex *x = calloc(1, sizeof *x);
    struct nvg_texture *t = &x->t;
    int ds = vf == VK_FORMAT_D32_SFLOAT || vf == VK_FORMAT_D32_SFLOAT_S8_UINT;
    t->desc = (struct nvg_texture_desc){ samples > 1 ? NVG_TEX_2D_MS : NVG_TEX_2D, mtl, W, H, 1, 1, 1, samples, usage, NVG_STORAGE_PRIVATE, 0, 0 };
    t->format = vf;
    t->aspect = vf == VK_FORMAT_D32_SFLOAT ? VK_IMAGE_ASPECT_DEPTH_BIT
              : vf == VK_FORMAT_D32_SFLOAT_S8_UINT ? VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT : VK_IMAGE_ASPECT_COLOR_BIT;
    t->mips = 1; t->layers = 1; t->owns_memory = 1;
    VkImageUsageFlags u = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    if (usage & NVG_TEX_USAGE_RENDER_TARGET) u |= ds ? VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT : VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    if (usage & NVG_TEX_USAGE_READ) u |= VK_IMAGE_USAGE_SAMPLED_BIT;
    /* a rebuildable device's memory is exportable: an image bound to it names the handle type (VUID 02728) */
    VkExternalMemoryImageCreateInfo ei = { VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO, NULL, VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT };
    VkImageCreateInfo ii = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, D->recover ? &ei : NULL, 0, VK_IMAGE_TYPE_2D, vf, { W, H, 1 }, 1, 1,
                             (VkSampleCountFlagBits)samples, VK_IMAGE_TILING_OPTIMAL, u, VK_SHARING_MODE_EXCLUSIVE, 0, NULL,
                             VK_IMAGE_LAYOUT_UNDEFINED };
    CHECK(DF(CreateImage)(nvg_device_vk(D), &ii, NULL, &t->image) == VK_SUCCESS);
    VkMemoryRequirements mr;
    DF(GetImageMemoryRequirements)(nvg_device_vk(D), t->image, &mr);
    int type = nvg_dev_pick_type(D, mr.memoryTypeBits, 0, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0);
    CHECK(type >= 0);
    CHECK(nvg_dev_alloc_memory(D, (uint32_t)type, mr.size, mr.alignment, &t->al, NULL) == 0);
    CHECK(DF(BindImageMemory)(nvg_device_vk(D), t->image, nvg_dev_memory(D, t->al.memory), t->al.offset) == VK_SUCCESS);
    VkImageViewCreateInfo vi = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, NULL, 0, t->image, VK_IMAGE_VIEW_TYPE_2D, vf, { 0, 0, 0, 0 },
                                 { ds ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
    CHECK(DF(CreateImageView)(nvg_device_vk(D), &vi, NULL, &t->view) == VK_SUCCESS);
    pthread_mutex_lock(&D->mu);
    t->rid = nvg_rid_alloc(D->rids, t);
    pthread_mutex_unlock(&D->mu);
    struct nvg_hz *h = nvg_pq_hazards_lock(nvg_device_queue(D));
    CHECK(nvg_hz_add_image(h, t->rid, 1, 1, NVG_LAYOUT_UNDEFINED) == 0);
    nvg_pq_hazards_unlock(nvg_device_queue(D));
    pthread_mutex_lock(&tex_mu);
    texs[ntex++] = x;
    pthread_mutex_unlock(&tex_mu);
    return t;
}

VkImageView nvg_texture_attachment_view(struct nvg_device *d, struct nvg_texture *t, uint32_t mip, uint32_t base, uint32_t layers)
{
    (void)d;
    struct ttex *x = (struct ttex *)t;
    for (int i = 0; i < x->nviews; i++)
        if (x->views[i].mip == mip && x->views[i].base == base && x->views[i].n == layers) return x->views[i].v;
    if (x->nviews == 8) return VK_NULL_HANDLE;
    VkImageViewCreateInfo vi = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, NULL, 0, t->image,
                                 layers > 1 ? VK_IMAGE_VIEW_TYPE_2D_ARRAY : VK_IMAGE_VIEW_TYPE_2D, t->format, { 0, 0, 0, 0 },
                                 { t->aspect, mip, 1, base, layers } };
    VkImageView v;
    if (DF(CreateImageView)(nvg_device_vk(D), &vi, NULL, &v)) return VK_NULL_HANDLE;
    x->views[x->nviews++] = (struct tview){ mip, base, layers, v };
    return v;
}

/* the textures package's use record, for a whole-texture mk_tex (no views onto a root) */
struct nvg_hz_use nvg_texture_use(const struct nvg_texture *t, uint32_t base_mip, uint32_t mips, uint32_t base_layer,
                                  uint32_t layers, uint64_t stages, uint64_t access, uint32_t layout)
{
    return (struct nvg_hz_use){ t->rid, base_mip, mips, base_layer, layers, stages, access, layout };
}

/* the textures package's argument hook (nvg_device_internal.h), as the render package sees it: what it bound for the
 * fragment stage of the command buffer being encoded */
static struct { struct nvg_cmd *c; struct nvg_texture *t; VkSampler s; VkDescriptorImageInfo ii[2]; unsigned ends; } hookst;
static int hook_bound(struct nvg_cmd *c, int stage) { return hookst.c == c && stage == NVG_LAYOUT_FRAGMENT && hookst.t; }
static int hook_uses(struct nvg_cmd *c, int stage, struct nvg_hz_use *u, size_t cap)
{
    if (!hook_bound(c, stage) || cap < 1) return 0;
    u[0] = (struct nvg_hz_use){ hookst.t->rid, 0, hookst.t->mips, 0, hookst.t->layers, NVG_STAGE_FRAGMENT_SHADER, NVG_ACCESS_SHADER_READ, NVG_LAYOUT_GENERAL };
    return 1;
}
static int hook_writes(struct nvg_cmd *c, int stage, VkDescriptorSet set, VkWriteDescriptorSet *w, size_t cap)
{
    if (!hook_bound(c, stage) || cap < 2) return 0;
    hookst.ii[0] = (VkDescriptorImageInfo){ VK_NULL_HANDLE, hookst.t->view, VK_IMAGE_LAYOUT_GENERAL };
    hookst.ii[1] = (VkDescriptorImageInfo){ hookst.s, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED };
    w[0] = (VkWriteDescriptorSet){ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, set, NVG_BIND_TEXTURE_FIRST, 0, 1, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &hookst.ii[0], NULL, NULL };
    w[1] = (VkWriteDescriptorSet){ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, set, NVG_BIND_SAMPLER_FIRST, 0, 1, VK_DESCRIPTOR_TYPE_SAMPLER, &hookst.ii[1], NULL, NULL };
    return 2;
}
static void hook_end(struct nvg_cmd *c) { if (hookst.c == c) { hookst.t = NULL; hookst.ends++; } }
static const struct nvg_args_hook HOOK = { hook_bound, hook_uses, hook_writes, NULL, hook_end, NULL, NULL };
static void bind_tex(struct nvg_cmd *c, struct nvg_texture *t, VkSampler s) { hookst.c = c; hookst.t = t; hookst.s = s; }

static void free_texs(void)
{
    VkDevice dev = nvg_device_vk(D);
    for (int i = 0; i < ntex; i++) {
        struct ttex *x = texs[i];
        struct nvg_hz *h = nvg_pq_hazards_lock(nvg_device_queue(D));
        nvg_hz_remove(h, x->t.rid);
        nvg_pq_hazards_unlock(nvg_device_queue(D));
        pthread_mutex_lock(&D->mu);
        nvg_rid_free(D->rids, x->t.rid, 0);
        pthread_mutex_unlock(&D->mu);
        for (int j = 0; j < x->nviews; j++) DF(DestroyImageView)(dev, x->views[j].v, NULL);
        DF(DestroyImageView)(dev, x->t.view, NULL);
        DF(DestroyImage)(dev, x->t.image, NULL);
        nvg_dev_free_memory(D, &x->t.al);
        free(x);
    }
    ntex = 0;
}

/* ---- pipelines from the SPIR-V stand-ins -------------------------------------------------------------------------------- */
struct shaders { VkShaderModule vert, color, tex, vpidx; };
static VkShaderModule vert_override;   /* t_viewports: another vertex stand-in */
static struct shaders SH;
struct build_ctx { VkShaderModule frag; unsigned builds; struct nvg_render_state rs; };
static VkResult build(void *ctx, const VkGraphicsPipelineCreateInfo *ci, const struct nvg_render_state *rs, VkPipeline *out,
                      char *why, size_t why_len)
{
    struct build_ctx *b = ctx;
    VkPipelineShaderStageCreateInfo st[2] = {
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_VERTEX_BIT, vert_override ? vert_override : SH.vert, "main", NULL },
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_FRAGMENT_BIT, b->frag, "main", NULL } };
    VkGraphicsPipelineCreateInfo c = *ci;
    CHECK(c.stageCount == 0 && c.layout != VK_NULL_HANDLE);
    c.stageCount = 2; c.pStages = st;
    b->builds++; b->rs = *rs;
    VkResult r = DF(CreateGraphicsPipelines)(nvg_device_vk(D), VK_NULL_HANDLE, 1, &c, NULL, out);
    if (r) snprintf(why, why_len, "vkCreateGraphicsPipelines %d", r);
    return r;
}

/* the vertex layout every pipeline here has: buffer 0 float4 position + float4 color (32 bytes per vertex), buffer 1
 * float2 per-instance offset (or Constant zero) */
static void vertex_desc(struct nvg_render_pipeline_desc *p, uint32_t inst_step)
{
    p->has_vertex_descriptor = 1;
    p->attr[0] = (struct nvg_vertex_attribute_desc){ 31, 0, 0 };    /* Float4 */
    p->attr[1] = (struct nvg_vertex_attribute_desc){ 31, 16, 0 };
    p->attr[2] = (struct nvg_vertex_attribute_desc){ 29, 0, 1 };    /* Float2 */
    p->layout[0] = (struct nvg_vertex_layout_desc){ 32, NVG_STEP_PER_VERTEX, 1 };
    p->layout[1] = (struct nvg_vertex_layout_desc){ 8, inst_step, inst_step == NVG_STEP_PER_INSTANCE ? 1 : 0 };
}
static struct nvg_render_pipeline_desc color_desc(uint32_t fmt)
{
    struct nvg_render_pipeline_desc p;
    memset(&p, 0, sizeof p);
    p.color[0] = (struct nvg_render_color_desc){ fmt, 0xf, 0, 0, 0, 1, 0, 1, 0 };
    p.samples = 1; p.rasterization = 1; p.has_fragment = 1;
    vertex_desc(&p, NVG_STEP_CONSTANT);
    return p;
}

/* ---- buffers and command buffers ---------------------------------------------------------------------------------------- */
static struct nvg_buffer *mkbuf(const void *data, uint64_t len)
{
    struct nvg_buffer *b = NULL;
    CHECK(nvg_buffer_create(D, len, NVG_STORAGE_SHARED, &b) == 0 && b);
    if (data) memcpy(b->contents, data, len);
    return b;
}
static int run(struct nvg_cmd *c)
{
    if (nvg_cmd_error(c)) fprintf(stderr, "  command buffer error: %s\n", nvg_cmd_error_text(c));
    CHECK(nvg_cmd_error(c) == 0);
    struct nvg_cb *cb = nvg_cmd_cb(c);
    nvg_cb_retain(cb);
    CHECK(nvg_cb_commit(cb) == 0);
    nvg_cmd_release(c);
    nvg_cb_wait_completed(cb);
    int ok = nvg_cb_status(cb) == NVG_CB_COMPLETED;
    nvg_cb_release(cb);
    CHECK(ok);
    return ok;
}

static struct nvg_cq *Q;
static struct nvg_buffer *RB;   /* one readback buffer: the tracker orders its copies */
/* the texture's pixels (4 bytes each), copied on the device's queue */
static void readback(struct nvg_texture *t, uint32_t *px)
{
    struct nvg_buffer *b = RB;
    struct nvg_cmd *c = nvg_cmd_create(D, Q);
    struct nvg_hz_use u[2] = { { t->rid, 0, 1, 0, 1, NVG_STAGE_TRANSFER, NVG_ACCESS_TRANSFER_READ, NVG_LAYOUT_TRANSFER_SRC },
                               { b->rid, 0, 0, 0, 0, NVG_STAGE_TRANSFER, NVG_ACCESS_TRANSFER_WRITE, 0 } };
    CHECK(nvg_cmd_point(c, u, 2) == 0);
    VkBufferImageCopy r = { 0, 0, 0, { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, { 0, 0, 0 }, { W, H, 1 } };
    DF(CmdCopyImageToBuffer)(nvg_cb_vk(nvg_cmd_cb(c)), t->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, b->buffer, 1, &r);
    run(c);
    memcpy(px, b->contents, W * H * 4);
}
/* fills an RGBA8 texture with a pattern: left half red, right half green (for sampling) */
static void upload_pattern(struct nvg_texture *t)
{
    uint32_t px[W * H];
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) px[y * W + x] = x < W / 2 ? 0xff0000ffu : 0xff00ff00u;
    struct nvg_buffer *b = mkbuf(px, sizeof px);
    struct nvg_cmd *c = nvg_cmd_create(D, Q);
    struct nvg_hz_use u[2] = { { t->rid, 0, 1, 0, 1, NVG_STAGE_TRANSFER, NVG_ACCESS_TRANSFER_WRITE, NVG_LAYOUT_TRANSFER_DST },
                               { b->rid, 0, 0, 0, 0, NVG_STAGE_TRANSFER, NVG_ACCESS_TRANSFER_READ, 0 } };
    CHECK(nvg_cmd_point(c, u, 2) == 0);
    VkBufferImageCopy r = { 0, 0, 0, { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, { 0, 0, 0 }, { W, H, 1 } };
    DF(CmdCopyBufferToImage)(nvg_cb_vk(nvg_cmd_cb(c)), b->buffer, t->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &r);
    run(c);
    nvg_buffer_destroy(D, b);
}

#define PX(p, x, y) ((p)[(y) * W + (x)])
static int near(uint32_t got, uint32_t want, int tol)
{
    for (int i = 0; i < 32; i += 8) {
        int a = (int)(got >> i & 0xff), b = (int)(want >> i & 0xff);
        if (abs(a - b) > tol) return 0;
    }
    return 1;
}
#define CHECK_PX(p, x, y, want) do { uint32_t g_ = PX(p, x, y); checks++; if (!near(g_, want, 2)) { failures++; \
    fprintf(stderr, "FAIL %s:%d pixel (%d,%d) = %08x, want %08x\n", __FILE__, __LINE__, x, y, g_, (uint32_t)(want)); } } while (0)

/* RGBA8 in memory: r | g << 8 | b << 16 | a << 24 */
#define RED   0xff0000ffu
#define GREEN 0xff00ff00u
#define BLUE  0xffff0000u
#define BLACK 0xff000000u
#define WHITE 0xffffffffu

struct vtx { float x, y, z, w, r, g, b, a; };
static const float ONE[4] = { 1, 1, 1, 1 };
static const float SCALE1 = 1.0f;

/* Apple's "Hello Triangle" winding: clockwise in Metal's y-up clip space */
static const struct vtx TRI[3] = { { 0.5f, -0.5f, 0.5f, 1, 1, 0, 0, 1 }, { -0.5f, -0.5f, 0.5f, 1, 1, 0, 0, 1 }, { 0.0f, 0.5f, 0.5f, 1, 1, 0, 0, 1 } };
/* a rectangle as two triangles (clockwise), x0..x1, y0..y1 in clip space, at depth z, in color */
static void rect(struct vtx *v, float x0, float y0, float x1, float y1, float z, float r, float g, float b, float a)
{
    struct vtx q[6] = { { x0, y1, z, 1, r, g, b, a }, { x1, y1, z, 1, r, g, b, a }, { x1, y0, z, 1, r, g, b, a },
                        { x0, y1, z, 1, r, g, b, a }, { x1, y0, z, 1, r, g, b, a }, { x0, y0, z, 1, r, g, b, a } };
    memcpy(v, q, sizeof q);
}

static struct nvg_render_pass_desc pass1(struct nvg_texture *t, uint32_t load, const double clear[4])
{
    struct nvg_render_pass_desc p;
    memset(&p, 0, sizeof p);
    p.color[0].texture = t; p.color[0].load = load; p.color[0].store = NVG_STORE_STORE;
    if (clear) memcpy(p.color[0].clear, clear, sizeof p.color[0].clear);
    return p;
}
static const double CLEAR_BLACK[4] = { 0, 0, 0, 1 };

/* buffers every draw binds: vertices at 0, zero instance offsets at 1 (Constant), scale at 2, tint at fragment 0 */
static void bind_common(struct nvg_cmd *c, struct nvg_buffer *vb, struct nvg_buffer *zero)
{
    nvg_render_set_buffer(c, NVG_RENDER_STAGE_VERTEX, 0, vb, 0);
    nvg_render_set_buffer(c, NVG_RENDER_STAGE_VERTEX, 1, zero, 0);
    CHECK(nvg_render_set_bytes(c, NVG_RENDER_STAGE_VERTEX, 2, &SCALE1, sizeof SCALE1) == 0);
    CHECK(nvg_render_set_bytes(c, NVG_RENDER_STAGE_FRAGMENT, 0, ONE, sizeof ONE) == 0);
}

/* 1. a triangle: Metal's orientation (y up), the winding and the cull mode */
static void t_triangle(struct nvg_buffer *zero)
{
    struct nvg_texture *rt = mk_tex(RGBA8, VK_FORMAT_R8G8B8A8_UNORM, 1, NVG_TEX_USAGE_RENDER_TARGET);
    struct build_ctx bc = { SH.color, 0, { 0 } };
    struct nvg_render_pipeline_desc pd = color_desc(RGBA8);
    struct nvg_render_pipeline *p;
    char why[200];
    CHECK(nvg_render_pipeline_create(D, &pd, build, &bc, &p, why, sizeof why) == 0);
    if (!p) { fprintf(stderr, "  %s\n", why); return; }
    CHECK(bc.builds == 1 && nvg_render_pipeline_variant_count(p) == 1);
    CHECK(bc.rs.color_count == 1 && bc.rs.color[0].pixel_format == RGBA8 && bc.rs.samples == 1 && bc.rs.rasterization == 1);
    struct nvg_buffer *vb = mkbuf(TRI, sizeof TRI);
    for (int mode = 0; mode < 4; mode++) {
        /* 0: cull back, winding cw (front): drawn; 1: cull front: culled; 2: winding ccw, cull back: culled; 3: no cull */
        struct nvg_cmd *c = nvg_cmd_create(D, Q);
        struct nvg_render_pass_desc pp = pass1(rt, NVG_LOAD_CLEAR, CLEAR_BLACK);
        CHECK(nvg_render_begin(c, &pp, why, sizeof why) == 0);
        nvg_render_set_pipeline(c, p);
        bind_common(c, vb, zero);
        nvg_render_set_cull(c, mode == 1 ? NVG_CULL_FRONT : mode == 3 ? NVG_CULL_NONE : NVG_CULL_BACK);
        nvg_render_set_winding(c, mode == 2 ? NVG_WINDING_COUNTER_CLOCKWISE : NVG_WINDING_CLOCKWISE);
        CHECK(nvg_render_draw(c, NVG_PRIM_TRIANGLE, 0, 3, 1, 0) == 0);
        nvg_render_end(c);
        run(c);
        uint32_t px[W * H];
        readback(rt, px);
        int drawn = mode == 0 || mode == 3;
        /* apex at clip (0, 0.5): framebuffer row 16; base at clip y -0.5: row 48. Metal's y is up. */
        CHECK_PX(px, 32, 20, drawn ? RED : BLACK);
        CHECK_PX(px, 20, 45, drawn ? RED : BLACK);
        CHECK_PX(px, 44, 45, drawn ? RED : BLACK);
        CHECK_PX(px, 20, 20, BLACK);          /* beside the apex: outside */
        CHECK_PX(px, 32, 52, BLACK);          /* below the base */
        CHECK_PX(px, 32, 10, BLACK);          /* above the apex */
    }
    /* MTLTextureUsageUnknown (0: any use), what CoreAnimation's drawables carry (16th K1): a color attachment like any
     * other (the textures package made the image with every usage its format allows) */
    {
        struct nvg_texture *any = mk_tex(RGBA8, VK_FORMAT_R8G8B8A8_UNORM, 1, NVG_TEX_USAGE_RENDER_TARGET);
        any->desc.usage = 0;
        struct nvg_cmd *c = nvg_cmd_create(D, Q);
        struct nvg_render_pass_desc pp = pass1(any, NVG_LOAD_CLEAR, CLEAR_BLACK);
        CHECK(nvg_render_begin(c, &pp, why, sizeof why) == 0);
        nvg_render_set_pipeline(c, p);
        bind_common(c, vb, zero);
        nvg_render_set_cull(c, NVG_CULL_NONE);
        CHECK(nvg_render_draw(c, NVG_PRIM_TRIANGLE, 0, 3, 1, 0) == 0);
        nvg_render_end(c);
        run(c);
        uint32_t px[W * H];
        readback(any, px);
        CHECK_PX(px, 32, 20, RED);
        CHECK_PX(px, 20, 20, BLACK);
        /* a usage that names other uses and not RenderTarget is still refused */
        any->desc.usage = NVG_TEX_USAGE_READ;
        c = nvg_cmd_create(D, Q);
        pp = pass1(any, NVG_LOAD_CLEAR, CLEAR_BLACK);
        CHECK(nvg_render_begin(c, &pp, why, sizeof why) != 0 && strstr(why, "lacks RenderTarget"));
        nvg_cmd_release(c);
    }
    nvg_buffer_destroy(D, vb);
    nvg_render_pipeline_destroy(D, p);
}

/* MTLBufferLayoutStrideDynamic: the vertex buffer's stride comes with setVertexBuffer:offset:attributeStride:atIndex:
 * (Vulkan's dynamic binding stride); the triangle laid out at 48 bytes per vertex draws as at 32 */
static void t_dynamic_stride(struct nvg_buffer *zero)
{
    struct nvg_texture *rt = mk_tex(RGBA8, VK_FORMAT_R8G8B8A8_UNORM, 1, NVG_TEX_USAGE_RENDER_TARGET);
    struct build_ctx bc = { SH.color, 0, { 0 } };
    struct nvg_render_pipeline_desc pd = color_desc(RGBA8);
    pd.layout[0].stride = 0; pd.dynamic_stride_mask = 1u;
    struct nvg_render_pipeline *p;
    char why[200];
    CHECK(nvg_render_pipeline_create(D, &pd, build, &bc, &p, why, sizeof why) == 0);
    if (!p) { fprintf(stderr, "  %s\n", why); return; }
    uint8_t wide[3 * 48];
    memset(wide, 0x7f, sizeof wide);
    for (int v = 0; v < 3; v++) memcpy(wide + 48 * v, &TRI[v], sizeof TRI[v]);
    struct nvg_buffer *vb = mkbuf(wide, sizeof wide);
    struct nvg_cmd *c = nvg_cmd_create(D, Q);
    struct nvg_render_pass_desc pp = pass1(rt, NVG_LOAD_CLEAR, CLEAR_BLACK);
    CHECK(nvg_render_begin(c, &pp, why, sizeof why) == 0);
    nvg_render_set_pipeline(c, p);
    bind_common(c, vb, zero);
    nvg_render_set_vertex_stride(c, 0, 48);
    nvg_render_set_cull(c, NVG_CULL_NONE);
    CHECK(nvg_render_draw(c, NVG_PRIM_TRIANGLE, 0, 3, 1, 0) == 0);
    nvg_render_end(c);
    run(c);
    uint32_t px[W * H];
    readback(rt, px);
    CHECK_PX(px, 32, 20, RED);
    CHECK_PX(px, 20, 45, RED);
    CHECK_PX(px, 44, 45, RED);
    CHECK_PX(px, 20, 20, BLACK);
    nvg_buffer_destroy(D, vb);
    nvg_render_pipeline_destroy(D, p);
}

/* Metal 3 mesh pipelines (NVG_MESH=1): mesh + fragment, one variant per threadsPerMeshThreadgroup, the mesh stage reading set 0's
 * table; without the mesh layout the pipeline is refused */
struct mesh_ctx { VkShaderModule mesh; unsigned builds; uint32_t local[3]; };
static VkResult build_mesh(void *ctx, const VkGraphicsPipelineCreateInfo *ci, const struct nvg_render_state *rs, const uint32_t local[NVG_MESH_KEY_WORDS],
                           VkPipeline *out, char *why, size_t why_len)
{
    (void)rs;
    struct mesh_ctx *m = ctx;
    VkPipelineShaderStageCreateInfo st[2] = {
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_MESH_BIT_EXT, m->mesh, "main", NULL },
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_FRAGMENT_BIT, SH.color, "main", NULL } };
    VkGraphicsPipelineCreateInfo c = *ci;
    CHECK(c.stageCount == 0 && !c.pVertexInputState && !c.pInputAssemblyState);
    c.stageCount = 2; c.pStages = st;
    m->builds++; memcpy(m->local, local, sizeof m->local);
    VkResult r = DF(CreateGraphicsPipelines)(nvg_device_vk(D), VK_NULL_HANDLE, 1, &c, NULL, out);
    if (r) snprintf(why, why_len, "vkCreateGraphicsPipelines %d", r);
    return r;
}
static void t_mesh(void)
{
    char why[200];
    struct nvg_render_pipeline_desc pd;
    memset(&pd, 0, sizeof pd);
    pd.color[0] = (struct nvg_render_color_desc){ RGBA8, 0xf, 0, 0, 0, 1, 0, 1, 0 };
    pd.samples = 1; pd.rasterization = 1; pd.has_fragment = 1; pd.mesh = 1;
    struct mesh_ctx mc = { VK_NULL_HANDLE, 0, { 0, 0, 0 } };
    struct nvg_render_pipeline *p = NULL;
    if (!nvg_device_caps(D)->mesh_layout) {
        CHECK(nvg_render_mesh_pipeline_create(D, &pd, build_mesh, &mc, &p, why, sizeof why) == -1 && !p && strstr(why, "NVG_MESH=1"));
        printf("test_render: mesh pipelines refused without NVG_MESH=1 (as they should be)\n");
        return;
    }
    VkShaderModuleCreateInfo mi = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, NULL, 0, sizeof render_mesh_spv, render_mesh_spv };
    CHECK(DF(CreateShaderModule)(nvg_device_vk(D), &mi, NULL, &mc.mesh) == VK_SUCCESS);
    struct nvg_render_pipeline_desc bad = pd;
    bad.has_vertex_descriptor = 1;
    CHECK(nvg_render_mesh_pipeline_create(D, &bad, build_mesh, &mc, &p, why, sizeof why) == -1 && strstr(why, "vertex descriptor"));
    CHECK(nvg_render_mesh_pipeline_create(D, &pd, build_mesh, &mc, &p, why, sizeof why) == 0 && p);
    if (!p) { fprintf(stderr, "  %s\n", why); return; }
    CHECK(mc.builds == 0);   /* built at the first draw of each threadgroup size */
    struct nvg_texture *rt = mk_tex(RGBA8, VK_FORMAT_R8G8B8A8_UNORM, 1, NVG_TEX_USAGE_RENDER_TARGET);
    struct nvg_buffer *vb = mkbuf(TRI, sizeof TRI);
    const uint32_t sizes[3] = { 3, 1, 3 };   /* 3 threads, then 1 (a second variant), then 3 again (the first) */
    for (int k = 0; k < 3; k++) {
        struct nvg_cmd *c = nvg_cmd_create(D, Q);
        struct nvg_render_pass_desc pp = pass1(rt, NVG_LOAD_CLEAR, CLEAR_BLACK);
        CHECK(nvg_render_begin(c, &pp, why, sizeof why) == 0);
        nvg_render_set_pipeline(c, p);
        nvg_render_set_buffer(c, NVG_RENDER_STAGE_VERTEX, 0, vb, 0);
        CHECK(nvg_render_set_bytes(c, NVG_RENDER_STAGE_FRAGMENT, 0, ONE, sizeof ONE) == 0);
        nvg_render_set_cull(c, NVG_CULL_NONE);
        const uint32_t g[3] = { 1, 1, 1 }, l[3] = { sizes[k], 1, 1 };
        CHECK(nvg_render_draw_mesh(c, g, l, NULL) == 0);
        nvg_render_end(c);
        run(c);
        uint32_t px[W * H];
        readback(rt, px);
        CHECK_PX(px, 32, 20, RED);   /* the same triangle as t_triangle's */
        CHECK_PX(px, 20, 45, RED);
        CHECK_PX(px, 20, 20, BLACK);
        CHECK_PX(px, 32, 52, BLACK);
        CHECK(mc.local[0] == (k ? 1u : 3u) && mc.builds == (k ? 2u : 1u));
    }
    CHECK(mc.builds == 2 && nvg_render_pipeline_variant_count(p) == 2);
    {   /* a vertex draw with a mesh pipeline, and a threadgroup past the device's, fail the command buffer */
        struct nvg_cmd *c = nvg_cmd_create(D, Q);
        struct nvg_render_pass_desc pp = pass1(rt, NVG_LOAD_CLEAR, CLEAR_BLACK);
        CHECK(nvg_render_begin(c, &pp, why, sizeof why) == 0);
        nvg_render_set_pipeline(c, p);
        CHECK(nvg_render_draw(c, NVG_PRIM_TRIANGLE, 0, 3, 1, 0) != 0);
        nvg_render_end(c);
        nvg_cmd_release(c);
        c = nvg_cmd_create(D, Q);
        CHECK(nvg_render_begin(c, &pp, why, sizeof why) == 0);
        nvg_render_set_pipeline(c, p);
        const uint32_t g[3] = { 1, 1, 1 }, l[3] = { nvg_device_caps(D)->max_mesh_invocations + 1, 1, 1 };
        CHECK(nvg_render_draw_mesh(c, g, l, NULL) != 0);
        nvg_render_end(c);
        nvg_cmd_release(c);
    }
    nvg_buffer_destroy(D, vb);
    nvg_render_pipeline_destroy(D, p);
    DF(DestroyShaderModule)(nvg_device_vk(D), mc.mesh, NULL);
    printf("test_render: mesh pipelines (NVG_MESH=1) drawn\n");
}

/* M11: a mesh pipeline with an object function: task + mesh + fragment, built with the object layout and per object threadgroup
 * size; the object stage reads set 3's table (NVG_RENDER_STAGE_OBJECT); a plain mesh pipeline after it in the same encoder binds
 * its sets again with the graphics layout */
struct obj_ctx { VkShaderModule task, mesh; unsigned builds; uint32_t local[NVG_MESH_KEY_WORDS]; };
static VkResult build_obj(void *ctx, const VkGraphicsPipelineCreateInfo *ci, const struct nvg_render_state *rs, const uint32_t local[NVG_MESH_KEY_WORDS],
                          VkPipeline *out, char *why, size_t why_len)
{
    (void)rs;
    struct obj_ctx *m = ctx;
    VkPipelineShaderStageCreateInfo st[3] = {
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_TASK_BIT_EXT, m->task, "main", NULL },
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_MESH_BIT_EXT, m->mesh, "main", NULL },
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_FRAGMENT_BIT, SH.color, "main", NULL } };
    VkGraphicsPipelineCreateInfo c = *ci;
    c.stageCount = 3; c.pStages = st;
    m->builds++; memcpy(m->local, local, sizeof m->local);
    VkResult r = DF(CreateGraphicsPipelines)(nvg_device_vk(D), VK_NULL_HANDLE, 1, &c, NULL, out);
    if (r) snprintf(why, why_len, "vkCreateGraphicsPipelines %d", r);
    return r;
}
static void t_mesh_object(void)
{
    if (!nvg_device_caps(D)->mesh_layout) return;
    char why[200];
    struct nvg_render_pipeline_desc pd;
    memset(&pd, 0, sizeof pd);
    pd.color[0] = (struct nvg_render_color_desc){ RGBA8, 0xf, 0, 0, 0, 1, 0, 1, 0 };
    pd.samples = 1; pd.rasterization = 1; pd.has_fragment = 1; pd.mesh = 1; pd.object = 1;
    struct obj_ctx oc;
    memset(&oc, 0, sizeof oc);
    VkShaderModuleCreateInfo ti = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, NULL, 0, sizeof render_task_spv, render_task_spv };
    VkShaderModuleCreateInfo mi = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, NULL, 0, sizeof render_mesh_spv, render_mesh_spv };
    CHECK(DF(CreateShaderModule)(nvg_device_vk(D), &ti, NULL, &oc.task) == VK_SUCCESS);
    CHECK(DF(CreateShaderModule)(nvg_device_vk(D), &mi, NULL, &oc.mesh) == VK_SUCCESS);
    struct mesh_ctx mc = { oc.mesh, 0, { 0, 0, 0 } };
    struct nvg_render_pipeline *p = NULL, *plain = NULL;
    CHECK(nvg_render_mesh_pipeline_create(D, &pd, build_obj, &oc, &p, why, sizeof why) == 0 && p);
    struct nvg_render_pipeline_desc pdm = pd;
    pdm.object = 0;
    CHECK(nvg_render_mesh_pipeline_create(D, &pdm, build_mesh, &mc, &plain, why, sizeof why) == 0 && plain);
    if (!p || !plain) { fprintf(stderr, "  %s\n", why); return; }
    struct nvg_texture *rt = mk_tex(RGBA8, VK_FORMAT_R8G8B8A8_UNORM, 1, NVG_TEX_USAGE_RENDER_TARGET);
    struct nvg_buffer *vb = mkbuf(TRI, sizeof TRI);
    const uint32_t one = 1, zero = 0;
    struct nvg_buffer *n1 = mkbuf(&one, 4), *n0 = mkbuf(&zero, 4);
    for (int k = 0; k < 3; k++) {   /* 1 mesh group: the triangle; 0: nothing; 0 and then the plain pipeline: the triangle */
        struct nvg_cmd *c = nvg_cmd_create(D, Q);
        struct nvg_render_pass_desc pp = pass1(rt, NVG_LOAD_CLEAR, CLEAR_BLACK);
        CHECK(nvg_render_begin(c, &pp, why, sizeof why) == 0);
        nvg_render_set_pipeline(c, p);
        nvg_render_set_buffer(c, NVG_RENDER_STAGE_VERTEX, 0, vb, 0);
        nvg_render_set_buffer(c, NVG_RENDER_STAGE_OBJECT, 0, k ? n0 : n1, 0);
        CHECK(nvg_render_set_bytes(c, NVG_RENDER_STAGE_FRAGMENT, 0, ONE, sizeof ONE) == 0);
        nvg_render_set_cull(c, NVG_CULL_NONE);
        const uint32_t g[3] = { 1, 1, 1 }, l[3] = { 3, 1, 1 }, ol[3] = { 2, 1, 1 };
        CHECK(nvg_render_draw_mesh(c, g, l, ol) == 0);
        if (k == 2) {
            nvg_render_set_pipeline(c, plain);
            CHECK(nvg_render_draw_mesh(c, g, l, ol) == 0);   /* the object size is ignored without an object function */
        }
        nvg_render_end(c);
        run(c);
        uint32_t px[W * H];
        readback(rt, px);
        CHECK_PX(px, 32, 20, k == 1 ? BLACK : RED);
        CHECK_PX(px, 20, 45, k == 1 ? BLACK : RED);
        CHECK_PX(px, 20, 20, BLACK);
    }
    CHECK(oc.builds == 1 && oc.local[0] == 3 && oc.local[3] == 2 && oc.local[4] == 1 && oc.local[6] == 0);
    CHECK(mc.builds == 1 && mc.local[0] == 3);
    {   /* setObjectThreadgroupMemoryLength: a new variant with the length (rounded to 16) at its index; the plain pipeline ignores it */
        struct nvg_cmd *c = nvg_cmd_create(D, Q);
        struct nvg_render_pass_desc pp = pass1(rt, NVG_LOAD_CLEAR, CLEAR_BLACK);
        CHECK(nvg_render_begin(c, &pp, why, sizeof why) == 0);
        nvg_render_set_pipeline(c, p);
        nvg_render_set_buffer(c, NVG_RENDER_STAGE_VERTEX, 0, vb, 0);
        nvg_render_set_buffer(c, NVG_RENDER_STAGE_OBJECT, 0, n1, 0);
        CHECK(nvg_render_set_bytes(c, NVG_RENDER_STAGE_FRAGMENT, 0, ONE, sizeof ONE) == 0);
        CHECK(nvg_render_set_object_threadgroup_bytes(c, 2, 20) == 0);
        const uint32_t g[3] = { 1, 1, 1 }, l[3] = { 3, 1, 1 }, ol[3] = { 2, 1, 1 };
        CHECK(nvg_render_draw_mesh(c, g, l, ol) == 0);
        nvg_render_set_pipeline(c, plain);
        CHECK(nvg_render_draw_mesh(c, g, l, ol) == 0);
        nvg_render_end(c);
        run(c);
        CHECK(oc.builds == 2 && oc.local[6 + 2] == 32 && oc.local[6] == 0);
        CHECK(mc.builds == 1);
    }
    {   /* an index past the slots, or more than the device's task shared memory, fails the command buffer */
        struct nvg_cmd *c = nvg_cmd_create(D, Q);
        struct nvg_render_pass_desc pp = pass1(rt, NVG_LOAD_CLEAR, CLEAR_BLACK);
        CHECK(nvg_render_begin(c, &pp, why, sizeof why) == 0);
        CHECK(nvg_render_set_object_threadgroup_bytes(c, NVG_TG_SLOTS, 16) != 0);
        nvg_render_end(c);
        nvg_cmd_release(c);
        c = nvg_cmd_create(D, Q);
        CHECK(nvg_render_begin(c, &pp, why, sizeof why) == 0);
        CHECK(nvg_render_set_object_threadgroup_bytes(c, 0, nvg_device_caps(D)->max_task_shared + 16) != 0);
        nvg_render_end(c);
        nvg_cmd_release(c);
    }
    {   /* an object draw without its threadgroup size fails the command buffer */
        struct nvg_cmd *c = nvg_cmd_create(D, Q);
        struct nvg_render_pass_desc pp = pass1(rt, NVG_LOAD_CLEAR, CLEAR_BLACK);
        CHECK(nvg_render_begin(c, &pp, why, sizeof why) == 0);
        nvg_render_set_pipeline(c, p);
        const uint32_t g[3] = { 1, 1, 1 }, l[3] = { 3, 1, 1 };
        CHECK(nvg_render_draw_mesh(c, g, l, NULL) != 0);
        nvg_render_end(c);
        nvg_cmd_release(c);
    }
    nvg_buffer_destroy(D, vb); nvg_buffer_destroy(D, n1); nvg_buffer_destroy(D, n0);
    nvg_render_pipeline_destroy(D, p); nvg_render_pipeline_destroy(D, plain);
    DF(DestroyShaderModule)(nvg_device_vk(D), oc.task, NULL);
    DF(DestroyShaderModule)(nvg_device_vk(D), oc.mesh, NULL);
    printf("test_render: mesh pipelines with an object function drawn\n");
}

/* 2. depth (Less, write) and 3. blending (source over) */
static void t_depth_blend(struct nvg_buffer *zero)
{
    char why[200];
    struct nvg_texture *rt = mk_tex(RGBA8, VK_FORMAT_R8G8B8A8_UNORM, 1, NVG_TEX_USAGE_RENDER_TARGET);
    struct nvg_texture *dt = mk_tex(D32F, VK_FORMAT_D32_SFLOAT, 1, NVG_TEX_USAGE_RENDER_TARGET);
    struct build_ctx bc = { SH.color, 0, { 0 } };
    struct nvg_render_pipeline_desc pd = color_desc(RGBA8);
    pd.depth_format = D32F;
    struct nvg_render_pipeline *p;
    CHECK(nvg_render_pipeline_create(D, &pd, build, &bc, &p, why, sizeof why) == 0);
    CHECK(bc.rs.depth_write == 1);
    struct vtx v[18];
    rect(v, -1, -1, 0.5f, 0.5f, 0.8f, 1, 0, 0, 1);     /* far red */
    rect(v + 6, -0.5f, -0.5f, 1, 1, 0.2f, 0, 1, 0, 1); /* near green, drawn later */
    rect(v + 12, -1, -1, 1, 1, 0.5f, 0, 0, 1, 1);      /* blue between them, drawn last */
    struct nvg_buffer *vb = mkbuf(v, sizeof v);
    struct nvg_cmd *c = nvg_cmd_create(D, Q);
    struct nvg_render_pass_desc pp = pass1(rt, NVG_LOAD_CLEAR, CLEAR_BLACK);
    pp.depth.texture = dt; pp.depth.load = NVG_LOAD_CLEAR; pp.depth.store = NVG_STORE_DONT_CARE; pp.depth.clear[0] = 1.0;
    CHECK(nvg_render_begin(c, &pp, why, sizeof why) == 0);
    nvg_render_set_pipeline(c, p);
    bind_common(c, vb, zero);
    struct nvg_depth_stencil_desc ds;
    nvg_depth_stencil_default(&ds);
    ds.depth_compare = 1; ds.depth_write = 1;   /* Less */
    nvg_render_set_depth_stencil(c, &ds);
    CHECK(nvg_render_draw(c, NVG_PRIM_TRIANGLE, 0, 18, 1, 0) == 0);
    nvg_render_end(c);
    run(c);
    uint32_t px[W * H];
    readback(rt, px);
    /* clip x -1..0.5, y -1..0.5 (red, z .8) = columns 0..48, rows 16..64; green z .2 = columns 16..64, rows 0..48 */
    CHECK_PX(px, 5, 60, BLUE);     /* red only, then blue (z .5 < .8) wins */
    CHECK_PX(px, 30, 30, GREEN);   /* red and green: green nearest; blue loses */
    CHECK_PX(px, 60, 5, GREEN);
    CHECK_PX(px, 5, 5, BLUE);      /* only blue */
    nvg_buffer_destroy(D, vb);
    nvg_render_pipeline_destroy(D, p);

    /* blending: SourceAlpha, OneMinusSourceAlpha, Add over a blue clear */
    pd = color_desc(RGBA8);
    pd.color[0] = (struct nvg_render_color_desc){ RGBA8, 0xf, 1, 0, 0, 4, 5, 4, 5 };
    bc.builds = 0;
    CHECK(nvg_render_pipeline_create(D, &pd, build, &bc, &p, why, sizeof why) == 0);
    CHECK(bc.rs.color[0].blending == 1 && bc.rs.color[0].src_rgb == 4);
    struct vtx q[6];
    rect(q, -1, -1, 0, 1, 0.5f, 1, 0, 0, 0.5f);   /* left half, red at alpha .5 */
    vb = mkbuf(q, sizeof q);
    static const double CLEAR_BLUE[4] = { 0, 0, 1, 1 };
    c = nvg_cmd_create(D, Q);
    pp = pass1(rt, NVG_LOAD_CLEAR, CLEAR_BLUE);
    CHECK(nvg_render_begin(c, &pp, why, sizeof why) == 0);
    nvg_render_set_pipeline(c, p);
    bind_common(c, vb, zero);
    CHECK(nvg_render_draw(c, NVG_PRIM_TRIANGLE, 0, 6, 1, 0) == 0);
    nvg_render_end(c);
    run(c);
    readback(rt, px);
    CHECK_PX(px, 10, 30, 0xbf80007fu);   /* rgb = .5 red + .5 blue; a = .5*.5 + .5*1 = .75 */
    CHECK_PX(px, 50, 30, BLUE);
    nvg_buffer_destroy(D, vb);
    nvg_render_pipeline_destroy(D, p);
}

/* 4. indexed, instanced: per-instance offsets, base vertex, base instance, uint16 and uint32 indices, a strip */
static void t_indexed(void)
{
    char why[200];
    struct nvg_texture *rt = mk_tex(RGBA8, VK_FORMAT_R8G8B8A8_UNORM, 1, NVG_TEX_USAGE_RENDER_TARGET);
    struct build_ctx bc = { SH.color, 0, { 0 } };
    struct nvg_render_pipeline_desc pd = color_desc(RGBA8);
    vertex_desc(&pd, NVG_STEP_PER_INSTANCE);
    struct nvg_render_pipeline *p;
    CHECK(nvg_render_pipeline_create(D, &pd, build, &bc, &p, why, sizeof why) == 0);
    /* 8 dummy vertices, then a small white quad at the top-left of clip space (base vertex 8) */
    struct vtx v[12];
    memset(v, 0, sizeof v);
    v[8] = (struct vtx){ -1, 1, 0.5f, 1, 1, 1, 1, 1 };       v[9] = (struct vtx){ -0.75f, 1, 0.5f, 1, 1, 1, 1, 1 };
    v[10] = (struct vtx){ -1, 0.75f, 0.5f, 1, 1, 1, 1, 1 };  v[11] = (struct vtx){ -0.75f, 0.75f, 0.5f, 1, 1, 1, 1, 1 };
    struct nvg_buffer *vb = mkbuf(v, sizeof v);
    /* instance offsets: one bogus, then four that move the quad right/down by half the target */
    const float off[10] = { 9, 9, 0, 0, 1, 0, 0, -1, 1, -1 };
    struct nvg_buffer *ob = mkbuf(off, sizeof off);
    const uint16_t idx16[6] = { 0, 1, 2, 2, 1, 3 };
    const uint32_t idx32[8] = { 7, 7, 0, 1, 2, 3, 0xffffffffu, 0 };   /* a strip after two skipped words (offset 8) */
    struct nvg_buffer *ib16 = mkbuf(idx16, sizeof idx16), *ib32 = mkbuf(idx32, sizeof idx32);
    struct nvg_cmd *c = nvg_cmd_create(D, Q);
    struct nvg_render_pass_desc pp = pass1(rt, NVG_LOAD_CLEAR, CLEAR_BLACK);
    CHECK(nvg_render_begin(c, &pp, why, sizeof why) == 0);
    nvg_render_set_pipeline(c, p);
    nvg_render_set_buffer(c, NVG_RENDER_STAGE_VERTEX, 0, vb, 0);
    nvg_render_set_buffer(c, NVG_RENDER_STAGE_VERTEX, 1, ob, 0);
    CHECK(nvg_render_set_bytes(c, NVG_RENDER_STAGE_VERTEX, 2, &SCALE1, sizeof SCALE1) == 0);
    CHECK(nvg_render_set_bytes(c, NVG_RENDER_STAGE_FRAGMENT, 0, ONE, sizeof ONE) == 0);
    /* instances 1 and 2 (base instance 1): offsets (0,0) and (1,0) */
    CHECK(nvg_render_draw_indexed(c, NVG_PRIM_TRIANGLE, 6, NVG_INDEX_UINT16, ib16, 0, 2, 8, 1) == 0);
    /* instances 3 and 4 as a strip of uint32 indices at offset 8 */
    CHECK(nvg_render_draw_indexed(c, NVG_PRIM_TRIANGLE_STRIP, 4, NVG_INDEX_UINT32, ib32, 8, 2, 8, 3) == 0);
    /* K1-31 SecurityAgent draw shape: uint16 triangle strip, 4 indices,
     * 512-byte offset in a 1032-byte shared index buffer, one instance.
     * Shift the vertex bindings so baseVertex/baseInstance are both zero. */
    uint16_t k1_indices[516] = {0};
    k1_indices[256] = 0; k1_indices[257] = 1;
    k1_indices[258] = 2; k1_indices[259] = 3;
    struct nvg_buffer *ib_k1 = mkbuf(k1_indices, sizeof k1_indices);
    nvg_render_set_buffer(c, NVG_RENDER_STAGE_VERTEX, 0, vb, 8 * sizeof(struct vtx));
    nvg_render_set_buffer(c, NVG_RENDER_STAGE_VERTEX, 1, ob, 2 * sizeof(float));
    CHECK(nvg_render_draw_indexed(c, NVG_PRIM_TRIANGLE_STRIP, 4, NVG_INDEX_UINT16, ib_k1, 512, 1, 0, 0) == 0);
    nvg_render_end(c);
    struct nvg_render_stats st = nvg_render_stats(c);
    CHECK(st.draws == 3 && st.segments == 1);
    /* the entries nothing is bound to hold the zero buffer's address, never 0 (Xid 109, No Man's Sky 15-dic) */
    CHECK(st.unbound > 0);
    {
        const uint64_t z = nvg_dev_zero_address(D);
        CHECK(z != 0 && z == nvg_dev_zero_address(D));
    }
    run(c);
    uint32_t px[W * H];
    readback(rt, px);
    /* the quad covers columns 0..8, rows 0..8; instance offsets move it by 32 columns / 32 rows */
    CHECK_PX(px, 4, 4, WHITE);
    CHECK_PX(px, 36, 4, WHITE);
    CHECK_PX(px, 4, 36, WHITE);
    CHECK_PX(px, 36, 36, WHITE);
    CHECK_PX(px, 20, 20, BLACK);
    CHECK_PX(px, 60, 60, BLACK);
    struct nvg_cmd *e = nvg_cmd_create(D, Q);
    CHECK(nvg_render_begin(e, &pp, why, sizeof why) == 0);
    nvg_render_set_pipeline(e, p);
    CHECK(nvg_render_draw_indexed(e, NVG_PRIM_TRIANGLE, 6, NVG_INDEX_UINT32, ib32, 2, 1, 0, 0) == -1);
    CHECK(nvg_cmd_error(e) != 0 && strstr(nvg_cmd_error_text(e), "multiple of 4"));
    nvg_render_end(e);
    nvg_cmd_release(e);
    e = nvg_cmd_create(D, Q);
    CHECK(nvg_render_begin(e, &pp, why, sizeof why) == 0);
    nvg_render_set_pipeline(e, p);
    CHECK(nvg_render_draw_indexed(e, NVG_PRIM_TRIANGLE, 60, NVG_INDEX_UINT16, ib16, 0, 1, 0, 0) == -1);
    CHECK(strstr(nvg_cmd_error_text(e), "past the index buffer") != NULL);
    nvg_render_end(e);
    nvg_cmd_release(e);
    /* Wraparound used to make a nonempty direct draw at UINT64_MAX-1 look in range. */
    e = nvg_cmd_create(D, Q);
    CHECK(nvg_render_begin(e, &pp, why, sizeof why) == 0);
    nvg_render_set_pipeline(e, p);
    CHECK(nvg_render_draw_indexed(e, NVG_PRIM_TRIANGLE, 2, NVG_INDEX_UINT16, ib16, UINT64_MAX - 1, 1, 0, 0) == -1);
    CHECK(strstr(nvg_cmd_error_text(e), "past the index buffer") != NULL);
    nvg_render_end(e); nvg_cmd_release(e);
    /* Reject the indirect index binding before recording any Vulkan command. */
    e = nvg_cmd_create(D, Q);
    CHECK(nvg_render_begin(e, &pp, why, sizeof why) == 0);
    nvg_render_set_pipeline(e, p);
    CHECK(nvg_render_draw_indexed_indirect(e, NVG_PRIM_TRIANGLE, NVG_INDEX_UINT32, ib32, 2, ib32, 0) == -1);
    CHECK(strstr(nvg_cmd_error_text(e), "multiple of 4") != NULL);
    nvg_render_end(e); nvg_cmd_release(e);
    e = nvg_cmd_create(D, Q);
    CHECK(nvg_render_begin(e, &pp, why, sizeof why) == 0);
    nvg_render_set_pipeline(e, p);
    CHECK(nvg_render_draw_indexed_indirect(e, NVG_PRIM_TRIANGLE, NVG_INDEX_UINT16, ib16, UINT64_MAX - 1, ib16, 0) == -1);
    CHECK(strstr(nvg_cmd_error_text(e), "past the index buffer") != NULL);
    nvg_render_end(e); nvg_cmd_release(e);
    e = nvg_cmd_create(D, Q);   /* the vertex descriptor's buffer not set */
    CHECK(nvg_render_begin(e, &pp, why, sizeof why) == 0);
    nvg_render_set_pipeline(e, p);
    CHECK(nvg_render_draw(e, NVG_PRIM_TRIANGLE, 0, 3, 1, 0) == -1);
    CHECK(strstr(nvg_cmd_error_text(e), "not set") != NULL);
    nvg_render_end(e);
    nvg_cmd_release(e);
    nvg_buffer_destroy(D, vb); nvg_buffer_destroy(D, ob); nvg_buffer_destroy(D, ib16); nvg_buffer_destroy(D, ib32);
    nvg_buffer_destroy(D, ib_k1);
    nvg_render_pipeline_destroy(D, p);
}

/* 4b. C-149: a per-instance buffer with step rate 2 advances once every two instances (Metal: instance / stepRate) */
static void t_step_rate(void)
{
    char why[200];
    if (!nvg_device_caps(D)->vertex_divisor) { printf("test_render: no vertex attribute divisor here, step rate skipped\n"); return; }
    struct nvg_texture *rt = mk_tex(RGBA8, VK_FORMAT_R8G8B8A8_UNORM, 1, NVG_TEX_USAGE_RENDER_TARGET);
    struct build_ctx bc = { SH.color, 0, { 0 } };
    struct nvg_render_pipeline_desc pd = color_desc(RGBA8);
    vertex_desc(&pd, NVG_STEP_PER_INSTANCE);
    pd.layout[1].step_rate = 2;
    struct nvg_render_pipeline *p;
    CHECK(nvg_render_pipeline_create(D, &pd, build, &bc, &p, why, sizeof why) == 0);
    struct vtx v[6] = { { -1, 1, 0.5f, 1, 1, 1, 1, 1 }, { -0.75f, 1, 0.5f, 1, 1, 1, 1, 1 }, { -1, 0.75f, 0.5f, 1, 1, 1, 1, 1 },
                        { -1, 0.75f, 0.5f, 1, 1, 1, 1, 1 }, { -0.75f, 1, 0.5f, 1, 1, 1, 1, 1 }, { -0.75f, 0.75f, 0.5f, 1, 1, 1, 1, 1 } };
    struct nvg_buffer *vb = mkbuf(v, sizeof v);
    /* four offsets: with step rate 2 the four instances take only the first two (top-left and top-right) */
    const float off[8] = { 0, 0, 1, 0, 0, -1, 1, -1 };
    struct nvg_buffer *ob = mkbuf(off, sizeof off);
    struct nvg_cmd *c = nvg_cmd_create(D, Q);
    struct nvg_render_pass_desc pp = pass1(rt, NVG_LOAD_CLEAR, CLEAR_BLACK);
    CHECK(nvg_render_begin(c, &pp, why, sizeof why) == 0);
    nvg_render_set_pipeline(c, p);
    nvg_render_set_buffer(c, NVG_RENDER_STAGE_VERTEX, 0, vb, 0);
    nvg_render_set_buffer(c, NVG_RENDER_STAGE_VERTEX, 1, ob, 0);
    CHECK(nvg_render_set_bytes(c, NVG_RENDER_STAGE_VERTEX, 2, &SCALE1, sizeof SCALE1) == 0);
    CHECK(nvg_render_set_bytes(c, NVG_RENDER_STAGE_FRAGMENT, 0, ONE, sizeof ONE) == 0);
    CHECK(nvg_render_draw(c, NVG_PRIM_TRIANGLE, 0, 6, 4, 0) == 0);
    nvg_render_end(c);
    run(c);
    uint32_t px[W * H];
    readback(rt, px);
    CHECK_PX(px, 4, 4, WHITE);
    CHECK_PX(px, 36, 4, WHITE);
    CHECK_PX(px, 4, 36, BLACK);    /* offsets 2 and 3 never used */
    CHECK_PX(px, 36, 36, BLACK);
    nvg_buffer_destroy(D, vb); nvg_buffer_destroy(D, ob);
    nvg_render_pipeline_destroy(D, p);
}

/* 4c. C-126 / C-158: a fragment function with no colour output that only writes a buffer, in a pass without
 * attachments (renderTargetWidth/Height): a valid pipeline, and every covered pixel writes its word */
static void t_no_color(struct nvg_buffer *zero)
{
    char why[200];
    VkShaderModule fs = VK_NULL_HANDLE;
    VkShaderModuleCreateInfo mi = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, NULL, 0, sizeof render_store_spv, render_store_spv };
    CHECK(DF(CreateShaderModule)(nvg_device_vk(D), &mi, NULL, &fs) == VK_SUCCESS);
    struct build_ctx bc = { fs, 0, { 0 } };
    struct nvg_render_pipeline_desc pd = color_desc(RGBA8);
    memset(&pd.color[0], 0, sizeof pd.color[0]);   /* no colour attachment at all */
    struct nvg_render_pipeline *p = NULL;
    int r = nvg_render_pipeline_create(D, &pd, build, &bc, &p, why, sizeof why);
    if (r) fprintf(stderr, "  no-colour pipeline: %s\n", why);
    CHECK(r == 0 && p);
    const struct vtx q[6] = { { -1, 1, 0.5f, 1, 1, 1, 1, 1 }, { 1, 1, 0.5f, 1, 1, 1, 1, 1 }, { -1, -1, 0.5f, 1, 1, 1, 1, 1 },
                              { -1, -1, 0.5f, 1, 1, 1, 1, 1 }, { 1, 1, 0.5f, 1, 1, 1, 1, 1 }, { 1, -1, 0.5f, 1, 1, 1, 1, 1 } };
    struct nvg_buffer *vb = mkbuf(q, sizeof q), *ob = mkbuf(NULL, 64 * 64 * 4);
    memset(ob->contents, 0, 64 * 64 * 4);
    if (p) {
        struct nvg_cmd *c = nvg_cmd_create(D, Q);
        struct nvg_render_pass_desc pp;
        memset(&pp, 0, sizeof pp);
        pp.width = 64; pp.height = 64;
        r = nvg_render_begin(c, &pp, why, sizeof why);
        if (r) fprintf(stderr, "  pass without attachments: %s\n", why);
        CHECK(r == 0);
        nvg_render_set_pipeline(c, p);
        nvg_render_set_buffer(c, NVG_RENDER_STAGE_VERTEX, 0, vb, 0);
        nvg_render_set_buffer(c, NVG_RENDER_STAGE_VERTEX, 1, zero, 0);
        CHECK(nvg_render_set_bytes(c, NVG_RENDER_STAGE_VERTEX, 2, &SCALE1, sizeof SCALE1) == 0);
        nvg_render_set_buffer(c, NVG_RENDER_STAGE_FRAGMENT, 0, ob, 0);
        CHECK(nvg_render_draw(c, NVG_PRIM_TRIANGLE, 0, 6, 1, 0) == 0);
        nvg_render_end(c);
        run(c);
        const uint32_t *o = ob->contents;
        int all = 1;
        for (uint32_t y = 0; y < 64; y++)
            for (uint32_t x = 0; x < 64; x++) all &= o[y * 64 + x] == (0xC0FFEE00u | x);
        if (!all) fprintf(stderr, "  no-colour pass: word (0,0) %08x, (63,63) %08x\n", o[0], o[64 * 64 - 1]);
        CHECK(all);
    }
    nvg_buffer_destroy(D, vb); nvg_buffer_destroy(D, ob);
    if (p) nvg_render_pipeline_destroy(D, p);
    DF(DestroyShaderModule)(nvg_device_vk(D), fs, NULL);
}

/* 5. MSAA: 4 samples resolved into a one-sample texture */
static void t_msaa(struct nvg_buffer *zero)
{
    char why[200];
    VkSampleCountFlags have = nvg_device_caps(D)->props.limits.framebufferColorSampleCounts;
    if (!(have & 4)) { printf("test_render: no 4x MSAA here, skipped\n"); return; }
    struct nvg_texture *ms = mk_tex(RGBA8, VK_FORMAT_R8G8B8A8_UNORM, 4, NVG_TEX_USAGE_RENDER_TARGET);
    struct nvg_texture *rt = mk_tex(RGBA8, VK_FORMAT_R8G8B8A8_UNORM, 1, NVG_TEX_USAGE_RENDER_TARGET);
    struct build_ctx bc = { SH.color, 0, { 0 } };
    struct nvg_render_pipeline_desc pd = color_desc(RGBA8);
    pd.samples = 4;
    struct nvg_render_pipeline *p;
    CHECK(nvg_render_pipeline_create(D, &pd, build, &bc, &p, why, sizeof why) == 0);
    CHECK(bc.rs.samples == 4);
    struct vtx tri[3] = { { -1, -1, 0.5f, 1, 1, 1, 1, 1 }, { -1, 1, 0.5f, 1, 1, 1, 1, 1 }, { 1, 1, 0.5f, 1, 1, 1, 1, 1 } };   /* upper-left half */
    struct nvg_buffer *vb = mkbuf(tri, sizeof tri);
    struct nvg_cmd *c = nvg_cmd_create(D, Q);
    struct nvg_render_pass_desc pp = pass1(ms, NVG_LOAD_CLEAR, CLEAR_BLACK);
    pp.color[0].store = NVG_STORE_RESOLVE; pp.color[0].resolve = rt;
    CHECK(nvg_render_begin(c, &pp, why, sizeof why) == 0);
    nvg_render_set_pipeline(c, p);
    bind_common(c, vb, zero);
    CHECK(nvg_render_draw(c, NVG_PRIM_TRIANGLE, 0, 3, 1, 0) == 0);
    nvg_render_end(c);
    run(c);
    uint32_t px[W * H];
    readback(rt, px);
    CHECK_PX(px, 5, 5, WHITE);     /* above the anti-diagonal (x + y = 64 in pixels): inside */
    CHECK_PX(px, 60, 60, BLACK);
    int partial = 0;
    for (int i = 0; i < W; i++) { uint32_t g = PX(px, i, W - 1 - i) & 0xff; partial += g > 10 && g < 245; }
    CHECK(partial > W / 2);   /* the diagonal's pixels are averaged samples */
    /* refused: resolve without a resolve texture, resolve of one sample */
    struct nvg_cmd *e = nvg_cmd_create(D, Q);
    pp.color[0].resolve = NULL;
    CHECK(nvg_render_begin(e, &pp, why, sizeof why) == -1 && strstr(why, "no resolve texture"));
    pp = pass1(rt, NVG_LOAD_CLEAR, CLEAR_BLACK);
    pp.color[0].store = NVG_STORE_RESOLVE; pp.color[0].resolve = rt;
    CHECK(nvg_render_begin(e, &pp, why, sizeof why) == -1 && strstr(why, "one sample"));
    nvg_cmd_release(e);
    nvg_buffer_destroy(D, vb);
    nvg_render_pipeline_destroy(D, p);
}

/* 6. stencil: a quad marks stencil 1 (color writes off), then a full-target draw passes only where stencil == 1 */
static void t_stencil(struct nvg_buffer *zero)
{
    char why[200];
    struct nvg_texture *rt = mk_tex(RGBA8, VK_FORMAT_R8G8B8A8_UNORM, 1, NVG_TEX_USAGE_RENDER_TARGET);
    struct nvg_texture *ds = mk_tex(D32FS8, VK_FORMAT_D32_SFLOAT_S8_UINT, 1, NVG_TEX_USAGE_RENDER_TARGET);
    struct build_ctx bc = { SH.color, 0, { 0 } };
    struct nvg_render_pipeline_desc pd = color_desc(RGBA8);
    pd.depth_format = D32FS8; pd.stencil_format = D32FS8;
    struct nvg_render_pipeline *p, *pm;
    CHECK(nvg_render_pipeline_create(D, &pd, build, &bc, &p, why, sizeof why) == 0);
    pd.color[0].write_mask = 0;
    CHECK(nvg_render_pipeline_create(D, &pd, build, &bc, &pm, why, sizeof why) == 0);
    CHECK(bc.rs.color[0].write_mask == 0 && bc.rs.stencil_write == 1);
    struct vtx v[12];
    rect(v, -0.5f, -0.5f, 0.5f, 0.5f, 0.5f, 1, 0, 0, 1);
    rect(v + 6, -1, -1, 1, 1, 0.5f, 0, 1, 0, 1);
    struct nvg_buffer *vb = mkbuf(v, sizeof v);
    struct nvg_cmd *c = nvg_cmd_create(D, Q);
    struct nvg_render_pass_desc pp = pass1(rt, NVG_LOAD_CLEAR, CLEAR_BLACK);
    pp.depth.texture = ds; pp.depth.load = NVG_LOAD_CLEAR; pp.depth.store = NVG_STORE_DONT_CARE; pp.depth.clear[0] = 1;
    pp.stencil.texture = ds; pp.stencil.load = NVG_LOAD_CLEAR; pp.stencil.store = NVG_STORE_DONT_CARE; pp.stencil.clear_stencil = 0;
    CHECK(nvg_render_begin(c, &pp, why, sizeof why) == 0);
    bind_common(c, vb, zero);
    struct nvg_depth_stencil_desc d1, d2;
    nvg_depth_stencil_default(&d1);
    d1.front_enabled = d1.back_enabled = 1;
    d1.front = d1.back = (struct nvg_stencil_desc){ 7, 0, 0, 2, 0xff, 0xff };   /* Always, pass: Replace */
    d2 = d1;
    d2.front = d2.back = (struct nvg_stencil_desc){ 2, 0, 0, 0, 0xff, 0 };      /* Equal, keep */
    nvg_render_set_pipeline(c, pm);
    nvg_render_set_depth_stencil(c, &d1);
    nvg_render_set_stencil_ref(c, 1, 1);
    CHECK(nvg_render_draw(c, NVG_PRIM_TRIANGLE, 0, 6, 1, 0) == 0);
    nvg_render_set_pipeline(c, p);
    nvg_render_set_depth_stencil(c, &d2);
    CHECK(nvg_render_draw(c, NVG_PRIM_TRIANGLE, 6, 6, 1, 0) == 0);
    nvg_render_end(c);
    run(c);
    uint32_t px[W * H];
    readback(rt, px);
    CHECK_PX(px, 32, 32, GREEN);
    CHECK_PX(px, 5, 5, BLACK);
    CHECK_PX(px, 60, 32, BLACK);
    nvg_buffer_destroy(D, vb);
    nvg_render_pipeline_destroy(D, p);
    nvg_render_pipeline_destroy(D, pm);
}

/* 7. memoryBarrier: the pass ends and begins again with its contents loaded; clear and store apply once */
static void t_segments(struct nvg_buffer *zero)
{
    char why[200];
    struct nvg_texture *rt = mk_tex(RGBA8, VK_FORMAT_R8G8B8A8_UNORM, 1, NVG_TEX_USAGE_RENDER_TARGET);
    struct build_ctx bc = { SH.color, 0, { 0 } };
    struct nvg_render_pipeline_desc pd = color_desc(RGBA8);
    struct nvg_render_pipeline *p;
    CHECK(nvg_render_pipeline_create(D, &pd, build, &bc, &p, why, sizeof why) == 0);
    struct vtx v[12];
    rect(v, -1, -1, 0, 1, 0.5f, 1, 0, 0, 1);
    rect(v + 6, 0, -1, 1, 1, 0.5f, 0, 1, 0, 1);
    struct nvg_buffer *vb = mkbuf(v, sizeof v);
    struct nvg_cmd *c = nvg_cmd_create(D, Q);
    struct nvg_render_pass_desc pp = pass1(rt, NVG_LOAD_CLEAR, CLEAR_BLACK);
    pp.color[0].store = NVG_STORE_UNKNOWN;
    CHECK(nvg_render_begin(c, &pp, why, sizeof why) == 0);
    nvg_render_set_pipeline(c, p);
    bind_common(c, vb, zero);
    CHECK(nvg_render_draw(c, NVG_PRIM_TRIANGLE, 0, 6, 1, 0) == 0);
    nvg_render_memory_barrier(c);
    CHECK(nvg_render_draw(c, NVG_PRIM_TRIANGLE, 6, 6, 1, 0) == 0);
    nvg_render_set_store_action(c, 0, NVG_STORE_STORE);
    nvg_render_end(c);
    struct nvg_render_stats st = nvg_render_stats(c);
    CHECK(st.segments == 2 && st.draws == 2);
    run(c);
    uint32_t px[W * H];
    readback(rt, px);
    CHECK_PX(px, 10, 30, RED);
    CHECK_PX(px, 50, 30, GREEN);
    /* a pass with no draws clears and stores */
    static const double CLEAR_WHITE[4] = { 1, 1, 1, 1 };
    c = nvg_cmd_create(D, Q);
    pp = pass1(rt, NVG_LOAD_CLEAR, CLEAR_WHITE);
    CHECK(nvg_render_begin(c, &pp, why, sizeof why) == 0);
    nvg_render_end(c);
    run(c);
    readback(rt, px);
    CHECK_PX(px, 10, 30, WHITE);
    nvg_buffer_destroy(D, vb);
    nvg_render_pipeline_destroy(D, p);
}

/* 7b. commands of other packages inside the pass (nvg_render_break): the draws before them run first, the pass goes on
 * with its contents loaded; waitForFence and counter samples land in the primary command buffer, outside the pass */
static void t_break(struct nvg_buffer *zero)
{
    char why[200];
    struct nvg_texture *rt = mk_tex(RGBA8, VK_FORMAT_R8G8B8A8_UNORM, 1, NVG_TEX_USAGE_RENDER_TARGET);
    struct build_ctx bc = { SH.color, 0, { 0 } };
    struct nvg_render_pipeline_desc pd = color_desc(RGBA8);
    struct nvg_render_pipeline *p;
    CHECK(nvg_render_pipeline_create(D, &pd, build, &bc, &p, why, sizeof why) == 0);
    struct vtx v[12];
    rect(v, -1, -1, 0, 1, 0.5f, 1, 0, 0, 1);
    rect(v + 6, 0, -1, 1, 1, 0.5f, 0, 1, 0, 1);
    struct nvg_buffer *vb = mkbuf(v, sizeof v), *mid = mkbuf(NULL, W * H * 4);
    struct nvg_counter_buffer *ctr = nvg_counter_buffer_create(D, 4, why, sizeof why);
    if (!ctr) printf("test_render: counter samples skipped (%s)\n", why);
    struct nvg_fence f = NVG_FENCE_INIT;
    struct nvg_cmd *c = nvg_cmd_create(D, Q);
    struct nvg_render_pass_desc pp = pass1(rt, NVG_LOAD_CLEAR, CLEAR_BLACK);
    CHECK(nvg_render_begin(c, &pp, why, sizeof why) == 0);
    /* before any draw: nothing to end, the primary's command comes before the pass */
    CHECK(nvg_render_break(c, "waitForFence") == 0);
    CHECK(nvg_cmd_fence_wait(c, &f, nvg_render_stages(NVG_RENDER_STAGE_VERTEX | NVG_RENDER_STAGE_FRAGMENT, 0)) == 0);
    if (ctr) CHECK(nvg_cmd_sample_counter(c, ctr, 0, 1) == 0);
    nvg_render_set_pipeline(c, p);
    bind_common(c, vb, zero);
    CHECK(nvg_render_draw(c, NVG_PRIM_TRIANGLE, 0, 6, 1, 0) == 0);
    /* a copy of the half-drawn target in the primary: it sees the left half and nothing of what follows */
    CHECK(nvg_render_break(c, "sampleCounters") == 0);
    if (ctr) CHECK(nvg_cmd_sample_counter(c, ctr, 1, 1) == 0);
    struct nvg_hz_use u[2] = { { rt->rid, 0, 1, 0, 1, NVG_STAGE_TRANSFER, NVG_ACCESS_TRANSFER_READ, NVG_LAYOUT_TRANSFER_SRC },
                               { mid->rid, 0, 0, 0, 0, NVG_STAGE_TRANSFER, NVG_ACCESS_TRANSFER_WRITE, 0 } };
    CHECK(nvg_cmd_point(c, u, 2) == 0);
    VkBufferImageCopy r = { 0, 0, 0, { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, { 0, 0, 0 }, { W, H, 1 } };
    DF(CmdCopyImageToBuffer)(nvg_cb_vk(nvg_cmd_cb(c)), rt->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, mid->buffer, 1, &r);
    nvg_fence_update(&f, nvg_render_stages(NVG_RENDER_STAGE_FRAGMENT, 0));
    CHECK(nvg_render_draw(c, NVG_PRIM_TRIANGLE, 6, 6, 1, 0) == 0);
    CHECK(nvg_render_break(c, "waitForFence") == 0);
    CHECK(nvg_cmd_fence_wait(c, &f, nvg_render_stages(NVG_RENDER_STAGE_VERTEX, 0)) == 0);
    if (ctr) CHECK(nvg_cmd_sample_counter(c, ctr, 2, 0) == 0);
    nvg_render_end(c);
    struct nvg_render_stats st = nvg_render_stats(c);
    CHECK(st.segments == 2 && st.draws == 2 && st.breaks == 3);
    run(c);
    uint32_t px[W * H];
    memcpy(px, mid->contents, sizeof px);
    CHECK_PX(px, 10, 30, RED);
    CHECK_PX(px, 50, 30, BLACK);
    readback(rt, px);
    CHECK_PX(px, 10, 30, RED);     /* loaded, not cleared again, by the pass after the break */
    CHECK_PX(px, 50, 30, GREEN);
    if (ctr) {
        uint64_t t[3] = { 0, 0, 0 };
        CHECK(nvg_counter_buffer_read(D, ctr, 0, 3, t) == 0);
        CHECK(t[0] != NVG_COUNTER_ERROR && t[1] != NVG_COUNTER_ERROR && t[2] != NVG_COUNTER_ERROR && t[0] <= t[1] && t[1] <= t[2]);
        nvg_counter_buffer_destroy(D, ctr);
    }
    /* outside an encoder: refused with the call's name */
    c = nvg_cmd_create(D, Q);
    CHECK(nvg_render_break(c, "waitForFence:beforeStages:") == -1 && strstr(nvg_cmd_error_text(c), "waitForFence:beforeStages: outside a render encoder"));
    nvg_cmd_release(c);
    nvg_buffer_destroy(D, vb);
    nvg_buffer_destroy(D, mid);
    nvg_render_pipeline_destroy(D, p);
}

struct vis_kctx { VkShaderModule module; };
static VkResult vis_kbuild(void *ctx, VkPipelineLayout layout, const uint32_t local[3], const uint32_t tg[NVG_TG_SLOTS], VkPipeline *out)
{
    struct vis_kctx *b = ctx;
    (void)tg;
    VkSpecializationMapEntry me[3] = { { 0, 0, 4 }, { 1, 4, 4 }, { 2, 8, 4 } };
    VkSpecializationInfo si = { 3, me, 12, local };
    VkComputePipelineCreateInfo ci = { VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO, NULL, 0,
                                       { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_COMPUTE_BIT,
                                         b->module, "main", &si }, layout, VK_NULL_HANDLE, 0 };
    return DF(CreateComputePipelines)(nvg_device_vk(D), VK_NULL_HANDLE, 1, &ci, NULL, out);
}

/* 7b'. visibility results (occlusion): Counting and Boolean; an offset used again in the pass and a query split by a
 * fence wait accumulate, as in Metal (the reference driver does the same); offsets never used stay untouched */
static void t_visibility(struct nvg_buffer *zero)
{
    char why[200];
    struct nvg_texture *rt = mk_tex(RGBA8, VK_FORMAT_R8G8B8A8_UNORM, 1, NVG_TEX_USAGE_RENDER_TARGET);
    struct build_ctx bc = { SH.color, 0, { 0 } };
    struct nvg_render_pipeline_desc pd = color_desc(RGBA8);
    struct nvg_render_pipeline *p;
    CHECK(nvg_render_pipeline_create(D, &pd, build, &bc, &p, why, sizeof why) == 0);
    struct vtx v[12];
    rect(v, -1, -1, 0, 1, 0.5f, 1, 0, 0, 1);
    rect(v + 6, 0, -1, 1, 1, 0.5f, 0, 1, 0, 1);
    struct nvg_buffer *vb = mkbuf(v, sizeof v), *vis = mkbuf(NULL, 40);
    memset(vis->contents, 0xab, 40);
    struct nvg_fence f = NVG_FENCE_INIT;
    struct nvg_cmd *c = nvg_cmd_create(D, Q);
    struct nvg_render_pass_desc pp = pass1(rt, NVG_LOAD_CLEAR, CLEAR_BLACK);
    pp.visibility_buffer = vis;
    CHECK(nvg_render_begin(c, &pp, why, sizeof why) == 0);
    nvg_render_set_pipeline(c, p);
    bind_common(c, vb, zero);
    nvg_render_set_visibility(c, 2, 0);                          /* Counting at 0: the left half */
    CHECK(nvg_render_draw(c, NVG_PRIM_TRIANGLE, 0, 6, 1, 0) == 0);
    nvg_render_set_visibility(c, 1, 8);                          /* Boolean at 8: the right half */
    CHECK(nvg_render_draw(c, NVG_PRIM_TRIANGLE, 6, 6, 1, 0) == 0);
    nvg_render_set_visibility(c, 2, 0);                          /* 0 again: adds the right half */
    CHECK(nvg_render_draw(c, NVG_PRIM_TRIANGLE, 6, 6, 1, 0) == 0);
    nvg_render_set_visibility(c, 2, 16);                         /* 16 across a fence wait: left half twice */
    CHECK(nvg_render_draw(c, NVG_PRIM_TRIANGLE, 0, 6, 1, 0) == 0);
    CHECK(nvg_render_break(c, "waitForFence") == 0);
    CHECK(nvg_cmd_fence_wait(c, &f, nvg_render_stages(NVG_RENDER_STAGE_VERTEX, 0)) == 0);
    CHECK(nvg_render_draw(c, NVG_PRIM_TRIANGLE, 0, 6, 1, 0) == 0);
    nvg_render_set_visibility(c, 0, 0);
    CHECK(nvg_render_draw(c, NVG_PRIM_TRIANGLE, 0, 6, 1, 0) == 0);  /* not counted */
    nvg_render_set_visibility(c, 2, 24);                         /* used, nothing drawn: 0 */
    nvg_render_end(c);
    CHECK(run(c));
    uint64_t r[5];
    memcpy(r, vis->contents, sizeof r);
    CHECK(r[0] == (uint64_t)W * H);
    CHECK(r[1] != 0);
    CHECK(r[2] == (uint64_t)W * H);
    CHECK(r[3] == 0);
    CHECK(r[4] == 0xababababababababull);
    /* with the device's nvg_vis_sum kernel (here its SPIR-V stand-in) the sums are written on the GPU when the pass
     * ends: a Private buffer takes them, and a blit later in the same command buffer reads them from a Shared one too
     * (the CPU sum at completion came after it: nvgmetal_render visibility-shared on the GPU, 14-dic). Without the
     * kernel a Private buffer is refused with the reason, never a wrong count. */
    struct nvg_buffer *pv = NULL;
    CHECK(nvg_buffer_create(D, 32, NVG_STORAGE_PRIVATE, &pv) == 0 && pv);
    struct nvg_buffer *sv = mkbuf(NULL, 32), *prv = pv;
    for (int with = 0; with < 3; with++) {
        pv = with == 2 ? sv : prv;
        struct vis_kctx kc = { VK_NULL_HANDLE };
        struct nvg_kernel *k = NULL;
        if (with) {
            VkShaderModuleCreateInfo mi = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, NULL, 0, sizeof render_vis_sum_spv, render_vis_sum_spv };
            CHECK(DF(CreateShaderModule)(nvg_device_vk(D), &mi, NULL, &kc.module) == VK_SUCCESS);
            CHECK((k = nvg_kernel_create(D, vis_kbuild, &kc, 0)) != NULL);
            nvg_device_set_vis_sum_kernel(D, k);
        }
        c = nvg_cmd_create(D, Q);
        CHECK(nvg_blit_fill_buffer(c, pv, 0, 32, 0xab) == 0);
        pp.visibility_buffer = pv;
        CHECK(nvg_render_begin(c, &pp, why, sizeof why) == 0);
        nvg_render_set_pipeline(c, p);
        bind_common(c, vb, zero);
        nvg_render_set_visibility(c, 2, 0);                      /* 0: left half, then right half */
        CHECK(nvg_render_draw(c, NVG_PRIM_TRIANGLE, 0, 6, 1, 0) == 0);
        nvg_render_set_visibility(c, 2, 8);                      /* 8 once: copied in place */
        CHECK(nvg_render_draw(c, NVG_PRIM_TRIANGLE, 6, 6, 1, 0) == 0);
        nvg_render_set_visibility(c, 2, 0);
        CHECK(nvg_render_draw(c, NVG_PRIM_TRIANGLE, 6, 6, 1, 0) == 0);
        nvg_render_set_visibility(c, 2, 16);                     /* 16 across a fence wait: left half twice */
        CHECK(nvg_render_draw(c, NVG_PRIM_TRIANGLE, 0, 6, 1, 0) == 0);
        CHECK(nvg_render_break(c, "waitForFence") == 0);
        CHECK(nvg_cmd_fence_wait(c, &f, nvg_render_stages(NVG_RENDER_STAGE_VERTEX, 0)) == 0);
        CHECK(nvg_render_draw(c, NVG_PRIM_TRIANGLE, 0, 6, 1, 0) == 0);
        nvg_render_set_visibility(c, 0, 0);
        nvg_render_end(c);
        if (!with) {
            CHECK(nvg_cmd_error(c) && strstr(nvg_cmd_error_text(c), "Private"));
            nvg_cmd_release(c);
            continue;
        }
        memset(vis->contents, 0, 40);
        CHECK(nvg_blit_copy_buffer(c, pv, 0, vis, 0, 32) == 0);
        CHECK(run(c));
        memcpy(r, vis->contents, 4 * 8);
        CHECK(r[0] == (uint64_t)W * H);
        CHECK(r[1] == (uint64_t)W * H / 2);
        CHECK(r[2] == (uint64_t)W * H);
        CHECK(r[3] == 0xababababababababull);
        nvg_device_set_vis_sum_kernel(D, NULL);
        nvg_kernel_destroy(D, k);
        DF(DestroyShaderModule)(nvg_device_vk(D), kc.module, NULL);
    }
    nvg_buffer_destroy(D, prv);
    nvg_buffer_destroy(D, sv);
    nvg_buffer_destroy(D, vb);
    nvg_buffer_destroy(D, vis);
    nvg_render_pipeline_destroy(D, p);
}

/* 7b''. what Metal's drivers accept without the validation layer: a zero-size viewport draws nothing, a scissor past
 * the target keeps its inside part, depth range outside [0, 1] is clamped; none of them fails the command buffer */
static void t_lenient(struct nvg_buffer *zero)
{
    char why[200];
    struct nvg_texture *rt = mk_tex(RGBA8, VK_FORMAT_R8G8B8A8_UNORM, 1, NVG_TEX_USAGE_RENDER_TARGET);
    struct build_ctx bc = { SH.color, 0, { 0 } };
    struct nvg_render_pipeline_desc pd = color_desc(RGBA8);
    struct nvg_render_pipeline *p;
    CHECK(nvg_render_pipeline_create(D, &pd, build, &bc, &p, why, sizeof why) == 0);
    struct vtx v[12];
    rect(v, -1, -1, 1, 1, 0.5f, 1, 0, 0, 1);
    rect(v + 6, -1, -1, 1, 1, 0.5f, 0, 1, 0, 1);
    struct nvg_buffer *vb = mkbuf(v, sizeof v);
    struct nvg_cmd *c = nvg_cmd_create(D, Q);
    struct nvg_render_pass_desc pp = pass1(rt, NVG_LOAD_CLEAR, CLEAR_BLACK);
    CHECK(nvg_render_begin(c, &pp, why, sizeof why) == 0);
    nvg_render_set_pipeline(c, p);
    bind_common(c, vb, zero);
    nvg_render_set_viewport(c, 0, 0, 0, H, -1, 2);               /* zero width: nothing drawn */
    CHECK(nvg_render_draw(c, NVG_PRIM_TRIANGLE, 0, 6, 1, 0) == 0);
    nvg_render_set_viewport(c, 0, 0, W, H, 0, 1);
    nvg_render_set_scissor(c, W / 2, 0, W, H * 4);               /* past the target: its right half */
    CHECK(nvg_render_draw(c, NVG_PRIM_TRIANGLE, 6, 6, 1, 0) == 0);
    nvg_render_set_scissor(c, W * 2, H * 2, 5, 5);               /* wholly outside: nothing */
    CHECK(nvg_render_draw(c, NVG_PRIM_TRIANGLE, 0, 6, 1, 0) == 0);
    nvg_render_end(c);
    CHECK(run(c));
    uint32_t px[W * H];
    readback(rt, px);
    CHECK_PX(px, 10, 30, BLACK);
    CHECK_PX(px, 50, 30, GREEN);
    c = nvg_cmd_create(D, Q);
    CHECK(nvg_render_begin(c, &pp, why, sizeof why) == 0);
    nvg_render_set_viewport(c, 0, 0, -4, H, 0, 1);               /* a mirrored x: still refused with the reason */
    CHECK(nvg_cmd_error(c) && strstr(nvg_cmd_error_text(c), "setViewport"));
    nvg_cmd_release(c);
    nvg_buffer_destroy(D, vb);
    nvg_render_pipeline_destroy(D, p);
}

/* 7b'. several viewports (setViewports:count:): a vertex function that writes [[viewport_array_index]] draws in the one it
 * picks (here, by instance); a pipeline whose function does not draws in the first; a scissor per viewport */
static void t_viewports(struct nvg_buffer *zero)
{
    char why[200];
    if (!nvg_device_caps(D)->multi_viewport) { printf("test_render: no multiViewport: t_viewports skipped\n"); return; }
    struct nvg_texture *rt = mk_tex(RGBA8, VK_FORMAT_R8G8B8A8_UNORM, 1, NVG_TEX_USAGE_RENDER_TARGET);
    struct build_ctx bc = { SH.color, 0, { 0 } };
    struct nvg_render_pipeline_desc pd = color_desc(RGBA8);
    pd.viewport_index = 1;
    struct nvg_render_pipeline *pi, *p1;
    vert_override = SH.vpidx;
    CHECK(nvg_render_pipeline_create(D, &pd, build, &bc, &pi, why, sizeof why) == 0);
    vert_override = VK_NULL_HANDLE;
    pd.viewport_index = 0;
    CHECK(nvg_render_pipeline_create(D, &pd, build, &bc, &p1, why, sizeof why) == 0);
    struct vtx v[12];
    rect(v, -1, -1, 1, 1, 0.5f, 0, 1, 0, 1);
    rect(v + 6, -1, -1, 1, 1, 0.5f, 0, 0, 1, 1);
    struct nvg_buffer *vb = mkbuf(v, sizeof v);
    struct nvg_cmd *c = nvg_cmd_create(D, Q);
    struct nvg_render_pass_desc pp = pass1(rt, NVG_LOAD_CLEAR, CLEAR_BLACK);
    CHECK(nvg_render_begin(c, &pp, why, sizeof why) == 0);
    const double vps[3][6] = { { 0, 0, W / 4, H, 0, 1 }, { 3 * W / 4, 0, W / 4, H, 0, 1 }, { 0, 0, 0, 0, 0, 1 } };
    const uint32_t scs[2][4] = { { 0, 0, W, H / 2 }, { 0, 0, W, H } };
    nvg_render_set_viewports(c, vps[0], 3);
    nvg_render_set_scissors(c, scs[0], 2);
    nvg_render_set_pipeline(c, pi);
    bind_common(c, vb, zero);
    CHECK(nvg_render_draw(c, NVG_PRIM_TRIANGLE, 0, 6, 3, 0) == 0);   /* instance 2: the empty viewport, nothing */
    const double one[1][6] = { { W / 4, H / 2, W / 2, H / 2, 0, 1 } };
    nvg_render_set_viewports(c, one[0], 1);
    nvg_render_set_scissors(c, scs[1], 1);
    nvg_render_set_pipeline(c, p1);
    CHECK(nvg_render_draw(c, NVG_PRIM_TRIANGLE, 6, 6, 1, 0) == 0);
    nvg_render_end(c);
    CHECK(run(c));
    uint32_t px[W * H];
    readback(rt, px);
    CHECK_PX(px, 5, 10, GREEN);      /* viewport 0, inside its scissor (the top half) */
    CHECK_PX(px, 5, 50, BLACK);      /* viewport 0, outside its scissor */
    CHECK_PX(px, 60, 10, GREEN);     /* viewport 1 */
    CHECK_PX(px, 60, 50, GREEN);
    CHECK_PX(px, 30, 10, BLACK);     /* between them */
    CHECK_PX(px, 30, 50, BLUE);      /* the single-viewport pipeline */
    c = nvg_cmd_create(D, Q);
    CHECK(nvg_render_begin(c, &pp, why, sizeof why) == 0);
    double many[17 * 6];
    for (int i = 0; i < 17; i++) { double *m = many + 6 * i; m[0] = 0; m[1] = 0; m[2] = W; m[3] = H; m[4] = 0; m[5] = 1; }
    nvg_render_set_viewports(c, many, 17);                           /* past Metal's 16 */
    CHECK(nvg_cmd_error(c) && strstr(nvg_cmd_error_text(c), "17 viewports"));
    nvg_cmd_release(c);
    nvg_buffer_destroy(D, vb);
    nvg_render_pipeline_destroy(D, pi);
    nvg_render_pipeline_destroy(D, p1);
}

/* 7c. sub-encoders of a parallel render encoder (nvg_render_reset_state): one pass, each sub-encoder from Metal's
 * defaults; the argument hooks hear each one end */
static void t_reset_state(struct nvg_buffer *zero)
{
    char why[200];
    struct nvg_texture *rt = mk_tex(RGBA8, VK_FORMAT_R8G8B8A8_UNORM, 1, NVG_TEX_USAGE_RENDER_TARGET);
    struct build_ctx bc = { SH.color, 0, { 0 } };
    struct nvg_render_pipeline_desc pd = color_desc(RGBA8);
    struct nvg_render_pipeline *p;
    CHECK(nvg_render_pipeline_create(D, &pd, build, &bc, &p, why, sizeof why) == 0);
    struct vtx v[12];
    rect(v, -1, -1, 1, 1, 0.5f, 1, 0, 0, 1);
    rect(v + 6, -1, -1, 1, 0, 0.5f, 0, 0, 1, 1);    /* the lower half */
    struct nvg_buffer *vb = mkbuf(v, sizeof v);
    struct nvg_cmd *c = nvg_cmd_create(D, Q);
    struct nvg_render_pass_desc pp = pass1(rt, NVG_LOAD_CLEAR, CLEAR_BLACK);
    CHECK(nvg_render_begin(c, &pp, why, sizeof why) == 0);
    /* sub-encoder 1: red everywhere, but scissored to the left half */
    nvg_render_set_pipeline(c, p);
    bind_common(c, vb, zero);
    nvg_render_set_scissor(c, 0, 0, W / 2, H);
    CHECK(nvg_render_draw(c, NVG_PRIM_TRIANGLE, 0, 6, 1, 0) == 0);
    unsigned ends = hookst.ends;
    hookst.c = c;
    nvg_render_reset_state(c);
    CHECK(hookst.ends == ends + 1);
    /* sub-encoder 2: no scissor of its own (the whole target), blue on the lower half */
    nvg_render_set_pipeline(c, p);
    bind_common(c, vb, zero);
    CHECK(nvg_render_draw(c, NVG_PRIM_TRIANGLE, 6, 6, 1, 0) == 0);
    nvg_render_end(c);
    struct nvg_render_stats st = nvg_render_stats(c);
    CHECK(st.segments == 1 && st.draws == 2);
    run(c);
    uint32_t px[W * H];
    readback(rt, px);
    CHECK_PX(px, 10, 10, RED);
    CHECK_PX(px, 50, 10, BLACK);
    CHECK_PX(px, 10, 50, BLUE);
    CHECK_PX(px, 50, 50, BLUE);
    /* the next sub-encoder has no pipeline until it sets one */
    c = nvg_cmd_create(D, Q);
    CHECK(nvg_render_begin(c, &pp, why, sizeof why) == 0);
    nvg_render_set_pipeline(c, p);
    bind_common(c, vb, zero);
    nvg_render_reset_state(c);
    bind_common(c, vb, zero);
    CHECK(nvg_render_draw(c, NVG_PRIM_TRIANGLE, 0, 6, 1, 0) == -1 && nvg_cmd_error(c));
    nvg_render_end(c);
    nvg_cmd_release(c);
    nvg_buffer_destroy(D, vb);
    nvg_render_pipeline_destroy(D, p);
}

/* 8. sampling a texture in the fragment stage, after it was a render target in an earlier pass of the same command buffer */
static void t_texture(struct nvg_buffer *zero)
{
    char why[200];
    struct nvg_texture *src = mk_tex(RGBA8, VK_FORMAT_R8G8B8A8_UNORM, 1, NVG_TEX_USAGE_READ | NVG_TEX_USAGE_RENDER_TARGET);
    struct nvg_texture *rt = mk_tex(RGBA8, VK_FORMAT_R8G8B8A8_UNORM, 1, NVG_TEX_USAGE_RENDER_TARGET);
    upload_pattern(src);
    VkSamplerCreateInfo si = { VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO, NULL, 0, VK_FILTER_NEAREST, VK_FILTER_NEAREST,
                               VK_SAMPLER_MIPMAP_MODE_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
                               VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, 0, VK_FALSE, 1, VK_FALSE, VK_COMPARE_OP_NEVER, 0, 0,
                               VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK, VK_FALSE };
    struct { VkSampler sampler; } smp = { VK_NULL_HANDLE };
    CHECK(DF(CreateSampler)(nvg_device_vk(D), &si, NULL, &smp.sampler) == VK_SUCCESS);
    struct build_ctx bc = { SH.tex, 0, { 0 } }, bcc = { SH.color, 0, { 0 } };
    struct nvg_render_pipeline_desc pd = color_desc(RGBA8);
    struct nvg_render_pipeline *p, *pc;
    CHECK(nvg_render_pipeline_create(D, &pd, build, &bc, &p, why, sizeof why) == 0);
    CHECK(nvg_render_pipeline_create(D, &pd, build, &bcc, &pc, why, sizeof why) == 0);
    struct vtx v[12];
    rect(v, -1, -1, 1, 1, 0.5f, 0, 0, 0, 1);
    rect(v + 6, -1, -1, 1, 0, 0.5f, 0, 0, 1, 1);   /* blue over the lower half of the source */
    struct nvg_buffer *vb = mkbuf(v, sizeof v);
    struct nvg_cmd *c = nvg_cmd_create(D, Q);
    /* pass 1: draw blue into the lower half of src (it is loaded: the pattern stays above) */
    struct nvg_render_pass_desc pp = pass1(src, NVG_LOAD_LOAD, NULL);
    CHECK(nvg_render_begin(c, &pp, why, sizeof why) == 0);
    nvg_render_set_pipeline(c, pc);
    bind_common(c, vb, zero);
    CHECK(nvg_render_draw(c, NVG_PRIM_TRIANGLE, 6, 6, 1, 0) == 0);
    nvg_render_end(c);
    /* pass 2: sample src over the whole target */
    pp = pass1(rt, NVG_LOAD_DONT_CARE, NULL);
    CHECK(nvg_render_begin(c, &pp, why, sizeof why) == 0);
    nvg_render_set_pipeline(c, p);
    bind_common(c, vb, zero);
    bind_tex(c, src, smp.sampler);
    CHECK(nvg_render_draw(c, NVG_PRIM_TRIANGLE, 0, 6, 1, 0) == 0);
    nvg_render_end(c);
    run(c);
    uint32_t px[W * H];
    readback(rt, px);
    CHECK_PX(px, 10, 10, RED);
    CHECK_PX(px, 50, 10, GREEN);
    CHECK_PX(px, 10, 50, BLUE);
    CHECK_PX(px, 50, 50, BLUE);
    /* a texture that is the pass's attachment and sampled in it: both in GENERAL, as Metal lets an app do */
    c = nvg_cmd_create(D, Q);
    pp = pass1(src, NVG_LOAD_LOAD, NULL);
    CHECK(nvg_render_begin(c, &pp, why, sizeof why) == 0);
    nvg_render_set_pipeline(c, p);
    bind_common(c, vb, zero);
    bind_tex(c, src, smp.sampler);
    CHECK(nvg_render_draw(c, NVG_PRIM_TRIANGLE, 0, 6, 1, 0) == 0);
    nvg_render_end(c);
    CHECK(nvg_cmd_error(c) == 0);
    run(c);
    nvg_buffer_destroy(D, vb);
    nvg_render_pipeline_destroy(D, p);
    nvg_render_pipeline_destroy(D, pc);
    DF(DeviceWaitIdle)(nvg_device_vk(D));
    DF(DestroySampler)(nvg_device_vk(D), smp.sampler, NULL);
}

/* 8b. optional features the device has: wireframe triangles (fillModeNonSolid) and depth clamping (depthClamp) */
static void t_features(struct nvg_buffer *zero)
{
    char why[200];
    const struct nvg_device_caps *cp = nvg_device_caps(D);
    struct nvg_texture *rt = mk_tex(RGBA8, VK_FORMAT_R8G8B8A8_UNORM, 1, NVG_TEX_USAGE_RENDER_TARGET);
    struct build_ctx bc = { SH.color, 0, { 0 } };
    struct nvg_render_pipeline_desc pd = color_desc(RGBA8);
    struct nvg_render_pipeline *p;
    CHECK(nvg_render_pipeline_create(D, &pd, build, &bc, &p, why, sizeof why) == 0);
    if (!p) return;
    struct vtx far[3];   /* the test triangle pushed past the far plane (z 1.5): clipped, unless clamped */
    memcpy(far, TRI, sizeof far);
    for (int i = 0; i < 3; i++) far[i].z = 1.5f;
    struct nvg_buffer *vb = mkbuf(TRI, sizeof TRI), *vf = mkbuf(far, sizeof far);
    for (int mode = 0; mode < 3; mode++) {
        /* 0: Lines fill: only the edges; 1: past the far plane, clipped; 2: the same, clamped */
        if (mode == 0 && !cp->fill_mode_non_solid) continue;
        if (mode == 2 && !cp->depth_clamp) continue;
        struct nvg_cmd *c = nvg_cmd_create(D, Q);
        struct nvg_render_pass_desc pp = pass1(rt, NVG_LOAD_CLEAR, CLEAR_BLACK);
        CHECK(nvg_render_begin(c, &pp, why, sizeof why) == 0);
        nvg_render_set_pipeline(c, p);
        bind_common(c, mode ? vf : vb, zero);
        if (mode == 0) nvg_render_set_fill(c, NVG_FILL_LINES);
        if (mode == 2) nvg_render_set_depth_clip(c, NVG_DEPTH_CLAMP);
        CHECK(nvg_render_draw(c, NVG_PRIM_TRIANGLE, 0, 3, 1, 0) == 0);
        nvg_render_end(c);
        run(c);
        uint32_t px[W * H];
        readback(rt, px);
        if (mode == 0) {
            CHECK_PX(px, 32, 38, BLACK);                               /* inside the triangle: not filled */
            CHECK(PX(px, 32, 47) == RED || PX(px, 32, 48) == RED);     /* its base, row 48 */
        } else {
            CHECK_PX(px, 32, 38, mode == 2 ? RED : BLACK);
        }
    }
    /* PA8: with the driver's dynamic polygon mode and depth clamp, fill and clip are no pipeline variants */
    CHECK(nvg_render_pipeline_variant_count(p) == (cp->dyn_fill_clamp ? 1u : 1u + (cp->fill_mode_non_solid != 0) + (cp->depth_clamp != 0)));
    {   /* setVertexBytes as the vertex descriptor's buffer: the upload memory is a vertex buffer too */
        struct nvg_cmd *c = nvg_cmd_create(D, Q);
        struct nvg_render_pass_desc pp = pass1(rt, NVG_LOAD_CLEAR, CLEAR_BLACK);
        CHECK(nvg_render_begin(c, &pp, why, sizeof why) == 0);
        nvg_render_set_pipeline(c, p);
        bind_common(c, vf, zero);   /* the clipped triangle first: the bytes replace it */
        CHECK(nvg_render_set_bytes(c, NVG_RENDER_STAGE_VERTEX, 0, TRI, sizeof TRI) == 0);
        CHECK(nvg_render_draw(c, NVG_PRIM_TRIANGLE, 0, 3, 1, 0) == 0);
        nvg_render_end(c);
        run(c);
        uint32_t px[W * H];
        readback(rt, px);
        CHECK_PX(px, 32, 38, RED);
        CHECK_PX(px, 32, 10, BLACK);
    }
    {   /* save and restore around a replay (indirect command buffers): the clipped triangle drawn in between */
        struct nvg_cmd *c = nvg_cmd_create(D, Q);
        CHECK(nvg_render_save(c) == NULL && strstr(nvg_cmd_error_text(c), "outside a render encoder"));
        nvg_cmd_release(c);
        c = nvg_cmd_create(D, Q);
        struct nvg_render_pass_desc pp = pass1(rt, NVG_LOAD_CLEAR, CLEAR_BLACK);
        CHECK(nvg_render_begin(c, &pp, why, sizeof why) == 0);
        nvg_render_set_pipeline(c, p);
        bind_common(c, vb, zero);
        struct nvg_render_saved *sv = nvg_render_save(c);
        CHECK(sv != NULL);
        nvg_render_set_buffer(c, NVG_RENDER_STAGE_VERTEX, 0, vf, 0);
        const float half[4] = { 0.5f, 0.5f, 0.5f, 1 };
        CHECK(nvg_render_set_bytes(c, NVG_RENDER_STAGE_FRAGMENT, 0, half, sizeof half) == 0);
        CHECK(nvg_render_draw(c, NVG_PRIM_TRIANGLE, 0, 3, 1, 0) == 0);
        nvg_render_restore(c, sv);
        CHECK(nvg_render_draw(c, NVG_PRIM_TRIANGLE, 0, 3, 1, 0) == 0);   /* the saved buffers and tint again */
        nvg_render_end(c);
        run(c);
        uint32_t px[W * H];
        readback(rt, px);
        CHECK_PX(px, 32, 38, RED);
    }
    {   /* an indirect draw without the arguments package linked: the command buffer fails with the reason */
        struct nvg_cmd *c = nvg_cmd_create(D, Q);
        struct nvg_render_pass_desc pp = pass1(rt, NVG_LOAD_CLEAR, CLEAR_BLACK);
        CHECK(nvg_render_begin(c, &pp, why, sizeof why) == 0);
        nvg_render_set_pipeline(c, p);
        bind_common(c, vb, zero);
        CHECK(nvg_render_draw_indirect(c, NVG_PRIM_TRIANGLE, zero, 0) == -1);
        CHECK(strstr(nvg_cmd_error_text(c), "arguments package") != NULL);
        nvg_render_end(c);
        nvg_cmd_release(c);
    }
    nvg_buffer_destroy(D, vb); nvg_buffer_destroy(D, vf);
    nvg_render_pipeline_destroy(D, p);
}

/* 9. what is refused, with its reason */
static void t_refusals(struct nvg_buffer *zero)
{
    char why[200];
    struct build_ctx bc = { SH.color, 0, { 0 } };
    struct nvg_render_pipeline *p = NULL;
    struct nvg_render_pipeline_desc pd = color_desc(RGBA8);
    /* optional device features: refused when the device lacks them (the caps say so), taken when it has them */
    struct nvg_device_caps saved = D->caps;
    D->caps.independent_blend = D->caps.dual_src_blend = D->caps.alpha_to_one = 0;
    D->caps.vertex_divisor = D->caps.vertex_divisor_zero = 0;
    for (int have = 0; have < 2; have++) {
        if (have) D->caps = saved;
        unsigned b0 = bc.builds;
        pd.color[0] = (struct nvg_render_color_desc){ RGBA8, 0xf, 1, 0, 0, 15, 16, 1, 0 };
        int r = nvg_render_pipeline_create(D, &pd, build, &bc, &p, why, sizeof why);
        CHECK(have && D->caps.dual_src_blend ? r == 0 && p : r == -1 && strstr(why, "dualSrcBlend") && !p);
        nvg_render_pipeline_destroy(D, p); p = NULL;
        pd = color_desc(RGBA8);
        pd.color[1] = (struct nvg_render_color_desc){ RGBA8, 0x8, 0, 0, 0, 1, 0, 1, 0 };
        r = nvg_render_pipeline_create(D, &pd, build, &bc, &p, why, sizeof why);
        CHECK(have && D->caps.independent_blend ? r == 0 : r == -1 && strstr(why, "independentBlend"));
        nvg_render_pipeline_destroy(D, p); p = NULL;
        pd = color_desc(RGBA8); pd.alpha_to_one = 1;
        r = nvg_render_pipeline_create(D, &pd, build, &bc, &p, why, sizeof why);
        CHECK(have && D->caps.alpha_to_one ? r == 0 : r == -1 && strstr(why, "alphaToOne"));
        nvg_render_pipeline_destroy(D, p); p = NULL;
        pd = color_desc(RGBA8); pd.layout[1] = (struct nvg_vertex_layout_desc){ 8, NVG_STEP_PER_INSTANCE, 2 };
        r = nvg_render_pipeline_create(D, &pd, build, &bc, &p, why, sizeof why);
        CHECK(have && D->caps.vertex_divisor ? r == 0 : r == -1 && strstr(why, "step rate 2"));
        nvg_render_pipeline_destroy(D, p); p = NULL;
        if (!have) CHECK(bc.builds == b0);   /* nothing reached the compiler */
        pd = color_desc(RGBA8);
    }
    printf("test_render: features here: independentBlend %u dualSrcBlend %u alphaToOne %u fillModeNonSolid %u depthClamp %u depthBiasClamp %u divisor %u\n",
           D->caps.independent_blend, D->caps.dual_src_blend, D->caps.alpha_to_one, D->caps.fill_mode_non_solid, D->caps.depth_clamp,
           D->caps.depth_bias_clamp, D->caps.vertex_divisor);
    unsigned builds0 = bc.builds;
    pd = color_desc(R32UINT);
    pd.color[0].blending = 1;
    CHECK(nvg_render_pipeline_create(D, &pd, build, &bc, &p, why, sizeof why) == -1 && strstr(why, "cannot be blended"));
    pd = color_desc(RGBA8); pd.layout[1] = (struct nvg_vertex_layout_desc){ 8, NVG_STEP_PER_PATCH, 1 };
    CHECK(nvg_render_pipeline_create(D, &pd, build, &bc, &p, why, sizeof why) == -1 && strstr(why, "tessellation"));
    pd = color_desc(RGBA8); pd.attr[3] = (struct nvg_vertex_attribute_desc){ 9999, 0, 0 };   /* not a Metal vertex format (UChar3 etc. now follow the ICD's features) */
    CHECK(nvg_render_pipeline_create(D, &pd, build, &bc, &p, why, sizeof why) == -1 && strstr(why, "not a Metal vertex format"));
    pd = color_desc(RGBA8); pd.attr[3] = (struct nvg_vertex_attribute_desc){ 31, 24, 0 };  /* past the stride */
    CHECK(nvg_render_pipeline_create(D, &pd, build, &bc, &p, why, sizeof why) == -1 && strstr(why, "stride"));
    pd = color_desc(RGBA8); pd.depth_format = 255; pd.stencil_format = 253;   /* Depth24Unorm_Stencil8 + Stencil8: not one stand-in */
    CHECK(nvg_render_pipeline_create(D, &pd, build, &bc, &p, why, sizeof why) == -1 && strstr(why, "separate depth and stencil"));
    pd = color_desc(D32F);
    CHECK(nvg_render_pipeline_create(D, &pd, build, &bc, &p, why, sizeof why) == -1 && strstr(why, "depth or stencil format"));
    CHECK(bc.builds == builds0);   /* nothing reached the compiler */
    CHECK(nvg_vertex_format(31, NULL) == VK_FORMAT_R32G32B32A32_SFLOAT && nvg_vertex_format(42, NULL) == VK_FORMAT_B8G8R8A8_UNORM);
    CHECK(nvg_vertex_format(43, NULL) == VK_FORMAT_UNDEFINED && nvg_vertex_format(0, NULL) == VK_FORMAT_UNDEFINED);

    /* the pass */
    struct nvg_texture *rt = mk_tex(RGBA8, VK_FORMAT_R8G8B8A8_UNORM, 1, NVG_TEX_USAGE_RENDER_TARGET);
    struct nvg_texture *bg = mk_tex(BGRA8, VK_FORMAT_B8G8R8A8_UNORM, 1, NVG_TEX_USAGE_RENDER_TARGET);
    struct nvg_texture *ro = mk_tex(RGBA8, VK_FORMAT_R8G8B8A8_UNORM, 1, NVG_TEX_USAGE_READ);
    struct nvg_texture *dt = mk_tex(D32F, VK_FORMAT_D32_SFLOAT, 1, NVG_TEX_USAGE_RENDER_TARGET);
    struct nvg_texture *ds = mk_tex(D32FS8, VK_FORMAT_D32_SFLOAT_S8_UINT, 1, NVG_TEX_USAGE_RENDER_TARGET);
    struct nvg_cmd *c = nvg_cmd_create(D, Q);
    struct nvg_render_pass_desc pp = pass1(ro, NVG_LOAD_CLEAR, CLEAR_BLACK);
    CHECK(nvg_render_begin(c, &pp, why, sizeof why) == -1 && strstr(why, "RenderTarget"));
    pp = pass1(rt, NVG_LOAD_CLEAR, CLEAR_BLACK); { static const struct nvg_buffer nobuf; pp.visibility_buffer = &nobuf; }
    CHECK(nvg_render_begin(c, &pp, why, sizeof why) == -1 && strstr(why, "visibilityResultBuffer"));
    pp = pass1(rt, NVG_LOAD_CLEAR, CLEAR_BLACK); pp.depth.texture = dt; pp.stencil.texture = ds;
    CHECK(nvg_render_begin(c, &pp, why, sizeof why) == -1 && strstr(why, "different textures"));
    memset(&pp, 0, sizeof pp);
    CHECK(nvg_render_begin(c, &pp, why, sizeof why) == -1 && strstr(why, "renderTargetWidth"));
    /* a pipeline whose sample count is not the pass's: the command buffer fails with Metal's reason (formats: t_mismatch) */
    pd = color_desc(RGBA8); pd.samples = 4;
    CHECK(nvg_render_pipeline_create(D, &pd, build, &bc, &p, why, sizeof why) == 0);
    pp = pass1(bg, NVG_LOAD_CLEAR, CLEAR_BLACK);
    CHECK(nvg_render_begin(c, &pp, why, sizeof why) == 0);
    CHECK(nvg_render_begin(c, &pp, why, sizeof why) == -1 && strstr(why, "already open"));
    nvg_render_set_pipeline(c, p);
    nvg_render_set_buffer(c, NVG_RENDER_STAGE_VERTEX, 1, zero, 0);
    CHECK(nvg_render_draw(c, NVG_PRIM_TRIANGLE, 0, 3, 1, 0) == -1);
    CHECK(strstr(nvg_cmd_error_text(c), "sample count") != NULL);
    nvg_render_end(c);
    nvg_cmd_release(c);
    nvg_render_pipeline_destroy(D, p);
    pd = color_desc(RGBA8);
    CHECK(nvg_render_pipeline_create(D, &pd, build, &bc, &p, why, sizeof why) == 0);
    c = nvg_cmd_create(D, Q);
    pp = pass1(rt, NVG_LOAD_CLEAR, CLEAR_BLACK);
    CHECK(nvg_render_begin(c, &pp, why, sizeof why) == 0);
    D->caps.fill_mode_non_solid = 0;
    nvg_render_set_fill(c, NVG_FILL_LINES);
    CHECK(strstr(nvg_cmd_error_text(c), "fillModeNonSolid") != NULL);
    D->caps = saved;
    nvg_render_end(c);
    nvg_cmd_release(c);
    c = nvg_cmd_create(D, Q);
    CHECK(nvg_render_begin(c, &pp, why, sizeof why) == 0);
    nvg_render_set_scissor(c, 60, 0, 10, 10);                     /* past the target: clamped, not refused (t_lenient) */
    CHECK(nvg_cmd_error(c) == 0);
    nvg_render_end(c);
    nvg_cmd_release(c);
    c = nvg_cmd_create(D, Q);   /* a draw with no pipeline, a draw outside an encoder */
    CHECK(nvg_render_draw(c, NVG_PRIM_TRIANGLE, 0, 3, 1, 0) == -1 && strstr(nvg_cmd_error_text(c), "outside a render encoder"));
    nvg_cmd_release(c);
    c = nvg_cmd_create(D, Q);
    CHECK(nvg_render_begin(c, &pp, why, sizeof why) == 0);
    CHECK(nvg_render_draw(c, NVG_PRIM_TRIANGLE, 0, 3, 1, 0) == -1 && strstr(nvg_cmd_error_text(c), "no render pipeline"));
    nvg_render_end(c);
    nvg_cmd_release(c);
    nvg_render_pipeline_destroy(D, p);
}

/* C-081 / C-099: a pipeline whose attachment formats are not the pass's draws into the pass's attachments, as on Apple's
 * GPUs: RGBA8 on a BGRA8 target (the colors land right), a depth pipeline in a pass without depth, a pipeline without
 * depth in a pass with one, a pipeline of another depth format in the middle of a pass */
static void t_mismatch(struct nvg_buffer *zero)
{
    char why[200];
    struct nvg_texture *bg = mk_tex(BGRA8, VK_FORMAT_B8G8R8A8_UNORM, 1, NVG_TEX_USAGE_RENDER_TARGET);
    struct nvg_texture *rt = mk_tex(RGBA8, VK_FORMAT_R8G8B8A8_UNORM, 1, NVG_TEX_USAGE_RENDER_TARGET);
    struct nvg_texture *dt = mk_tex(D32F, VK_FORMAT_D32_SFLOAT, 1, NVG_TEX_USAGE_RENDER_TARGET);
    struct nvg_texture *ds = mk_tex(D32FS8, VK_FORMAT_D32_SFLOAT_S8_UINT, 1, NVG_TEX_USAGE_RENDER_TARGET);
    struct build_ctx bc = { SH.color, 0, { 0 } };
    struct nvg_render_pipeline_desc pd = color_desc(RGBA8);
    struct nvg_render_pipeline *p = NULL, *pz = NULL;
    CHECK(nvg_render_pipeline_create(D, &pd, build, &bc, &p, why, sizeof why) == 0 && p);
    pd.depth_format = D32F;
    CHECK(nvg_render_pipeline_create(D, &pd, build, &bc, &pz, why, sizeof why) == 0 && pz);
    if (!p || !pz) return;
    struct vtx v[12];
    rect(v, -1, -1, 0, 1, 0.5f, 1, 0, 0, 1);        /* left half red */
    rect(v + 6, 0, -1, 1, 1, 0.5f, 0, 1, 0, 1);     /* right half green */
    struct nvg_buffer *vb = mkbuf(v, sizeof v);
    uint32_t px[W * H];
    /* RGBA8 pipeline, BGRA8 target: red is red (B, G, R, A in memory) */
    struct nvg_cmd *c = nvg_cmd_create(D, Q);
    struct nvg_render_pass_desc pp = pass1(bg, NVG_LOAD_CLEAR, CLEAR_BLACK);
    CHECK(nvg_render_begin(c, &pp, why, sizeof why) == 0);
    nvg_render_set_pipeline(c, p);
    bind_common(c, vb, zero);
    CHECK(nvg_render_draw(c, NVG_PRIM_TRIANGLE, 0, 12, 1, 0) == 0);
    nvg_render_end(c);
    run(c);
    CHECK(bc.rs.color[0].pixel_format == BGRA8);   /* the variant was built for the pass's format */
    readback(bg, px);
    CHECK_PX(px, 10, 30, 0xffff0000u);   /* bytes 00 00 ff ff: B G R A of red */
    CHECK_PX(px, 50, 30, GREEN);   /* green's bytes are the same in both orders */
    /* the depth pipeline in a pass with no depth, then the plain one in a pass with depth, then the depth pipeline in a
     * pass whose depth is Depth32Float_Stencil8 (C-099: another depth format in the middle of the pass) */
    c = nvg_cmd_create(D, Q);
    pp = pass1(rt, NVG_LOAD_CLEAR, CLEAR_BLACK);
    CHECK(nvg_render_begin(c, &pp, why, sizeof why) == 0);
    nvg_render_set_pipeline(c, pz);
    bind_common(c, vb, zero);
    CHECK(nvg_render_draw(c, NVG_PRIM_TRIANGLE, 0, 12, 1, 0) == 0);
    nvg_render_end(c);
    run(c);
    readback(rt, px);
    CHECK_PX(px, 10, 30, RED);
    CHECK_PX(px, 50, 30, GREEN);
    struct nvg_depth_stencil_desc dsd;
    nvg_depth_stencil_default(&dsd);
    dsd.depth_compare = 1; dsd.depth_write = 1;   /* Less */
    for (int k = 0; k < 2; k++) {
        c = nvg_cmd_create(D, Q);
        pp = pass1(rt, NVG_LOAD_CLEAR, CLEAR_BLACK);
        pp.depth.texture = k ? ds : dt; pp.depth.load = NVG_LOAD_CLEAR; pp.depth.store = NVG_STORE_DONT_CARE; pp.depth.clear[0] = 1.0;
        if (k) { pp.stencil.texture = ds; pp.stencil.load = NVG_LOAD_CLEAR; pp.stencil.store = NVG_STORE_DONT_CARE; }
        CHECK(nvg_render_begin(c, &pp, why, sizeof why) == 0);
        nvg_render_set_pipeline(c, k ? pz : p);
        bind_common(c, vb, zero);
        nvg_render_set_depth_stencil(c, &dsd);
        CHECK(nvg_render_draw(c, NVG_PRIM_TRIANGLE, 0, 12, 1, 0) == 0);
        if (k) {   /* the pipeline of the pass's own formats after the other: both draw */
            nvg_render_set_pipeline(c, p);
            CHECK(nvg_render_draw(c, NVG_PRIM_TRIANGLE, 0, 12, 1, 0) == 0);
        }
        nvg_render_end(c);
        run(c);
        readback(rt, px);
        CHECK_PX(px, 10, 30, RED);
        CHECK_PX(px, 50, 30, GREEN);
    }
    nvg_buffer_destroy(D, vb);
    nvg_render_pipeline_destroy(D, p);
    nvg_render_pipeline_destroy(D, pz);
}

/* 10. many draws in one encoder: bindings the secondary already holds are not recorded again, tables are reused */
static void t_many(struct nvg_buffer *zero)
{
    char why[200];
    struct nvg_texture *rt = mk_tex(RGBA8, VK_FORMAT_R8G8B8A8_UNORM, 1, NVG_TEX_USAGE_RENDER_TARGET);
    struct build_ctx bc = { SH.color, 0, { 0 } };
    struct nvg_render_pipeline_desc pd = color_desc(RGBA8);
    struct nvg_render_pipeline *p;
    CHECK(nvg_render_pipeline_create(D, &pd, build, &bc, &p, why, sizeof why) == 0);
    struct vtx v[6 * 64];
    for (int i = 0; i < 64; i++) {
        float x0 = -1 + (i % 8) * 0.25f, y0 = -1 + (i / 8) * 0.25f;
        rect(v + 6 * i, x0, y0, x0 + 0.25f, y0 + 0.25f, 0.5f, (i & 1) ? 1.f : 0.f, (i & 2) ? 1.f : 0.f, (i & 4) ? 1.f : 0.f, 1);
    }
    struct nvg_buffer *vb = mkbuf(v, sizeof v);
    struct nvg_cmd *c = nvg_cmd_create(D, Q);
    struct nvg_render_pass_desc pp = pass1(rt, NVG_LOAD_CLEAR, CLEAR_BLACK);
    CHECK(nvg_render_begin(c, &pp, why, sizeof why) == 0);
    nvg_render_set_pipeline(c, p);
    bind_common(c, vb, zero);
    for (int i = 0; i < 64; i++) CHECK(nvg_render_draw(c, NVG_PRIM_TRIANGLE, 6 * (uint32_t)i, 6, 1, 0) == 0);
    nvg_render_end(c);
    struct nvg_render_stats st = nvg_render_stats(c);
    CHECK(st.draws == 64 && st.sets == 2 && st.binds_skipped >= 63 * 3);
    run(c);
    uint32_t px[W * H];
    readback(rt, px);
    for (int i = 0; i < 64; i++) {
        int cx = (i % 8) * 8 + 4, cy = 63 - ((i / 8) * 8 + 4);
        uint32_t want = 0xff000000u | ((i & 1) ? 0xffu : 0) | ((i & 2) ? 0xff00u : 0) | ((i & 4) ? 0xff0000u : 0);
        CHECK_PX(px, cx, cy, want);
    }
    nvg_buffer_destroy(D, vb);
    nvg_render_pipeline_destroy(D, p);
}


/* ---- 13. Core Animation's composition (D3): what WindowServer draws into IOSurface textures ------------------------ */
enum { BGR10A2 = 94, RGBA16F = 115 };
struct cfmt { uint32_t mtl; VkFormat vk; uint32_t bpp; float tol; const char *name; };
static const struct cfmt CFMT[3] = {
    { BGRA8, VK_FORMAT_B8G8R8A8_UNORM, 4, 1.5f / 255, "BGRA8Unorm" },
    { RGBA16F, VK_FORMAT_R16G16B16A16_SFLOAT, 8, 0.002f, "RGBA16Float" },
    { BGR10A2, VK_FORMAT_A2R10G10B10_UNORM_PACK32, 4, 1.5f / 1023, "BGR10A2Unorm" } };

static float half_to_float(uint16_t h)
{
    uint32_t e = h >> 10 & 31, m = h & 1023, s = h >> 15;
    float v = e == 0 ? ldexpf((float)m, -24) : e == 31 ? INFINITY : ldexpf((float)(m | 1024), (int)e - 25);
    return s ? -v : v;
}
/* the texture's pixels as float RGBA (W x H), whatever its format */
static struct nvg_buffer *RB8;   /* one readback buffer of 8 bytes a pixel: the tracker orders its copies */
static void readback_rgba(struct nvg_texture *t, const struct cfmt *f, float (*out)[4])
{
    if (!RB8) RB8 = mkbuf(NULL, (uint64_t)W * H * 8);
    struct nvg_buffer *b = RB8;
    struct nvg_cmd *c = nvg_cmd_create(D, Q);
    struct nvg_hz_use u[2] = { { t->rid, 0, 1, 0, 1, NVG_STAGE_TRANSFER, NVG_ACCESS_TRANSFER_READ, NVG_LAYOUT_TRANSFER_SRC },
                               { b->rid, 0, 0, 0, 0, NVG_STAGE_TRANSFER, NVG_ACCESS_TRANSFER_WRITE, 0 } };
    CHECK(nvg_cmd_point(c, u, 2) == 0);
    VkBufferImageCopy r = { 0, 0, 0, { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, { 0, 0, 0 }, { W, H, 1 } };
    DF(CmdCopyImageToBuffer)(nvg_cb_vk(nvg_cmd_cb(c)), t->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, b->buffer, 1, &r);
    run(c);
    for (int i = 0; i < W * H; i++) {
        const uint8_t *p = (const uint8_t *)b->contents + (size_t)i * f->bpp;
        if (f->mtl == BGRA8) { out[i][0] = p[2] / 255.f; out[i][1] = p[1] / 255.f; out[i][2] = p[0] / 255.f; out[i][3] = p[3] / 255.f; }
        else if (f->mtl == RGBA16F) { uint16_t h[4]; memcpy(h, p, 8); for (int k = 0; k < 4; k++) out[i][k] = half_to_float(h[k]); }
        else {
            uint32_t v; memcpy(&v, p, 4);
            out[i][0] = (v >> 20 & 1023) / 1023.f; out[i][1] = (v >> 10 & 1023) / 1023.f; out[i][2] = (v & 1023) / 1023.f; out[i][3] = (v >> 30) / 3.f;
        }
    }
}
static int cnear(const float *got, const float *want, float tol)
{
    for (int k = 0; k < 4; k++) if (fabsf(got[k] - want[k]) > tol) return 0;
    return 1;
}
/* one pixel (x, y from the top) against want; prints the first few misses of a section */
static unsigned cmiss;
/* got holds want as the format can: unorm targets clamp (float ones do not) and then take either of the two nearest
 * steps (Vulkan and Metal round to nearest but allow the other neighbour: the RTX 5050 stores BGR10A2's 2-bit alpha 0.5
 * as 1/3, lavapipe as 2/3); f->tol covers the rest */
static int unorm_ok(const struct cfmt *f, const float *got, const float *want, float *q)
{
    int ok = 1;
    for (int k = 0; k < 4; k++) {
        float steps = f->mtl == BGR10A2 ? (k == 3 ? 3.f : 1023.f) : f->mtl == BGRA8 ? 255.f : 0;
        float v = steps && want[k] > 1 ? 1 : steps && want[k] < 0 ? 0 : want[k];
        q[k] = steps ? roundf(v * steps) / steps : v;
        if (fabsf(got[k] - q[k]) <= f->tol) continue;
        if (steps && (fabsf(got[k] - floorf(v * steps) / steps) <= f->tol || fabsf(got[k] - ceilf(v * steps) / steps) <= f->tol)) continue;
        ok = 0;
    }
    return ok;
}
static void cpx(const struct cfmt *f, float (*px)[4], int x, int y, const float *want, const char *what)
{
    checks++;
    float q[4];
    if (unorm_ok(f, px[y * W + x], want, q)) return;
    failures++;
    if (cmiss++ < 6)
        fprintf(stderr, "FAIL composite %s %s (%d,%d) = %.4f %.4f %.4f %.4f, want %.4f %.4f %.4f %.4f\n", f->name, what, x, y,
                px[y * W + x][0], px[y * W + x][1], px[y * W + x][2], px[y * W + x][3], q[0], q[1], q[2], q[3]);
}
/* Core Animation's blend modes on premultiplied colors: (src factor, dst factor) as MTLBlendFactor, and the CPU's result */
struct camode { const char *name; uint32_t sf, df; };
static const struct camode CAMODE[5] = {
    { "copy", 1, 0 },             /* One, Zero (blending off gives the same) */
    { "source-over", 1, 5 },      /* One, OneMinusSourceAlpha */
    { "plus", 1, 1 },             /* One, One (plusL: kCAFilterPlusL) */
    { "multiply", 6, 5 },         /* DestinationColor, OneMinusSourceAlpha (opaque destination) */
    { "screen", 1, 3 } };         /* One, OneMinusSourceColor */
static float factor(uint32_t f, const float *s, const float *d, int k)
{
    switch (f) {
    case 0: return 0;
    case 1: return 1;
    case 3: return 1 - s[k];
    case 5: return 1 - s[3];
    case 6: return d[k];
    default: return NAN;
    }
}
static void blend_cpu(const struct camode *m, const float *s, const float *d, float *o)
{
    for (int k = 0; k < 4; k++) o[k] = s[k] * factor(m->sf, s, d, k) + d[k] * factor(m->df, s, d, k);   /* unorm clamps in cpx */
}
static struct nvg_render_pipeline *ca_pipeline(const struct cfmt *f, const struct camode *m, struct build_ctx *bc)
{
    char why[200];
    struct nvg_render_pipeline_desc pd = color_desc(f->mtl);
    pd.color[0].blending = m->df != 0 || m->sf != 1;
    pd.color[0].src_rgb = pd.color[0].src_alpha = m->sf;
    pd.color[0].dst_rgb = pd.color[0].dst_alpha = m->df;
    struct nvg_render_pipeline *p = NULL;
    int r = nvg_render_pipeline_create(D, &pd, build, bc, &p, why, sizeof why);
    if (r) fprintf(stderr, "  %s %s: %s\n", f->name, m->name, why);
    CHECK(r == 0 && p);
    return p;
}
static void tint(struct nvg_cmd *c, const float *rgba) { CHECK(nvg_render_set_bytes(c, NVG_RENDER_STAGE_FRAGMENT, 0, rgba, 16) == 0); }

static void t_composite(struct nvg_buffer *zero)
{
    char why[200];
    struct vtx full[6];
    rect(full, -1, -1, 1, 1, 0.5f, 1, 1, 1, 1);   /* white: the tint (setFragmentBytes) gives each draw its color */
    struct nvg_buffer *vb = mkbuf(full, sizeof full);
    static float px[W * H][4];
    const float DST[4] = { 0.2f, 0.4f, 0.6f, 1 }, SRC[4] = { 0.5f, 0.25f, 0, 0.5f };   /* premultiplied */
    for (int fi = 0; fi < 3; fi++) {
        const struct cfmt *f = &CFMT[fi];
        struct nvg_render_format rf;
        CHECK(nvg_render_pixel_format(f->mtl, &rf) == 0 && rf.vk == (uint32_t)f->vk);
        struct nvg_texture *rt = mk_tex(f->mtl, f->vk, 1, NVG_TEX_USAGE_RENDER_TARGET | NVG_TEX_USAGE_READ);
        struct build_ctx bc[5];
        struct nvg_render_pipeline *pm[5];
        for (int m = 0; m < 5; m++) { bc[m] = (struct build_ctx){ SH.color, 0, { 0 } }; pm[m] = ca_pipeline(f, &CAMODE[m], &bc[m]); }
        if (!pm[0] || !pm[1] || !pm[2] || !pm[3] || !pm[4]) continue;
        cmiss = 0;

        /* load actions: Clear (stored), Load + source-over on the left half (scissor), DontCare + copy over everything */
        struct nvg_cmd *c = nvg_cmd_create(D, Q);
        const double clear[4] = { DST[0], DST[1], DST[2], DST[3] };
        struct nvg_render_pass_desc pp = pass1(rt, NVG_LOAD_CLEAR, clear);
        CHECK(nvg_render_begin(c, &pp, why, sizeof why) == 0);
        nvg_render_end(c);
        pp = pass1(rt, NVG_LOAD_LOAD, NULL);
        CHECK(nvg_render_begin(c, &pp, why, sizeof why) == 0);
        nvg_render_set_pipeline(c, pm[1]);
        bind_common(c, vb, zero);
        tint(c, SRC);
        nvg_render_set_scissor(c, 0, 0, W / 2, H);
        CHECK(nvg_render_draw(c, NVG_PRIM_TRIANGLE, 0, 6, 1, 0) == 0);
        nvg_render_end(c);
        run(c);
        readback_rgba(rt, f, px);
        float over[4]; blend_cpu(&CAMODE[1], SRC, DST, over);
        cpx(f, px, 8, 8, over, "load+source-over"); cpx(f, px, 31, 60, over, "load+source-over");
        cpx(f, px, 40, 8, DST, "load (outside the scissor)"); cpx(f, px, 63, 63, DST, "load (outside the scissor)");
        c = nvg_cmd_create(D, Q);
        pp = pass1(rt, NVG_LOAD_DONT_CARE, NULL);
        CHECK(nvg_render_begin(c, &pp, why, sizeof why) == 0);
        nvg_render_set_pipeline(c, pm[0]);
        bind_common(c, vb, zero);
        const float GREEN_[4] = { 0, 1, 0, 1 };
        tint(c, GREEN_);
        CHECK(nvg_render_draw(c, NVG_PRIM_TRIANGLE, 0, 6, 1, 0) == 0);
        nvg_render_end(c);
        run(c);
        readback_rgba(rt, f, px);
        cpx(f, px, 0, 0, GREEN_, "dont-care+copy"); cpx(f, px, 63, 63, GREEN_, "dont-care+copy"); cpx(f, px, 32, 20, GREEN_, "dont-care+copy");
        {   /* DontCare and stored starts at zero where nothing is drawn (as an Apple GPU); a pass that records nothing keeps */
            const float ZERO_[4] = { 0, 0, 0, 0 };
            c = nvg_cmd_create(D, Q);
            pp = pass1(rt, NVG_LOAD_DONT_CARE, NULL);
            CHECK(nvg_render_begin(c, &pp, why, sizeof why) == 0);
            nvg_render_set_pipeline(c, pm[0]);
            bind_common(c, vb, zero);
            tint(c, GREEN_);
            nvg_render_set_scissor(c, 0, 0, W / 2, H);
            CHECK(nvg_render_draw(c, NVG_PRIM_TRIANGLE, 0, 6, 1, 0) == 0);
            nvg_render_end(c);
            CHECK(nvg_render_begin(c, &pp, why, sizeof why) == 0);
            nvg_render_end(c);
            run(c);
            readback_rgba(rt, f, px);
            cpx(f, px, 8, 8, GREEN_, "dont-care drawn"); cpx(f, px, 40, 8, ZERO_, "dont-care not drawn"); cpx(f, px, 63, 63, ZERO_, "dont-care not drawn");
        }

        /* the blend modes, one per column of 12 pixels, over the cleared destination; scissor per draw */
        c = nvg_cmd_create(D, Q);
        pp = pass1(rt, NVG_LOAD_CLEAR, clear);
        CHECK(nvg_render_begin(c, &pp, why, sizeof why) == 0);
        bind_common(c, vb, zero);
        tint(c, SRC);
        for (int m = 0; m < 5; m++) {
            nvg_render_set_pipeline(c, pm[m]);
            nvg_render_set_scissor(c, (uint32_t)(12 * m), 0, 12, H);
            CHECK(nvg_render_draw(c, NVG_PRIM_TRIANGLE, 0, 6, 1, 0) == 0);
        }
        nvg_render_end(c);
        run(c);
        readback_rgba(rt, f, px);
        for (int m = 0; m < 5; m++) {
            float want[4]; blend_cpu(&CAMODE[m], SRC, DST, want);
            cpx(f, px, 12 * m + 6, 32, want, CAMODE[m].name);
        }
        cpx(f, px, 62, 32, DST, "outside every scissor");

        /* viewport and scissor per draw, a tint per draw: 64 cells of 8x8 (scissor) and the same cells again through the
         * viewport with a half-size quad, so each cell's inner 4x4 takes the second color */
        c = nvg_cmd_create(D, Q);
        pp = pass1(rt, NVG_LOAD_CLEAR, CLEAR_BLACK);
        CHECK(nvg_render_begin(c, &pp, why, sizeof why) == 0);
        nvg_render_set_pipeline(c, pm[0]);
        bind_common(c, vb, zero);
        float cell[64][4], inner[64][4];
        for (int i = 0; i < 64; i++) {
            cell[i][0] = (float)(i % 8) / 7; cell[i][1] = (float)(i / 8) / 7; cell[i][2] = 0.5f; cell[i][3] = 1;
            inner[i][0] = 1 - cell[i][0]; inner[i][1] = 1 - cell[i][1]; inner[i][2] = 1; inner[i][3] = 1;
            nvg_render_set_scissor(c, (uint32_t)(i % 8) * 8, (uint32_t)(i / 8) * 8, 8, 8);
            tint(c, cell[i]);
            CHECK(nvg_render_draw(c, NVG_PRIM_TRIANGLE, 0, 6, 1, 0) == 0);
        }
        nvg_render_set_scissor(c, 0, 0, W, H);
        struct vtx halfq[6];
        rect(halfq, -0.5f, -0.5f, 0.5f, 0.5f, 0.5f, 1, 1, 1, 1);
        struct nvg_buffer *hb = mkbuf(halfq, sizeof halfq);
        nvg_render_set_buffer(c, NVG_RENDER_STAGE_VERTEX, 0, hb, 0);
        for (int i = 0; i < 64; i++) {
            nvg_render_set_viewport(c, (i % 8) * 8, (i / 8) * 8, 8, 8, 0, 1);
            tint(c, inner[i]);
            CHECK(nvg_render_draw(c, NVG_PRIM_TRIANGLE, 0, 6, 1, 0) == 0);
        }
        nvg_render_end(c);
        run(c);
        readback_rgba(rt, f, px);
        for (int i = 0; i < 64; i++) {
            int x0 = (i % 8) * 8, y0 = (i / 8) * 8;   /* Metal's viewport and scissor origin: the top left */
            cpx(f, px, x0, y0, cell[i], "scissor cell"); cpx(f, px, x0 + 7, y0 + 7, cell[i], "scissor cell");
            cpx(f, px, x0 + 3, y0 + 3, inner[i], "viewport cell"); cpx(f, px, x0 + 4, y0 + 4, inner[i], "viewport cell");
        }

        /* many small draws in one pass: 1024 quads of 2x2 pixels, each with its own tint, two pipelines alternating */
        c = nvg_cmd_create(D, Q);
        pp = pass1(rt, NVG_LOAD_DONT_CARE, NULL);
        CHECK(nvg_render_begin(c, &pp, why, sizeof why) == 0);
        bind_common(c, vb, zero);
        for (int i = 0; i < 1024; i++) {
            nvg_render_set_pipeline(c, pm[i & 1]);   /* copy, source-over with alpha 1: the same result */
            nvg_render_set_scissor(c, (uint32_t)(i % 32) * 2, (uint32_t)(i / 32) * 2, 2, 2);
            const float t4[4] = { (float)(i % 32) / 31, (float)(i / 32) / 31, (float)(i & 7) / 7, 1 };
            tint(c, t4);
            CHECK(nvg_render_draw(c, NVG_PRIM_TRIANGLE, 0, 6, 1, 0) == 0);
        }
        nvg_render_end(c);
        struct nvg_render_stats st = nvg_render_stats(c);
        CHECK(st.draws == 1024);
        run(c);
        readback_rgba(rt, f, px);
        unsigned bad = 0;
        for (int i = 0; i < 1024; i++) {
            const float t4[4] = { (float)(i % 32) / 31, (float)(i / 32) / 31, (float)(i & 7) / 7, 1 };
            for (int k = 0; k < 4; k++) {
                int x = (i % 32) * 2 + (k & 1), y = (i / 32) * 2 + (k >> 1);
                if (!cnear(px[y * W + x], t4, f->tol)) bad++;
            }
        }
        checks++;
        if (bad) { failures++; fprintf(stderr, "FAIL composite %s many draws: %u of 4096 pixels wrong\n", f->name, bad); }
        printf("test_render: composite %s: load/clear/dont-care, %d blend modes, scissor/viewport per draw, 1024 draws: %s\n",
               f->name, 5, cmiss || bad ? "FAIL" : "ok");
        nvg_buffer_destroy(D, hb);
        for (int m = 0; m < 5; m++) nvg_render_pipeline_destroy(D, pm[m]);
    }
    nvg_buffer_destroy(D, vb);
}


/* ---- 14. CPU cost per draw (WindowServer: hundreds of draws a frame at 60-120 Hz) ------------------------------------ */
static double now_ns(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e9 + t.tv_nsec; }
/* ns per draw of encoding n draws as Core Animation does: a pipeline of three per draw, setVertexBytes (64 B of
 * transform), setFragmentBytes (16 B), a scissor, with or without a texture bound; the best of reps runs */
static double bench_draws(struct nvg_buffer *zero, int n, int reps, int with_texture, struct nvg_render_stats *stats)
{
    char why[200];
    struct nvg_texture *rt = mk_tex(BGRA8, VK_FORMAT_B8G8R8A8_UNORM, 1, NVG_TEX_USAGE_RENDER_TARGET);
    struct nvg_texture *src = mk_tex(BGRA8, VK_FORMAT_B8G8R8A8_UNORM, 1, NVG_TEX_USAGE_READ | NVG_TEX_USAGE_RENDER_TARGET);
    VkSamplerCreateInfo si = { VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO, NULL, 0, VK_FILTER_LINEAR, VK_FILTER_LINEAR,
                               VK_SAMPLER_MIPMAP_MODE_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
                               VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, 0, VK_FALSE, 1, VK_FALSE, VK_COMPARE_OP_NEVER, 0, 0,
                               VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK, VK_FALSE };
    VkSampler smp;
    CHECK(DF(CreateSampler)(nvg_device_vk(D), &si, NULL, &smp) == VK_SUCCESS);
    struct build_ctx bc[3] = { { SH.color, 0, { 0 } }, { SH.color, 0, { 0 } }, { SH.color, 0, { 0 } } };   /* the texture is bound, not sampled */
    struct nvg_render_pipeline *p[3];
    for (int m = 0; m < 3; m++) {
        struct nvg_render_pipeline_desc pd = color_desc(BGRA8);
        pd.color[0].blending = m > 0; pd.color[0].dst_rgb = pd.color[0].dst_alpha = m == 1 ? 5 : 1;
        CHECK(nvg_render_pipeline_create(D, &pd, build, &bc[m], &p[m], why, sizeof why) == 0);
    }
    struct vtx q[6];
    rect(q, -1, -1, 1, 1, 0.5f, 1, 1, 1, 1);
    struct nvg_buffer *vb = mkbuf(q, sizeof q);
    float xf[16] = { 1 };
    const float t4[4] = { 1, 1, 1, 1 };
    double best = INFINITY;
    for (int r = 0; r < reps; r++) {
        struct nvg_cmd *c = nvg_cmd_create(D, Q);
        struct nvg_render_pass_desc pp = pass1(rt, NVG_LOAD_CLEAR, CLEAR_BLACK);
        double t0 = now_ns();
        CHECK(nvg_render_begin(c, &pp, why, sizeof why) == 0);
        nvg_render_set_buffer(c, NVG_RENDER_STAGE_VERTEX, 0, vb, 0);
        nvg_render_set_buffer(c, NVG_RENDER_STAGE_VERTEX, 1, zero, 0);
        for (int i = 0; i < n; i++) {
            nvg_render_set_pipeline(c, p[i % 3]);
            nvg_render_set_bytes(c, NVG_RENDER_STAGE_VERTEX, 2, xf, sizeof xf);
            nvg_render_set_bytes(c, NVG_RENDER_STAGE_FRAGMENT, 0, t4, sizeof t4);
            nvg_render_set_scissor(c, (uint32_t)(i % 8) * 8, (uint32_t)(i / 8 % 8) * 8, 8, 8);
            if (with_texture) bind_tex(c, src, smp);
            nvg_render_draw(c, NVG_PRIM_TRIANGLE, 0, 6, 1, 0);
        }
        nvg_render_end(c);
        double dt = (now_ns() - t0) / n;
        if (stats) *stats = nvg_render_stats(c);
        if (dt < best) best = dt;
        run(c);
    }
    nvg_buffer_destroy(D, vb);
    for (int m = 0; m < 3; m++) nvg_render_pipeline_destroy(D, p[m]);
    DF(DeviceWaitIdle)(nvg_device_vk(D));
    DF(DestroySampler)(nvg_device_vk(D), smp, NULL);
    return best;
}
static void t_bench(struct nvg_buffer *zero, int reps)
{
    struct nvg_render_stats st;
    double plain = bench_draws(zero, 2000, reps, 0, NULL);
    double tex = bench_draws(zero, 2000, reps, 1, &st);
    printf("test_render: encode cost per draw (2000 draws, pipeline + setVertexBytes + setFragmentBytes + scissor): "
           "%.0f ns, with a texture bound %.0f ns (sets %llu, reused %llu, binds skipped %llu)\n", plain, tex,
           (unsigned long long)st.sets, (unsigned long long)st.sets_reused, (unsigned long long)st.binds_skipped);
}

/* B5: a render pipeline, the segment pools and a command buffer held across the loss on a rebuilt device (own device in
 * recover mode; the stand-in textures of this test are not the textures package's: they are made again by the test) */
static void make_shaders(void)
{
    VkShaderModuleCreateInfo mi = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, NULL, 0, sizeof render_vert_spv, render_vert_spv };
    CHECK(DF(CreateShaderModule)(nvg_device_vk(D), &mi, NULL, &SH.vert) == VK_SUCCESS);
    mi.codeSize = sizeof render_color_spv; mi.pCode = render_color_spv;
    CHECK(DF(CreateShaderModule)(nvg_device_vk(D), &mi, NULL, &SH.color) == VK_SUCCESS);
}
static void t_rebuild(void)
{
    char why[256];
    setenv("NVG_RECOVER", "1", 1); setenv("NVG_RECOVER_TEST", "1", 1);
    struct nvg_device_info info = { vkGetInstanceProcAddr, 0, 0, "test_render", NULL, 0 };
    D = nvg_device_create(&info, why, sizeof why);
    unsetenv("NVG_RECOVER"); unsetenv("NVG_RECOVER_TEST");
    if (!D || !D->recover) { printf("test_render: rebuild skipped (%s)\n", D ? "no external memory fd" : why); if (D) nvg_device_destroy(D); D = NULL; return; }
    gdpa = nvg_device_gdpa(D);
    nvg_dev_set_args_hook(D, NVG_EXT_TEXTURE, &HOOK);
    nvg_pq_set_image_lookup(nvg_device_queue(D), lookup, NULL);
    VkResult vr;
    Q = nvg_cq_create(nvg_device_queue(D), 0, &vr);
    make_shaders();
    const float zeros[2] = { 0, 0 };
    struct nvg_buffer *zero = mkbuf(zeros, sizeof zeros), *vb = mkbuf(TRI, sizeof TRI);
    RB = mkbuf(NULL, W * H * 4);
    struct build_ctx bc = { SH.color, 0, { 0 } };
    struct nvg_render_pipeline_desc pd = color_desc(RGBA8);
    struct nvg_render_pipeline *p = NULL;
    CHECK(nvg_render_pipeline_create(D, &pd, build, &bc, &p, why, sizeof why) == 0 && p);
    struct nvg_texture *rt = mk_tex(RGBA8, VK_FORMAT_R8G8B8A8_UNORM, 1, NVG_TEX_USAGE_RENDER_TARGET);
    uint32_t px[W * H];
    struct nvg_cb *hcb = NULL;
    for (int k = 0; p && k < 2; k++) {   /* the second one is held by the app across the loss */
        struct nvg_cmd *c = nvg_cmd_create(D, Q);
        struct nvg_render_pass_desc pp = pass1(rt, NVG_LOAD_CLEAR, CLEAR_BLACK);
        CHECK(nvg_render_begin(c, &pp, why, sizeof why) == 0);
        nvg_render_set_pipeline(c, p);
        bind_common(c, vb, zero);
        nvg_render_set_cull(c, NVG_CULL_NONE);
        CHECK(nvg_render_draw(c, NVG_PRIM_TRIANGLE, 0, 3, 1, 0) == 0);
        nvg_render_end(c);
        if (k == 0) { run(c); readback(rt, px); CHECK_PX(px, 32, 20, RED); continue; }
        hcb = nvg_cmd_cb(c); nvg_cb_retain(hcb);
        CHECK(nvg_cb_commit(hcb) == 0);
        nvg_cb_wait_completed(hcb);
        nvg_cmd_release(c);
    }
    /* the stand-ins go before the loss (the test's own images); the pipeline, buffers and pools stay */
    DF(DeviceWaitIdle)(nvg_device_vk(D));
    nvg_device_collect(D);
    free_texs();
    DF(DestroyShaderModule)(nvg_device_vk(D), SH.vert, NULL);   /* the frontal's modules end with the lost device */
    DF(DestroyShaderModule)(nvg_device_vk(D), SH.color, NULL);
    nvg_pq_test_lose(nvg_device_queue(D));
    const unsigned builds = bc.builds;
    const int rb = nvg_device_rebuild(D, why, sizeof why);
    printf("test_render: rebuild %d (%s)\n", rb, why);
    CHECK(rb == 0);
    if (!rb) {
        CHECK(p && nvg_render_pipeline_variant_count(p) == 0);
        make_shaders();   /* the frontal's shader modules are the app's functions made again on the new device */
        bc.frag = SH.color;
        rt = mk_tex(RGBA8, VK_FORMAT_R8G8B8A8_UNORM, 1, NVG_TEX_USAGE_RENDER_TARGET);
        struct nvg_cmd *c = nvg_cmd_create(D, Q);
        struct nvg_render_pass_desc pp = pass1(rt, NVG_LOAD_CLEAR, CLEAR_BLACK);
        CHECK(nvg_render_begin(c, &pp, why, sizeof why) == 0);
        nvg_render_set_pipeline(c, p);
        bind_common(c, vb, zero);
        nvg_render_set_cull(c, NVG_CULL_NONE);
        CHECK(nvg_render_draw(c, NVG_PRIM_TRIANGLE, 0, 3, 1, 0) == 0);
        nvg_render_end(c);
        run(c);
        readback(rt, px);
        CHECK_PX(px, 32, 20, RED);
        CHECK_PX(px, 20, 20, BLACK);
        CHECK(bc.builds == builds + 1 && nvg_render_pipeline_variant_count(p) == 1);
    }
    if (hcb) nvg_cb_release(hcb);
    nvg_render_pipeline_destroy(D, p);
    nvg_buffer_destroy(D, vb); nvg_buffer_destroy(D, zero); nvg_buffer_destroy(D, RB); RB = NULL;
    nvg_cq_destroy(Q); Q = NULL;
    DF(DeviceWaitIdle)(nvg_device_vk(D));
    nvg_device_collect(D);
    free_texs();
    DF(DestroyShaderModule)(nvg_device_vk(D), SH.vert, NULL);
    DF(DestroyShaderModule)(nvg_device_vk(D), SH.color, NULL);
    nvg_device_destroy(D); D = NULL;
}

int main(void)
{
    char why[256];
    /* Mesa's lavapipe keeps per-thread state of its rasterizer threads in globals of its own module, which the
     * loader unloads at vkDestroyInstance: LeakSanitizer then no longer sees the pointers and reports that state
     * (2 x 56 B, unsymbolized frames) as leaked. Keeping the module loaded leaves it reachable; elsewhere this is
     * a no-op. Nothing of nvg-core is involved (the same run reports nothing with the module kept). */
    (void)dlopen("libvulkan_lvp.so", RTLD_NOW | RTLD_NODELETE);
    struct nvg_device_info info = { vkGetInstanceProcAddr, 0, 0, "test_render", NULL, 0 };
    D = nvg_device_create(&info, why, sizeof why);
    if (!D) {
        printf("test_render: no Vulkan 1.3 device here (%s): render tests skipped\n", why);
        return 0;
    }
    gdpa = nvg_device_gdpa(D);
    printf("test_render: %s\n", nvg_device_caps(D)->props.deviceName);
    const VkDescriptorSetLayoutCreateInfo *sets[NVG_PIPELINE_SETS] = { NULL };
    const VkPushConstantRange *push = NULL;
    CHECK(nvg_render_layout(D, sets, &push) != VK_NULL_HANDLE && sets[0] && sets[1] && sets[2] && push);
    CHECK(sets[0]->pBindings[0].stageFlags == (VK_SHADER_STAGE_VERTEX_BIT | (nvg_device_caps(D)->mesh_layout ? VK_SHADER_STAGE_MESH_BIT_EXT : 0)) && sets[1]->pBindings[0].stageFlags == VK_SHADER_STAGE_FRAGMENT_BIT);
    nvg_dev_set_args_hook(D, NVG_EXT_TEXTURE, &HOOK);
    nvg_pq_set_image_lookup(nvg_device_queue(D), lookup, NULL);
    VkResult vr;
    Q = nvg_cq_create(nvg_device_queue(D), 0, &vr);
    CHECK(Q != NULL);
    VkShaderModuleCreateInfo mi = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, NULL, 0, sizeof render_vert_spv, render_vert_spv };
    CHECK(DF(CreateShaderModule)(nvg_device_vk(D), &mi, NULL, &SH.vert) == VK_SUCCESS);
    mi.codeSize = sizeof render_color_spv; mi.pCode = render_color_spv;
    CHECK(DF(CreateShaderModule)(nvg_device_vk(D), &mi, NULL, &SH.color) == VK_SUCCESS);
    mi.codeSize = sizeof render_tex_spv; mi.pCode = render_tex_spv;
    CHECK(DF(CreateShaderModule)(nvg_device_vk(D), &mi, NULL, &SH.tex) == VK_SUCCESS);
    mi.codeSize = sizeof render_vpidx_spv; mi.pCode = render_vpidx_spv;
    CHECK(DF(CreateShaderModule)(nvg_device_vk(D), &mi, NULL, &SH.vpidx) == VK_SUCCESS);
    const float zeros[2] = { 0, 0 };
    struct nvg_buffer *zero = mkbuf(zeros, sizeof zeros);
    RB = mkbuf(NULL, W * H * 4);

    t_triangle(zero);
    t_dynamic_stride(zero);
    t_mesh();
    t_mesh_object();
    t_depth_blend(zero);
    t_indexed();
    t_step_rate();
    t_no_color(zero);
    t_msaa(zero);
    t_stencil(zero);
    t_segments(zero);
    t_break(zero);
    t_visibility(zero);
    t_lenient(zero);
    t_viewports(zero);
    t_reset_state(zero);
    t_texture(zero);
    t_features(zero);
    t_refusals(zero);
    t_mismatch(zero);
    t_many(zero);
    t_composite(zero);
#ifdef NVG_RENDER_BENCH
    t_bench(zero, 7);
#else
    t_bench(zero, 1);   /* under the sanitizers: that it runs clean; the numbers come from bench_render.sh */
#endif

    CHECK(hookst.ends > 0);   /* the render encoder told the argument hooks it ended */
    nvg_buffer_destroy(D, zero);
    nvg_buffer_destroy(D, RB);
    if (RB8) nvg_buffer_destroy(D, RB8);
    nvg_cq_destroy(Q);
    DF(DeviceWaitIdle)(nvg_device_vk(D));
    nvg_device_collect(D);
    free_texs();
    DF(DestroyShaderModule)(nvg_device_vk(D), SH.vert, NULL);
    DF(DestroyShaderModule)(nvg_device_vk(D), SH.vpidx, NULL);
    DF(DestroyShaderModule)(nvg_device_vk(D), SH.color, NULL);
    DF(DestroyShaderModule)(nvg_device_vk(D), SH.tex, NULL);
    nvg_device_destroy(D);
    t_rebuild();
    printf("test_render: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
