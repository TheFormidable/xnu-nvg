/* SPDX-License-Identifier: GPL-3.0-only */
#ifdef __linux__
#define _GNU_SOURCE   /* mremap, MAP_FIXED_NOREPLACE: the facade's part of a rebuild, done here for lavapipe's memfd memory */
#else
#define _POSIX_C_SOURCE 200809L
#endif
/* Host test of nvg_device on a CPU Vulkan implementation (Mesa lavapipe through the Khronos loader: the test's own
 * choice; NVGMetal takes the driver's vkGetInstanceProcAddr from nvg_runtime_vk and never a loader). The kernel is a
 * SPIR-V stand-in that reads exactly what an air2nvvm kernel reads (testdata/device_kernel.comp), so the address
 * table, setBytes, the push words and the edge regions of dispatchThreads are checked thread by thread.
 * Without any Vulkan 1.3 device the test says so and passes (the CI images have none); test_core.sh installs none. */
#include "nvg_device_internal.h"
#include <stdatomic.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <vulkan/vulkan.h>
#include "testdata/test_device_spv.h"

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

/* ---- regions (pure) ---------------------------------------------------------------------------------------------- */
static void regions(void)
{
    struct nvg_region r[8];
    uint32_t t1[3] = { 1000, 1, 1 }, g1[3] = { 64, 1, 1 };
    unsigned n = nvg_dispatch_regions(t1, g1, r);
    CHECK(n == 2);
    CHECK(r[0].local[0] == 64 && r[0].groups[0] == 15 && r[0].thread_base[0] == 0);
    CHECK(r[1].local[0] == 40 && r[1].groups[0] == 1 && r[1].thread_base[0] == 960 && r[1].group_base[0] == 15);
    uint32_t t2[3] = { 37, 23, 3 }, g2[3] = { 8, 4, 2 };
    n = nvg_dispatch_regions(t2, g2, r);
    CHECK(n == 8);
    uint64_t covered = 0;
    for (unsigned i = 0; i < n; i++)
        covered += (uint64_t)r[i].local[0] * r[i].groups[0] * r[i].local[1] * r[i].groups[1] * r[i].local[2] * r[i].groups[2];
    CHECK(covered == 37ull * 23 * 3);
    uint32_t t3[3] = { 64, 64, 1 }, g3[3] = { 8, 8, 1 };
    CHECK(nvg_dispatch_regions(t3, g3, r) == 1 && r[0].groups[0] == 8 && r[0].groups[1] == 8);
    uint32_t t4[3] = { 5, 1, 1 }, g4[3] = { 64, 1, 1 };   /* smaller than one threadgroup: only the edge */
    CHECK(nvg_dispatch_regions(t4, g4, r) == 1 && r[0].local[0] == 5 && r[0].group_base[0] == 0);
    uint32_t t5[3] = { 0, 1, 1 };
    CHECK(nvg_dispatch_regions(t5, g4, r) == 0);
    uint32_t w[12], total[3] = { 16, 1, 1 };
    n = nvg_dispatch_regions(t1, g1, r);
    nvg_dispatch_push(&r[1], t1, total, w);
    CHECK(w[0] == 1000 && w[3] == 960 && w[6] == 15 && w[9] == 16 && w[1] == 1 && w[10] == 1);
}

/* ---- the kernel as a pipeline (what nvg_shader_compute_pipeline is in NVGMetal) ------------------------------------- */
struct build_ctx { struct nvg_device *d; VkShaderModule module; unsigned builds; };
static VkResult build(void *ctx, VkPipelineLayout layout, const uint32_t local[3], const uint32_t tg[NVG_TG_SLOTS], VkPipeline *out)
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
    b->builds++;
    return create(dev, VK_NULL_HANDLE, 1, &ci, NULL, out);
}

static struct nvg_buffer *mk(struct nvg_device *d, uint64_t len, uint32_t storage)
{
    struct nvg_buffer *b = NULL;
    int r = nvg_buffer_create(d, len, storage, &b);
    CHECK(r == 0 && b);
    return b;
}

static int run(struct nvg_device *d, struct nvg_cq *q, struct nvg_cmd *c)
{
    (void)d; (void)q;
    CHECK(nvg_cmd_error(c) == 0);
    if (nvg_cmd_error(c)) fprintf(stderr, "  %s\n", nvg_cmd_error_text(c));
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

static void drop_queue(void *ctx, struct nvg_cb *cb) { (void)cb; nvg_cq_destroy(ctx); }

static void device_tests(struct nvg_device *d)
{
    const struct nvg_device_caps *caps = nvg_device_caps(d);
    printf("device: %s, api 0x%x, pipeline_binary %u, memory_fd %u, semaphore_fd %u, max threads/group %u, threadgroup memory %u\n",
           caps->props.deviceName, caps->props.apiVersion, caps->pipeline_binary, caps->external_memory_fd,
           caps->external_semaphore_fd, caps->max_threads_per_group, caps->max_threadgroup_memory);
    VkResult vr;
    struct nvg_cq *q = nvg_cq_create(nvg_device_queue(d), 0, &vr);
    CHECK(q != NULL);

    /* buffers */
    struct nvg_buffer *in = mk(d, 4096 * 4, NVG_STORAGE_SHARED), *out = mk(d, 4096 * 4, NVG_STORAGE_SHARED),
                      *info = mk(d, 4096 * 16, NVG_STORAGE_SHARED), *priv = mk(d, 4096 * 4, NVG_STORAGE_PRIVATE);
    CHECK(in->contents && out->contents && !priv->contents);
    CHECK(in->address && out->address && in->address != out->address && priv->address);
    int zero = 1;
    for (int i = 0; i < 4096; i++) zero &= ((uint32_t *)out->contents)[i] == 0;
    CHECK(zero);
    struct nvg_buffer_stats st = nvg_buffer_stats(d);
    CHECK(st.live == 4 && st.parked == 0);
    uint64_t rs = 0, ra = 0;
    CHECK(nvg_buffer_requirements(d, 1000, &rs, &ra) == 0 && rs >= 1000 && ra && !(ra & (ra - 1)));
    uint32_t *src = in->contents;
    for (uint32_t i = 0; i < 4096; i++) src[i] = i * 7 + 1;

    /* kernel */
    PFN_vkCreateShaderModule csm = (PFN_vkCreateShaderModule)nvg_device_gdpa(d)(nvg_device_vk(d), "vkCreateShaderModule");
    PFN_vkDestroyShaderModule dsm = (PFN_vkDestroyShaderModule)nvg_device_gdpa(d)(nvg_device_vk(d), "vkDestroyShaderModule");
    struct build_ctx bc = { d, VK_NULL_HANDLE, 0 };
    VkShaderModuleCreateInfo mi = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, NULL, 0, sizeof device_kernel_spv, device_kernel_spv };
    CHECK(csm(nvg_device_vk(d), &mi, NULL, &bc.module) == VK_SUCCESS);
    struct nvg_kernel *k = nvg_kernel_create(d, build, &bc, 0);
    CHECK(k != NULL);
    uint32_t too_big[3] = { caps->max_threads_per_group + 1, 1, 1 };
    VkPipeline p;
    CHECK(nvg_kernel_variant(k, too_big, NULL, &p) == VK_ERROR_FEATURE_NOT_PRESENT);
    uint32_t tg_over[NVG_TG_SLOTS] = { 0 }, l1[3] = { 1, 1, 1 };
    tg_over[3] = caps->max_threadgroup_memory + 16;
    CHECK(nvg_kernel_variant(k, l1, tg_over, &p) == VK_ERROR_FEATURE_NOT_PRESENT);
    CHECK(bc.builds == 0);

    /* 1. dispatchThreads 1000 x 1 with threadgroups of 64: 15 full groups and an edge group of 40 */
    struct nvg_cmd *c = nvg_cmd_create(d, q);
    CHECK(c != NULL);
    CHECK(nvg_compute_begin(c) == 0);
    nvg_compute_set_kernel(c, k);
    nvg_compute_set_buffer(c, 0, in, 0);
    nvg_compute_set_buffer(c, 1, out, 0);
    uint32_t ma[2] = { 3, 5 };
    CHECK(nvg_compute_set_bytes(c, 2, ma, sizeof ma) == 0);
    nvg_compute_set_buffer(c, 3, info, 0);
    uint32_t t1[3] = { 1000, 1, 1 }, g1[3] = { 64, 1, 1 };
    CHECK(nvg_compute_dispatch_threads(c, t1, g1) == 0);
    nvg_compute_end(c);
    run(d, q, c);
    uint32_t *o = out->contents, *inf = info->contents;
    int good = 1, edge = 1;
    for (uint32_t i = 0; i < 1000; i++) {
        good &= o[i] == src[i] * 3 + 5;
        uint32_t want_tg = i < 960 ? 64 : 40;
        edge &= inf[4 * i] == (want_tg | 1u << 16) && (inf[4 * i + 1] & 0xffff) == i / 64 && inf[4 * i + 2] == (16 | 1u << 16) &&
                inf[4 * i + 3] == (1000 | 1u << 16);
    }
    CHECK(good); CHECK(edge);
    CHECK(o[1000] == 0);                                   /* nothing past the grid */
    CHECK(nvg_kernel_variant_count(k) == 2 && bc.builds == 2);

    /* 1b. C-066: setBuffer:offset: with an offset below every descriptor alignment (4 bytes, one element): the kernel's
     * writes land from that byte on, nothing rounded down, the word before it untouched */
    {
        memset(out->contents, 0xee, 4096 * 4);
        c = nvg_cmd_create(d, q);
        nvg_compute_begin(c);
        nvg_compute_set_kernel(c, k);
        nvg_compute_set_buffer(c, 0, in, 0);
        nvg_compute_set_buffer(c, 1, out, 4);
        CHECK(nvg_compute_set_bytes(c, 2, ma, sizeof ma) == 0);
        nvg_compute_set_buffer(c, 3, info, 0);
        uint32_t t1b[3] = { 100, 1, 1 };
        CHECK(nvg_compute_dispatch_threads(c, t1b, g1) == 0);
        nvg_compute_end(c);
        run(d, q, c);
        int at = o[0] == 0xeeeeeeeeu && o[101] == 0xeeeeeeeeu;
        for (uint32_t i = 0; i < 100; i++) at &= o[1 + i] == src[i] * 3 + 5;
        CHECK(at);
    }

    /* 2. a 2D grid 37 x 23 with 8 x 4 groups (four regions), then dispatchThreadgroups on the same buffers */
    memset(out->contents, 0, 4096 * 4);
    c = nvg_cmd_create(d, q);
    nvg_compute_begin(c);
    nvg_compute_set_kernel(c, k);
    nvg_compute_set_buffer(c, 0, in, 0);
    nvg_compute_set_buffer(c, 1, out, 0);
    uint32_t mb[2] = { 2, 9 };
    nvg_compute_set_bytes(c, 2, mb, sizeof mb);
    nvg_compute_set_buffer(c, 3, info, 0);
    uint32_t t2[3] = { 37, 23, 1 }, g2[3] = { 8, 4, 1 };
    CHECK(nvg_compute_dispatch_threads(c, t2, g2) == 0);
    nvg_compute_end(c);
    run(d, q, c);
    good = 1; edge = 1;
    for (uint32_t y = 0; y < 23; y++)
        for (uint32_t x = 0; x < 37; x++) {
            uint32_t i = x + 37 * y;
            good &= o[i] == src[i] * 2 + 9;
            uint32_t wx = x < 32 ? 8 : 5, wy = y < 20 ? 4 : 3;
            edge &= inf[4 * i] == (wx | wy << 16) && inf[4 * i + 1] == ((x / 8) | (y / 4) << 16) && inf[4 * i + 2] == (5 | 6u << 16);
        }
    CHECK(good); CHECK(edge);
    CHECK(o[37 * 23] == 0);

    /* 2b. more groups than maxComputeWorkGroupCount in y (K1: MetalTest bigGrid, 2 x 70000 groups wrote only 4464 rows) */
    {
        struct nvg_buffer *bi = mk(d, 140000 * 4, NVG_STORAGE_SHARED), *bo = mk(d, 140000 * 4, NVG_STORAGE_SHARED),
                          *bf = mk(d, 140000 * 16, NVG_STORAGE_SHARED);
        for (uint32_t i = 0; i < 140000; i++) ((uint32_t *)bi->contents)[i] = i * 5 + 3;
        c = nvg_cmd_create(d, q);
        nvg_compute_begin(c);
        nvg_compute_set_kernel(c, k);
        nvg_compute_set_buffer(c, 0, bi, 0);
        nvg_compute_set_buffer(c, 1, bo, 0);
        uint32_t mc[2] = { 2, 7 };
        nvg_compute_set_bytes(c, 2, mc, sizeof mc);
        nvg_compute_set_buffer(c, 3, bf, 0);
        uint32_t big[3] = { 2, 70000, 1 }, one3[3] = { 1, 1, 1 };
        CHECK(nvg_compute_dispatch_groups(c, big, one3) == 0);
        nvg_compute_end(c);
        run(d, q, c);
        uint32_t *bov = bo->contents, *bfv = bf->contents;
        int bg = 1, bp = 1;
        for (uint32_t i = 0; i < 140000; i++) {
            bg &= bov[i] == (i * 5 + 3) * 2 + 7;
            bp &= (bfv[4 * i + 1] & 0xffff) == i % 2 && (bfv[4 * i + 1] >> 16) == ((i / 2) & 0xffff);
        }
        CHECK(bg); CHECK(bp);
        nvg_buffer_destroy(d, bi); nvg_buffer_destroy(d, bo); nvg_buffer_destroy(d, bf);
    }

    /* 3. serial hazards: dispatch A writes out from in; dispatch B reads out (as buffer 0) into priv, a blit copies priv
     *    back into in's second half; a fill and a copy in another command buffer, all checked at the end */
    c = nvg_cmd_create(d, q);
    nvg_compute_begin(c);
    nvg_compute_set_kernel(c, k);
    nvg_compute_set_buffer(c, 0, in, 0);
    nvg_compute_set_buffer(c, 1, out, 0);
    uint32_t m1[2] = { 1, 1 };
    nvg_compute_set_bytes(c, 2, m1, sizeof m1);
    nvg_compute_set_buffer(c, 3, NULL, 0);
    uint32_t g64[3] = { 64, 1, 1 }, n16[3] = { 16, 1, 1 };
    CHECK(nvg_compute_dispatch_groups(c, n16, g64) == 0);      /* out = in + 1 (1024 threads) */
    nvg_compute_set_buffer(c, 0, out, 0);
    nvg_compute_set_buffer(c, 1, priv, 0);
    uint32_t m2[2] = { 2, 0 };
    nvg_compute_set_bytes(c, 2, m2, sizeof m2);
    CHECK(nvg_compute_dispatch_groups(c, n16, g64) == 0);      /* priv = out * 2 */
    nvg_compute_end(c);
    CHECK(nvg_blit_copy_buffer(c, priv, 0, in, 2048 * 4, 1024 * 4) == 0);
    run(d, q, c);
    good = 1;
    for (uint32_t i = 0; i < 1024; i++) good &= src[2048 + i] == (i * 7 + 1 + 1) * 2;
    CHECK(good);
    c = nvg_cmd_create(d, q);
    CHECK(nvg_blit_fill_buffer(c, priv, 0, 4096 * 4, 0xab) == 0);
    CHECK(nvg_blit_copy_buffer(c, priv, 16, out, 0, 64) == 0);
    run(d, q, c);
    good = 1;
    for (uint32_t i = 0; i < 16; i++) good &= o[i] == 0xababababu;
    CHECK(good);

    /* 4. refused uses are errors of the command buffer, not crashes */
    c = nvg_cmd_create(d, q);
    CHECK(nvg_blit_fill_buffer(c, priv, 2, 4, 0) == -1 && nvg_cmd_error(c) == -1);
    nvg_cmd_release(c);                                         /* never committed: its chunks come back */
    c = nvg_cmd_create(d, q);
    nvg_compute_begin(c);
    uint32_t one[3] = { 1, 1, 1 };
    CHECK(nvg_compute_dispatch_threads(c, one, one) == -1 && nvg_cmd_error_text(c));
    nvg_compute_end(c);
    nvg_cmd_release(c);

    /* 5. many dispatches: more table and setBytes data than one upload chunk, several command buffers in flight, and
     *    buffers destroyed while the GPU may still use them (parked, then released) */
    struct nvg_cb *fly[4];
    for (int b = 0; b < 4; b++) {
        c = nvg_cmd_create(d, q);
        nvg_compute_begin(c);
        nvg_compute_set_kernel(c, k);
        nvg_compute_set_buffer(c, 0, in, 0);
        nvg_compute_set_buffer(c, 1, out, 0);
        nvg_compute_set_buffer(c, 3, NULL, 0);
        uint32_t t[3] = { 64, 1, 1 };
        for (uint32_t i = 0; i < 1200; i++) {
            uint32_t m[2] = { 1, i + 1000u * (uint32_t)b };
            nvg_compute_set_bytes(c, 2, m, sizeof m);
            nvg_compute_set_offset(c, 1, 0);
            nvg_compute_dispatch_threads(c, t, g64);
        }
        nvg_compute_end(c);
        CHECK(nvg_cmd_error(c) == 0);
        fly[b] = nvg_cmd_cb(c);
        nvg_cb_retain(fly[b]);
        CHECK(nvg_cb_commit(fly[b]) == 0);
        nvg_cmd_release(c);
    }
    struct nvg_buffer *tmp = mk(d, 1 << 20, NVG_STORAGE_PRIVATE);
    c = nvg_cmd_create(d, q);
    nvg_blit_fill_buffer(c, tmp, 0, 1 << 20, 1);
    struct nvg_cb *last = nvg_cmd_cb(c);
    nvg_cb_retain(last);
    nvg_cb_commit(last);
    nvg_cmd_release(c);
    nvg_buffer_destroy(d, tmp);                                 /* in flight: parked */
    for (int b = 0; b < 4; b++) { nvg_cb_wait_completed(fly[b]); CHECK(nvg_cb_status(fly[b]) == NVG_CB_COMPLETED); nvg_cb_release(fly[b]); }
    nvg_cb_wait_completed(last);
    nvg_cb_release(last);
    good = 1;
    for (uint32_t i = 0; i < 64; i++) good &= o[i] == src[i] + 1199 + 3000;   /* the last dispatch of the last buffer */
    CHECK(good);
    nvg_device_collect(d);
    st = nvg_buffer_stats(d);
    CHECK(st.live == 4 && st.parked == 0);

    nvg_buffer_destroy(d, in); nvg_buffer_destroy(d, out); nvg_buffer_destroy(d, info); nvg_buffer_destroy(d, priv);
    nvg_kernel_destroy(d, k);
    nvg_device_collect(d);
    st = nvg_buffer_stats(d);
    CHECK(st.live == 0 && st.parked == 0);
    dsm(nvg_device_vk(d), bc.module, NULL);
    nvg_cq_destroy(q);

    /* the last reference to a queue dropped inside a completion handler of its own command buffer (an MTLCommandQueue
     * released by the app while its last command buffer runs): the queue outlives the handler (ASan checks it) */
    struct nvg_cq *q2 = nvg_cq_create(nvg_device_queue(d), 0, &vr);
    c = nvg_cmd_create(d, q2);
    struct nvg_cb *cb2 = nvg_cmd_cb(c);
    CHECK(nvg_cb_on_completed(cb2, drop_queue, q2) == 0);
    struct nvg_buffer *tq = mk(d, 4096, NVG_STORAGE_SHARED);
    nvg_blit_fill_buffer(c, tq, 0, 4096, 7);
    CHECK(nvg_cb_commit(cb2) == 0);
    nvg_cmd_release(c);
    nvg_device_collect(d);
    for (int i = 0; i < 1000 && ((uint8_t *)tq->contents)[4095] != 7; i++) {
        struct timespec ts = { 0, 1000000 }; nanosleep(&ts, NULL);
    }
    CHECK(((uint8_t *)tq->contents)[4095] == 7);
    nvg_buffer_destroy(d, tq);
}

/* the packages' extension points (nvg_device_internal.h) */
static int ext_made, ext_destroyed, cmd_ext_made, cmd_ext_freed, deferred_ran;
/* a release that defers another, as a texture's does (heap index, root): the chain must run flat, not nested */
static int chain_left, chain_depth, chain_max, chain_ran;
static void chain_fn(struct nvg_device *d, void *arg)
{
    (void)arg;
    if (++chain_depth > chain_max) chain_max = chain_depth;
    chain_ran++;
    if (chain_left > 0) { chain_left--; (void)nvg_dev_defer_fn(d, chain_fn, NULL); }
    chain_depth--;
}
static void *ext_make(struct nvg_device *d) { (void)d; ext_made++; return malloc(16); }
static void ext_destroy(struct nvg_device *d, void *e)
{
    /* runs without d->mu: memory can be freed from here */
    struct nvg_allocation al;
    CHECK(nvg_dev_alloc_memory(d, nvg_dev_storage_type(d, NVG_STORAGE_PRIVATE), 4096, 256, &al, NULL) == 0);
    nvg_dev_free_memory(d, &al);
    ext_destroyed++; free(e);
}
static void *cmd_ext_make(struct nvg_cmd *c) { (void)c; cmd_ext_made++; return malloc(8); }
static void cmd_ext_free(struct nvg_cmd *c, void *e) { (void)c; cmd_ext_freed++; free(e); }
static void deferred(struct nvg_device *d, void *arg)
{
    nvg_dev_free_memory(d, arg);   /* takes d->mu: proves the release runs without it */
    free(arg);
    deferred_ran++;
}
static int prepared, ended, committed;
static int hook_prepare(struct nvg_cmd *c, int stage, VkCommandBuffer cb, VkPipelineLayout layout, VkPipelineBindPoint bp)
{
    (void)c; CHECK(stage == NVG_LAYOUT_COMPUTE && cb && layout && bp == VK_PIPELINE_BIND_POINT_COMPUTE);
    prepared++; return 0;
}
static void hook_end(struct nvg_cmd *c) { (void)c; ended++; }
static const struct nvg_args_hook test_hook = { .prepare = hook_prepare, .encoder_end = hook_end };
static int on_commit(struct nvg_cmd *c, void *arg) { (void)c; committed += *(int *)arg; return 0; }
static int dev_commits;
static int dev_commit(struct nvg_cmd *c) { (void)c; dev_commits++; return 0; }
static int on_commit_fail(struct nvg_cmd *c, void *arg) { (void)arg; nvg_cmd_fail(c, -1, "test refusal"); return -1; }
static void ext_tests(struct nvg_device *d, struct nvg_cq *q)
{
    /* the pipeline layouts: compute { args, empty, heap }, graphics { vertex, fragment, heap } */
    const VkDescriptorSetLayoutCreateInfo *cs[NVG_PIPELINE_SETS], *gs[NVG_PIPELINE_SETS]; const VkPushConstantRange *pc;
    CHECK(nvg_device_compute_layout(d, cs, &pc) && nvg_device_graphics_layout(d, gs, &pc) && nvg_device_heap_layout(d));
    CHECK(cs[0]->bindingCount == NVG_ARGS_BINDINGS && cs[1]->bindingCount == 0 && cs[2] == gs[2] &&
          cs[2]->bindingCount == NVG_HEAP_BINDINGS && cs[2]->pBindings[0].descriptorCount == NVG_HEAP_SAMPLED_IMAGES &&
          cs[2]->pBindings[4].descriptorType == VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER &&
          (cs[2]->flags & VK_DESCRIPTOR_SET_LAYOUT_CREATE_UPDATE_AFTER_BIND_POOL_BIT));
    CHECK(nvg_dev_iproc(d, "vkGetPhysicalDeviceFormatProperties2") != NULL);
    /* The validation layer of the CI (1.3.275) does not follow host waits on timeline semaphores (syncval learned them
     * in 1.3.290): memory that device_tests released after its timeline wait, reused below, would read as a hazard.
     * An idle wait is the synchronization that layer understands. */
    ((PFN_vkDeviceWaitIdle)nvg_device_gdpa(d)(nvg_device_vk(d), "vkDeviceWaitIdle"))(nvg_device_vk(d));
    void *e = nvg_dev_ext(d, NVG_EXT_TEXTURE, ext_make, ext_destroy);
    CHECK(e && nvg_dev_ext(d, NVG_EXT_TEXTURE, ext_make, ext_destroy) == e && ext_made == 1);
    CHECK(nvg_dev_ext(d, NVG_EXT_SLOTS, ext_make, ext_destroy) == NULL);
    CHECK(nvg_dev_proc(d, "vkCmdDraw") != NULL);
    struct nvg_cmd *c = nvg_cmd_create(d, q);
    void *ce = nvg_cmd_ext(c, NVG_EXT_RENDER, cmd_ext_make, cmd_ext_free);
    CHECK(ce && nvg_cmd_ext(c, NVG_EXT_RENDER, cmd_ext_make, cmd_ext_free) == ce);
    void *cpu = NULL; VkBuffer vb = VK_NULL_HANDLE; uint64_t off = 1; VkDeviceAddress va = 0;
    CHECK(nvg_cmd_upload(c, 1000, 256, &cpu, &vb, &off, &va) == 0 && cpu && vb && off % 256 == 0 && va % 256 == 0);
    CHECK(nvg_cmd_upload(c, 16, 3, &cpu, &vb, &off, &va) != 0);
    struct nvg_allocation *al = malloc(sizeof *al);
    CHECK(al && nvg_dev_alloc_memory(d, nvg_dev_storage_type(d, NVG_STORAGE_SHARED), 65536, 256, al, &cpu) == 0 && cpu);
    /* a buffer on the caller's memory: the GPU fills it, its release leaves the memory alone */
    struct nvg_buffer *fb = NULL;
    uint64_t rs = 0, ra = 0;
    CHECK(nvg_buffer_requirements(d, 4096, &rs, &ra) == 0);
    uint64_t fo = (al->offset + ra - 1) & ~(ra - 1);
    CHECK(fo + 4096 <= al->offset + al->size);
    CHECK(nvg_buffer_create_on_memory(d, (VkDeviceMemory)al->memory, fo, 4096, NVG_STORAGE_SHARED,
                                      (uint8_t *)cpu + (fo - al->offset), &fb) == 0 && fb && fb->foreign && fb->address);
    nvg_buffer_destroy(d, fb);
    CHECK(nvg_buffer_create_on_memory(d, VK_NULL_HANDLE, 0, 4096, NVG_STORAGE_SHARED, NULL, &fb) == -1 && fb == NULL);
    struct nvg_buffer *fb2 = NULL;
    CHECK(nvg_buffer_create_on_memory(d, (VkDeviceMemory)al->memory, fo, 4096, NVG_STORAGE_SHARED,
                                      (uint8_t *)cpu + (fo - al->offset), &fb2) == 0);
    CHECK(nvg_blit_fill_buffer(c, fb2, 0, 4096, 0x5a) == 0);
    int one = 1, two = 2;
    CHECK(nvg_cmd_on_commit(c, on_commit, &one) == 0 && nvg_cmd_on_commit(c, on_commit, &two) == 0);
    nvg_dev_commit_hook(d, NVG_EXT_PRESENT, dev_commit);
    CHECK(nvg_cmd_commit_hooks(c) == 0 && committed == 3 && dev_commits == 1 && nvg_cmd_commit_hooks(c) == 0 &&
          committed == 3 && dev_commits == 1);
    nvg_dev_commit_hook(d, NVG_EXT_PRESENT, NULL);
    run(d, q, c);
    CHECK(((uint8_t *)fb2->contents)[0] == 0x5a && ((uint8_t *)fb2->contents)[4095] == 0x5a);
    nvg_buffer_destroy(d, fb2);
    struct nvg_cmd *cf = nvg_cmd_create(d, q);
    CHECK(nvg_cmd_on_commit(cf, on_commit_fail, NULL) == 0 && nvg_cmd_commit_hooks(cf) == -1 &&
          nvg_cmd_error(cf) && strstr(nvg_cmd_error_text(cf), "test refusal"));
    nvg_cmd_release(cf);
    CHECK(cmd_ext_freed == 1 || cmd_ext_freed == 0);   /* freed when the completion handler drops the last reference */
    CHECK(nvg_dev_defer_fn(d, deferred, al) == 0);
    nvg_device_collect(d);
    CHECK(deferred_ran == 1);
    chain_left = 100000; chain_depth = chain_max = chain_ran = 0;
    CHECK(nvg_dev_defer_fn(d, chain_fn, NULL) == 0);
    nvg_device_collect(d);
    CHECK(chain_ran == 100001 && chain_left == 0);
    CHECK(chain_max == 1);
    if (chain_max != 1) printf("test_device: deferred chain nested %d deep\n", chain_max);
}

/* A buffer destroyed right after the commit of a command buffer that uses it, before the submit thread reached that
 * command buffer: the release waits for the commit to retire, not for the physical timeline (which had no value for
 * it yet; the CI saw VUID-vkQueueSubmit2-commandBuffer-03874 and lavapipe faulting on the freed buffer). */
static void defer_after_commit_tests(struct nvg_device *d, struct nvg_cq *q)
{
    int early = 0;
    d->vk.DeviceWaitIdle(d->dev);   /* the earlier tests' memory comes back here (same syncval note as below) */
    for (int i = 0; i < 200; i++) {
        struct nvg_buffer *b = NULL;
        CHECK(nvg_buffer_create(d, 65536, NVG_STORAGE_PRIVATE, &b) == VK_SUCCESS);
        if (!b) return;
        struct nvg_cmd *c = nvg_cmd_create(d, q);
        CHECK(nvg_blit_fill_buffer(c, b, 0, 65536, 0xab) == 0);
        struct nvg_cb *cb = nvg_cmd_cb(c);
        nvg_cb_retain(cb);
        CHECK(nvg_cb_commit(cb) == 0);
        nvg_cmd_release(c);
        pthread_mutex_lock(&d->mu); size_t before = d->ndef; pthread_mutex_unlock(&d->mu);
        nvg_buffer_destroy(d, b);
        pthread_mutex_lock(&d->mu); size_t after = d->ndef; pthread_mutex_unlock(&d->mu);
        if (after <= before && nvg_cb_status(cb) < NVG_CB_COMPLETED) early++;
        nvg_cb_wait_completed(cb);
        nvg_cb_release(cb);
        /* the next buffer reuses this memory: the validation layer's syncval does not follow host waits on a
         * timeline semaphore (1.3.275), so a device wait tells it what nvg_cb_wait_completed already ensured */
        d->vk.DeviceWaitIdle(d->dev);
    }
    nvg_device_collect(d);
    CHECK(early == 0);
    printf("defer after commit: %d of 200 released before their command buffer finished\n", early);
}

/* B5: a kernel whose module is made with each pipeline (on whatever device the kernel's is now) */
static VkResult build_fresh(void *ctx, VkPipelineLayout layout, const uint32_t local[3], const uint32_t tg[NVG_TG_SLOTS], VkPipeline *out)
{
    struct build_ctx *b = ctx;
    VkDevice dev = nvg_device_vk(b->d);
    PFN_vkCreateShaderModule csm = (PFN_vkCreateShaderModule)nvg_device_gdpa(b->d)(dev, "vkCreateShaderModule");
    PFN_vkDestroyShaderModule dsm = (PFN_vkDestroyShaderModule)nvg_device_gdpa(b->d)(dev, "vkDestroyShaderModule");
    VkShaderModuleCreateInfo mi = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, NULL, 0, sizeof device_kernel_spv, device_kernel_spv };
    if (csm(dev, &mi, NULL, &b->module)) return VK_ERROR_INITIALIZATION_FAILED;
    VkResult r = build(ctx, layout, local, tg, out);
    dsm(dev, b->module, NULL);
    return r;
}
/* B5: another thread makes and releases buffers while the device is made again (the gate, NVG_GATE) */
static atomic_int churn_stop;
static int churn_bad;
static void *churn(void *arg)
{
    struct nvg_device *d = arg;
    while (!atomic_load(&churn_stop)) {
        struct nvg_buffer *b[4] = { 0 };
        for (int i = 0; i < 4; i++) churn_bad |= nvg_buffer_create(d, 4096u << i, i & 1 ? NVG_STORAGE_PRIVATE : NVG_STORAGE_SHARED, &b[i]) != 0;
        for (int i = 0; i < 4; i++) if (b[i]) nvg_buffer_destroy(d, b[i]);
    }
    return NULL;
}
/* B5: after a loss the device is made again; buffers keep contents, CPU and GPU work goes on */
#ifdef __linux__
#include <sys/mman.h>
#include <unistd.h>
/* B5, the app's CPU pointers across a rebuild. What the facade does on the Mac (vfd nvg_vfd_cpu_hold / cpu_rebind /
 * cpu_unbind), done here for lavapipe, whose exportable memory is a shared mapping of a memfd: a held range is an
 * inaccessible reservation, a rebind puts a second view of the new mapping's pages at the old address (never over
 * something it does not hold: 16), an unbind ends that view. `hostile` stands for the rest of a process: at the first
 * import it maps something of its own on every old range still free, as the new device's own mappings or another
 * thread may. */
#define T_RANGES 16
static struct { uint64_t a, n; int held; } t_range[T_RANGES];
static int t_nrange, t_holds, t_rebinds, t_unbinds, t_refused, t_hostile, t_stolen;
static int t_find(uint64_t a) { for (int i = 0; i < t_nrange; i++) if (t_range[i].a == a) return i; return -1; }
static int t_hold(uint64_t old, uint64_t bytes, int alias)
{
    void *p = mmap((void *)(uintptr_t)old, bytes, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | (alias ? MAP_FIXED : MAP_FIXED_NOREPLACE), -1, 0);
    if (p != (void *)(uintptr_t)old) { if (p != MAP_FAILED) munmap(p, bytes); t_refused++; return 16; }
    int i = t_find(old);
    if (i < 0 && t_nrange < T_RANGES) { i = t_nrange++; t_range[i].a = old; t_range[i].n = bytes; }
    if (i >= 0) t_range[i].held = 1;
    t_holds++;
    return 0;
}
static int t_rebind(uint64_t old, uint64_t now, uint64_t bytes)
{
    if (old == now) return 0;
    const int i = t_find(old);
    if (i < 0 || !t_range[i].held) {   /* not held: only a free range may be taken */
        void *p = mmap((void *)(uintptr_t)old, bytes, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED_NOREPLACE, -1, 0);
        if (p != (void *)(uintptr_t)old) { if (p != MAP_FAILED) munmap(p, bytes); t_refused++; return 16; }
    }
    if (mremap((void *)(uintptr_t)now, 0, bytes, MREMAP_MAYMOVE | MREMAP_FIXED, (void *)(uintptr_t)old) != (void *)(uintptr_t)old) { t_refused++; return 5; }
    if (i >= 0) t_range[i].held = 0;
    t_rebinds++;
    return 0;
}
static int t_unbind(uint64_t old, uint64_t bytes) { t_unbinds++; return munmap((void *)(uintptr_t)old, bytes) ? 5 : 0; }
static int t_fd_dup(int fd)
{
    if (t_hostile) {
        t_hostile = 0;
        for (int i = 0; i < t_nrange; i++) {
            void *p = mmap((void *)(uintptr_t)t_range[i].a, t_range[i].n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED_NOREPLACE, -1, 0);
            if (p == (void *)(uintptr_t)t_range[i].a) t_stolen++;
            else if (p != MAP_FAILED) munmap(p, t_range[i].n);
        }
    }
    return dup(fd);
}
static int t_fd_close(int fd) { return close(fd); }
static void *t_base(struct nvg_device *d, struct nvg_buffer *b, uint64_t *size)
{
    void *p = NULL;
    pthread_mutex_lock(&d->rmu);
    for (size_t i = 0; i < d->nrmem; i++) if (d->rmem[i].key == b->al.memory) { p = d->rmem[i].map; *size = d->rmem[i].size; }
    pthread_mutex_unlock(&d->rmu);
    return p;
}
/* hold: with the facade's hold (the fix); without: the rebind alone, as before it */
static void rebuild_pointer_tests(const struct nvg_device_info *info0, int hold)
{
    setenv("NVG_RECOVER", "1", 1); setenv("NVG_RECOVER_TEST", "1", 1);
    char why[256];
    struct nvg_device_info info = *info0;
    struct nvg_device *d = nvg_device_create(&info, why, sizeof why);
    unsetenv("NVG_RECOVER"); unsetenv("NVG_RECOVER_TEST");
    if (!d || !d->recover) { if (d) nvg_device_destroy(d); return; }
    t_nrange = t_holds = t_rebinds = t_unbinds = t_refused = t_hostile = t_stolen = 0;
    nvg_device_set_cpu_rebind(d, t_rebind);
    nvg_device_set_fd_ops(d, t_fd_dup, t_fd_close);
    if (hold) nvg_device_set_cpu_hold(d, t_hold, t_unbind);
    VkResult vr;
    struct nvg_cq *q = nvg_cq_create(nvg_device_queue(d), 0, &vr);
    /* three memories of their own (above the allocator's blocks), then one goes and another comes: the table's order
     * is no longer the order of their addresses, as in any process that has run for a while */
    enum { N = 3 };
    const uint64_t len[N] = { 5u << 20, 6u << 20, 7u << 20 };
    struct nvg_buffer *b[N], *out = mk(d, 4096, NVG_STORAGE_SHARED);
    for (int i = 0; i < N; i++) b[i] = mk(d, len[i], NVG_STORAGE_SHARED);
    nvg_buffer_destroy(d, b[0]);
    pthread_mutex_lock(&d->mu); nvg_alloc_trim(d->alloc); pthread_mutex_unlock(&d->mu);
    b[0] = mk(d, len[0], NVG_STORAGE_SHARED);
    uint32_t *ptr[N];
    int own = 1;
    for (int i = 0; i < N; i++) {
        uint64_t size = 0;
        void *base = t_base(d, b[i], &size);
        own &= base != NULL && (i == 0 || b[i]->al.memory != b[i - 1]->al.memory);
        if (base && t_nrange < T_RANGES) { t_range[t_nrange].a = (uint64_t)(uintptr_t)base; t_range[t_nrange].n = size; t_range[t_nrange++].held = 0; }
        ptr[i] = (uint32_t *)b[i]->contents;
        for (uint32_t k = 0; k < 1024; k++) ptr[i][k] = (uint32_t)(i + 1) * 1000003u + k;
    }
    CHECK(own);
    if (!own) { printf("test_device: pointer test skipped (the buffers share a memory)\n"); return; }
    for (int round = 0; round < 2; round++) {   /* the second finds the first's aliases at those addresses */
        nvg_pq_test_lose(nvg_device_queue(d));
        t_hostile = round == 0;
        const int rb = nvg_device_rebuild(d, why, sizeof why);
        CHECK(rb == 0);
        if (rb) { printf("test_device: pointer test: rebuild %d (%s)\n", rb, why); return; }
        int same = 1, bytes = 1;
        for (int i = 0; i < N; i++) {
            same &= (uint32_t *)b[i]->contents == ptr[i];
            if (hold) for (uint32_t k = 0; k < 1024; k++) bytes &= ptr[i][k] == (uint32_t)(i + 1) * 1000003u + k + (uint32_t)round;
        }
        if (hold) {
            CHECK(same);    /* every pointer the app took before the loss is still its buffer's */
            CHECK(bytes);
            /* and what the app writes through it is what the GPU reads */
            for (int i = 0; i < N; i++) {
                for (uint32_t k = 0; k < 1024; k++) ptr[i][k] += 1;
                struct nvg_cmd *c = nvg_cmd_create(d, q);
                CHECK(c != NULL);
                if (!c) continue;
                CHECK(nvg_blit_copy_buffer(c, b[i], 0, out, 0, 4096) == 0);
                run(d, q, c);
                const uint32_t *o = (const uint32_t *)out->contents;
                int good = 1;
                for (uint32_t k = 0; k < 1024; k++) good &= o[k] == (uint32_t)(i + 1) * 1000003u + k + (uint32_t)round + 1;
                CHECK(good);
            }
        } else if (round == 0) {
            printf("test_device: without the hold: %d of %d old ranges taken by another mapping, pointers %s\n", t_stolen, N, same ? "kept" : "moved");
            /* said, not checked: where the new device's own mappings land is the host's choice, so the count varies */
        }
    }
    if (hold) {
        printf("test_device: pointers across two rebuilds: %d holds, %d rebinds, %d refused, %d taken by another mapping\n", t_holds, t_rebinds, t_refused, t_stolen);
        CHECK(t_holds >= 2 * N && t_rebinds >= 2 * N && !t_refused && !t_stolen);
        /* an alias ends with its memory */
        const int u0 = t_unbinds;
        nvg_buffer_destroy(d, b[0]); b[0] = NULL;
        pthread_mutex_lock(&d->mu); nvg_alloc_trim(d->alloc); pthread_mutex_unlock(&d->mu);
        CHECK(t_unbinds == u0 + 1);
    }
    for (int i = 0; i < N; i++) if (b[i]) nvg_buffer_destroy(d, b[i]);
    nvg_buffer_destroy(d, out);
    nvg_cq_destroy(q);
    nvg_device_destroy(d);
}
#endif

static void rebuild_tests(const struct nvg_device_info *info0)
{
    /* on by default with NVIDIA's device whatever the process (WindowServer had it off until reinicio35); 0 turns it off */
    CHECK(nvg_recover_wanted(NULL, 0x10de) == 1);
    CHECK(nvg_recover_wanted("1", 0x10de) == 1 && nvg_recover_wanted("1", 0) == 1);
    CHECK(nvg_recover_wanted("0", 0x10de) == 0 && nvg_recover_wanted("", 0x10de) == 0);
    CHECK(nvg_recover_wanted(NULL, 0) == 0);   /* a host test's device: only when asked */
    setenv("NVG_RECOVER", "1", 1); setenv("NVG_RECOVER_TEST", "1", 1);
    char why[256];
    struct nvg_device_info info = *info0;
    struct nvg_device *d = nvg_device_create(&info, why, sizeof why);
    unsetenv("NVG_RECOVER"); unsetenv("NVG_RECOVER_TEST");
    if (!d || !d->recover) { printf("test_device: rebuild skipped (%s)\n", d ? "no external memory fd" : why); if (d) nvg_device_destroy(d); return; }
    VkResult vr;
    struct nvg_cq *q = nvg_cq_create(nvg_device_queue(d), 0, &vr);
    struct nvg_buffer *in = mk(d, 4096 * 4, NVG_STORAGE_SHARED), *priv = mk(d, 4096 * 4, NVG_STORAGE_PRIVATE),
                      *out = mk(d, 4096 * 4, NVG_STORAGE_SHARED);
    uint32_t *src = in->contents;
    for (uint32_t i = 0; i < 4096; i++) src[i] = i * 3 + 5;
    struct build_ctx bc = { d, VK_NULL_HANDLE, 0 };
    struct nvg_kernel *k = nvg_kernel_create(d, build_fresh, &bc, 0);
    struct nvg_cmd *c = nvg_cmd_create(d, q);
    CHECK(nvg_blit_copy_buffer(c, in, 0, priv, 0, 4096 * 4) == 0);
    /* asked before any loss, nothing touched: this device would be rebuilt (a command buffer being recorded passes) */
    CHECK(nvg_device_rebuild_check(d, why, sizeof why) == 0 && !strcmp(why, "ok"));
    run(d, q, c);
    {   /* and one made without recovery would not */
        struct nvg_device *plain = nvg_device_create(&info, why, sizeof why);
        CHECK(plain != NULL);
        if (plain) {
            CHECK(nvg_device_rebuild_check(plain, why, sizeof why) == -1 && strstr(why, "rebuild off"));
            nvg_device_destroy(plain);
        }
    }
    struct nvg_cmd *held = nvg_cmd_create(d, q);   /* the app still holds a finished command buffer across the loss */
    CHECK(nvg_blit_copy_buffer(held, in, 0, out, 0, 64) == 0);
    struct nvg_cb *hcb = nvg_cmd_cb(held); nvg_cb_retain(hcb);
    CHECK(nvg_cb_commit(hcb) == 0);
    nvg_cb_wait_completed(hcb);
    /* the loss */
    nvg_pq_test_lose(nvg_device_queue(d));
    struct nvg_cmd *lost = nvg_cmd_create(d, q);
    CHECK(lost != NULL);
    if (lost) {   /* recorded on the lost device: it ends in error, as a removed device's */
        struct nvg_cb *lcb = nvg_cmd_cb(lost); nvg_cb_retain(lcb);
        CHECK(nvg_cb_commit(lcb) == 0);
        nvg_cmd_release(lost);
        nvg_cb_wait_completed(lcb);
        CHECK(nvg_cb_status(lcb) == NVG_CB_ERROR);
        nvg_cb_release(lcb);
    }
    const uint32_t gen = nvg_device_generation(d);
    const int rb = nvg_device_rebuild(d, why, sizeof why);
    printf("test_device: rebuild %d (%s)\n", rb, why);
    CHECK(rb == 0);
    if (rb) { printf("test_device: rebuild failed, rest skipped\n"); return; }
    CHECK(nvg_device_generation(d) == gen + 1 && !nvg_pq_lost(nvg_device_queue(d)));
    CHECK(nvg_device_rebuild(d, why, sizeof why) == 1);   /* not lost: nothing to do */
    /* CPU contents and the Private bytes the GPU wrote before the loss */
    src = in->contents;
    int good = 1;
    for (uint32_t i = 0; i < 4096; i++) good &= src[i] == i * 3 + 5;
    CHECK(good);
    c = nvg_cmd_create(d, q);
    CHECK(c != NULL);
    if (c) {
        CHECK(nvg_blit_copy_buffer(c, priv, 0, out, 0, 4096 * 4) == 0);
        run(d, q, c);
        uint32_t *o = out->contents;
        good = 1;
        for (uint32_t i = 0; i < 4096; i++) good &= o[i] == i * 3 + 5;
        CHECK(good);
    }
    /* a kernel's variants are made again on the new device */
    c = nvg_cmd_create(d, q);
    if (c) {
        nvg_compute_begin(c);
        nvg_compute_set_kernel(c, k);
        nvg_compute_set_buffer(c, 0, in, 0);
        nvg_compute_set_buffer(c, 1, out, 0);
        uint32_t m1[2] = { 2, 1 };
        nvg_compute_set_bytes(c, 2, m1, sizeof m1);
        nvg_compute_set_buffer(c, 3, NULL, 0);
        uint32_t g64[3] = { 64, 1, 1 }, n16[3] = { 16, 1, 1 };
        CHECK(nvg_compute_dispatch_groups(c, n16, g64) == 0);
        nvg_compute_end(c);
        run(d, q, c);
        uint32_t *o = out->contents;
        good = 1;
        for (uint32_t i = 0; i < 1024; i++) good &= o[i] == (i * 3 + 5) * 2 + 1;
        CHECK(good);
        CHECK(bc.builds == 1);
    }
    pthread_t th;
    CHECK(pthread_create(&th, NULL, churn, d) == 0);
    for (int i = 0; i < 8; i++) {
        nvg_pq_test_lose(nvg_device_queue(d));
        CHECK(nvg_device_rebuild(d, why, sizeof why) == 0);
    }
    atomic_store(&churn_stop, 1);
    pthread_join(th, NULL);
    CHECK(!churn_bad);
    nvg_cmd_release(held);
    nvg_cb_release(hcb);
    nvg_kernel_destroy(d, k);
    nvg_buffer_destroy(d, in); nvg_buffer_destroy(d, priv); nvg_buffer_destroy(d, out);
    nvg_cq_destroy(q);
    nvg_device_destroy(d);
}

static _Atomic int idle_calls;
static void test_idle_hook(struct nvg_device *d, void *p) { (void)d; (void)p; atomic_fetch_add(&idle_calls, 1); }
int main(void)
{
    regions();
    char why[256];
    struct nvg_device_info info = { vkGetInstanceProcAddr, 0x10de, 0, "test_device", NULL, 0 };
    struct nvg_device *d = nvg_device_create(&info, why, sizeof why);
    if (getenv("NVG_TEST_ANY_VENDOR") || !d) {
        if (d) nvg_device_destroy(d);
        info.require_vendor = 0;
        d = nvg_device_create(&info, why, sizeof why);
    }
    if (!d) {
        printf("test_device: no Vulkan 1.3 device here (%s): device tests skipped, %d checks, %d failures\n", why, checks, failures);
        return failures != 0;
    }
    const struct nvg_device_caps *cp = nvg_device_caps(d);
    printf("optional: anisotropy %u, cube array %u, BC %u, storage read/write w/o format %u/%u, storage MS %u, mirror clamp %u, "
           "minmax %u, divisor %u (zero %u), memory host %u (align %llu), drm modifier %u, calibrated %u\n",
           cp->sampler_anisotropy, cp->image_cube_array, cp->texture_bc, cp->storage_read_without_format,
           cp->storage_write_without_format, cp->storage_multisample, cp->mirror_clamp_to_edge, cp->filter_minmax,
           cp->vertex_divisor, cp->vertex_divisor_zero, cp->external_memory_host,
           (unsigned long long)cp->host_pointer_alignment, cp->drm_format_modifier, cp->calibrated_timestamps);
    {   /* the unified memory manager: the working set follows the driver's budget, never above the heap, never zero */
        CHECK(!cp->pageable || cp->memory_budget);   /* the driver's pager needs its figures */
        const uint64_t ws = nvg_device_working_set(d);
        CHECK(ws > 0 && ws <= cp->device_local_bytes);
        const char *had = getenv("NVG_WS_RESERVE_MB");
        setenv("NVG_WS_RESERVE_MB", "0", 1);
        const uint64_t all = nvg_device_working_set(d);
        CHECK(all >= ws && all <= cp->device_local_bytes);
        if (had) setenv("NVG_WS_RESERVE_MB", had, 1); else unsetenv("NVG_WS_RESERVE_MB");
        /* a block kept empty is reused by the next allocation (no new block from the driver) */
        struct nvg_allocation al1, al2;
        CHECK(nvg_dev_alloc_memory(d, 0, 4096, 256, &al1, NULL) == 0);
        pthread_mutex_lock(&d->mu); const uint64_t b0 = nvg_alloc_stats(d->alloc).blocks; pthread_mutex_unlock(&d->mu);
        nvg_dev_free_memory(d, &al1);
        pthread_mutex_lock(&d->mu); const struct nvg_alloc_stats kept = nvg_alloc_stats(d->alloc); pthread_mutex_unlock(&d->mu);
        CHECK(kept.blocks == b0 && kept.pooled >= 1);
        CHECK(nvg_dev_alloc_memory(d, 0, 4096, 256, &al2, NULL) == 0);
        pthread_mutex_lock(&d->mu); const struct nvg_alloc_stats again = nvg_alloc_stats(d->alloc); pthread_mutex_unlock(&d->mu);
        CHECK(again.blocks == b0 && again.pooled == kept.pooled - 1);
        nvg_dev_free_memory(d, &al2);
        /* a priority hint on a dedicated allocation: reaches the driver's pager when it has one, nothing otherwise */
        struct nvg_allocation big;
        CHECK(nvg_dev_alloc_memory(d, 0, 5u << 20, 4096, &big, NULL) == 0 && big.dedicated);
        nvg_dev_memory_priority(d, &big, 0.8f);
        nvg_dev_memory_priority(d, &al2, 0.8f);   /* a freed, non-dedicated one: ignored */
        printf("test_device: driver pages device-local memory: %u\n", cp->pageable);
        nvg_dev_free_memory(d, &big);
        /* idle release: what the pool keeps goes back once nothing was allocated for NVG_MM_IDLE_POOL_MS (the stamp is
         * moved back instead of sleeping 5 s), and the packages' idle hook runs from the same thread */
        pthread_mutex_lock(&d->mu); const struct nvg_alloc_stats held = nvg_alloc_stats(d->alloc); pthread_mutex_unlock(&d->mu);
        CHECK(held.pooled >= 1 || held.kept_dedicated >= 1);
        nvg_dev_ext_idle(d, NVG_EXT_APPS, test_idle_hook);
        void *had_ext = d->ext[NVG_EXT_APPS];
        if (!had_ext) { pthread_mutex_lock(&d->mu); d->ext[NVG_EXT_APPS] = &idle_calls; pthread_mutex_unlock(&d->mu); }   /* the hook runs only for a slot with state */
        struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
        atomic_store(&d->mem_ms, (uint64_t)ts.tv_sec * 1000 + (uint64_t)ts.tv_nsec / 1000000 - 6000);
        struct nvg_alloc_stats after = held;
        for (int i = 0; i < 40 && (after.pooled || after.kept_dedicated); i++) {
            nanosleep(&(struct timespec){ 0, 100000000 }, NULL);
            pthread_mutex_lock(&d->mu); after = nvg_alloc_stats(d->alloc); pthread_mutex_unlock(&d->mu);
        }
        CHECK(after.pooled == 0 && after.kept_dedicated == 0 && after.kept_dedicated_bytes == 0);
        CHECK(atomic_load(&idle_calls) >= 1);
        nvg_dev_ext_idle(d, NVG_EXT_APPS, NULL);
        if (!had_ext) { pthread_mutex_lock(&d->mu); d->ext[NVG_EXT_APPS] = NULL; pthread_mutex_unlock(&d->mu); }
        /* a fresh allocation still works after the release and the pool refills */
        struct nvg_allocation al3;
        CHECK(nvg_dev_alloc_memory(d, 0, 4096, 256, &al3, NULL) == 0);
        nvg_dev_free_memory(d, &al3);
        printf("test_device: idle release gave back %llu blocks and %llu kept dedicated\n",
               (unsigned long long)held.pooled, (unsigned long long)held.kept_dedicated);
    }
    nvg_dev_set_args_hook(d, NVG_EXT_APPS, &test_hook);
    device_tests(d);
    CHECK(prepared > 0 && ended > 0);
    nvg_dev_set_args_hook(d, NVG_EXT_APPS, NULL);
    {
        VkResult vr;
        struct nvg_cq *q = nvg_cq_create(nvg_device_queue(d), 0, &vr);
        CHECK(q != NULL);
        if (q) { ext_tests(d, q); defer_after_commit_tests(d, q); nvg_cq_destroy(q); }
    }
    nvg_device_destroy(d);
    CHECK(ext_destroyed == 1 && cmd_ext_made == 1 && cmd_ext_freed == 1);
    rebuild_tests(&info);
#ifdef __linux__
    rebuild_pointer_tests(&info, 0);
    rebuild_pointer_tests(&info, 1);
#endif
    /* NVG_TESSELLATION=1: the graphics layout takes the control and evaluation stages (set 0's bands, the heap, the push range) where
     * the device has tessellationShader; the fixed layout stays as it was without it */
    {
        const VkShaderStageFlags tb = VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT | VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT;
        const VkDescriptorSetLayoutCreateInfo *gs[NVG_PIPELINE_SETS];
        const VkPushConstantRange *gp;
        struct nvg_device *p0 = nvg_device_create(&info, why, sizeof why);
        if (p0) {
            CHECK(!nvg_device_caps(p0)->tess_layout);
            nvg_device_graphics_layout(p0, gs, &gp);
            CHECK(!(gp->stageFlags & tb) && !(gs[0]->pBindings[0].stageFlags & tb) && !(gs[2]->pBindings[0].stageFlags & tb));
            nvg_device_destroy(p0);
            setenv("NVG_TESSELLATION", "1", 1);
            struct nvg_device *p1 = nvg_device_create(&info, why, sizeof why);
            unsetenv("NVG_TESSELLATION");
            if (p1 && nvg_device_caps(p1)->tess_layout) {
                CHECK(nvg_device_caps(p1)->tessellation);
                nvg_device_graphics_layout(p1, gs, &gp);
                CHECK((gp->stageFlags & tb) == tb && (gp->stageFlags & VK_SHADER_STAGE_VERTEX_BIT));
                int all = 1;
                for (uint32_t i = 0; i < gs[0]->bindingCount; i++) all &= (gs[0]->pBindings[i].stageFlags & tb) == tb;
                for (uint32_t i = 0; i < gs[2]->bindingCount; i++) all &= (gs[2]->pBindings[i].stageFlags & tb) == tb;
                for (uint32_t i = 0; i < gs[1]->bindingCount; i++) all &= !(gs[1]->pBindings[i].stageFlags & tb);   /* the fragment set stays */
                CHECK(all && gs[0]->bindingCount);
            } else printf("test_device: no tessellationShader here: the widened layout is not tested\n");
            if (p1) nvg_device_destroy(p1);
        }
    }
    /* refusals are reasons, never a fallback */
    struct nvg_device_info none = { vkGetInstanceProcAddr, 0x1234, 0, "test_device", NULL, 0 };
    CHECK(nvg_device_create(&none, why, sizeof why) == NULL && strstr(why, "0x1234"));
    printf("test_device: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
