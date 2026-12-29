/* SPDX-License-Identifier: GPL-3.0-only */
#define _GNU_SOURCE
/* CPU cost per command buffer on WindowServer's path, on the host (Mesa lavapipe: what counts is the relative cost of
 * nvg-core, the GPU work is kept tiny). One frame = what the frontal does for a typical compositor command buffer:
 *   nvg_cmd_create -> render encoder over a BGRA8 target (load) -> 20 draws (pipeline switch every 5 draws, vertex
 *   buffer offset, setVertexBytes and setFragmentBytes, fragment texture i % 10 and a sampler) -> endEncoding ->
 *   nvg_cmd_commit_hooks + completion handler + nvg_cb_commit -> nvg_cmd_release; the handler runs on the queue's
 *   completion thread. Frames in flight: 2 (the caller waits for frame i - 2 before encoding frame i).
 * It reports, per frame: the caller thread's CPU time (encode, commit), the CPU time of the threads nvg-core starts
 * (submit, completion, watchdog), the allocations and mutex locks made by nvg-core's own code (link-time wraps: only
 * calls from the objects linked here count, not the driver's), and the wall time from commit to the handler.
 *
 *   sh bench_frame.sh [frames]      (bench_frame.sh builds it with -O2, no sanitizers)
 *   sh bench_frame.sh --check       50 frames under ASan/UBSan and the validation layer, then the pixels of the last
 *                                   frame and the Vulkan calls per frame (test_pkg_frame.sh, run by test_core.sh) */
#include "nvg_render.h"
#include "nvg_device_internal.h"
#include "nvg_texture.h"
#include "nvg_texture_ext.h"
#include "nvg_args.h"
#include <dlfcn.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <vulkan/vulkan.h>
#include "testdata/test_render_spv.h"

/* ---- counting wraps (-Wl,--wrap=...): calls made by nvg-core's objects only ----------------------------------------- */
static _Atomic uint64_t n_alloc, n_free, n_lock;
void *__real_malloc(size_t); void *__real_calloc(size_t, size_t); void *__real_realloc(void *, size_t); void __real_free(void *);
int __real_pthread_mutex_lock(pthread_mutex_t *);
int __real_pthread_create(pthread_t *, const pthread_attr_t *, void *(*)(void *), void *);
void *__wrap_malloc(size_t n) { atomic_fetch_add_explicit(&n_alloc, 1, memory_order_relaxed); return __real_malloc(n); }
void *__wrap_calloc(size_t a, size_t b) { atomic_fetch_add_explicit(&n_alloc, 1, memory_order_relaxed); return __real_calloc(a, b); }
void *__wrap_realloc(void *p, size_t n) { atomic_fetch_add_explicit(&n_alloc, 1, memory_order_relaxed); return __real_realloc(p, n); }
void __wrap_free(void *p) { if (p) atomic_fetch_add_explicit(&n_free, 1, memory_order_relaxed); __real_free(p); }
int __wrap_pthread_mutex_lock(pthread_mutex_t *m) { atomic_fetch_add_explicit(&n_lock, 1, memory_order_relaxed); return __real_pthread_mutex_lock(m); }
static pthread_t threads[16]; static _Atomic int nthreads;
int __wrap_pthread_create(pthread_t *t, const pthread_attr_t *a, void *(*fn)(void *), void *arg)
{
    int r = __real_pthread_create(t, a, fn, arg);
    if (!r) { int i = atomic_fetch_add(&nthreads, 1); if (i < 16) threads[i] = *t; }
    return r;
}
static uint64_t ts_ns(const struct timespec *t) { return (uint64_t)t->tv_sec * 1000000000u + (uint64_t)t->tv_nsec; }
static uint64_t thread_ns(void) { struct timespec t; clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t); return ts_ns(&t); }
static uint64_t wall_ns(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return ts_ns(&t); }
static uint64_t core_threads_ns(uint64_t each[16])
{
    uint64_t s = 0;
    int n = atomic_load(&nthreads);
    for (int i = 0; i < n && i < 16; i++) {
        clockid_t id; struct timespec t;
        if (!pthread_getcpuclockid(threads[i], &id) && !clock_gettime(id, &t)) { s += ts_ns(&t); each[i] = ts_ns(&t); }
    }
    return s;
}

/* ---- Vulkan calls nvg-core makes (its vkGetInstanceProcAddr hands out counting wrappers of these) ------------------- */
#define VKCOUNTED(X) \
    X(AllocateDescriptorSets, VkResult, (VkDevice a, const VkDescriptorSetAllocateInfo *b, VkDescriptorSet *c), (a, b, c)) \
    X(UpdateDescriptorSets, void, (VkDevice a, uint32_t b, const VkWriteDescriptorSet *c, uint32_t e, const VkCopyDescriptorSet *f), (a, b, c, e, f)) \
    X(CmdBindDescriptorSets, void, (VkCommandBuffer a, VkPipelineBindPoint b, VkPipelineLayout c, uint32_t e, uint32_t f, const VkDescriptorSet *g, uint32_t h, const uint32_t *i), (a, b, c, e, f, g, h, i)) \
    X(CmdBindPipeline, void, (VkCommandBuffer a, VkPipelineBindPoint b, VkPipeline c), (a, b, c)) \
    X(CmdBindVertexBuffers, void, (VkCommandBuffer a, uint32_t b, uint32_t c, const VkBuffer *e, const VkDeviceSize *f), (a, b, c, e, f)) \
    X(CmdSetPrimitiveTopology, void, (VkCommandBuffer a, VkPrimitiveTopology b), (a, b)) \
    X(CmdSetScissor, void, (VkCommandBuffer a, uint32_t b, uint32_t c, const VkRect2D *e), (a, b, c, e)) \
    X(CmdPushConstants, void, (VkCommandBuffer a, VkPipelineLayout b, VkShaderStageFlags c, uint32_t e, uint32_t f, const void *g), (a, b, c, e, f, g)) \
    X(CmdDraw, void, (VkCommandBuffer a, uint32_t b, uint32_t c, uint32_t e, uint32_t f), (a, b, c, e, f)) \
    X(CmdPipelineBarrier2, void, (VkCommandBuffer a, const VkDependencyInfo *b), (a, b)) \
    X(AllocateCommandBuffers, VkResult, (VkDevice a, const VkCommandBufferAllocateInfo *b, VkCommandBuffer *c), (a, b, c)) \
    X(BeginCommandBuffer, VkResult, (VkCommandBuffer a, const VkCommandBufferBeginInfo *b), (a, b)) \
    X(QueueSubmit2, VkResult, (VkQueue a, uint32_t b, const VkSubmitInfo2 *c, VkFence e), (a, b, c, e)) \
    X(ResetCommandPool, VkResult, (VkDevice a, VkCommandPool b, VkCommandPoolResetFlags c), (a, b, c)) \
    X(ResetDescriptorPool, VkResult, (VkDevice a, VkDescriptorPool b, VkDescriptorPoolResetFlags c), (a, b, c))
enum {
#define X(n, r, p, a) VKC_##n,
    VKCOUNTED(X)
#undef X
    VKC_N };
static const char *vkc_name[VKC_N] = {
#define X(n, r, p, a) #n,
    VKCOUNTED(X)
#undef X
};
static _Atomic uint64_t vkc[VKC_N];
#define RET_VkResult return
#define RET_void
#define X(n, r, p, a) static PFN_vk##n real_##n; static r VKAPI_CALL count_##n p { atomic_fetch_add_explicit(&vkc[VKC_##n], 1, memory_order_relaxed); RET_##r real_##n a; }
VKCOUNTED(X)
#undef X
static PFN_vkGetDeviceProcAddr real_gdpa;
static PFN_vkVoidFunction VKAPI_CALL count_gdpa(VkDevice dev, const char *name)
{
    PFN_vkVoidFunction f = real_gdpa(dev, name);
    if (!f) return f;
#define X(n, r, p, a) if (!strcmp(name, "vk" #n)) { real_##n = (PFN_vk##n)f; return (PFN_vkVoidFunction)count_##n; }
    VKCOUNTED(X)
#undef X
    return f;
}
static PFN_vkVoidFunction VKAPI_CALL count_gipa(VkInstance inst, const char *name)
{
    PFN_vkVoidFunction f = vkGetInstanceProcAddr(inst, name);
    if (f && !strcmp(name, "vkGetDeviceProcAddr")) { real_gdpa = (PFN_vkGetDeviceProcAddr)f; return (PFN_vkVoidFunction)count_gdpa; }
    return f;
}

static struct nvg_device *D;
static PFN_vkGetDeviceProcAddr gdpa;
#define DF(name) ((PFN_vk##name)gdpa(nvg_device_vk(D), "vk" #name))
#define DIE(...) do { fprintf(stderr, "bench_frame: " __VA_ARGS__); fputc('\n', stderr); exit(1); } while (0)

static VkShaderModule vert, frag;
static VkResult build(void *ctx, const VkGraphicsPipelineCreateInfo *ci, const struct nvg_render_state *rs, VkPipeline *out,
                      char *why, size_t why_len)
{
    (void)ctx; (void)rs;
    VkPipelineShaderStageCreateInfo st[2] = {
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_VERTEX_BIT, vert, "main", NULL },
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_FRAGMENT_BIT, frag, "main", NULL } };
    VkGraphicsPipelineCreateInfo c = *ci;
    c.stageCount = 2; c.pStages = st;
    VkResult r = DF(CreateGraphicsPipelines)(nvg_device_vk(D), VK_NULL_HANDLE, 1, &c, NULL, out);
    if (r) snprintf(why, why_len, "vkCreateGraphicsPipelines %d", r);
    return r;
}
static struct nvg_render_pipeline *mk_pipeline(int blending)
{
    struct nvg_render_pipeline_desc p;
    memset(&p, 0, sizeof p);
    /* BGRA8; source-over when blending (One, OneMinusSourceAlpha) */
    p.color[0] = (struct nvg_render_color_desc){ 80, 0xf, blending, 0, 0, 1, 5, 1, 5 };
    p.samples = 1; p.rasterization = 1; p.has_fragment = 1;
    p.has_vertex_descriptor = 1;
    p.attr[0] = (struct nvg_vertex_attribute_desc){ 31, 0, 0 };
    p.attr[1] = (struct nvg_vertex_attribute_desc){ 31, 16, 0 };
    p.attr[2] = (struct nvg_vertex_attribute_desc){ 29, 0, 1 };
    p.layout[0] = (struct nvg_vertex_layout_desc){ 32, NVG_STEP_PER_VERTEX, 1 };
    p.layout[1] = (struct nvg_vertex_layout_desc){ 8, NVG_STEP_CONSTANT, 0 };
    struct nvg_render_pipeline *rp = NULL;
    char why[256];
    if (nvg_render_pipeline_create(D, &p, build, NULL, &rp, why, sizeof why)) DIE("pipeline: %s", why);
    return rp;
}
static struct nvg_texture *mk_tex(uint32_t w, uint32_t h, uint32_t usage)
{
    struct nvg_texture_desc td = { NVG_TEX_2D, 80, w, h, 1, 1, 1, 1, usage, NVG_STORAGE_PRIVATE, 0, 0 };
    struct nvg_texture *t = NULL;
    char why[256];
    if (nvg_texture_create(D, &td, &t, why, sizeof why)) DIE("texture: %s", why);
    return t;
}

/* a one-off command buffer, waited for */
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
struct fill { struct nvg_texture *t; struct nvg_buffer *b; uint32_t w, h; int to_buffer; };
static void rec_fill(struct nvg_cmd *c, void *arg)
{
    struct fill *f = arg;
    const uint32_t o[3] = { 0, 0, 0 }, sz[3] = { f->w, f->h, 1 };
    if (f->to_buffer) nvg_blit_texture_to_buffer(c, f->t, 0, 0, o, sz, f->b, 0, f->w * 4, f->w * f->h * 4);
    else nvg_blit_buffer_to_texture(c, f->b, 0, f->w * 4, f->w * f->h * 4, sz, f->t, 0, 0, o);
}

#define DRAWS 20
#define TEXTURES 10
#define IN_FLIGHT 2
struct frame { struct nvg_cb *cb; uint64_t t_commit; _Atomic uint64_t t_done; };
static _Atomic uint64_t lat_sum, lat_n;
static void on_completed(void *ctx, struct nvg_cb *cb)
{
    (void)cb;
    struct frame *f = ctx;
    uint64_t now = wall_ns();
    atomic_store(&f->t_done, now);
    atomic_fetch_add(&lat_sum, now - f->t_commit);
    atomic_fetch_add(&lat_n, 1);
}

struct scene {
    struct nvg_cq *q;
    struct nvg_render_pipeline *p[2];
    struct nvg_texture *rt, *tex[TEXTURES];
    struct nvg_sampler *smp;
    struct nvg_buffer *vb, *zero;
};
static const float SCALE = 1.0f, TINT[4] = { 1, 1, 1, 1 };

/* one compositor frame; returns the caller's CPU ns spent encoding (*enc) and committing (*com) */
static void frame(struct scene *s, struct frame *f, uint64_t *enc, uint64_t *com)
{
    uint64_t t0 = thread_ns();
    struct nvg_cmd *c = nvg_cmd_create(D, s->q);
    if (!c) DIE("nvg_cmd_create");
    struct nvg_render_pass_desc pd;
    memset(&pd, 0, sizeof pd);
    pd.color[0].texture = s->rt; pd.color[0].load = NVG_LOAD_LOAD; pd.color[0].store = NVG_STORE_STORE;
    char why[256];
    if (nvg_render_begin(c, &pd, why, sizeof why)) DIE("render begin: %s", why);
    nvg_render_set_viewport(c, 0, 0, 256, 256, 0, 1);
    for (int i = 0; i < DRAWS; i++) {
        if (i % 5 == 0) nvg_render_set_pipeline(c, s->p[(i / 5) & 1]);
        nvg_render_set_buffer(c, NVG_RENDER_STAGE_VERTEX, 0, s->vb, (uint64_t)(i % 4) * 6 * 32);
        nvg_render_set_buffer(c, NVG_RENDER_STAGE_VERTEX, 1, s->zero, 0);
        nvg_render_set_bytes(c, NVG_RENDER_STAGE_VERTEX, 2, &SCALE, sizeof SCALE);
        nvg_render_set_bytes(c, NVG_RENDER_STAGE_FRAGMENT, 0, TINT, sizeof TINT);
        nvg_stage_set_texture(c, NVG_LAYOUT_FRAGMENT, 0, s->tex[i % TEXTURES]);
        nvg_stage_set_sampler(c, NVG_LAYOUT_FRAGMENT, 0, s->smp);
        nvg_render_set_scissor(c, (uint32_t)(i % 4) * 64, 0, 64, 256);
        if (nvg_render_draw(c, NVG_PRIM_TRIANGLE, 0, 6, 1, 0)) DIE("draw: %s", nvg_cmd_error_text(c));
    }
    nvg_render_end(c);
    uint64_t t1 = thread_ns();
    struct nvg_cb *cb = nvg_cmd_cb(c);
    nvg_cb_retain(cb);
    nvg_cmd_commit_hooks(c);
    atomic_store(&f->t_done, 0);
    nvg_cb_on_completed(cb, on_completed, f);
    f->t_commit = wall_ns();
    if (nvg_cb_commit(cb)) DIE("commit");
    nvg_cmd_release(c);
    f->cb = cb;
    uint64_t t2 = thread_ns();
    *enc = t1 - t0; *com = t2 - t1;
}

int main(int argc, char **argv)
{
    /* --check: a few frames, then the pixels each texture should have left and the Vulkan calls a frame may make */
    int check = argc > 1 && !strcmp(argv[1], "--check");
    int frames = check ? 50 : argc > 1 ? atoi(argv[1]) : 2000;
    (void)dlopen("libvulkan_lvp.so", RTLD_NOW | RTLD_NODELETE);
    char why[256];
    struct nvg_device_info info = { count_gipa, 0, 0, "bench_frame", NULL, 0 };
    if (!(D = nvg_device_create(&info, why, sizeof why))) { printf("bench_frame: no Vulkan 1.3 device (%s)\n", why); return 0; }
    gdpa = nvg_device_gdpa(D);
    if (nvg_texture_package_init(D)) DIE("textures package");
    nvg_args_attach(D);
    VkShaderModuleCreateInfo mi = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, NULL, 0, sizeof render_vert_spv, render_vert_spv };
    if (DF(CreateShaderModule)(nvg_device_vk(D), &mi, NULL, &vert)) DIE("shader");
    mi.codeSize = sizeof render_tex_spv; mi.pCode = render_tex_spv;
    if (DF(CreateShaderModule)(nvg_device_vk(D), &mi, NULL, &frag)) DIE("shader");

    struct scene s;
    memset(&s, 0, sizeof s);
    VkResult vr;
    if (!(s.q = nvg_cq_create(nvg_device_queue(D), 0, &vr))) DIE("queue %d", vr);
    s.p[0] = mk_pipeline(0); s.p[1] = mk_pipeline(1);
    s.rt = mk_tex(256, 256, NVG_TEX_USAGE_RENDER_TARGET | NVG_TEX_USAGE_READ);
    for (int i = 0; i < TEXTURES; i++) s.tex[i] = mk_tex(64, 64, NVG_TEX_USAGE_READ);
    struct nvg_sampler_desc sd = { 1, 1, 0, 1, 0, 0, 0, 0, 1, 0, 1000, 0, 0, 0, 0 };
    if (nvg_sampler_from_metal(D, &sd, &s.smp, why, sizeof why)) DIE("sampler: %s", why);
    if (nvg_buffer_create(D, 4 * 6 * 32, NVG_STORAGE_SHARED, &s.vb) || nvg_buffer_create(D, 16, NVG_STORAGE_SHARED, &s.zero)) DIE("buffers");
    float *v = s.vb->contents;
    for (int q = 0; q < 4; q++) {
        float x0 = -1 + q * 0.5f, x1 = x0 + 0.5f;
        const float quad[6][2] = { { x0, 1 }, { x1, 1 }, { x1, -1 }, { x0, 1 }, { x1, -1 }, { x0, -1 } };
        for (int k = 0; k < 6; k++) {
            float *o = v + (q * 6 + k) * 8;
            o[0] = quad[k][0]; o[1] = quad[k][1]; o[2] = 0.5f; o[3] = 1; o[4] = o[5] = o[6] = o[7] = 1;
        }
    }
    memset(s.zero->contents, 0, 16);
    /* texture i is one color (BGRA8 in memory: b, g, r, a), the target black */
    struct nvg_buffer *px;
    if (nvg_buffer_create(D, 256 * 256 * 4, NVG_STORAGE_SHARED, &px)) DIE("buffer");
    for (int i = 0; i < TEXTURES; i++) {
        uint32_t col = 0xff000000u | (uint32_t)(i * 25) << 16 | (uint32_t)(250 - i * 25) << 8 | (uint32_t)(i * 7);
        for (int k = 0; k < 64 * 64; k++) ((uint32_t *)px->contents)[k] = col;
        struct fill f = { s.tex[i], px, 64, 64, 0 };
        run_once(s.q, rec_fill, &f);
    }
    memset(px->contents, 0, 256 * 256 * 4);
    { struct fill f = { s.rt, px, 256, 256, 0 }; run_once(s.q, rec_fill, &f); }

    struct frame fr[IN_FLIGHT];
    memset(fr, 0, sizeof fr);
    int warm = frames / 10 + 10;
    uint64_t enc = 0, com = 0, w_enc, w_com, a0 = 0, f0 = 0, l0 = 0, th0 = 0, wall0 = 0, encmax = 0, commax = 0;
    uint64_t each0[16] = { 0 }, vkc0[VKC_N] = { 0 };
    uint64_t *per = calloc((size_t)frames, sizeof *per);
    for (int i = 0; i < warm + frames; i++) {
        if (i == warm) {
            a0 = atomic_load(&n_alloc); f0 = atomic_load(&n_free); l0 = atomic_load(&n_lock);
            th0 = core_threads_ns(each0); wall0 = wall_ns();
            atomic_store(&lat_sum, 0); atomic_store(&lat_n, 0);
            for (int k = 0; k < VKC_N; k++) vkc0[k] = atomic_load(&vkc[k]);
        }
        struct frame *f = &fr[i % IN_FLIGHT];
        if (f->cb) {
            nvg_cb_wait_completed(f->cb);
            if (nvg_cb_status(f->cb) != NVG_CB_COMPLETED) DIE("frame %d failed", i);
            nvg_cb_release(f->cb); f->cb = NULL;
        }
        frame(&s, f, &w_enc, &w_com);
        if (i >= warm) {
            enc += w_enc; com += w_com;
            if (w_enc > encmax) encmax = w_enc;
            if (w_com > commax) commax = w_com;
            per[i - warm] = w_enc + w_com;
        }
    }
    for (int i = 0; i < IN_FLIGHT; i++) if (fr[i].cb) { nvg_cb_wait_completed(fr[i].cb); nvg_cb_release(fr[i].cb); }
    uint64_t each1[16] = { 0 };
    uint64_t wall = wall_ns() - wall0, th = core_threads_ns(each1) - th0;
    uint64_t allocs = atomic_load(&n_alloc) - a0, frees = atomic_load(&n_free) - f0, locks = atomic_load(&n_lock) - l0;
    /* median of the caller's CPU per frame */
    for (int i = 1; i < frames; i++) { uint64_t x = per[i]; int j = i - 1; while (j >= 0 && per[j] > x) { per[j + 1] = per[j]; j--; } per[j + 1] = x; }
    double F = frames;
    printf("bench_frame: %s, %d frames of %d draws / %d textures, %d in flight\n", nvg_device_caps(D)->props.deviceName,
           frames, DRAWS, TEXTURES, IN_FLIGHT);
    printf("  caller CPU per frame: encode %.1f us + commit %.1f us = %.1f us (median %.1f us, max encode %.1f us, max commit %.1f us)\n",
           enc / F / 1e3, com / F / 1e3, (enc + com) / F / 1e3, per[frames / 2] / 1e3, encmax / 1e3, commax / 1e3);
    printf("  nvg-core threads CPU per frame (submit + completion + watchdog): %.1f us\n", th / F / 1e3);
    printf("   ");
    for (int i = 0; i < atomic_load(&nthreads) && i < 16; i++) printf(" thread %d %.1f us", i, (each1[i] - each0[i]) / F / 1e3);
    printf("\n");
    printf("  total nvg-side CPU per frame: %.1f us\n", (enc + com + th) / F / 1e3);
    printf("  per frame: %.1f allocations, %.1f frees, %.1f mutex locks (nvg-core's own calls)\n", allocs / F, frees / F, locks / F);
    printf("  commit -> completed handler: %.1f us average (lavapipe executes the frame on the CPU); wall %.1f us per frame\n",
           atomic_load(&lat_n) ? (double)atomic_load(&lat_sum) / (double)atomic_load(&lat_n) / 1e3 : 0.0, wall / F / 1e3);
    printf("  Vulkan calls per frame:");
    uint64_t vtot = 0;
    for (int k = 0; k < VKC_N; k++) { uint64_t v = atomic_load(&vkc[k]) - vkc0[k]; vtot += v; if (v) printf(" %s %.1f", vkc_name[k], v / F); }
    printf(" (counted ones: %.1f)\n", vtot / F);
    int bad = 0;
    if (check) {
        /* the last draw over quad q (x 64q..64q+63) is draw 16 + q, with texture (16 + q) % 10 */
        struct fill f = { s.rt, px, 256, 256, 1 };
        run_once(s.q, rec_fill, &f);
        for (int q = 0; q < 4; q++) {
            int i = (16 + q) % TEXTURES;
            uint32_t want = 0xff000000u | (uint32_t)(i * 25) << 16 | (uint32_t)(250 - i * 25) << 8 | (uint32_t)(i * 7);
            uint32_t got = ((uint32_t *)px->contents)[128 * 256 + q * 64 + 32];
            if (got != want) { printf("FAIL quad %d: pixel %08x, want %08x (texture %d)\n", q, got, want, i); bad++; }
        }
        /* per frame: one argument set per distinct (stage, bindings) — the vertex stage's and the 10 textures' —,
         * written in one update each, and the heap bound once */
        struct { int k; double max; } want[] = { { VKC_AllocateDescriptorSets, 11 }, { VKC_UpdateDescriptorSets, 11 },
                                                  { VKC_CmdBindDescriptorSets, 41 }, { VKC_CmdDraw, 20 } };
        for (unsigned k = 0; k < sizeof want / sizeof *want; k++) {
            double v = (double)(atomic_load(&vkc[want[k].k]) - vkc0[want[k].k]) / F;
            if (v > want[k].max) { printf("FAIL %s: %.1f per frame, at most %.0f\n", vkc_name[want[k].k], v, want[k].max); bad++; }
        }
        printf("bench_frame --check: %s\n", bad ? "FAIL" : "pixels and calls per frame as expected");
    }
    nvg_buffer_destroy(D, px);
    printf("BENCH_FRAME cpu_us=%.1f\n", (enc + com + th) / F / 1e3);
    free(per);

    nvg_buffer_destroy(D, s.vb); nvg_buffer_destroy(D, s.zero);
    nvg_sampler_destroy(D, s.smp);
    for (int i = 0; i < TEXTURES; i++) nvg_texture_destroy(D, s.tex[i]);
    nvg_texture_destroy(D, s.rt);
    nvg_render_pipeline_destroy(D, s.p[0]); nvg_render_pipeline_destroy(D, s.p[1]);
    nvg_cq_destroy(s.q);
    DF(DeviceWaitIdle)(nvg_device_vk(D));
    nvg_device_collect(D);
    DF(DestroyShaderModule)(nvg_device_vk(D), vert, NULL);
    DF(DestroyShaderModule)(nvg_device_vk(D), frag, NULL);
    nvg_device_destroy(D);
    return bad != 0;
}
