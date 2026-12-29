/* SPDX-License-Identifier: GPL-3.0-only */
#define _POSIX_C_SOURCE 200809L
/* Host test of MTLTextureTypeTextureBuffer (nvg_texture.c texel_buffer_new, the device's mutable set 0 bands, the
 * texture hook's texel writes) on a CPU Vulkan implementation with VK_EXT_mutable_descriptor_type (lavapipe). Without
 * NVG_TEXEL_BUFFER=1 the texture is refused with the reason; with it a compute kernel reads one texture buffer and
 * writes another, as MetalTest's texture_buffer_offsets does. test_pkg_texel.sh runs it under ASan/UBSan with the
 * validation layer. Without such a device the test says so and passes. */
#include "nvg_texture_pkg.h"
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vulkan/vulkan.h>
#include "testdata/test_texel_spv.h"

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)
enum { RGBA32F = 125 };

struct kctx { struct nvg_device *d; VkShaderModule module; };
static VkResult build(void *ctx, VkPipelineLayout layout, const uint32_t local[3], const uint32_t tg[NVG_TG_SLOTS], VkPipeline *out)
{
    struct kctx *k = ctx;
    (void)local; (void)tg;
    VkDevice dev = nvg_device_vk(k->d);
    PFN_vkCreateComputePipelines create = (PFN_vkCreateComputePipelines)nvg_device_gdpa(k->d)(dev, "vkCreateComputePipelines");
    VkComputePipelineCreateInfo ci = { VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO, NULL, 0,
                                       { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_COMPUTE_BIT,
                                         k->module, "main", NULL }, layout, VK_NULL_HANDLE, 0 };
    return create(dev, VK_NULL_HANDLE, 1, &ci, NULL, out);
}
static int run(struct nvg_cmd *c)
{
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
static struct nvg_texture_desc tb(uint32_t w, uint32_t usage)
{
    struct nvg_texture_desc d = { NVG_TEX_BUFFER, RGBA32F, w, 1, 1, 1, 1, 1, usage, NVG_STORAGE_SHARED, 0, 0 };
    return d;
}

int main(void)
{
    char why[256];
    void *lvp = dlopen("libvulkan_lvp.so", RTLD_NOW | RTLD_NODELETE);
    (void)lvp;
    struct nvg_device_info info = { vkGetInstanceProcAddr, 0, 0, "test_texel", NULL, 0 };
    /* 1. with NVG_TEXEL_BUFFER=0 (it is on by default since the K1 of 12-12): refused, with the reason */
    setenv("NVG_TEXEL_BUFFER", "0", 1);
    struct nvg_device *d = nvg_device_create(&info, why, sizeof why);
    if (!d) { printf("test_texel: no Vulkan 1.3 device here (%s): skipped\n", why); return 0; }
    CHECK(!nvg_device_caps(d)->texel_buffers);
    struct nvg_buffer *b = NULL;
    CHECK(nvg_buffer_create(d, 4096, NVG_STORAGE_SHARED, &b) == 0);
    struct nvg_texture_desc td = tb(100, NVG_TEX_USAGE_READ);
    struct nvg_texture *t = NULL;
    CHECK(nvg_texture_create_on_buffer(d, &td, b, 0, 1600, &t, why, sizeof why) != 0 && !t && strstr(why, "NVG_TEXEL_BUFFER"));
    nvg_buffer_destroy(d, b);
    nvg_device_destroy(d);

    /* 2. with it */
    setenv("NVG_TEXEL_BUFFER", "1", 1);
    d = nvg_device_create(&info, why, sizeof why);
    if (!d || !nvg_device_caps(d)->texel_buffers) {
        printf("test_texel: no VK_EXT_mutable_descriptor_type here (%s): skipped\n", d ? "not enabled" : why);
        if (d) nvg_device_destroy(d);
        return 0;
    }
    printf("test_texel: device %s\n", nvg_device_caps(d)->props.deviceName);
    VkResult vr;
    struct nvg_cq *q = nvg_cq_create(nvg_device_queue(d), 0, &vr);
    CHECK(q != NULL);
    const uint64_t al = nvg_device_caps(d)->props.limits.minTexelBufferOffsetAlignment;
    const uint64_t off = al > 16 ? al : 16;
    enum { N = 1000 };
    struct nvg_buffer *in = NULL, *out = NULL;
    CHECK(nvg_buffer_create(d, off + N * 16 + 64, NVG_STORAGE_SHARED, &in) == 0 && nvg_buffer_create(d, off + N * 16 + 64, NVG_STORAGE_SHARED, &out) == 0);
    float *fi = (float *)((uint8_t *)in->contents + off), *fo = (float *)((uint8_t *)out->contents + off);
    for (int i = 0; i < N * 4; i++) { fi[i] = (float)i; fo[i] = -1.f; }
    struct nvg_texture *ti = NULL, *to = NULL;
    td = tb(N, NVG_TEX_USAGE_READ);
    CHECK(nvg_texture_create_on_buffer(d, &td, in, off, N * 16, &ti, why, sizeof why) == 0 && ti);
    td = tb(N, NVG_TEX_USAGE_WRITE);
    CHECK(nvg_texture_create_on_buffer(d, &td, out, off, N * 16, &to, why, sizeof why) == 0 && to);
    /* refusals with their reasons */
    struct nvg_texture *bad = NULL;
    td = tb(N, NVG_TEX_USAGE_READ);
    if (al > 1) CHECK(nvg_texture_create_on_buffer(d, &td, in, off + 1, N * 16, &bad, why, sizeof why) != 0 && strstr(why, "minTexelBufferOffsetAlignment"));
    td = tb(N + 100, NVG_TEX_USAGE_READ);
    CHECK(nvg_texture_create_on_buffer(d, &td, in, off, (N + 100) * 16, &bad, why, sizeof why) != 0 && strstr(why, "past the buffer"));
    td = tb(N, NVG_TEX_USAGE_RENDER_TARGET);
    CHECK(nvg_texture_create_on_buffer(d, &td, in, off, N * 16, &bad, why, sizeof why) != 0 && strstr(why, "usage"));
    td = tb(N, NVG_TEX_USAGE_READ);
    td.pixel_format = 130;   /* BC1 */
    CHECK(nvg_texture_create_on_buffer(d, &td, in, off, N * 16, &bad, why, sizeof why) != 0 && !bad);
    td = tb(N, NVG_TEX_USAGE_READ);
    CHECK(nvg_texture_create(d, &td, &bad, why, sizeof why) != 0 && !bad);   /* not on a buffer */
    if (ti) {
        uint32_t o0[3] = { 0, 0, 0 }, s[3] = { N, 1, 1 };
        float tmp[16];
        CHECK(nvg_texture_read(d, ti, 0, 0, o0, s, tmp, 16, 0, why, sizeof why) != 0 && strstr(why, "texture buffer"));
    }

    VkDevice dev = nvg_device_vk(d);
    PFN_vkGetDeviceProcAddr g = nvg_device_gdpa(d);
    PFN_vkCreateShaderModule CreateShaderModule = (PFN_vkCreateShaderModule)g(dev, "vkCreateShaderModule");
    PFN_vkDestroyShaderModule DestroyShaderModule = (PFN_vkDestroyShaderModule)g(dev, "vkDestroyShaderModule");
    struct kctx kc = { d, VK_NULL_HANDLE };
    VkShaderModuleCreateInfo mi = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, NULL, 0, sizeof texel_kernel_spv, texel_kernel_spv };
    CHECK(CreateShaderModule(dev, &mi, NULL, &kc.module) == VK_SUCCESS);
    struct nvg_kernel *k = nvg_kernel_create(d, build, &kc, 0);
    CHECK(k != NULL);
    if (k && q && ti && to) {
        for (int pass = 0; pass < 2; pass++) {   /* twice: the second encoder meets the first one's hazards on the buffers */
            struct nvg_cmd *c = nvg_cmd_create(d, q);
            CHECK(nvg_compute_begin(c) == 0);
            nvg_compute_set_kernel(c, k);
            nvg_compute_set_texture(c, 0, ti);
            nvg_compute_set_texture(c, 1, to);
            struct nvg_hz_use u[4];
            int nu = nvg_cmd_args_uses(c, NVG_LAYOUT_COMPUTE, u, 0, 4);
            CHECK(nu == 2 && u[0].rid == in->rid && (u[0].access & NVG_ACCESS_SHADER_READ) && !(u[0].access & NVG_ACCESS_SHADER_WRITE) &&
                  u[1].rid == out->rid && (u[1].access & NVG_ACCESS_SHADER_WRITE));
            uint32_t groups[3] = { (N + 63) / 64, 1, 1 }, tgs[3] = { 64, 1, 1 };
            CHECK(nvg_compute_dispatch_groups(c, groups, tgs) == 0);
            nvg_compute_end(c);
            run(c);
            int ok = 1;
            for (int i = 0; i < N * 4; i++) ok &= fo[i] == (float)i + 0.5f;
            CHECK(ok);
            for (int i = 0; i < N * 4; i++) fo[i] = -1.f;
        }
    }
    nvg_texture_destroy(d, ti); nvg_texture_destroy(d, to);
    nvg_buffer_destroy(d, in); nvg_buffer_destroy(d, out);
    nvg_kernel_destroy(d, k);
    nvg_device_collect(d);
    DestroyShaderModule(dev, kc.module, NULL);
    if (q) nvg_cq_destroy(q);
    nvg_device_destroy(d);
    printf("test_texel: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
