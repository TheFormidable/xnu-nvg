/* SPDX-License-Identifier: GPL-3.0-only */
#define _POSIX_C_SOURCE 200809L
#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1   /* MAP_ANON */
#else
#define _DEFAULT_SOURCE 1    /* MAP_ANONYMOUS */
#endif
/* Host test of the textures package (nvg_texture, nvg_texture_blit, nvg_sampler, nvg_heap) on a CPU Vulkan
 * implementation (Mesa lavapipe through the Khronos loader: the test's choice; NVGMetal uses the driver's own
 * vkGetInstanceProcAddr). test_pkg_textures.sh runs it under ASan/UBSan with the validation layer and synchronization
 * validation; any validation message fails the run. Without a Vulkan 1.3 device the test says so and passes.
 *
 * What it checks: every texture type made, uploaded and read back through the Shared and Managed paths (Private is
 * refused for CPU access, as Metal does), copies texture <-> texture <-> buffer, generateMipmaps, views (format,
 * level, slice, swizzle), linear textures over a buffer, the refusals (each with its reason), samplers and their
 * sharing, heaps (automatic, placement, aliasable), and a compute kernel that samples one texture and writes another
 * through the Binding ABI v2 bands the compute layout will carry. */
#include "nvg_texture_pkg.h"
#include "nvg_heap.h"
#include "nvg_y422.h"
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <vulkan/vulkan.h>
#include "testdata/test_textures_spv.h"
#include "testdata/test_constexpr_spv.h"
#include <float.h>

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

enum { RGBA8 = 70, RGBA8_SRGB = 71, BGRA8 = 80, R32F = 55, R8 = 10, A8 = 1, D32F = 252, D32S8 = 260, X32S8 = 261, BC1 = 130,
       ASTC4 = 204, RGBA16F = 115 };

static struct nvg_texture_desc desc2(uint32_t type, uint32_t fmt, uint32_t w, uint32_t h, uint32_t dep, uint32_t mips,
                                     uint32_t arr, uint32_t usage, uint32_t storage)
{
    struct nvg_texture_desc d = { type, fmt, w, h, dep, mips, arr, 1, usage, storage, 0, 0 };
    return d;
}

static struct nvg_texture *mk(struct nvg_device *d, struct nvg_texture_desc desc)
{
    struct nvg_texture *t = NULL;
    char why[256];
    int r = nvg_texture_create(d, &desc, &t, why, sizeof why);
    if (r) fprintf(stderr, "  create: %s\n", why);
    CHECK(r == 0 && t);
    return t;
}

static int refused(struct nvg_device *d, struct nvg_texture_desc desc, const char *needle)
{
    struct nvg_texture *t = NULL;
    char why[256] = "";
    int r = nvg_texture_create(d, &desc, &t, why, sizeof why);
    if (t) nvg_texture_destroy(d, t);
    int ok = r != 0 && !t && strstr(why, needle);
    if (!ok) fprintf(stderr, "  expected a refusal with \"%s\", got %d \"%s\"\n", needle, r, why);
    return ok;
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

static uint32_t px(uint32_t x, uint32_t y, uint32_t z, uint32_t salt) { return (x * 0x01u) | (y << 8) | (z << 16) | (salt << 24); }

/* write a pattern by replaceRegion, read it back by getBytes (both through the GPU), compare */
static void roundtrip(struct nvg_device *d, struct nvg_texture *t, uint32_t mip, uint32_t slice, const uint32_t o[3],
                      const uint32_t s[3], uint32_t salt)
{
    size_t n = (size_t)s[0] * s[1] * s[2];
    uint32_t *a = malloc(n * 4), *b = calloc(n, 4);
    for (uint32_t z = 0; z < s[2]; z++)
        for (uint32_t y = 0; y < s[1]; y++)
            for (uint32_t x = 0; x < s[0]; x++) a[(z * s[1] + y) * s[0] + x] = px(x, y, z, salt);
    char why[256];
    int r = nvg_texture_replace(d, t, mip, slice, o, s, a, (uint64_t)s[0] * 4, (uint64_t)s[0] * 4 * s[1], why, sizeof why);
    if (r) fprintf(stderr, "  replace: %s\n", why);
    CHECK(r == 0);
    r = nvg_texture_read(d, t, mip, slice, o, s, b, (uint64_t)s[0] * 4, (uint64_t)s[0] * 4 * s[1], why, sizeof why);
    if (r) fprintf(stderr, "  read: %s\n", why);
    CHECK(r == 0);
    CHECK(!memcmp(a, b, n * 4));
    free(a); free(b);
}

static void types_and_cpu(struct nvg_device *d)
{
    uint32_t o0[3] = { 0, 0, 0 };
    /* 1D, 1D array, 2D with mips, 2D array, cube, 3D: made, written and read back (Shared and Managed) */
    struct nvg_texture *t1 = mk(d, desc2(NVG_TEX_1D, RGBA8, 64, 1, 1, 1, 1, NVG_TEX_USAGE_READ, NVG_STORAGE_SHARED));
    struct nvg_texture *t1a = mk(d, desc2(NVG_TEX_1D_ARRAY, RGBA8, 32, 1, 1, 1, 4, NVG_TEX_USAGE_READ, NVG_STORAGE_MANAGED));
    struct nvg_texture *t2 = mk(d, desc2(NVG_TEX_2D, RGBA8, 64, 32, 1, 7, 1, NVG_TEX_USAGE_READ | NVG_TEX_USAGE_WRITE, NVG_STORAGE_SHARED));
    struct nvg_texture *t2a = mk(d, desc2(NVG_TEX_2D_ARRAY, R32F, 16, 16, 1, 1, 3, NVG_TEX_USAGE_READ, NVG_STORAGE_MANAGED));
    struct nvg_texture *tc = mk(d, desc2(NVG_TEX_CUBE, RGBA8, 8, 8, 1, 4, 1, NVG_TEX_USAGE_READ, NVG_STORAGE_SHARED));
    struct nvg_texture *t3 = mk(d, desc2(NVG_TEX_3D, RGBA8, 8, 8, 8, 4, 1, NVG_TEX_USAGE_READ | NVG_TEX_USAGE_RENDER_TARGET, NVG_STORAGE_SHARED));
    struct nvg_texture_desc ms = desc2(NVG_TEX_2D_MS, RGBA8, 32, 32, 1, 1, 1, NVG_TEX_USAGE_RENDER_TARGET | NVG_TEX_USAGE_READ, NVG_STORAGE_PRIVATE);
    ms.sample_count = 4;
    struct nvg_texture *tms = mk(d, ms);
    struct nvg_texture *td = mk(d, desc2(NVG_TEX_2D, D32F, 32, 32, 1, 1, 1, NVG_TEX_USAGE_RENDER_TARGET | NVG_TEX_USAGE_READ, NVG_STORAGE_PRIVATE));
    /* a multisample depth attachment (the MSAA path of render), with and without shader read */
    for (uint32_t k = 0; k < 2; k++) {
        struct nvg_texture_desc dms = desc2(NVG_TEX_2D_MS, D32F, 32, 32, 1, 1, 1,
                                            NVG_TEX_USAGE_RENDER_TARGET | (k ? NVG_TEX_USAGE_READ : 0), NVG_STORAGE_PRIVATE);
        dms.sample_count = 4;
        struct nvg_texture *x = mk(d, dms);
        CHECK(x != NULL);
        if (x) nvg_texture_destroy(d, x);
    }
    if (!t1 || !t1a || !t2 || !t2a || !tc || !t3 || !tms || !td) return;
    CHECK(t2->mips == 7 && t2->layers == 1 && tc->layers == 6 && t3->layers == 1 && t1a->layers == 4 && t2a->layers == 3);
    CHECK(t2->rid && t2->rid != tc->rid && t2->view && nvg_texture_storage_view(t2) && !nvg_texture_storage_view(tc));
    CHECK(nvg_texture_allocated_size(t2) >= 64 * 32 * 4);
    {
        struct nvg_hz *h = nvg_pq_hazards_lock(nvg_device_queue(d));
        uint32_t m = 0, l = 0;
        CHECK(nvg_hz_shape(h, tc->rid, &m, &l) == 0 && m == 4 && l == 6);
        CHECK(nvg_hz_layout(h, tc->rid, 0, 0) == NVG_LAYOUT_UNDEFINED);
        nvg_pq_hazards_unlock(nvg_device_queue(d));
    }
    uint32_t s1[3] = { 64, 1, 1 }; roundtrip(d, t1, 0, 0, o0, s1, 1);
    uint32_t s1a[3] = { 32, 1, 1 }; roundtrip(d, t1a, 0, 3, o0, s1a, 2);
    uint32_t s2[3] = { 64, 32, 1 }; roundtrip(d, t2, 0, 0, o0, s2, 3);
    uint32_t o2[3] = { 2, 1, 0 }, s2m[3] = { 5, 3, 1 }; roundtrip(d, t2, 2, 0, o2, s2m, 4);   /* level 2 is 16x8 */
    uint32_t s2a[3] = { 16, 16, 1 }; roundtrip(d, t2a, 0, 2, o0, s2a, 5);
    uint32_t sc[3] = { 4, 4, 1 }; roundtrip(d, tc, 1, 3, o0, sc, 6);   /* face 3, level 1 */
    uint32_t o3[3] = { 1, 2, 3 }, s3[3] = { 4, 4, 4 }; roundtrip(d, t3, 0, 0, o3, s3, 7);
    {   /* a region of 11 MB through the pipelined upload (two 4 MiB staging halves, 3 chunks, the last one short), at an offset */
        struct nvg_texture *tb = mk(d, desc2(NVG_TEX_2D, RGBA8, 1536, 1926, 1, 2, 1, NVG_TEX_USAGE_READ, NVG_STORAGE_SHARED));
        uint32_t ob[3] = { 3, 5, 0 }, sb[3] = { 1500, 1900, 1 }; roundtrip(d, tb, 0, 0, ob, sb, 9);
        nvg_texture_destroy(d, tb);
    }
    uint32_t s3m[3] = { 2, 2, 2 }; roundtrip(d, t3, 2, 0, o0, s3m, 8);   /* level 2 is 2x2x2 */
    {   /* the layout after the read: TRANSFER_SRC, as the copy left it */
        struct nvg_hz *h = nvg_pq_hazards_lock(nvg_device_queue(d));
        CHECK(nvg_hz_layout(h, t2->rid, 2, 0) == NVG_LAYOUT_TRANSFER_SRC);
        nvg_pq_hazards_unlock(nvg_device_queue(d));
    }
    /* refused CPU access: outside the level, Private, multisample */
    char why[256];
    uint32_t big[3] = { 65, 1, 1 }, v = 0;
    CHECK(nvg_texture_replace(d, t2, 0, 0, o0, big, &v, 4 * 65, 0, why, sizeof why) == -1 && strstr(why, "outside"));
    uint32_t one[3] = { 1, 1, 1 };
    CHECK(nvg_texture_replace(d, td, 0, 0, o0, one, &v, 4, 0, why, sizeof why) == -1 && strstr(why, "Private"));
    CHECK(nvg_texture_read(d, t2, 7, 0, o0, one, &v, 4, 0, why, sizeof why) == -1 && strstr(why, "level"));
    struct nvg_texture *all[] = { t1, t1a, t2, t2a, tc, t3, tms, td };
    for (size_t i = 0; i < sizeof all / sizeof *all; i++) nvg_texture_destroy(d, all[i]);
}

static void refusals(struct nvg_device *d)
{
    CHECK(refused(d, desc2(NVG_TEX_2D, ASTC4, 16, 16, 1, 1, 1, NVG_TEX_USAGE_READ, NVG_STORAGE_PRIVATE), "ASTC"));
    const struct nvg_device_caps *k = nvg_device_caps(d);
    /* the optional features: refused without them, made with them (lavapipe has them all) */
    if (!k->texture_bc) CHECK(refused(d, desc2(NVG_TEX_2D, BC1, 16, 16, 1, 1, 1, NVG_TEX_USAGE_READ, NVG_STORAGE_PRIVATE), "textureCompressionBC"));
    if (!nvg_texfmt_a8_native(NULL)) CHECK(refused(d, desc2(NVG_TEX_2D, A8, 16, 16, 1, 1, 1, NVG_TEX_USAGE_WRITE, NVG_STORAGE_PRIVATE), "A8Unorm"));
    if (!k->image_cube_array) CHECK(refused(d, desc2(NVG_TEX_CUBE_ARRAY, RGBA8, 16, 16, 1, 1, 2, NVG_TEX_USAGE_READ, NVG_STORAGE_PRIVATE), "imageCubeArray"));
    CHECK(refused(d, desc2(NVG_TEX_BUFFER, RGBA8, 16, 1, 1, 1, 1, NVG_TEX_USAGE_READ, NVG_STORAGE_PRIVATE), "TextureBuffer"));
    CHECK(refused(d, desc2(NVG_TEX_2D, RGBA8, 16, 16, 1, 1, 1, NVG_TEX_USAGE_READ, 3), "Memoryless"));
    CHECK(refused(d, desc2(NVG_TEX_2D, RGBA8, 16, 16, 1, 6, 1, NVG_TEX_USAGE_READ, NVG_STORAGE_PRIVATE), "mipmap"));
    CHECK(refused(d, desc2(NVG_TEX_CUBE, RGBA8, 16, 8, 1, 1, 1, NVG_TEX_USAGE_READ, NVG_STORAGE_PRIVATE), "square"));
    CHECK(refused(d, desc2(NVG_TEX_2D, 9999, 16, 16, 1, 1, 1, NVG_TEX_USAGE_READ, NVG_STORAGE_PRIVATE), "MTLPixelFormat"));
    CHECK(refused(d, desc2(NVG_TEX_2D, RGBA8_SRGB, 16, 16, 1, 1, 1, NVG_TEX_USAGE_WRITE, NVG_STORAGE_PRIVATE), "STORAGE"));
    {   /* Apple's XR on the GPU only: a Private one is made, a Shared one refuses CPU access */
        char why[256];
        struct nvg_texture *xr = NULL;
        struct nvg_texture_desc xd = desc2(NVG_TEX_2D, 552 /* BGRA10_XR */, 16, 16, 1, 1, 1, NVG_TEX_USAGE_READ | NVG_TEX_USAGE_RENDER_TARGET, NVG_STORAGE_SHARED);
        CHECK(nvg_texture_create(d, &xd, &xr, why, sizeof why) == 0 && xr);
        uint8_t px[16 * 8] = { 0 };
        const uint32_t o[3] = { 0, 0, 0 }, sz[3] = { 16, 1, 1 };
        CHECK(nvg_texture_replace(d, xr, 0, 0, o, sz, px, sizeof px, 0, why, sizeof why) != 0 && strstr(why, "XR"));
        nvg_texture_destroy(d, xr);
    }
    CHECK(refused(d, desc2(NVG_TEX_2D, 31 /* RG8Unorm_sRGB */, 16, 16, 1, 1, 1, NVG_TEX_USAGE_READ, NVG_STORAGE_PRIVATE), "Apple"));
    struct nvg_texture_desc ms = desc2(NVG_TEX_2D_MS, RGBA8, 32, 32, 1, 1, 1, NVG_TEX_USAGE_WRITE, NVG_STORAGE_PRIVATE);
    ms.sample_count = 4;
    if (!k->storage_multisample) CHECK(refused(d, ms, "shaderStorageImageMultisample"));
    else { struct nvg_texture *m = mk(d, ms); if (m) { CHECK(nvg_texture_storage_view(m) != VK_NULL_HANDLE); nvg_texture_destroy(d, m); } }
    /* A8Unorm: VK_FORMAT_A8_UNORM_KHR when the device has it as a render target (then also a render target here),
     * else R8 under a (0, 0, 0, R) swizzle: sampled view made, no storage view */
    struct nvg_texture *a8 = mk(d, desc2(NVG_TEX_2D, A8, 16, 16, 1, 1, 1, NVG_TEX_USAGE_READ, NVG_STORAGE_SHARED));
    if (nvg_texfmt_a8_native(NULL)) {
        if (a8) { CHECK(a8->format == (VkFormat)1000470001 && a8->view); nvg_texture_destroy(d, a8); }
        struct nvg_texture *a8rt = mk(d, desc2(NVG_TEX_2D, A8, 16, 16, 1, 1, 1, NVG_TEX_USAGE_READ | NVG_TEX_USAGE_RENDER_TARGET, NVG_STORAGE_PRIVATE));
        CHECK(a8rt != NULL);
        if (a8rt) nvg_texture_destroy(d, a8rt);
    } else if (a8) { CHECK(a8->format == VK_FORMAT_R8_UNORM && a8->view && !nvg_texture_storage_view(a8)); nvg_texture_destroy(d, a8); }
}

/* the optional features, when the device has them: BC (bytes copied as they are) and cube arrays */
static void optional(struct nvg_device *d, struct nvg_cq *q)
{
    const struct nvg_device_caps *k = nvg_device_caps(d);
    char why[256];
    uint32_t o0[3] = { 0, 0, 0 };
    if (k->texture_bc) {
        struct nvg_texture *bc = mk(d, desc2(NVG_TEX_2D, BC1, 8, 8, 1, 2, 1, NVG_TEX_USAGE_READ, NVG_STORAGE_SHARED));
        struct nvg_buffer *out = NULL;
        CHECK(nvg_buffer_create(d, 64, NVG_STORAGE_SHARED, &out) == 0);
        if (bc && out) {
            uint8_t blk[32], back[32];
            for (int i = 0; i < 32; i++) blk[i] = (uint8_t)(i * 7 + 1);
            uint32_t s8[3] = { 8, 8, 1 }, s4[3] = { 4, 4, 1 }, bad[3] = { 3, 4, 1 };
            CHECK(nvg_texture_replace(d, bc, 0, 0, o0, s8, blk, 16, 0, why, sizeof why) == 0);   /* 2 x 2 blocks */
            CHECK(nvg_texture_read(d, bc, 0, 0, o0, s8, back, 16, 0, why, sizeof why) == 0 && !memcmp(blk, back, 32));
            CHECK(nvg_texture_replace(d, bc, 1, 0, o0, s4, blk, 8, 0, why, sizeof why) == 0);    /* level 1: one block */
            struct nvg_cmd *c = nvg_cmd_create(d, q);
            nvg_blit_texture_to_buffer(c, bc, 0, 1, o0, s4, out, 0, 8, 0);
            run(c);
            CHECK(!memcmp(out->contents, blk, 8));
            CHECK(nvg_texture_replace(d, bc, 0, 0, o0, bad, blk, 8, 0, why, sizeof why) == -1);   /* not whole blocks */
            /* a level smaller than a block (8x8, level 2 = 2x2) is copied as one whole 4x4 block, as Metal sizes it
             * (Angry Birds' BC3 mips, K1 2026-12-14) */
            struct nvg_texture *bm = mk(d, desc2(NVG_TEX_2D, BC1, 8, 8, 1, 3, 1, NVG_TEX_USAGE_READ, NVG_STORAGE_SHARED));
            if (bm) {
                memcpy(out->contents, blk + 8, 8);
                memset((uint8_t *)out->contents + 16, 0, 8);
                c = nvg_cmd_create(d, q);
                nvg_blit_buffer_to_texture(c, out, 0, 8, 0, s4, bm, 0, 2, o0);
                nvg_blit_texture_to_buffer(c, bm, 0, 2, o0, s4, out, 16, 8, 0);
                run(c);
                CHECK(!memcmp((uint8_t *)out->contents + 16, blk + 8, 8));
                uint32_t s8b[3] = { 8, 4, 1 };   /* two blocks into a level of one: still refused */
                c = nvg_cmd_create(d, q);
                nvg_blit_texture_to_buffer(c, bm, 0, 2, o0, s8b, out, 16, 16, 0);
                CHECK(nvg_cmd_error(c) == -1 && strstr(nvg_cmd_error_text(c), "outside"));
                nvg_cmd_release(c);
                /* C-121: texture to texture, level 2 (2x2) of one into level 2 of another, sized 2x2 and as a whole block */
                struct nvg_texture *bn = mk(d, desc2(NVG_TEX_2D, BC1, 8, 8, 1, 3, 1, NVG_TEX_USAGE_READ, NVG_STORAGE_SHARED));
                if (bn) {
                    uint32_t s2[3] = { 2, 2, 1 };
                    for (int k = 0; k < 2; k++) {
                        memset((uint8_t *)out->contents + 32, 0, 8);
                        c = nvg_cmd_create(d, q);
                        nvg_blit_copy_texture(c, bm, 0, 2, o0, k ? s4 : s2, bn, 0, 2, o0);
                        nvg_blit_texture_to_buffer(c, bn, 0, 2, o0, s2, out, 32, 8, 0);
                        CHECK(nvg_cmd_error(c) == 0);
                        run(c);
                        CHECK(!memcmp((uint8_t *)out->contents + 32, blk + 8, 8));
                    }
                    nvg_texture_destroy(d, bn);
                }
                nvg_texture_destroy(d, bm);
            }
        }
        nvg_texture_destroy(d, bc); nvg_buffer_destroy(d, out);
    }
    if (k->image_cube_array) {
        struct nvg_texture *ca = mk(d, desc2(NVG_TEX_CUBE_ARRAY, RGBA8, 4, 4, 1, 1, 2, NVG_TEX_USAGE_READ, NVG_STORAGE_SHARED));
        if (ca) {
            CHECK(ca->layers == 12);
            uint32_t s4[3] = { 4, 4, 1 };
            roundtrip(d, ca, 0, 7, o0, s4, 12);   /* cube 1, face 1 */
            struct nvg_texture *v = NULL;
            CHECK(nvg_texture_create_view(d, ca, RGBA8, NVG_TEX_CUBE, 0, 1, 6, 6, 0, &v, why, sizeof why) == 0 && v);
            nvg_texture_destroy(d, v);
            nvg_texture_destroy(d, ca);
        }
    }
}

static void blits(struct nvg_device *d, struct nvg_cq *q)
{
    struct nvg_texture *a = mk(d, desc2(NVG_TEX_2D_ARRAY, RGBA8, 16, 16, 1, 5, 2, NVG_TEX_USAGE_READ, NVG_STORAGE_PRIVATE));
    struct nvg_texture *b = mk(d, desc2(NVG_TEX_2D, RGBA8, 16, 16, 1, 5, 1, NVG_TEX_USAGE_READ, NVG_STORAGE_PRIVATE));
    struct nvg_texture *dd = mk(d, desc2(NVG_TEX_2D, D32S8, 8, 8, 1, 1, 1, NVG_TEX_USAGE_READ | NVG_TEX_USAGE_RENDER_TARGET, NVG_STORAGE_PRIVATE));
    struct nvg_buffer *in = NULL, *out = NULL;
    CHECK(nvg_buffer_create(d, 16 * 16 * 4 * 2, NVG_STORAGE_SHARED, &in) == 0);
    CHECK(nvg_buffer_create(d, 16 * 16 * 4 * 2, NVG_STORAGE_SHARED, &out) == 0);
    if (!a || !b || !dd || !in || !out) return;
    uint32_t *src = in->contents;
    for (uint32_t i = 0; i < 16 * 16; i++) src[i] = px(i % 16, i / 16, 0, 0x5a);
    /* level 0 of slice 1: two colours in 2x2 blocks (a level built by averaging 2x2 stays exact) */
    for (uint32_t y = 0; y < 16; y++)
        for (uint32_t x = 0; x < 16; x++) src[256 + y * 16 + x] = ((x / 2 + y / 2) & 1) ? 0xff00ff00u : 0x0000ff00u;
    uint32_t o0[3] = { 0, 0, 0 }, s16[3] = { 16, 16, 1 }, o4[3] = { 4, 4, 0 }, s8[3] = { 8, 8, 1 };
    struct nvg_cmd *c = nvg_cmd_create(d, q);
    nvg_blit_buffer_to_texture(c, in, 0, 64, 0, s16, a, 0, 0, o0);
    nvg_blit_buffer_to_texture(c, in, 1024, 64, 0, s16, a, 1, 0, o0);
    nvg_blit_copy_texture(c, a, 0, 0, o4, s8, b, 0, 0, o0);         /* a[0] (4,4)+8x8 -> b (0,0) */
    nvg_blit_generate_mipmaps(c, a);
    nvg_blit_texture_to_buffer(c, b, 0, 0, o0, s8, out, 0, 32, 0);  /* b's 8x8 corner */
    uint32_t s2[3] = { 8, 8, 1 };
    nvg_blit_texture_to_buffer(c, a, 1, 1, o0, s2, out, 1024, 32, 0);   /* slice 1, level 1 (8x8) */
    run(c);
    const uint32_t *o = out->contents;
    int ok = 1;
    for (uint32_t y = 0; y < 8; y++)
        for (uint32_t x = 0; x < 8; x++) ok &= o[y * 8 + x] == px(x + 4, y + 4, 0, 0x5a);
    CHECK(ok);
    ok = 1;
    for (uint32_t y = 0; y < 8; y++)
        for (uint32_t x = 0; x < 8; x++) ok &= o[256 + y * 8 + x] == (((x + y) & 1) ? 0xff00ff00u : 0x0000ff00u);
    CHECK(ok);
    /* an overlapping copy inside one level moves the old texels, as on Apple (Maps shifting its atlas: the refusal cost
     * the whole command buffer and left noise where it was to draw) */
    struct nvg_texture *m = mk(d, desc2(NVG_TEX_2D, RGBA8, 16, 16, 1, 1, 1, NVG_TEX_USAGE_READ, NVG_STORAGE_PRIVATE));
    if (m) {
        uint32_t s12[3] = { 12, 12, 1 };
        c = nvg_cmd_create(d, q);
        nvg_blit_buffer_to_texture(c, in, 0, 64, 0, s16, m, 0, 0, o0);
        nvg_blit_copy_texture(c, m, 0, 0, o0, s12, m, 0, 0, o4);
        nvg_blit_texture_to_buffer(c, m, 0, 0, o0, s16, out, 0, 64, 0);
        run(c);
        ok = 1;
        for (uint32_t y = 0; y < 16; y++)
            for (uint32_t x = 0; x < 16; x++)
                ok &= o[y * 16 + x] == (x >= 4 && y >= 4 ? px(x - 4, y - 4, 0, 0x5a) : px(x, y, 0, 0x5a));
        CHECK(ok);
        nvg_texture_destroy(d, m);
    }
    /* refusals land in the command buffer, with the reason */
    c = nvg_cmd_create(d, q);
    uint32_t s32[3] = { 32, 1, 1 };
    nvg_blit_buffer_to_texture(c, in, 0, 128, 0, s32, b, 0, 0, o0);
    CHECK(nvg_cmd_error(c) == -1 && strstr(nvg_cmd_error_text(c), "outside"));
    nvg_cmd_release(c);
    c = nvg_cmd_create(d, q);
    uint32_t s1[3] = { 8, 8, 1 };
    nvg_blit_texture_to_buffer(c, dd, 0, 0, o0, s1, out, 0, 32, 0);
    CHECK(nvg_cmd_error(c) == -1 && strstr(nvg_cmd_error_text(c), "DepthFromDepthStencil"));
    nvg_cmd_release(c);
    /* C-110: a buffer -> texture copy that fails names the format, the texture's size and the region */
    c = nvg_cmd_create(d, q);
    nvg_blit_buffer_to_texture(c, in, 4096, 64, 0, s16, b, 0, 0, o0);   /* 1024 bytes asked at 4096 of a 2048-byte buffer */
    CHECK(nvg_cmd_error(c) == -1 && strstr(nvg_cmd_error_text(c), "past the buffer") && strstr(nvg_cmd_error_text(c), "RGBA8Unorm") &&
          strstr(nvg_cmd_error_text(c), "16x16x1") && strstr(nvg_cmd_error_text(c), "(0,0,0)+(16,16,1)"));
    if (nvg_cmd_error(c)) printf("test_textures: C-110 %s\n", nvg_cmd_error_text(c));
    nvg_cmd_release(c);
    /* depth and stencil of a D32S8 texture, each up from a buffer and back to a buffer, compared (the GPU probe's blit-ds) */
    float *dv = in->contents;
    uint8_t *sv = (uint8_t *)in->contents + 512;
    for (uint32_t i = 0; i < 64; i++) { dv[i] = (float)i / 64.0f; sv[i] = (uint8_t)(i * 3 + 1); }
    memset(out->contents, 0xcd, 2048);
    c = nvg_cmd_create(d, q);
    nvg_blit_buffer_to_texture_opt(c, in, 0, 32, 0, s1, dd, 0, 0, o0, NVG_BLIT_DEPTH_FROM_DEPTH_STENCIL);
    nvg_blit_buffer_to_texture_opt(c, in, 512, 8, 0, s1, dd, 0, 0, o0, NVG_BLIT_STENCIL_FROM_DEPTH_STENCIL);
    nvg_blit_texture_to_buffer_opt(c, dd, 0, 0, o0, s1, out, 0, 32, 0, NVG_BLIT_DEPTH_FROM_DEPTH_STENCIL);
    nvg_blit_texture_to_buffer_opt(c, dd, 0, 0, o0, s1, out, 1024, 8, 0, NVG_BLIT_STENCIL_FROM_DEPTH_STENCIL);
    run(c);
    CHECK(!memcmp(out->contents, dv, 256));
    CHECK(!memcmp((const uint8_t *)out->contents + 1024, sv, 64));
    /* and in two command buffers: the upload, then the read back */
    memset(out->contents, 0xcd, 2048);
    c = nvg_cmd_create(d, q);
    nvg_blit_buffer_to_texture_opt(c, in, 512, 8, 0, s1, dd, 0, 0, o0, NVG_BLIT_STENCIL_FROM_DEPTH_STENCIL);
    run(c);
    c = nvg_cmd_create(d, q);
    nvg_blit_texture_to_buffer_opt(c, dd, 0, 0, o0, s1, out, 0, 32, 0, NVG_BLIT_DEPTH_FROM_DEPTH_STENCIL);
    nvg_blit_texture_to_buffer_opt(c, dd, 0, 0, o0, s1, out, 1024, 8, 0, NVG_BLIT_STENCIL_FROM_DEPTH_STENCIL);
    run(c);
    CHECK(!memcmp(out->contents, dv, 256));
    CHECK(!memcmp((const uint8_t *)out->contents + 1024, sv, 64));
    /* copy of every level and slice */
    struct nvg_texture *a2 = mk(d, desc2(NVG_TEX_2D_ARRAY, RGBA8, 16, 16, 1, 5, 2, NVG_TEX_USAGE_READ, NVG_STORAGE_PRIVATE));
    if (a2) {
        c = nvg_cmd_create(d, q);
        nvg_blit_copy_texture_all(c, a, a2);
        nvg_blit_texture_to_buffer(c, a2, 1, 1, o0, s2, out, 0, 32, 0);
        run(c);
        ok = 1;
        for (uint32_t y = 0; y < 8; y++)
            for (uint32_t x = 0; x < 8; x++) ok &= ((const uint32_t *)out->contents)[y * 8 + x] == (((x + y) & 1) ? 0xff00ff00u : 0x0000ff00u);
        CHECK(ok);
        nvg_texture_destroy(d, a2);
    }
    nvg_texture_destroy(d, a); nvg_texture_destroy(d, b); nvg_texture_destroy(d, dd);
    nvg_buffer_destroy(d, in); nvg_buffer_destroy(d, out);
}

static void views(struct nvg_device *d, struct nvg_cq *q)
{
    char why[256];
    struct nvg_texture *p = mk(d, desc2(NVG_TEX_2D_ARRAY, RGBA8, 8, 8, 1, 3, 6, NVG_TEX_USAGE_READ | NVG_TEX_USAGE_WRITE, NVG_STORAGE_SHARED));
    if (!p) return;
    uint32_t o0[3] = { 0, 0, 0 }, s4[3] = { 4, 4, 1 };
    roundtrip(d, p, 1, 4, o0, s4, 9);   /* level 1, slice 4 */
    struct nvg_texture *v = NULL, *cube = NULL, *srgb = NULL, *sw = NULL, *vv = NULL;
    /* a 2D view of level 1..2, slice 4: its level 0 is the parent's level 1 */
    CHECK(nvg_texture_create_view(d, p, RGBA8, NVG_TEX_2D, 1, 2, 4, 1, 0, &v, why, sizeof why) == 0 && v);
    CHECK(nvg_texture_create_view(d, p, RGBA8, NVG_TEX_CUBE, 0, 3, 0, 6, 0, &cube, why, sizeof why) == 0 && cube);
    CHECK(nvg_texture_create_view(d, p, RGBA8_SRGB, NVG_TEX_2D_ARRAY, 0, 3, 0, 6, 0, &srgb, why, sizeof why) == 0 && srgb);
    uint32_t bgra = 4u | 3u << 8 | 2u << 16 | 5u << 24;   /* (B, G, R, A) */
    CHECK(nvg_texture_create_view(d, p, RGBA8, NVG_TEX_2D_ARRAY, 0, 1, 0, 2, bgra, &sw, why, sizeof why) == 0 && sw);
    if (sw) CHECK(sw->view && nvg_texture_storage_view(sw) && nvg_texture_storage_view(sw) != sw->view);
    if (srgb) CHECK(!nvg_texture_storage_view(srgb) && srgb->format == VK_FORMAT_R8G8B8A8_SRGB);
    CHECK(nvg_texture_create_view(d, p, R32F, NVG_TEX_2D, 0, 1, 0, 1, 0, &vv, why, sizeof why) == -1 && strstr(why, "PixelFormatView"));
    CHECK(nvg_texture_create_view(d, p, RGBA8, NVG_TEX_3D, 0, 1, 0, 1, 0, &vv, why, sizeof why) == -1);
    CHECK(nvg_texture_create_view(d, p, RGBA8, NVG_TEX_2D, 0, 4, 0, 1, 0, &vv, why, sizeof why) == -1 && strstr(why, "outside"));
    if (v) {   /* a view of a view, read through the GPU: the parent's level 1, slice 4 */
        CHECK(nvg_texture_create_view(d, v, RGBA8, NVG_TEX_2D, 0, 1, 0, 1, 0, &vv, why, sizeof why) == 0 && vv);
        struct nvg_buffer *out = NULL;
        CHECK(nvg_buffer_create(d, 4 * 4 * 4, NVG_STORAGE_SHARED, &out) == 0);
        if (vv && out) {
            struct nvg_cmd *c = nvg_cmd_create(d, q);
            nvg_blit_texture_to_buffer(c, vv, 0, 0, o0, s4, out, 0, 16, 0);
            run(c);
            int ok = 1;
            for (uint32_t y = 0; y < 4; y++)
                for (uint32_t x = 0; x < 4; x++) ok &= ((const uint32_t *)out->contents)[y * 4 + x] == px(x, y, 0, 9);
            CHECK(ok);
            struct nvg_hz_use u = nvg_texture_use(vv, 0, 1, 0, 1, 0, 0, NVG_LAYOUT_GENERAL);
            CHECK(u.rid == p->rid && u.base_mip == 1 && u.base_layer == 4);
        }
        nvg_buffer_destroy(d, out);
        VkImageView at = nvg_texture_attachment_view(d, v, 0, 0, 1);
        CHECK(at == VK_NULL_HANDLE);   /* no RenderTarget usage */
    }
    /* the parent goes first: its image lives until the last view is gone */
    nvg_texture_destroy(d, p);
    nvg_device_collect(d);
    nvg_texture_destroy(d, vv); nvg_texture_destroy(d, v); nvg_texture_destroy(d, cube); nvg_texture_destroy(d, srgb);
    nvg_texture_destroy(d, sw);
    /* attachment views of a render target: cached */
    struct nvg_texture *rt = mk(d, desc2(NVG_TEX_2D_ARRAY, RGBA8, 8, 8, 1, 2, 3, NVG_TEX_USAGE_RENDER_TARGET, NVG_STORAGE_PRIVATE));
    struct nvg_texture *r3 = mk(d, desc2(NVG_TEX_3D, RGBA8, 8, 8, 4, 1, 1, NVG_TEX_USAGE_RENDER_TARGET, NVG_STORAGE_PRIVATE));
    if (rt) {
        VkImageView a1 = nvg_texture_attachment_view(d, rt, 1, 2, 1), a2 = nvg_texture_attachment_view(d, rt, 1, 2, 1);
        CHECK(a1 && a1 == a2 && !rt->view);
        CHECK(nvg_texture_attachment_view(d, rt, 0, 0, 3) != VK_NULL_HANDLE);
        CHECK(nvg_texture_attachment_view(d, rt, 0, 2, 2) == VK_NULL_HANDLE);
    }
    if (r3) CHECK(nvg_texture_attachment_view(d, r3, 0, 3, 1) != VK_NULL_HANDLE);   /* a depth slice of a 3D texture */
    nvg_texture_destroy(d, rt); nvg_texture_destroy(d, r3);
}

static void linear(struct nvg_device *d, struct nvg_cq *q)
{
    char why[256];
    uint64_t al = nvg_texture_linear_alignment(d, RGBA8);
    CHECK(al > 0 && !(al & (al - 1)));
    uint64_t bpr = (20 * 4 + al - 1) / al * al;
    struct nvg_buffer *b = NULL, *out = NULL;
    CHECK(nvg_buffer_create(d, bpr * 16 + 65536, NVG_STORAGE_SHARED, &b) == 0);
    CHECK(nvg_buffer_create(d, 20 * 16 * 4, NVG_STORAGE_SHARED, &out) == 0);
    if (!b || !out) return;
    struct nvg_texture *t = NULL;
    struct nvg_texture_desc ld = desc2(NVG_TEX_2D, RGBA8, 20, 16, 1, 1, 1, NVG_TEX_USAGE_READ, NVG_STORAGE_SHARED);
    int r = nvg_texture_create_on_buffer(d, &ld, b, 0, bpr, &t, why, sizeof why);
    if (r) fprintf(stderr, "  linear: %s\n", why);
    CHECK(r == 0 && t);
    if (t) {
        uint32_t o0[3] = { 0, 0, 0 }, s[3] = { 20, 16, 1 };
        uint32_t *a = malloc(20 * 16 * 4);
        for (uint32_t i = 0; i < 20 * 16; i++) a[i] = px(i % 20, i / 20, 0, 0x33);
        CHECK(nvg_texture_replace(d, t, 0, 0, o0, s, a, 80, 0, why, sizeof why) == 0);   /* directly, into the buffer */
        CHECK(((const uint32_t *)b->contents)[bpr / 4 * 3 + 5] == px(5, 3, 0, 0x33));
        struct nvg_cmd *c = nvg_cmd_create(d, q);
        nvg_blit_texture_to_buffer(c, t, 0, 0, o0, s, out, 0, 80, 0);   /* and through the GPU */
        run(c);
        CHECK(!memcmp(out->contents, a, 20 * 16 * 4));
        free(a);
        nvg_texture_destroy(d, t);
    }
    if (!nvg_tex_dev(d)->drm_modifier) {   /* a pitch the driver does not lay out is refused, never guessed */
        CHECK(nvg_texture_create_on_buffer(d, &ld, b, 0, bpr + al, &t, why, sizeof why) != 0 && strstr(why, "rows of"));
    }
    /* C-135: a BGRA8 texture over a buffer seen as RGBA8 (and the other way round, and sRGB): the same texel in another
     * channel order is a valid view without PixelFormatView; the view reads the buffer's bytes */
    {
        struct nvg_texture_desc bd = desc2(NVG_TEX_2D, BGRA8, 20, 16, 1, 1, 1, NVG_TEX_USAGE_READ, NVG_STORAGE_SHARED);
        struct nvg_texture *bt = NULL, *v = NULL, *vs = NULL, *rv = NULL;
        CHECK(nvg_texture_create_on_buffer(d, &bd, b, 0, bpr, &bt, why, sizeof why) == 0 && bt);
        if (bt) {
            int r2 = nvg_texture_create_view(d, bt, RGBA8, NVG_TEX_2D, 0, 1, 0, 1, 0, &v, why, sizeof why);
            if (r2) fprintf(stderr, "  BGRA8 as RGBA8: %s\n", why);
            CHECK(r2 == 0 && v && v->format == VK_FORMAT_R8G8B8A8_UNORM);
            CHECK(nvg_texture_create_view(d, bt, RGBA8_SRGB, NVG_TEX_2D, 0, 1, 0, 1, 0, &vs, why, sizeof why) == 0 && vs);
            if (v) {
                for (uint32_t i = 0; i < 16; i++) ((uint32_t *)b->contents)[i] = 0x11223300u + i;
                uint32_t o0[3] = { 0, 0, 0 }, s1[3] = { 16, 1, 1 };
                struct nvg_cmd *c = nvg_cmd_create(d, q);
                nvg_blit_texture_to_buffer(c, v, 0, 0, o0, s1, out, 0, 64, 0);
                run(c);
                int ok = 1;
                for (uint32_t i = 0; i < 16; i++) ok &= ((const uint32_t *)out->contents)[i] == 0x11223300u + i;
                CHECK(ok);
            }
            /* a format of another kind still needs PixelFormatView */
            CHECK(nvg_texture_create_view(d, bt, R32F, NVG_TEX_2D, 0, 1, 0, 1, 0, &rv, why, sizeof why) == -1 && strstr(why, "PixelFormatView"));
        }
        nvg_texture_destroy(d, v); nvg_texture_destroy(d, vs); nvg_texture_destroy(d, bt);
        /* an optimal RGBA8 texture seen as BGRA8 */
        struct nvg_texture *ot = mk(d, desc2(NVG_TEX_2D, RGBA8, 8, 8, 1, 1, 1, NVG_TEX_USAGE_READ, NVG_STORAGE_PRIVATE));
        v = NULL;
        if (ot) CHECK(nvg_texture_create_view(d, ot, BGRA8, NVG_TEX_2D, 0, 1, 0, 1, 0, &v, why, sizeof why) == 0 && v);
        nvg_texture_destroy(d, v); nvg_texture_destroy(d, ot);
    }
    nvg_buffer_destroy(d, b); nvg_buffer_destroy(d, out);
}

#ifdef TEST_WITH_ARGS
#include "nvg_args.h"
/* a linear texture over a no-copy buffer (the app's pages imported as host memory): the image is made for that
 * handle type, as Vulkan requires to bind it to imported memory; the app's pages hold what the GPU writes */
static void linear_nocopy(struct nvg_device *d, struct nvg_cq *q)
{
    char why[256];
    const struct nvg_device_caps *caps = nvg_device_caps(d);
    if (!caps->external_memory_host) { printf("test_textures: no-copy linear texture skipped (no external_memory_host)\n"); return; }
    uint64_t al = nvg_texture_linear_alignment(d, RGBA8);
    uint64_t bpr = (20 * 4 + al - 1) / al * al;
    size_t pal = (size_t)caps->host_pointer_alignment, len = (size_t)((bpr * 16 + pal - 1) / pal * pal);
    uint8_t *mem = aligned_alloc(pal, len);
    CHECK(mem != NULL);
    if (!mem) return;
    memset(mem, 0, len);
    struct nvg_buffer *b = NULL, *src = NULL;
    struct nvg_nocopy *nc = NULL;
    CHECK(nvg_args_buffer_nocopy(d, mem, len, &b, &nc, why, sizeof why) == 0 && b);
    CHECK(nvg_buffer_create(d, 20 * 16 * 4, NVG_STORAGE_SHARED, &src) == 0 && src);
    if (!b || !src) { free(mem); return; }
    struct nvg_texture *t = NULL;
    struct nvg_texture_desc ld = desc2(NVG_TEX_2D, RGBA8, 20, 16, 1, 1, 1, NVG_TEX_USAGE_READ, NVG_STORAGE_SHARED);
    int r = nvg_texture_create_on_buffer_ex(d, &ld, b, 0, bpr, VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT, &t, why, sizeof why);
    if (r) printf("test_textures: no-copy linear texture refused here: %s\n", why);
    else {
        uint32_t *a = src->contents;
        for (uint32_t i = 0; i < 20 * 16; i++) a[i] = px(i % 20, i / 20, 0, 0x5a);
        uint32_t o0[3] = { 0, 0, 0 }, sz[3] = { 20, 16, 1 };
        struct nvg_cmd *c = nvg_cmd_create(d, q);
        nvg_blit_buffer_to_texture(c, src, 0, 80, 0, sz, t, 0, 0, o0);   /* the GPU writes the app's pages */
        run(c);
        CHECK(((const uint32_t *)mem)[bpr / 4 * 7 + 11] == px(11, 7, 0, 0x5a));
        nvg_texture_destroy(d, t);
    }
    nvg_buffer_destroy(d, src);
    nvg_args_nocopy_destroy(d, b, nc, free, mem);
}

/* newTextureWithBytesNoCopy: a texture straight over the app's pages, rows packed tight; BGRA8, and BC1 (blocks) when
 * the driver samples linear BC1; the app's memory goes back only after the texture and the import are released */
static int nocopy_done;
static void nocopy_free(void *p) { nocopy_done++; free(p); }
static void bytes_nocopy(struct nvg_device *d, struct nvg_cq *q)
{
    char why[256];
    const struct nvg_device_caps *caps = nvg_device_caps(d);
    if (!caps->external_memory_host) { printf("test_textures: bytes no-copy skipped (no external_memory_host)\n"); return; }
    size_t pal = (size_t)caps->host_pointer_alignment;
    /* earlier sections' memory comes back here (same syncval note as at the end of each case below) */
    ((PFN_vkDeviceWaitIdle)nvg_device_gdpa(d)(nvg_device_vk(d), "vkDeviceWaitIdle"))(nvg_device_vk(d));
    static const struct { uint32_t fmt, w, h, row, rows; const char *name; } cs[] = {
        { BGRA8, 64, 16, 256, 16, "BGRA8" }, { BC1, 64, 64, 128, 16, "BC1" } };
    for (size_t i = 0; i < sizeof cs / sizeof *cs; i++) {
        size_t len = ((size_t)cs[i].row * cs[i].rows + pal - 1) / pal * pal;
        uint8_t *mem = aligned_alloc(pal, len);
        CHECK(mem != NULL);
        if (!mem) return;
        for (size_t k = 0; k < len; k++) mem[k] = (uint8_t)(k * 29u + i);
        struct nvg_buffer *b = NULL, *out = NULL;
        struct nvg_nocopy *nc = NULL;
        CHECK(nvg_args_buffer_nocopy(d, mem, len, &b, &nc, why, sizeof why) == 0 && b);
        CHECK(nvg_buffer_create(d, (uint64_t)cs[i].row * cs[i].rows, NVG_STORAGE_SHARED, &out) == 0 && out);
        if (!b || !out) { free(mem); return; }
        struct nvg_texture *t = NULL;
        struct nvg_texture_desc ld = desc2(NVG_TEX_2D, cs[i].fmt, cs[i].w, cs[i].h, 1, 1, 1, NVG_TEX_USAGE_READ, NVG_STORAGE_SHARED);
        if (cs[i].fmt == BC1)   /* without the flag a linear BC texture is refused (Metal's buffer textures) */
            CHECK(nvg_texture_create_on_buffer_ex(d, &ld, b, 0, cs[i].row, VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT, &t,
                                                  why, sizeof why) == -1 && strstr(why, "uncompressed"));
        ld.usage |= (uint32_t)NVG_TEX_USAGE_LINEAR_BLOCKS;
        int r = nvg_texture_create_on_buffer_ex(d, &ld, b, 0, cs[i].row, VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT, &t,
                                                why, sizeof why);
        if (r) {
            printf("test_textures: bytes no-copy %s refused here: %s\n", cs[i].name, why);
            CHECK(cs[i].fmt == BC1 && strstr(why, "linear"));   /* only a linear BC1 the driver cannot sample may be refused */
        } else {
            /* read by the GPU (a copy to a buffer) and by the CPU (straight from the pages) */
            uint32_t o0[3] = { 0, 0, 0 }, sz[3] = { cs[i].w, cs[i].h, 1 };
            struct nvg_cmd *c = nvg_cmd_create(d, q);
            nvg_blit_texture_to_buffer(c, t, 0, 0, o0, sz, out, 0, cs[i].row, 0);
            if (run(c)) CHECK(!memcmp(out->contents, mem, (size_t)cs[i].row * cs[i].rows));
            uint8_t *cpu = malloc((size_t)cs[i].row * cs[i].rows);
            CHECK(nvg_texture_read(d, t, 0, 0, o0, sz, cpu, cs[i].row, 0, why, sizeof why) == 0);
            CHECK(!memcmp(cpu, mem, (size_t)cs[i].row * cs[i].rows));
            free(cpu);
            nvg_texture_destroy(d, t);
        }
        nvg_buffer_destroy(d, out);
        /* the next case gets this one's memory back; the CI's syncval (1.3.275) does not follow host waits on a
         * timeline, so it would see the reuse as a hazard: wait for idle here (as test_device does) */
        ((PFN_vkDeviceWaitIdle)nvg_device_gdpa(d)(nvg_device_vk(d), "vkDeviceWaitIdle"))(nvg_device_vk(d));
        int before = nocopy_done;
        nvg_args_nocopy_destroy(d, b, nc, nocopy_free, mem);
        nvg_device_collect(d);
        CHECK(nocopy_done == before + 1);   /* the app gets its pages back once both are released */
    }
}
#endif

static void samplers(struct nvg_device *d)
{
    char why[256];
    struct nvg_sampler_desc s = { 1, 1, 2, 1, 2, 2, 2, 0, 1, 0.0f, 1000.0f, 0.0f, 0, 0, 0 };
    struct nvg_sampler *a = NULL, *b = NULL, *c = NULL;
    CHECK(nvg_sampler_from_metal(d, &s, &a, why, sizeof why) == 0 && a && a->sampler);
    CHECK(nvg_sampler_from_metal(d, &s, &b, why, sizeof why) == 0 && b == a);   /* shared */
    s.mag_filter = 0;
    CHECK(nvg_sampler_from_metal(d, &s, &c, why, sizeof why) == 0 && c && c != a);
    nvg_sampler_destroy(d, a); nvg_sampler_destroy(d, b); nvg_sampler_destroy(d, c);
    struct nvg_sampler *x = NULL;
    const struct nvg_device_caps *k = nvg_device_caps(d);
    s = (struct nvg_sampler_desc){ 1, 1, 0, 8, 0, 0, 0, 0, 1, 0, 1000, 0, 0, 0, 0 };
    if (!k->sampler_anisotropy) CHECK(nvg_sampler_from_metal(d, &s, &x, why, sizeof why) == -1 && strstr(why, "samplerAnisotropy"));
    else { CHECK(nvg_sampler_from_metal(d, &s, &x, why, sizeof why) == 0 && x); nvg_sampler_destroy(d, x); x = NULL; }
    s.max_anisotropy = 1; s.s = 1;
    if (!k->mirror_clamp_to_edge) CHECK(nvg_sampler_from_metal(d, &s, &x, why, sizeof why) == -1 && strstr(why, "MirrorClampToEdge"));
    else { CHECK(nvg_sampler_from_metal(d, &s, &x, why, sizeof why) == 0 && x); nvg_sampler_destroy(d, x); x = NULL; }
    s.s = 4; s.t = 5; s.border = 2;
    CHECK(nvg_sampler_from_metal(d, &s, &x, why, sizeof why) == -1 && strstr(why, "one border color"));
    s.t = 5; s.s = 5; s.normalized = 0; s.min_filter = 1; s.mag_filter = 0;
    CHECK(nvg_sampler_from_metal(d, &s, &x, why, sizeof why) == -1 && strstr(why, "pixel coordinates"));
    s.mag_filter = 1;
    CHECK(nvg_sampler_from_metal(d, &s, &x, why, sizeof why) == 0 && x);   /* pixel coordinates, clamp to border */
    nvg_sampler_destroy(d, x);
    s.mip_filter = 2; s.max_anisotropy = 4;   /* pixel coordinates read level 0: mipmaps and anisotropy are dropped */
    CHECK(nvg_sampler_from_metal(d, &s, &x, why, sizeof why) == 0 && x);
    nvg_sampler_destroy(d, x);
    /* what Metal's drivers clamp instead of refusing: lodBias past the device, negative or inverted lod clamps, NaN */
    s = (struct nvg_sampler_desc){ 1, 1, 2, 1, 0, 0, 0, 0, 1, -1.0f, -5.0f, 1000.0f, 0, 0, 0 };
    CHECK(nvg_sampler_from_metal(d, &s, &x, why, sizeof why) == 0 && x);
    nvg_sampler_destroy(d, x);
    s.lod_min = 4; s.lod_max = 2; s.lod_bias = 0.0f / 0.0f;
    CHECK(nvg_sampler_from_metal(d, &s, &x, why, sizeof why) == 0 && x);
    nvg_sampler_destroy(d, x);
    s = (struct nvg_sampler_desc){ 0, 0, 1, 1, 0, 0, 0, 0, 1, 0, 1000, 0, 3 /* LessEqual */, 0, 0 };
    CHECK(nvg_sampler_from_metal(d, &s, &x, why, sizeof why) == 0 && x);
    nvg_sampler_destroy(d, x);
    s.reduction = 1;
    CHECK(nvg_sampler_from_metal(d, &s, &x, why, sizeof why) == -1 && strstr(why, "comparison"));
    s.compare = 0;
    if (!k->filter_minmax) CHECK(nvg_sampler_from_metal(d, &s, &x, why, sizeof why) == -1 && strstr(why, "samplerFilterMinmax"));
    else { CHECK(nvg_sampler_from_metal(d, &s, &x, why, sizeof why) == 0 && x); nvg_sampler_destroy(d, x); x = NULL; }
    /* lod clamps of setSamplerState:lodMinClamp:lodMaxClamp: on a mipmapped sampler: another sampler, shared */
    s = (struct nvg_sampler_desc){ 1, 1, 2, 1, 0, 0, 0, 0, 1, 0, 1000, 0, 0, 0, 0 };
    struct nvg_sampler *base = NULL, *l1 = NULL, *l2 = NULL;
    CHECK(nvg_sampler_from_metal(d, &s, &base, why, sizeof why) == 0);
    CHECK(nvg_sampler_with_lod_clamp(d, base, 1, 2, &l1, why, sizeof why) == 0 && l1 && l1 != base);
    CHECK(nvg_sampler_with_lod_clamp(d, base, 1, 2, &l2, why, sizeof why) == 0 && l2 == l1);
    CHECK(nvg_sampler_with_lod_clamp(d, base, 3, 2, &x, why, sizeof why) == 0 && x);   /* inverted: clamped to 2..2 */
    nvg_sampler_destroy(d, x);
    nvg_sampler_destroy(d, base); nvg_sampler_destroy(d, l1); nvg_sampler_destroy(d, l2);
}

static void heaps(struct nvg_device *d, struct nvg_cq *q)
{
    char why[256];
    struct nvg_heap *h = NULL, *ph = NULL, *x = NULL;
    struct nvg_heap_info hi = { 1 << 20, NVG_STORAGE_PRIVATE, NVG_HEAP_AUTOMATIC };
    CHECK(nvg_heap_create(d, &hi, &h, why, sizeof why) == 0 && h);
    struct nvg_heap_info sp = { 1 << 20, NVG_STORAGE_PRIVATE, NVG_HEAP_SPARSE }, mg = { 1 << 20, NVG_STORAGE_MANAGED, NVG_HEAP_AUTOMATIC };
    CHECK(nvg_heap_create(d, &sp, &x, why, sizeof why) == -1 && strstr(why, "Sparse"));
    CHECK(nvg_heap_create(d, &mg, &x, why, sizeof why) == -1 && strstr(why, "Managed"));
    struct nvg_heap_info ov = { UINT64_MAX - 65534, NVG_STORAGE_PRIVATE, NVG_HEAP_AUTOMATIC };
    CHECK(nvg_heap_create(d, &ov, &x, why, sizeof why) == -1 && !x && strstr(why, "overflows"));
    if (!h) return;
    CHECK(nvg_heap_size(h) == 1 << 20 && nvg_heap_used(h) == 0 && nvg_heap_max_available(h, 256) == 1 << 20);
    struct nvg_texture_desc td = desc2(NVG_TEX_2D, RGBA8, 64, 64, 1, 1, 1, NVG_TEX_USAGE_READ, NVG_STORAGE_PRIVATE);
    uint64_t tsz = 0, tal = 0, o1 = 0, o2 = 0, ob = 0;
    CHECK(nvg_texture_requirements(d, &td, &tsz, &tal, why, sizeof why) == 0 && tsz >= 64 * 64 * 4 && tal);
    struct nvg_texture *t1 = NULL, *t2 = NULL;
    CHECK(nvg_heap_new_texture(d, h, &td, NVG_HEAP_AUTO_OFFSET, &t1, &o1, why, sizeof why) == 0 && t1);
    CHECK(nvg_heap_new_texture(d, h, &td, NVG_HEAP_AUTO_OFFSET, &t2, &o2, why, sizeof why) == 0 && t2 && o2 != o1);
    struct nvg_buffer *b = NULL;
    CHECK(nvg_heap_new_buffer(d, h, 4096, NVG_HEAP_AUTO_OFFSET, &b, &ob, why, sizeof why) == 0 && b && b->address && !b->contents);
    uint64_t bsz = nvg_heap_buffer_size(d, 4096);
    CHECK(nvg_heap_used(h) == 2 * tsz + bsz);
    { struct nvg_texture *tx = NULL; CHECK(nvg_heap_new_texture(d, h, &td, 0, &tx, NULL, why, sizeof why) == -1 && !tx && strstr(why, "automatic heap")); }
    /* the heap's texture works like any other: a copy from the heap buffer into it and back */
    if (t1 && b) {
        struct nvg_buffer *st = NULL;
        CHECK(nvg_buffer_create(d, 4096, NVG_STORAGE_SHARED, &st) == 0);
        for (uint32_t i = 0; i < 1024; i++) ((uint32_t *)st->contents)[i] = i * 3;
        uint32_t o0[3] = { 0, 0, 0 }, s[3] = { 32, 32, 1 };
        struct nvg_cmd *c = nvg_cmd_create(d, q);
        nvg_blit_copy_buffer(c, st, 0, b, 0, 4096);
        nvg_blit_buffer_to_texture(c, b, 0, 128, 0, s, t1, 0, 0, o0);
        nvg_blit_fill_buffer(c, st, 0, 4096, 0);
        nvg_blit_texture_to_buffer(c, t1, 0, 0, o0, s, st, 0, 128, 0);
        run(c);
        int ok = 1;
        for (uint32_t i = 0; i < 1024; i++) ok &= ((uint32_t *)st->contents)[i] == i * 3;
        CHECK(ok);
        nvg_buffer_destroy(d, st);
    }
    /* aliasable: the range is free again at once; destroyed: once the GPU is done */
    nvg_heap_texture_make_aliasable(t2);
    CHECK(nvg_heap_texture_is_aliasable(t2) && nvg_heap_used(h) == tsz + bsz);
    nvg_heap_buffer_release(d, h, ob, bsz, 0);
    nvg_buffer_destroy(d, b);
    nvg_texture_destroy(d, t1);
    nvg_texture_destroy(d, t2);
    nvg_heap_destroy(d, h);   /* the owner goes first; the memory follows the last resource */
    nvg_device_collect(d);
    /* placement: the app's offsets, aliasing allowed */
    struct nvg_heap_info pi = { 1 << 20, NVG_STORAGE_PRIVATE, NVG_HEAP_PLACEMENT };
    CHECK(nvg_heap_create(d, &pi, &ph, why, sizeof why) == 0 && ph);
    if (ph) {
        struct nvg_texture *p1 = NULL, *p2 = NULL, *p3 = NULL;
        CHECK(nvg_heap_new_texture(d, ph, &td, 0, &p1, NULL, why, sizeof why) == 0 && p1);
        CHECK(nvg_heap_new_texture(d, ph, &td, 0, &p2, NULL, why, sizeof why) == 0 && p2);   /* aliases p1 */
        CHECK(nvg_heap_new_texture(d, ph, &td, NVG_HEAP_AUTO_OFFSET, &p3, NULL, why, sizeof why) == -1 && strstr(why, "offset"));
        CHECK(nvg_heap_new_texture(d, ph, &td, (1 << 20) - tal, &p3, NULL, why, sizeof why) == -1 && strstr(why, "fit"));
        nvg_texture_destroy(d, p1); nvg_texture_destroy(d, p2);
        nvg_heap_destroy(d, ph);
    }
    struct nvg_heap_info shi = { 1 << 20, NVG_STORAGE_SHARED, NVG_HEAP_AUTOMATIC };
    struct nvg_heap *sh = NULL;
    CHECK(nvg_heap_create(d, &shi, &sh, why, sizeof why) == 0 && sh);
    if (sh) {
        struct nvg_buffer *sb = NULL;
        uint64_t so = 0;
        CHECK(nvg_heap_new_buffer(d, sh, 100, NVG_HEAP_AUTO_OFFSET, &sb, &so, why, sizeof why) == 0 && sb && sb->contents);
        if (sb) { memset(sb->contents, 7, 100); nvg_heap_buffer_release(d, sh, so, nvg_heap_buffer_size(d, 100), 0); nvg_buffer_destroy(d, sb); }
        nvg_heap_destroy(d, sh);
    }
}

/* C-080: copyFromTexture:toTexture: between formats of the same texel size (RGBA8 into R32Uint): the bytes as they are */
static void copy_formats(struct nvg_device *d, struct nvg_cq *q)
{
    char why[256];
    struct nvg_texture *a = mk(d, desc2(NVG_TEX_2D, RGBA8, 4, 4, 1, 1, 1, NVG_TEX_USAGE_READ, NVG_STORAGE_SHARED));
    struct nvg_texture *b = mk(d, desc2(NVG_TEX_2D, 53 /* R32Uint */, 4, 4, 1, 1, 1, NVG_TEX_USAGE_READ, NVG_STORAGE_SHARED));
    if (a && b) {
        uint32_t px16[16], back[16], o0[3] = { 0, 0, 0 }, s4[3] = { 4, 4, 1 };
        for (uint32_t i = 0; i < 16; i++) px16[i] = 0x01020304u * (i + 1);
        CHECK(nvg_texture_replace(d, a, 0, 0, o0, s4, px16, 16, 0, why, sizeof why) == 0);
        struct nvg_cmd *c = nvg_cmd_create(d, q);
        nvg_blit_copy_texture(c, a, 0, 0, o0, s4, b, 0, 0, o0);
        CHECK(nvg_cmd_error(c) == 0);
        run(c);
        CHECK(nvg_texture_read(d, b, 0, 0, o0, s4, back, 16, 0, why, sizeof why) == 0 && !memcmp(px16, back, sizeof back));
    }
    nvg_texture_destroy(d, a); nvg_texture_destroy(d, b);
    /* a 3D copy whose bytesPerImage is not a whole number of rows (5x5x3, 20-byte rows, images padded to 112 bytes):
     * Metal takes it, so it goes slice by slice; the padding bytes are neither read nor written */
    struct nvg_texture *l = mk(d, desc2(NVG_TEX_3D, RGBA8, 5, 5, 3, 1, 1, NVG_TEX_USAGE_READ, NVG_STORAGE_PRIVATE));
    struct nvg_buffer *in = NULL, *out = NULL;
    CHECK(nvg_buffer_create(d, 512, NVG_STORAGE_SHARED, &in) == 0);
    CHECK(nvg_buffer_create(d, 512, NVG_STORAGE_SHARED, &out) == 0);
    if (l && in && out) {
        uint32_t o0[3] = { 0, 0, 0 }, s5[3] = { 5, 5, 3 };
        memset(in->contents, 0xee, 512); memset(out->contents, 0x77, 512);
        for (uint32_t z = 0; z < 3; z++)
            for (uint32_t i = 0; i < 25; i++) { uint32_t v = px(i % 5, i / 5, z, 0x3d); memcpy((uint8_t *)in->contents + 4 + z * 112 + i * 4, &v, 4); }
        struct nvg_cmd *c = nvg_cmd_create(d, q);
        nvg_blit_buffer_to_texture(c, in, 4, 20, 112, s5, l, 0, 0, o0);
        nvg_blit_texture_to_buffer(c, l, 0, 0, o0, s5, out, 8, 20, 112);
        CHECK(nvg_cmd_error(c) == 0);
        run(c);
        int ok = 1;
        for (uint32_t z = 0; z < 3; z++) {
            ok &= !memcmp((uint8_t *)in->contents + 4 + z * 112, (uint8_t *)out->contents + 8 + z * 112, 100);
            if (z < 2) for (uint32_t i = 100; i < 112; i++) ok &= ((uint8_t *)out->contents)[8 + z * 112 + i] == 0x77;
        }
        CHECK(ok);
        c = nvg_cmd_create(d, q);
        nvg_blit_buffer_to_texture(c, in, 0, 20, 96, s5, l, 0, 0, o0);   /* smaller than the image: refused */
        CHECK(nvg_cmd_error(c) != 0);
        nvg_cmd_release(c);
    }
    if (l) nvg_texture_destroy(d, l);
    if (in) nvg_buffer_destroy(d, in);
    if (out) nvg_buffer_destroy(d, out);
}

/* C-078: a large automatic heap takes its memory piece by piece as resources land in it, not all at creation */
static void heap_lazy(struct nvg_device *d, struct nvg_cq *q)
{
    char why[256];
    struct nvg_heap *h = NULL;
    struct nvg_heap_info hi = { 2ull << 30, NVG_STORAGE_PRIVATE, NVG_HEAP_AUTOMATIC };
    CHECK(nvg_heap_create(d, &hi, &h, why, sizeof why) == 0 && h);
    if (!h) { fprintf(stderr, "  heap_lazy: %s\n", why); return; }
    CHECK(nvg_heap_size(h) == 2ull << 30 && nvg_heap_allocated(h) == 0 && nvg_heap_max_available(h, 256) == 2ull << 30);
    /* 22 KB: one piece */
    struct nvg_buffer *b = NULL, *big = NULL, *st = NULL;
    uint64_t ob = 0, obig = 0, bsz = nvg_heap_buffer_size(d, 22 << 10), bigsz = nvg_heap_buffer_size(d, 3 * (NVG_HEAP_CHUNK / 2));
    CHECK(nvg_heap_new_buffer(d, h, 22 << 10, NVG_HEAP_AUTO_OFFSET, &b, &ob, why, sizeof why) == 0 && b && b->address);
    CHECK(nvg_heap_allocated(h) == NVG_HEAP_CHUNK && nvg_heap_used(h) == bsz);
    /* a texture next to it shares the piece */
    struct nvg_texture_desc td = desc2(NVG_TEX_2D, RGBA8, 64, 64, 1, 1, 1, NVG_TEX_USAGE_READ, NVG_STORAGE_PRIVATE);
    struct nvg_texture *t = NULL;
    CHECK(nvg_heap_new_texture(d, h, &td, NVG_HEAP_AUTO_OFFSET, &t, NULL, why, sizeof why) == 0 && t);
    CHECK(nvg_heap_allocated(h) == NVG_HEAP_CHUNK);
    /* a resource larger than a piece: whole pieces of its own, in one range of memory */
    CHECK(nvg_heap_new_buffer(d, h, 3 * (NVG_HEAP_CHUNK / 2), NVG_HEAP_AUTO_OFFSET, &big, &obig, why, sizeof why) == 0 && big);
    CHECK(obig % NVG_HEAP_CHUNK == 0 && nvg_heap_allocated(h) == 3 * NVG_HEAP_CHUNK);
    /* the memory works: data through the small buffer, the big one's last bytes, back */
    CHECK(nvg_buffer_create(d, 4096, NVG_STORAGE_SHARED, &st) == 0 && st);
    if (b && big && st) {
        for (uint32_t i = 0; i < 1024; i++) ((uint32_t *)st->contents)[i] = i * 7 + 1;
        struct nvg_cmd *c = nvg_cmd_create(d, q);
        nvg_blit_copy_buffer(c, st, 0, b, 0, 4096);
        nvg_blit_copy_buffer(c, b, 0, big, 3 * (NVG_HEAP_CHUNK / 2) - 4096, 4096);
        nvg_blit_fill_buffer(c, st, 0, 4096, 0);
        nvg_blit_copy_buffer(c, big, 3 * (NVG_HEAP_CHUNK / 2) - 4096, st, 0, 4096);
        run(c);
        int ok = 1;
        for (uint32_t i = 0; i < 1024; i++) ok &= ((uint32_t *)st->contents)[i] == i * 7 + 1;
        CHECK(ok);
    }
    if (st) nvg_buffer_destroy(d, st);
    /* once its resources are gone (and the GPU is done), a piece goes back */
    if (big) { nvg_heap_buffer_release(d, h, obig, bigsz, 0); nvg_buffer_destroy(d, big); }
    nvg_device_collect(d);
    { uint64_t tsz = 0, tal = 0; nvg_texture_requirements(d, &td, &tsz, &tal, why, sizeof why);
      CHECK(nvg_heap_allocated(h) == NVG_HEAP_CHUNK && nvg_heap_used(h) == bsz + tsz); }
    if (b) { nvg_heap_buffer_release(d, h, ob, bsz, 0); nvg_buffer_destroy(d, b); }
    nvg_texture_destroy(d, t);
    nvg_device_collect(d);
    CHECK(nvg_heap_allocated(h) == 0 && nvg_heap_used(h) == 0 && nvg_heap_max_available(h, 256) == 2ull << 30);
    /* a small heap still takes its memory at creation (one piece: its size) */
    struct nvg_heap *s = NULL;
    struct nvg_heap_info si = { 1 << 20, NVG_STORAGE_PRIVATE, NVG_HEAP_AUTOMATIC };
    CHECK(nvg_heap_create(d, &si, &s, why, sizeof why) == 0 && s && nvg_heap_allocated(s) == 1 << 20);
    nvg_heap_destroy(d, s);
    nvg_heap_destroy(d, h);
    nvg_device_collect(d);
}

/* a kernel that samples [[texture(0)]] with [[sampler(0)]] and writes [[texture(1)]] (bgra of the sample), dispatched
 * by the device (nvg_compute_dispatch_*) against its fixed compute layout: the textures reach the argument set through
 * the package's argument hook, exactly as on the GPU */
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

static void compute(struct nvg_device *d, struct nvg_cq *q)
{
    VkDevice dev = nvg_device_vk(d);
    PFN_vkGetDeviceProcAddr g = nvg_device_gdpa(d);
    PFN_vkCreateShaderModule CreateShaderModule = (PFN_vkCreateShaderModule)g(dev, "vkCreateShaderModule");
    PFN_vkDestroyShaderModule DestroyShaderModule = (PFN_vkDestroyShaderModule)g(dev, "vkDestroyShaderModule");
    struct kctx kc = { d, VK_NULL_HANDLE };
    VkShaderModuleCreateInfo mi = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, NULL, 0, sizeof textures_kernel_spv, textures_kernel_spv };
    CHECK(CreateShaderModule(dev, &mi, NULL, &kc.module) == VK_SUCCESS);
    struct nvg_kernel *k = nvg_kernel_create(d, build, &kc, 0);
    CHECK(k != NULL);

    struct nvg_texture *src = mk(d, desc2(NVG_TEX_2D, RGBA8, 16, 16, 1, 1, 1, NVG_TEX_USAGE_READ, NVG_STORAGE_SHARED));
    struct nvg_texture *dst = mk(d, desc2(NVG_TEX_2D, RGBA8, 16, 16, 1, 1, 1, NVG_TEX_USAGE_WRITE, NVG_STORAGE_SHARED));
    char why[256];
    struct nvg_sampler_desc sd = { 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 1000, 0, 0, 0, 0 };
    struct nvg_sampler *smp = NULL, *smp2 = NULL;
    CHECK(nvg_sampler_from_metal(d, &sd, &smp, why, sizeof why) == 0);
    CHECK(nvg_sampler_with_lod_clamp(d, smp, 0, 0, &smp2, why, sizeof why) == 0 && smp2 == smp);   /* not mipmapped: same */
    if (k && src && dst && smp) {
        uint32_t o0[3] = { 0, 0, 0 }, s[3] = { 16, 16, 1 }, a[256], r[256];
        for (uint32_t i = 0; i < 256; i++) a[i] = px(i % 16, i / 16, 0, 0x11) | 0x80000000u;
        CHECK(nvg_texture_replace(d, src, 0, 0, o0, s, a, 64, 0, why, sizeof why) == 0);
        struct nvg_cmd *c = nvg_cmd_create(d, q);
        /* src first written by a blit in this command buffer (TRANSFER_DST -> GENERAL inside one command buffer) */
        struct nvg_buffer *in = NULL;
        CHECK(nvg_buffer_create(d, 1024, NVG_STORAGE_SHARED, &in) == 0);
        if (in) memcpy(in->contents, a, 1024);
        nvg_blit_buffer_to_texture(c, in, 0, 64, 0, s, src, 0, 0, o0);
        CHECK(nvg_compute_begin(c) == 0);
        CHECK(!nvg_cmd_args_bound(c, NVG_LAYOUT_COMPUTE));
        nvg_compute_set_kernel(c, k);
        nvg_compute_set_texture(c, 0, src);
        nvg_compute_set_texture(c, 1, dst);
        struct nvg_sampler *lc = NULL;   /* setSamplerState:lodMinClamp:lodMaxClamp: (the command buffer keeps it) */
        CHECK(nvg_sampler_with_lod_clamp(d, smp, 0, 0, &lc, why, sizeof why) == 0 && lc);
        nvg_cmd_keep_sampler(c, lc);
        nvg_compute_set_sampler(c, 0, lc);
        CHECK(nvg_cmd_args_bound(c, NVG_LAYOUT_COMPUTE) && !nvg_cmd_args_bound(c, NVG_LAYOUT_FRAGMENT));
        struct nvg_hz_use u[4];
        int nu = nvg_cmd_args_uses(c, NVG_LAYOUT_COMPUTE, u, 0, 4);
        CHECK(nu == 2 && u[0].layout == NVG_LAYOUT_GENERAL && !(u[0].access & NVG_ACCESS_SHADER_WRITE) &&
              (u[1].access & NVG_ACCESS_SHADER_WRITE) && u[1].stages == NVG_STAGE_COMPUTE_SHADER);
        uint32_t groups[3] = { 2, 2, 1 }, tg[3] = { 8, 8, 1 };
        CHECK(nvg_compute_dispatch_groups(c, groups, tg) == 0);
        nvg_compute_end(c);
        CHECK(!nvg_cmd_args_bound(c, NVG_LAYOUT_COMPUTE));   /* bindings end with the encoder */
        nvg_blit_texture_to_buffer(c, dst, 0, 0, o0, s, in, 0, 64, 0);   /* GENERAL -> TRANSFER_SRC */
        run(c);
        CHECK(nvg_texture_read(d, dst, 0, 0, o0, s, r, 64, 0, why, sizeof why) == 0);
        int ok = 1, ok2 = 1;
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t v = a[i];   /* bytes R G B A -> B G R A */
            uint32_t e = ((v >> 16) & 0xff) | (v & 0xff00) | ((v & 0xff) << 16) | (v & 0xff000000u);
            ok &= r[i] == e;
            ok2 &= in && ((const uint32_t *)in->contents)[i] == e;
        }
        CHECK(ok && ok2);
#ifdef TEST_WITH_ARGS
        /* a binding nothing is bound to holds the heap's null descriptor (a 1x1 zero placeholder): a new encoder that
         * never sets [[texture(0)]] / [[sampler(0)]], and setTexture:nil after a texture, sample zero (Metal's nil);
         * each after an encoder that wrote dst with src bound, so a zero comes from the null descriptor */
        CHECK(d->null_view != VK_NULL_HANDLE && d->null_sampler != VK_NULL_HANDLE);
        for (int pass = 0; pass < 2; pass++) {
            c = nvg_cmd_create(d, q);
            CHECK(nvg_compute_begin(c) == 0);
            nvg_compute_set_kernel(c, k);
            nvg_compute_set_texture(c, 0, src); nvg_compute_set_texture(c, 1, dst); nvg_compute_set_sampler(c, 0, smp);
            CHECK(nvg_compute_dispatch_groups(c, groups, tg) == 0);
            nvg_compute_end(c);
            CHECK(nvg_compute_begin(c) == 0);
            nvg_compute_set_kernel(c, k);
            if (pass) { nvg_compute_set_texture(c, 0, src); nvg_compute_set_texture(c, 0, NULL); }   /* nil after a texture */
            nvg_compute_set_texture(c, 1, dst);
            CHECK(nvg_compute_dispatch_groups(c, groups, tg) == 0);
            nvg_compute_end(c);
            run(c);
            CHECK(nvg_texture_read(d, dst, 0, 0, o0, s, r, 64, 0, why, sizeof why) == 0);
            int zero = 1;
            for (uint32_t i = 0; i < 256; i++) zero &= r[i] == 0;
            CHECK(zero);
        }
#endif
        /* a stage index or table index outside the ABI fails the command buffer with the reason */
        c = nvg_cmd_create(d, q);
        nvg_stage_set_texture(c, NVG_LAYOUT_FRAGMENT, 128, src);
        CHECK(nvg_cmd_error(c) && strstr(nvg_cmd_error_text(c), "past the table"));
        nvg_cmd_release(c);
        /* C-140: a texture the app releases right after binding it: the command buffer keeps it until the GPU is done
         * (no use after free under ASan, no error), as Metal's command buffers retain what they use */
        {
            struct nvg_texture *tmp = mk(d, desc2(NVG_TEX_2D, RGBA8, 16, 16, 1, 1, 1, NVG_TEX_USAGE_READ, NVG_STORAGE_PRIVATE));
            c = nvg_cmd_create(d, q);
            CHECK(nvg_compute_begin(c) == 0);
            nvg_compute_set_kernel(c, k);
            nvg_compute_set_texture(c, 0, tmp); nvg_compute_set_texture(c, 1, dst); nvg_compute_set_sampler(c, 0, smp);
            nvg_texture_destroy(d, tmp);   /* released before the dispatch is even encoded */
            nvg_device_collect(d);
            CHECK(nvg_compute_dispatch_groups(c, groups, tg) == 0);
            nvg_compute_end(c);
            CHECK(run(c));
        }
        nvg_buffer_destroy(d, in);
    }
    nvg_texture_destroy(d, src); nvg_texture_destroy(d, dst); nvg_sampler_destroy(d, smp); nvg_sampler_destroy(d, smp2);
    nvg_kernel_destroy(d, k);
    nvg_device_collect(d);
    DestroyShaderModule(dev, kc.module, NULL);
}

/* constexpr samplers: AIR's packed state of every case measured with Apple's compiler (tools/constexpr-samplers), each
 * as the MTLSamplerDescriptor it means; the reflection's list; and a kernel that samples through two of them, bound by
 * the package at slots 16 and 17 as air2nvvm puts them */
static void constexpr_samplers(struct nvg_device *d, struct nvg_cq *q)
{
    static const struct { uint64_t w; uint32_t s, t, r, mag, min, mip, norm, cmp, an, border; float lo, hi; } m[] = {
        { 34901797601017856ull, 4, 4, 4, 0, 0, 0, 1, 0, 1, 0, 0, FLT_MAX },   /* clamp_to_zero (and clamp_to_border) */
        { 34901797601017929ull, 0, 0, 0, 0, 0, 0, 1, 0, 1, 0, 0, FLT_MAX },   /* clamp_to_edge: the default; compare never */
        { 34901797601018002ull, 2, 2, 2, 0, 0, 0, 1, 0, 1, 0, 0, FLT_MAX },   /* repeat */
        { 34901797601018075ull, 3, 3, 3, 0, 0, 0, 1, 0, 1, 0, 0, FLT_MAX },   /* mirrored_repeat */
        { 34901797601017930ull, 2, 0, 0, 0, 0, 0, 1, 0, 1, 0, 0, FLT_MAX },   /* s_address::repeat */
        { 34901797601017937ull, 0, 2, 0, 0, 0, 0, 1, 0, 1, 0, 0, FLT_MAX },   /* t_address::repeat */
        { 34901797601017993ull, 0, 0, 2, 0, 0, 0, 1, 0, 1, 0, 0, FLT_MAX },   /* r_address::repeat */
        { 34901797601018441ull, 0, 0, 0, 1, 0, 0, 1, 0, 1, 0, 0, FLT_MAX },   /* mag_filter::linear */
        { 34901797601019977ull, 0, 0, 0, 0, 1, 0, 1, 0, 1, 0, 0, FLT_MAX },   /* min_filter::linear */
        { 34901797601026121ull, 0, 0, 0, 0, 0, 1, 1, 0, 1, 0, 0, FLT_MAX },   /* mip_filter::nearest */
        { 34901797601034313ull, 0, 0, 0, 0, 0, 2, 1, 0, 1, 0, 0, FLT_MAX },   /* mip_filter::linear */
        { 34901797601050697ull, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, FLT_MAX },   /* coord::pixel */
        { 34901797602066505ull, 0, 0, 0, 0, 0, 0, 1, 0, 2, 0, 0, FLT_MAX },   /* max_anisotropy(2) */
        { 34901797616746569ull, 0, 0, 0, 0, 0, 0, 1, 0, 16, 0, 0, FLT_MAX },  /* max_anisotropy(16) */
        { 20055358379130953ull, 0, 0, 0, 0, 0, 0, 1, 0, 1, 0, 1.5f, 7.25f },  /* lod_clamp(1.5, 7.25) */
        { 106959391638945792ull, 5, 5, 5, 0, 0, 0, 1, 0, 1, 1, 0, FLT_MAX },  /* clamp_to_border, opaque_black */
        { 179016985676873728ull, 5, 5, 5, 0, 0, 0, 1, 0, 1, 2, 0, FLT_MAX },  /* clamp_to_border, opaque_white */
        { 34901797600559177ull, 0, 0, 0, 0, 0, 0, 1, 1, 1, 0, 0, FLT_MAX },   /* compare_func::less */
        { 34901797600624713ull, 0, 0, 0, 0, 0, 0, 1, 3, 1, 0, 0, FLT_MAX },   /* less_equal */
        { 34901797600690249ull, 0, 0, 0, 0, 0, 0, 1, 4, 1, 0, 0, FLT_MAX },   /* greater */
        { 34901797600755785ull, 0, 0, 0, 0, 0, 0, 1, 6, 1, 0, 0, FLT_MAX },   /* greater_equal */
        { 34901797600821321ull, 0, 0, 0, 0, 0, 0, 1, 2, 1, 0, 0, FLT_MAX },   /* equal */
        { 34901797600886857ull, 0, 0, 0, 0, 0, 0, 1, 5, 1, 0, 0, FLT_MAX },   /* not_equal */
        { 34901797600952393ull, 0, 0, 0, 0, 0, 0, 1, 7, 1, 0, 0, FLT_MAX },   /* always */
    };
    char why[256];
    for (size_t i = 0; i < sizeof m / sizeof *m; i++) {
        struct nvg_sampler_desc x;
        int r = nvg_sampler_desc_from_air(m[i].w, 0, &x, why, sizeof why);
        int ok = r == 0 && x.s == m[i].s && x.t == m[i].t && x.r == m[i].r && x.mag_filter == m[i].mag && x.min_filter == m[i].min &&
                 x.mip_filter == m[i].mip && x.normalized == m[i].norm && x.compare == m[i].cmp && x.max_anisotropy == m[i].an &&
                 x.border == m[i].border && x.lod_min == m[i].lo && x.lod_max == m[i].hi && !x.lod_bias && !x.reduction;
        if (!ok) fprintf(stderr, "  constexpr sampler %zu (0x%016llx): %s\n", i, (unsigned long long)m[i].w, why);
        CHECK(ok);
        struct nvg_sampler *sm = NULL;   /* every measured one makes a sampler, or says which feature it lacks */
        r = nvg_sampler_from_metal(d, &x, &sm, why, sizeof why);
        CHECK(r == 0 ? sm != NULL : strstr(why, "samplerAnisotropy") != NULL);
        nvg_sampler_destroy(d, sm);
    }
    /* what nobody measured is refused, with the reason */
    struct nvg_sampler_desc x;
    CHECK(nvg_sampler_desc_from_air(34901797601017929ull, 1, &x, why, sizeof why) == -1 && strstr(why, "measured"));
    CHECK(nvg_sampler_desc_from_air(34901797601017929ull | (1ull << 60), 0, &x, why, sizeof why) == -1 && strstr(why, "measured"));
    CHECK(nvg_sampler_desc_from_air(34901797601017856ull | 4, 0, &x, why, sizeof why) == -1 && strstr(why, "address"));
    CHECK(nvg_sampler_desc_from_air(34901797601017929ull | (2u << 9), 0, &x, why, sizeof why) == -1 && strstr(why, "bicubic"));
    CHECK(nvg_sampler_desc_from_air(34901797601017929ull | (3u << 13), 0, &x, why, sizeof why) == -1 && strstr(why, "mip"));
    CHECK(nvg_sampler_desc_from_air(34901797601017929ull & ~(15ull << 16), 0, &x, why, sizeof why) == -1 && strstr(why, "compare"));
    CHECK(nvg_sampler_desc_from_air(34901797601017856ull | (3ull << 56), 0, &x, why, sizeof why) == -1 && strstr(why, "border"));

    /* the reflection as air2nvvm writes it: an argument sampler (slot 0, the app's) and two constexpr ones */
    static const char refl[] =
        "{\"status\":\"ok\",\"entry\":\"k\",\"stage\":\"kernel\",\"set\":0,\"local_size\":[8,8,1],\"buffer_mask\":0,\"resources\":["
        "{\"kind\":\"texture\",\"global\":\"nvmtl.texture.0\",\"set\":0,\"binding\":32,\"slot\":0,\"bytes\":0,\"dim\":\"2d\",\"comp\":\"float\",\"depth\":false,\"readonly\":true,\"words\":[0,0]},"
        "{\"kind\":\"sampler\",\"global\":\"nvmtl.sampler.0\",\"set\":0,\"binding\":160,\"slot\":0,\"bytes\":0,\"dim\":\"sampler\",\"comp\":\"\",\"depth\":false,\"readonly\":false,\"words\":[0,0]},"
        "{\"kind\":\"sampler\",\"global\":\"nvmtl.sampler.16\",\"set\":0,\"binding\":176,\"slot\":16,\"bytes\":0,\"dim\":\"sampler\",\"comp\":\"\",\"depth\":false,\"readonly\":false,\"words\":[34901797601018002,0]},"
        "{\"kind\":\"sampler\",\"global\":\"nvmtl.sampler.17\",\"set\":0,\"binding\":177,\"slot\":17,\"bytes\":0,\"dim\":\"sampler\",\"comp\":\"\",\"depth\":false,\"readonly\":false,\"words\":[34901797601017856,0]}"
        "],\"arguments\":[]}";
    struct nvg_static_samplers ss, none;
    CHECK(nvg_static_samplers_from_reflection(d, refl, &ss, why, sizeof why) == 0 && ss.n == 2 && ss.e[0].slot == 16 &&
          ss.e[1].slot == 17 && ss.e[0].s && ss.e[1].s && ss.e[0].s != ss.e[1].s);
    CHECK(nvg_static_samplers_from_reflection(d, "{\"status\":\"ok\",\"resources\":[],\"arguments\":[]}", &none, why, sizeof why) == 0 && none.n == 0);
    struct nvg_static_samplers bad;
    char moved[sizeof refl];
    memcpy(moved, refl, sizeof refl);
    char *b176 = strstr(moved, "\"binding\":176");
    if (b176) memcpy(b176, "\"binding\":171", 13);   /* not 160 + its slot */
    CHECK(nvg_static_samplers_from_reflection(d, moved, &bad, why, sizeof why) == -1 && strstr(why, "binding 171") && bad.n == 0);
    memcpy(moved, refl, sizeof refl);
    char *w = strstr(moved, "[34901797601017856,0]");
    if (w) memcpy(w, "[34901797601017856,1]", 21);
    CHECK(nvg_static_samplers_from_reflection(d, moved, &bad, why, sizeof why) == -1 && strstr(why, "measured") && bad.n == 0);
    CHECK(nvg_static_samplers_from_reflection(d, "{\"status\":\"ok\"}", &bad, why, sizeof why) == -1);
    /* air2nvvm's own reflection of k_lod (constexpr_samplers.metal, Apple's compiler, 25G342), as the Mac printed it */
    static const char real[] =
        "{\"status\":\"ok\",\"entry\":\"k_lod\",\"stage\":\"kernel\",\"set\":0,\"local_size\":[1,1,1],\"buffer_mask\":1"
        ",\"shared_bytes\":0,\"own_shared_bytes\":0,\"max_total_threads_per_threadgroup\":0,\"uses\":{\"barrier\":false"
        ",\"shared\":false,\"num_groups\":false,\"subgroup\":false,\"discard\":false,\"instance\":false},\"resources\":"
        "[{\"kind\":\"texture\",\"global\":\"nvmtl.texture.0\",\"set\":0,\"binding\":32,\"slot\":0,\"bytes\":0,\"dim\":"
        "\"2d\",\"comp\":\"f\",\"depth\":false,\"readonly\":false,\"words\":[0,0]},{\"kind\":\"table\",\"global\":\"nvm"
        "tl.table\",\"set\":0,\"binding\":640,\"slot\":0,\"bytes\":248,\"dim\":\"\",\"comp\":\"\",\"depth\":false,\"rea"
        "donly\":false,\"words\":[0,0]},{\"kind\":\"sampler\",\"global\":\"nvmtl.sampler.16\",\"set\":0,\"binding\":176"
        ",\"slot\":16,\"bytes\":0,\"dim\":\"\",\"comp\":\"\",\"depth\":false,\"readonly\":false,\"words\":[200553583791"
        "30953,0]}],\"arguments\":[{\"name\":\"t\",\"kind\":\"texture\",\"index\":0,\"count\":1,\"access\":\"read\",\"t"
        "ype_name\":\"texture2d<float, sample>\",\"address_space\":-1,\"data_size\":0,\"alignment\":0,\"buffer_size\":0"
        ",\"indirect\":false},{\"name\":\"o\",\"kind\":\"buffer\",\"index\":0,\"count\":1,\"access\":\"read_write\",\"t"
        "ype_name\":\"float4\",\"address_space\":1,\"data_size\":16,\"alignment\":16,\"buffer_size\":0,\"indirect\":fal"
        "se}],\"air_intrinsics\":[\"air.sample_texture_2d.v4f32\"],\"notes\":[]}";
    struct nvg_static_samplers lod;
    CHECK(nvg_static_samplers_from_reflection(d, real, &lod, why, sizeof why) == 0 && lod.n == 1 && lod.e[0].slot == 16 &&
          lod.e[0].air == 20055358379130953ull && lod.e[0].s);
    nvg_static_samplers_release(d, &lod);
    nvg_static_samplers_release(d, &none);

    /* the kernel: [[texture(0)]] sampled one width to the right through slot 16 (repeat: the texel itself) and slot 17
     * (clamp_to_zero: 0), written to [[texture(1)]] and [[texture(2)]] */
    VkDevice dev = nvg_device_vk(d);
    PFN_vkGetDeviceProcAddr g = nvg_device_gdpa(d);
    PFN_vkCreateShaderModule CreateShaderModule = (PFN_vkCreateShaderModule)g(dev, "vkCreateShaderModule");
    PFN_vkDestroyShaderModule DestroyShaderModule = (PFN_vkDestroyShaderModule)g(dev, "vkDestroyShaderModule");
    struct kctx kc = { d, VK_NULL_HANDLE };
    VkShaderModuleCreateInfo mi = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, NULL, 0, sizeof constexpr_kernel_spv, constexpr_kernel_spv };
    CHECK(CreateShaderModule(dev, &mi, NULL, &kc.module) == VK_SUCCESS);
    struct nvg_kernel *k = nvg_kernel_create(d, build, &kc, 0);
    struct nvg_texture *src = mk(d, desc2(NVG_TEX_2D, RGBA8, 16, 16, 1, 1, 1, NVG_TEX_USAGE_READ, NVG_STORAGE_SHARED));
    struct nvg_texture *dst = mk(d, desc2(NVG_TEX_2D, RGBA8, 16, 16, 1, 1, 1, NVG_TEX_USAGE_WRITE, NVG_STORAGE_SHARED));
    struct nvg_texture *dst2 = mk(d, desc2(NVG_TEX_2D, RGBA8, 16, 16, 1, 1, 1, NVG_TEX_USAGE_WRITE, NVG_STORAGE_SHARED));
    if (k && src && dst && dst2 && ss.n == 2) {
        uint32_t o0[3] = { 0, 0, 0 }, sz[3] = { 16, 16, 1 }, a[256], r[256], r2[256];
        for (uint32_t i = 0; i < 256; i++) a[i] = px(i % 16, i / 16, 0, 0x33) | 0x80000000u;
        CHECK(nvg_texture_replace(d, src, 0, 0, o0, sz, a, 64, 0, why, sizeof why) == 0);
        struct nvg_cmd *c = nvg_cmd_create(d, q);
        CHECK(nvg_compute_begin(c) == 0);
        nvg_compute_set_kernel(c, k);
        nvg_stage_set_static_samplers(c, NVG_LAYOUT_COMPUTE, &ss);   /* setComputePipelineState */
        nvg_compute_set_texture(c, 0, src);
        nvg_compute_set_texture(c, 1, dst);
        nvg_compute_set_texture(c, 2, dst2);
        uint32_t groups[3] = { 2, 2, 1 }, tg[3] = { 8, 8, 1 };
        CHECK(nvg_compute_dispatch_groups(c, groups, tg) == 0);
        nvg_stage_set_static_samplers(c, NVG_LAYOUT_COMPUTE, NULL);   /* another pipeline without them: slots 16-31 clear */
        nvg_compute_set_texture(c, 0, NULL); nvg_compute_set_texture(c, 1, NULL); nvg_compute_set_texture(c, 2, NULL);
        CHECK(!nvg_cmd_args_bound(c, NVG_LAYOUT_COMPUTE));
        nvg_compute_end(c);
        run(c);
        CHECK(nvg_texture_read(d, dst, 0, 0, o0, sz, r, 64, 0, why, sizeof why) == 0);
        CHECK(nvg_texture_read(d, dst2, 0, 0, o0, sz, r2, 64, 0, why, sizeof why) == 0);
        int ok = 1, ok2 = 1;
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t v = a[i];   /* bytes R G B A -> B G R A */
            ok &= r[i] == (((v >> 16) & 0xff) | (v & 0xff00) | ((v & 0xff) << 16) | (v & 0xff000000u));
            ok2 &= r2[i] == 0;
        }
        if (!ok || !ok2) fprintf(stderr, "  constexpr kernel: [0] 0x%08x (want texel), 0x%08x (want 0)\n", r[0], r2[0]);
        CHECK(ok && ok2);
    }
    nvg_texture_destroy(d, src); nvg_texture_destroy(d, dst); nvg_texture_destroy(d, dst2);
    nvg_kernel_destroy(d, k);
    nvg_static_samplers_release(d, &ss);
    nvg_device_collect(d);
    if (kc.module) DestroyShaderModule(dev, kc.module, NULL);
}

/* ---- ws: what WindowServer / CoreAnimation use -------------------------------------------------------------------- */
enum { RGB10A2 = 90, BGR10A2 = 94, BGRA8_SRGB = 81, RG8 = 30, R16F = 25, RG16F = 65, R32U = 53, R8U = 13, RG32F = 105 };
static const struct { uint32_t fmt, bpp; } ws_fmts[] = {
    { BGRA8, 4 }, { BGRA8_SRGB, 4 }, { RGBA16F, 8 }, { BGR10A2, 4 }, { RGB10A2, 4 }, { R8, 1 }, { RG8, 2 }, { R16F, 2 }, { RG16F, 4 } };

/* bytes in, bytes out, compared (any format: the copies move bits) */
static int bytes_roundtrip(struct nvg_device *d, struct nvg_texture *t, uint32_t w, uint32_t h, uint32_t bpp, uint32_t salt)
{
    size_t n = (size_t)w * h * bpp;
    uint8_t *a = malloc(n), *b = calloc(1, n);
    for (size_t i = 0; i < n; i++) a[i] = (uint8_t)(i * 7u + salt + (i >> 8));
    if (bpp == 8 || bpp == 2) for (size_t i = 1; i < n; i += 2) a[i] &= 0x3b;   /* halfs: no NaN or Inf (exact either way) */
    uint32_t o0[3] = { 0, 0, 0 }, sz[3] = { w, h, 1 };
    char why[256];
    int r = nvg_texture_replace(d, t, 0, 0, o0, sz, a, (uint64_t)w * bpp, 0, why, sizeof why);
    if (r) fprintf(stderr, "  replace: %s\n", why);
    int ok = r == 0;
    r = nvg_texture_read(d, t, 0, 0, o0, sz, b, (uint64_t)w * bpp, 0, why, sizeof why);
    if (r) fprintf(stderr, "  read: %s\n", why);
    ok = ok && r == 0 && !memcmp(a, b, n);
    free(a); free(b);
    return ok;
}

static void ws(struct nvg_device *d, struct nvg_cq *q)
{
    char why[256];
    const uint32_t u_ca = NVG_TEX_USAGE_READ | NVG_TEX_USAGE_RENDER_TARGET | NVG_TEX_USAGE_PIXEL_FORMAT_VIEW;
    /* every CA format: Shared with CPU access (odd size), and a Private copy of it read back through a buffer */
    for (size_t i = 0; i < sizeof ws_fmts / sizeof *ws_fmts; i++) {
        uint32_t f = ws_fmts[i].fmt, bpp = ws_fmts[i].bpp, w = 37, h = 29;
        struct nvg_texture *sh = mk(d, desc2(NVG_TEX_2D, f, w, h, 1, 1, 1, u_ca, NVG_STORAGE_SHARED));
        struct nvg_texture *pv = mk(d, desc2(NVG_TEX_2D, f, w, h, 1, 1, 1, u_ca, NVG_STORAGE_PRIVATE));
        struct nvg_buffer *out = NULL;
        CHECK(nvg_buffer_create(d, (uint64_t)w * h * bpp, NVG_STORAGE_SHARED, &out) == 0);
        if (sh && pv && out) {
            int ok = bytes_roundtrip(d, sh, w, h, bpp, (uint32_t)i);
            if (!ok) fprintf(stderr, "  ws: format %u CPU round trip\n", f);
            CHECK(ok);
            uint8_t *want = malloc((size_t)w * h * bpp);
            uint32_t o0[3] = { 0, 0, 0 }, sz[3] = { w, h, 1 };
            CHECK(nvg_texture_read(d, sh, 0, 0, o0, sz, want, (uint64_t)w * bpp, 0, why, sizeof why) == 0);
            struct nvg_cmd *c = nvg_cmd_create(d, q);
            nvg_blit_copy_texture(c, sh, 0, 0, o0, sz, pv, 0, 0, o0);
            nvg_blit_texture_to_buffer(c, pv, 0, 0, o0, sz, out, 0, (uint64_t)w * bpp, 0);
            if (run(c)) {
                ok = !memcmp(out->contents, want, (size_t)w * h * bpp);
                if (!ok) fprintf(stderr, "  ws: format %u Shared -> Private -> buffer\n", f);
                CHECK(ok);
            }
            free(want);
        }
        if (out) nvg_buffer_destroy(d, out);
        if (sh) nvg_texture_destroy(d, sh);
        if (pv) nvg_texture_destroy(d, pv);
    }
    /* pixel format views between same-size formats, read back through the view (bits unchanged) */
    static const struct { uint32_t from, to, bpp; } vw[] = {
        { BGRA8, BGRA8_SRGB, 4 }, { BGRA8, RGBA8, 4 }, { BGRA8, R32U, 4 }, { BGRA8, BGR10A2, 4 }, { BGRA8, RG16F, 4 },
        { BGR10A2, BGRA8, 4 }, { RGBA16F, RG32F, 8 }, { R8, R8U, 1 }, { RG8, R16F, 2 }, { BGRA8_SRGB, BGRA8, 4 } };
    for (size_t i = 0; i < sizeof vw / sizeof *vw; i++) {
        struct nvg_texture *t = mk(d, desc2(NVG_TEX_2D, vw[i].from, 16, 8, 1, 1, 1, u_ca, NVG_STORAGE_SHARED)), *v = NULL;
        if (!t) continue;
        uint32_t bpp = vw[i].bpp, n = 16 * 8 * bpp;
        uint8_t *a = malloc(n), *b = calloc(1, n);
        for (uint32_t k = 0; k < n; k++) a[k] = (uint8_t)(k * 13u + 5u);
        if (bpp == 8 || bpp == 2 || vw[i].to == RG16F) for (uint32_t k = 1; k < n; k += 2) a[k] &= 0x3b;
        uint32_t o0[3] = { 0, 0, 0 }, sz[3] = { 16, 8, 1 };
        CHECK(nvg_texture_replace(d, t, 0, 0, o0, sz, a, 16 * bpp, 0, why, sizeof why) == 0);
        int r = nvg_texture_create_view(d, t, vw[i].to, NVG_TEX_2D, 0, 1, 0, 1, 0, &v, why, sizeof why);
        if (r) fprintf(stderr, "  ws: view %u -> %u: %s\n", vw[i].from, vw[i].to, why);
        CHECK(r == 0 && v);
        if (v) {
            CHECK(nvg_texture_read(d, v, 0, 0, o0, sz, b, 16 * bpp, 0, why, sizeof why) == 0);
            CHECK(!memcmp(a, b, n));
            nvg_texture_destroy(d, v);
        }
        free(a); free(b);
        nvg_texture_destroy(d, t);
    }
    /* sizes: power-of-two sides 64..4096 (8192 on the GPU probe) and the 5K/6K screens, BGRA8 and Depth32Float Private:
     * 64x64 tiles at the four corners and the centre, up from a buffer and back */
    static const uint32_t sides[][2] = { { 64, 64 }, { 128, 128 }, { 256, 256 }, { 512, 512 }, { 1024, 1024 }, { 2048, 2048 },
                                         { 4096, 4096 }, { 5120, 2880 }, { 6016, 3384 } };
    struct nvg_buffer *in = NULL, *out = NULL;
    CHECK(nvg_buffer_create(d, 5 * 64 * 64 * 4, NVG_STORAGE_SHARED, &in) == 0);
    CHECK(nvg_buffer_create(d, 5 * 64 * 64 * 4, NVG_STORAGE_SHARED, &out) == 0);
    for (size_t i = 0; in && out && i < sizeof sides / sizeof *sides; i++)
        for (int depth = 0; depth < 2; depth++) {
            uint32_t w = sides[i][0], h = sides[i][1];
            struct nvg_texture *t = mk(d, desc2(NVG_TEX_2D, depth ? D32F : BGRA8, w, h, 1, 1, 1,
                                                NVG_TEX_USAGE_READ | NVG_TEX_USAGE_RENDER_TARGET, NVG_STORAGE_PRIVATE));
            if (!t) { fprintf(stderr, "  ws: %ux%u %s\n", w, h, depth ? "D32F" : "BGRA8"); continue; }
            CHECK(nvg_texture_allocated_size(t) >= (uint64_t)w * h * 4);
            uint32_t *src = in->contents;
            for (uint32_t k = 0; k < 5 * 64 * 64; k++) {
                uint32_t v = k * 2654435761u ^ (uint32_t)i;
                src[k] = depth ? (uint32_t)(0x3e800000u + (v & 0x7fffffu)) : v;   /* depth: floats in [0.25, 0.5) */
            }
            memset(out->contents, 0xcd, 5 * 64 * 64 * 4);
            const uint32_t at[5][3] = { { 0, 0, 0 }, { w - 64, 0, 0 }, { 0, h - 64, 0 }, { w - 64, h - 64, 0 }, { w / 2 - 32, h / 2 - 32, 0 } };
            uint32_t s64[3] = { 64, 64, 1 }, nt = w >= 192 && h >= 192 ? 5 : 1;   /* tiles that do not overlap */
            struct nvg_cmd *c = nvg_cmd_create(d, q);
            for (uint32_t k = 0; k < nt; k++) nvg_blit_buffer_to_texture(c, in, k * 16384u, 256, 0, s64, t, 0, 0, at[k]);
            for (uint32_t k = 0; k < nt; k++) nvg_blit_texture_to_buffer(c, t, 0, 0, at[k], s64, out, k * 16384u, 256, 0);
            if (run(c)) {
                int ok = !memcmp(in->contents, out->contents, nt * 64 * 64 * 4);
                if (!ok) fprintf(stderr, "  ws: %ux%u %s tiles differ\n", w, h, depth ? "D32F" : "BGRA8");
                CHECK(ok);
            }
            nvg_texture_destroy(d, t);
        }
    if (in) nvg_buffer_destroy(d, in);
    if (out) nvg_buffer_destroy(d, out);
    /* generateMipmaps of BGRA8 and RGBA16F: level 1 of 2x2-uniform blocks is exact */
    for (int hf = 0; hf < 2; hf++) {
        uint32_t bpp = hf ? 8 : 4;
        struct nvg_texture *t = mk(d, desc2(NVG_TEX_2D, hf ? RGBA16F : BGRA8, 64, 64, 1, 7, 1, u_ca, NVG_STORAGE_PRIVATE));
        struct nvg_buffer *b = NULL, *o = NULL;
        CHECK(nvg_buffer_create(d, 64 * 64 * bpp, NVG_STORAGE_SHARED, &b) == 0);
        CHECK(nvg_buffer_create(d, 32 * 32 * bpp, NVG_STORAGE_SHARED, &o) == 0);
        if (t && b && o) {
            const uint64_t c8[2] = { 0xff3366ccu, 0x80104020u }, c16[2] = { 0x3c00380034003000ull, 0x3800300038003c00ull };
            for (uint32_t y = 0; y < 64; y++)
                for (uint32_t x = 0; x < 64; x++) {
                    int k = ((x / 2) ^ (y / 2)) & 1;
                    if (hf) ((uint64_t *)b->contents)[y * 64 + x] = c16[k];
                    else ((uint32_t *)b->contents)[y * 64 + x] = (uint32_t)c8[k];
                }
            uint32_t o0[3] = { 0, 0, 0 }, s64[3] = { 64, 64, 1 }, s32[3] = { 32, 32, 1 };
            struct nvg_cmd *c = nvg_cmd_create(d, q);
            nvg_blit_buffer_to_texture(c, b, 0, 64 * bpp, 0, s64, t, 0, 0, o0);
            nvg_blit_generate_mipmaps(c, t);
            nvg_blit_texture_to_buffer(c, t, 0, 1, o0, s32, o, 0, 32 * bpp, 0);
            if (run(c)) {
                int ok = 1;
                for (uint32_t y = 0; y < 32; y++)
                    for (uint32_t x = 0; x < 32; x++) {
                        int k = (x ^ y) & 1;
                        uint64_t got = hf ? ((uint64_t *)o->contents)[y * 32 + x] : ((uint32_t *)o->contents)[y * 32 + x];
                        ok &= got == (hf ? c16[k] : c8[k]);
                    }
                if (!ok) fprintf(stderr, "  ws: generateMipmaps %s level 1\n", hf ? "RGBA16F" : "BGRA8");
                CHECK(ok);
            }
        }
        if (b) nvg_buffer_destroy(d, b);
        if (o) nvg_buffer_destroy(d, o);
        if (t) nvg_texture_destroy(d, t);
    }
}

/* GBGR422 / BGRG422 (nvg_y422.h): RGBA8 samples of the packed bytes, the packed bytes back by getBytes, blits refused */
static void y422(struct nvg_device *d, struct nvg_cq *q)
{
    char why[256];
    /* GBGR422, two pairs: (G0 B G1 R) = (10 100 20 200), (30 60 40 40) */
    const uint8_t pk[8] = { 10, 100, 20, 200, 30, 60, 40, 40 };
    uint8_t px[16];
    nvg_y422_decode_row(240, pk, 4, px);
    /* x0: own R 200, B 100 (no pair before it); x1: 3/4 own + 1/4 next; x2: 3/4 own + 1/4 previous; x3: own */
    const uint8_t want[16] = { 200, 10, 100, 255, 160, 20, 90, 255, 80, 30, 70, 255, 40, 40, 60, 255 };
    CHECK(!memcmp(px, want, 16));
    const uint8_t pb[8] = { 100, 10, 200, 20, 60, 30, 40, 40 };   /* the same pixels as BGRG422 (B G0 R G1) */
    nvg_y422_decode_row(241, pb, 4, px);
    CHECK(!memcmp(px, want, 16));
    for (uint32_t fmt = 240; fmt <= 241; fmt++) {
        struct nvg_texture *t = mk(d, desc2(NVG_TEX_2D, fmt, 4, 2, 1, 1, 1, NVG_TEX_USAGE_READ, NVG_STORAGE_SHARED));
        if (!t) continue;
        uint32_t o0[3] = { 0, 0, 0 }, s4[3] = { 4, 2, 1 }, o2[3] = { 2, 1, 0 }, s2[3] = { 2, 1, 1 };
        uint8_t rows[16], back[16];
        memcpy(rows, fmt == 240 ? pk : pb, 8); memcpy(rows + 8, fmt == 240 ? pk : pb, 8);
        CHECK(nvg_texture_replace(d, t, 0, 0, o0, s4, rows, 8, 0, why, sizeof why) == 0);
        const uint8_t one[4] = { 1, 2, 3, 4 };
        CHECK(nvg_texture_replace(d, t, 0, 0, o2, s2, one, 4, 0, why, sizeof why) == 0);   /* the second pair of row 1 */
        CHECK(nvg_texture_read(d, t, 0, 0, o0, s4, back, 8, 0, why, sizeof why) == 0);
        CHECK(!memcmp(back, rows, 12) && !memcmp(back + 12, one, 4));
        /* the image holds the samples: read it as the RGBA8 it is */
        struct nvg_texfmt keep = tpkg(t)->fmt;
        tpkg(t)->fmt.flags &= ~(uint32_t)NVG_TEXFMT_Y422; tpkg(t)->fmt.block_w = 1; tpkg(t)->fmt.bytes_per_block = 4;
        uint8_t img[32];
        CHECK(nvg_texture_read(d, t, 0, 0, o0, s4, img, 16, 0, why, sizeof why) == 0);
        tpkg(t)->fmt = keep;
        CHECK(!memcmp(img, want, 16));
        uint8_t r1[16];
        nvg_y422_decode_row(fmt, back + 8, 4, r1);
        CHECK(!memcmp(img + 16, r1, 16));
        /* an app's blit of the packed bytes, and a render target, are refused with a reason */
        struct nvg_buffer *b = NULL;
        CHECK(nvg_buffer_create(d, 64, NVG_STORAGE_SHARED, &b) == 0);
        struct nvg_cmd *c = nvg_cmd_create(d, q);
        nvg_blit_buffer_to_texture(c, b, 0, 8, 0, s4, t, 0, 0, o0);
        CHECK(nvg_cmd_error(c) == -1 && strstr(nvg_cmd_error_text(c), "packed"));
        nvg_cmd_release(c);
        nvg_buffer_destroy(d, b);
        nvg_texture_destroy(d, t);
        struct nvg_texture_desc rt = desc2(NVG_TEX_2D, fmt, 4, 2, 1, 1, 1, NVG_TEX_USAGE_RENDER_TARGET, NVG_STORAGE_PRIVATE);
        struct nvg_texture *u = NULL;
        CHECK(nvg_texture_create(d, &rt, &u, why, sizeof why) != 0 && !u && strstr(why, "4"));
    }
}

static void refusals_q(struct nvg_device *d, struct nvg_cq *q) { (void)q; refusals(d); }
static void types_q(struct nvg_device *d, struct nvg_cq *q) { (void)q; types_and_cpu(d); }
static void samplers_q(struct nvg_device *d, struct nvg_cq *q) { (void)q; samplers(d); }

/* the recycle cache: a dead texture's image and dedicated memory go to the next texture of exactly that shape */
static void recycle(struct nvg_device *d, struct nvg_cq *q)
{
    (void)q;
    const struct nvg_texture_desc big = desc2(NVG_TEX_2D, RGBA8, 2048, 2048, 1, 1, 1, NVG_TEX_USAGE_READ | NVG_TEX_USAGE_RENDER_TARGET,
                                              NVG_STORAGE_PRIVATE);
    struct nvg_texture *a = mk(d, big);
    if (!a) return;
    const VkImage ia = a->image;
    const int dedicated = (int)a->al.dedicated;
    nvg_texture_destroy(d, a);
    nvg_device_collect(d);   /* nothing in flight: the deferred release runs */
    struct nvg_texture *b = mk(d, big);
    struct nvg_texture *c = mk(d, desc2(NVG_TEX_2D, RGBA8, 2048, 1024, 1, 1, 1, NVG_TEX_USAGE_READ | NVG_TEX_USAGE_RENDER_TARGET,
                                        NVG_STORAGE_PRIVATE));
    const char *rc_env = getenv("NVG_TEX_RECYCLE");
    if (dedicated && !(rc_env && rc_env[0] == '0')) {
        CHECK(b && b->image == ia);           /* same shape: the parked image, still bound */
        CHECK(c && c->image != ia);           /* another shape: its own */
    } else
        printf("test_textures: recycle: 16 MiB is not a dedicated allocation here, nothing to park\n");
    struct nvg_texture *e = mk(d, desc2(NVG_TEX_2D, D32F, 512, 512, 1, 1, 1, NVG_TEX_USAGE_RENDER_TARGET, NVG_STORAGE_PRIVATE));
    const VkImage ie = e ? e->image : VK_NULL_HANDLE;
    if (e) nvg_texture_destroy(d, e);
    nvg_device_collect(d);
    struct nvg_texture *f = mk(d, desc2(NVG_TEX_2D, D32F, 512, 512, 1, 1, 1, NVG_TEX_USAGE_RENDER_TARGET, NVG_STORAGE_PRIVATE));
    (void)ie;   /* depth is never parked: whatever handle the driver gives is its own (handles may repeat) */
    if (b) nvg_texture_destroy(d, b);
    if (c) nvg_texture_destroy(d, c);
    if (f) nvg_texture_destroy(d, f);
    nvg_device_collect(d);
}

/* C-104: MTLTextureUsageUnknown (0) is any use, shader writes included: the image has a storage view and the heap
 * a storage descriptor, as with ShaderWrite asked */
static void usage0(struct nvg_device *d, struct nvg_cq *q)
{
    (void)q;
    struct nvg_texture *t = mk(d, desc2(NVG_TEX_2D, BGRA8, 8, 8, 1, 1, 1, 0, NVG_STORAGE_SHARED));
    struct nvg_texture *w = mk(d, desc2(NVG_TEX_2D, BGRA8, 8, 8, 1, 1, 1, NVG_TEX_USAGE_WRITE, NVG_STORAGE_SHARED));
    if (t && w) CHECK(nvg_texture_storage_view(t) != VK_NULL_HANDLE && nvg_texture_storage_view(w) != VK_NULL_HANDLE);
    if (t) nvg_texture_destroy(d, t);
    if (w) nvg_texture_destroy(d, w);
}

/* C-105: a texture whose image is gone (an import waiting for its owner after a rebuild): replaceRegion and getBytes
 * are refused with the reason, never a copy into a null image */
static void unbacked(struct nvg_device *d, struct nvg_cq *q)
{
    (void)q;
    char why[256];
    struct nvg_texture *t = mk(d, desc2(NVG_TEX_2D, RGBA8, 8, 8, 1, 1, 1, NVG_TEX_USAGE_READ, NVG_STORAGE_SHARED));
    if (!t) return;
    uint32_t o0[3] = { 0, 0, 0 }, s4[3] = { 4, 4, 1 }, pix[16] = { 0 };
    const VkImage keep = t->image;
    t->image = VK_NULL_HANDLE;
    CHECK(nvg_texture_replace(d, t, 0, 0, o0, s4, pix, 16, 0, why, sizeof why) == -1 && strstr(why, "no image"));
    CHECK(nvg_texture_read(d, t, 0, 0, o0, s4, pix, 16, 0, why, sizeof why) == -1 && strstr(why, "no image"));
    t->image = keep;
    CHECK(nvg_texture_replace(d, t, 0, 0, o0, s4, pix, 16, 0, why, sizeof why) == 0);
    nvg_texture_destroy(d, t);
}

/* B5: textures, views, a linear texture over a buffer and a sampler survive a device rebuild (own device, recover mode) */
static void rebuild(struct nvg_device *d0, struct nvg_cq *q0)
{
    (void)q0;
    char why[256];
    setenv("NVG_RECOVER", "1", 1); setenv("NVG_RECOVER_TEST", "1", 1);
    struct nvg_device_info info = { vkGetInstanceProcAddr, 0, 0, "test_textures", NULL, 0 };
    struct nvg_device *d = nvg_device_create(&info, why, sizeof why);
    unsetenv("NVG_RECOVER"); unsetenv("NVG_RECOVER_TEST");
    (void)d0;
    if (!d || !d->recover) { printf("test_textures: rebuild skipped (%s)\n", d ? "no external memory fd" : why); if (d) nvg_device_destroy(d); return; }
    VkResult vr;
    struct nvg_cq *q = nvg_cq_create(nvg_device_queue(d), 0, &vr);
    CHECK(q != NULL);
    if (!q) { nvg_device_destroy(d); return; }
    struct nvg_texture *pt = mk(d, desc2(NVG_TEX_2D, RGBA8, 16, 16, 1, 3, 1, NVG_TEX_USAGE_READ | NVG_TEX_USAGE_WRITE, NVG_STORAGE_PRIVATE));
    struct nvg_texture *st = mk(d, desc2(NVG_TEX_2D_ARRAY, RGBA8, 8, 8, 1, 2, 3, NVG_TEX_USAGE_READ | NVG_TEX_USAGE_WRITE, NVG_STORAGE_SHARED));
    struct nvg_buffer *lb = NULL, *out = NULL;
    CHECK(nvg_buffer_create(d, 64 * 1024, NVG_STORAGE_SHARED, &lb) == 0);
    CHECK(nvg_buffer_create(d, 16 * 16 * 4, NVG_STORAGE_SHARED, &out) == 0);
    struct nvg_texture *v = NULL, *lt = NULL;
    struct nvg_sampler *smp = NULL;
#ifdef TEST_WITH_ARGS
    uint8_t *nmem = NULL, *tmem = NULL, *gmem = NULL;
    uint8_t gcopy[4096];
    struct nvg_buffer *nb = NULL, *tb = NULL, *nout = NULL, *gb = NULL;
    struct nvg_nocopy *nnc = NULL, *tnc = NULL, *gnc = NULL;
    struct nvg_texture *nt = NULL;
#endif
    if (!pt || !st || !lb || !out) goto done;
    uint32_t o0[3] = { 0, 0, 0 }, s4[3] = { 4, 4, 1 }, s8[3] = { 8, 8, 1 };
    /* contents before the loss: Private through the GPU, Shared, a level and slice of a view */
    uint32_t pix[16 * 16];
    for (uint32_t y = 0; y < 8; y++) for (uint32_t x = 0; x < 8; x++) ((uint32_t *)out->contents)[y * 8 + x] = px(x, y, 0, 3);
    {
        struct nvg_cmd *c = nvg_cmd_create(d, q);
        nvg_blit_buffer_to_texture(c, out, 0, 32, 0, s8, pt, 0, 1, o0);
        run(c);
    }
    for (uint32_t y = 0; y < 4; y++) for (uint32_t x = 0; x < 4; x++) pix[y * 4 + x] = px(x, y, 2, 7);
    CHECK(nvg_texture_replace(d, st, 1, 2, o0, s4, pix, 4 * 4, 0, why, sizeof why) == 0);
    CHECK(nvg_texture_create_view(d, st, RGBA8, NVG_TEX_2D, 1, 1, 2, 1, 0, &v, why, sizeof why) == 0 && v);
    struct nvg_texture_desc ld = desc2(NVG_TEX_2D, RGBA8, 16, 16, 1, 1, 1, NVG_TEX_USAGE_READ, NVG_STORAGE_SHARED);
    const uint64_t al = nvg_texture_linear_alignment(d, RGBA8);
    const uint64_t bpr = (16 * 4 + al - 1) / al * al;
    int lr = nvg_texture_create_on_buffer(d, &ld, lb, 0, bpr, &lt, why, sizeof why);
    if (lr) fprintf(stderr, "  rebuild linear: %s\n", why);
    CHECK(lr == 0 && lt);
    for (uint32_t y = 0; y < 16; y++) for (uint32_t x = 0; x < 16; x++) ((uint32_t *)lb->contents)[y * (bpr / 4) + x] = px(x, y, 0, 5);
    VkSamplerCreateInfo sci = { .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO, .magFilter = VK_FILTER_LINEAR, .minFilter = VK_FILTER_LINEAR,
                                .addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT, .addressModeV = VK_SAMPLER_ADDRESS_MODE_REPEAT,
                                .addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT, .maxLod = 4 };
    CHECK(nvg_sampler_create(d, &sci, &smp) == 0 && smp);
    const uint64_t sid = smp ? smp->id : 0;
    const VkImageView pview = pt->view;
    const nvg_rid prid = pt->rid;
#ifdef TEST_WITH_ARGS
    /* the app's own pages imported without a copy (what a window's contents are in WindowServer): a buffer, and a
     * texture straight over a second import. Neither holds the rebuild back; both are imported again. */
    const struct nvg_device_caps *caps = nvg_device_caps(d);
    const size_t pal = caps->external_memory_host ? (size_t)caps->host_pointer_alignment : 0;
    const size_t nlen = pal ? (4096 + pal - 1) / pal * pal : 0;
    if (pal) {
        nmem = aligned_alloc(pal, nlen); tmem = aligned_alloc(pal, nlen);
        CHECK(nmem && tmem);
        for (size_t k = 0; nmem && tmem && k < nlen; k++) { nmem[k] = (uint8_t)(k * 7u + 1); tmem[k] = (uint8_t)(k * 29u + 3); }
        CHECK(nvg_buffer_create(d, 4096, NVG_STORAGE_SHARED, &nout) == 0 && nout);
        if (nmem && tmem) {
            CHECK(nvg_args_buffer_nocopy(d, nmem, nlen, &nb, &nnc, why, sizeof why) == 0 && nb);
            CHECK(nvg_args_buffer_nocopy(d, tmem, nlen, &tb, &tnc, why, sizeof why) == 0 && tb);
        }
        struct nvg_texture_desc nd = desc2(NVG_TEX_2D, BGRA8, 64, 16, 1, 1, 1, NVG_TEX_USAGE_READ | (uint32_t)NVG_TEX_USAGE_LINEAR_BLOCKS, NVG_STORAGE_SHARED);
        if (tb) CHECK(nvg_texture_create_on_buffer_ex(d, &nd, tb, 0, 256, VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT, &nt, why, sizeof why) == 0 && nt);
        if (nb) nvg_buffer_name_address(nb);   /* an address the app keeps: the test mode moves every address, so it is not refused */
        /* a third one whose memory the app lets go of while the buffer lives (SkyLight's stand-in buffers): its address
         * holds something else by the rebuild, and the pages are imported again from the core's own mapping of them */
        gmem = mmap(NULL, nlen, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
        if (gmem == MAP_FAILED) gmem = NULL;
        CHECK(gmem != NULL);
        if (gmem) {
            for (size_t k = 0; k < 4096; k++) gcopy[k] = gmem[k] = (uint8_t)(k * 13u + 5);
            CHECK(nvg_args_buffer_nocopy(d, gmem, nlen, &gb, &gnc, why, sizeof why) == 0 && gb);
            CHECK(mmap(gmem, nlen, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0) == (void *)gmem);
        }
        const int can = nvg_device_rebuild_check(d, why, sizeof why);
        if (can) fprintf(stderr, "  rebuild check: %s\n", why);
        CHECK(can == 0);
    } else printf("test_textures: rebuild without no-copy buffers (no external_memory_host)\n");
#endif
    /* the loss and the rebuild */
    nvg_pq_test_lose(nvg_device_queue(d));
    const uint32_t gen = nvg_device_generation(d);
    const int rb = nvg_device_rebuild(d, why, sizeof why);
    printf("test_textures: rebuild %d (%s)\n", rb, why);
    CHECK(rb == 0 && nvg_device_generation(d) == gen + 1);
    if (rb) goto done;
    CHECK(pt->rid == prid && pt->view);
    (void)pview;
    /* contents kept, objects usable on the new device */
    uint32_t back[16 * 16];
    int ok = 1;
    {   /* the Private level the GPU wrote before the loss */
        struct nvg_cmd *c = nvg_cmd_create(d, q);
        CHECK(c != NULL);
        if (c) {
            memset(out->contents, 0, 16 * 16 * 4);
            nvg_blit_texture_to_buffer(c, pt, 0, 1, o0, s8, out, 0, 32, 0);
            run(c);
            for (uint32_t y = 0; y < 8; y++) for (uint32_t x = 0; x < 8; x++) ok &= ((const uint32_t *)out->contents)[y * 8 + x] == px(x, y, 0, 3);
            CHECK(ok);
        }
    }
    CHECK(nvg_texture_read(d, st, 1, 2, o0, s4, back, 4 * 4, 0, why, sizeof why) == 0);
    ok = 1;
    for (uint32_t y = 0; y < 4; y++) for (uint32_t x = 0; x < 4; x++) ok &= back[y * 4 + x] == px(x, y, 2, 7);
    CHECK(ok);
    roundtrip(d, st, 0, 1, o0, s4, 11);
    if (v) {   /* the view reads its parent's level 1, slice 2 through the GPU */
        struct nvg_cmd *c = nvg_cmd_create(d, q);
        CHECK(c != NULL);
        if (c) {
            memset(out->contents, 0, 16 * 16 * 4);
            nvg_blit_texture_to_buffer(c, v, 0, 0, o0, s4, out, 0, 16, 0);
            run(c);
            ok = 1;
            for (uint32_t y = 0; y < 4; y++) for (uint32_t x = 0; x < 4; x++) ok &= ((const uint32_t *)out->contents)[y * 4 + x] == px(x, y, 2, 7);
            CHECK(ok);
        }
    }
    if (lt) {   /* the linear texture still shows the buffer's bytes */
        struct nvg_cmd *c = nvg_cmd_create(d, q);
        if (c) {
            memset(out->contents, 0, 16 * 16 * 4);
            nvg_blit_texture_to_buffer(c, lt, 0, 0, o0, s8, out, 0, 32, 0);
            run(c);
            ok = 1;
            for (uint32_t y = 0; y < 8; y++) for (uint32_t x = 0; x < 8; x++) ok &= ((const uint32_t *)out->contents)[y * 8 + x] == px(x, y, 0, 5);
            CHECK(ok);
        }
    }
    if (smp) CHECK(smp->sampler && smp->id == sid);
#ifdef TEST_WITH_ARGS
    CHECK(nvg_args_heap_set(d) != VK_NULL_HANDLE && nvg_args_heap_info(d).ok);
#endif
    CHECK(nvg_device_rebuild(d, why, sizeof why) == 1);
#ifdef TEST_WITH_ARGS
    /* the no-copy imports after the rebuild, and after a second one: the GPU reads the app's pages through the buffer
     * (what the app writes after the loss too) and through the texture over the other import */
    for (int round = 0; nb && nt && nout && round < 2; round++) {
        if (round) {
            nvg_pq_test_lose(nvg_device_queue(d));
            const int rb2 = nvg_device_rebuild(d, why, sizeof why);
            if (rb2) fprintf(stderr, "  second rebuild: %s\n", why);
            CHECK(rb2 == 0);
            if (rb2) break;
        }
        CHECK(nb->buffer && nb->contents == nmem && tb->buffer);
        nmem[5 + round] ^= 0x55; tmem[9 + round] ^= 0x33;   /* the app goes on writing its pages */
        struct nvg_cmd *c = nvg_cmd_create(d, q);
        CHECK(c != NULL);
        if (!c) break;
        memset(nout->contents, 0, 4096);
        nvg_blit_copy_buffer(c, nb, 0, nout, 0, 4096);
        if (run(c)) CHECK(!memcmp(nout->contents, nmem, 4096));
        uint32_t s64[3] = { 64, 16, 1 };
        c = nvg_cmd_create(d, q);
        CHECK(c != NULL);
        if (!c) break;
        memset(nout->contents, 0, 4096);
        nvg_blit_texture_to_buffer(c, nt, 0, 0, o0, s64, nout, 0, 256, 0);
        if (run(c)) CHECK(!memcmp(nout->contents, tmem, 4096));
        uint8_t cpu[4096];
        CHECK(nvg_texture_read(d, nt, 0, 0, o0, s64, cpu, 256, 0, why, sizeof why) == 0 && !memcmp(cpu, tmem, 4096));
        if (gb) {   /* the pages the app gave its address away of: still the buffer's */
            c = nvg_cmd_create(d, q);
            CHECK(c != NULL);
            if (!c) break;
            memset(nout->contents, 0, 4096);
            nvg_blit_copy_buffer(c, gb, 0, nout, 0, 4096);
            if (run(c)) CHECK(!memcmp(nout->contents, gcopy, 4096));
        }
    }
#endif
done:
#ifdef TEST_WITH_ARGS
    if (nt) nvg_texture_destroy(d, nt);
    if (nout) nvg_buffer_destroy(d, nout);
    {
        ((PFN_vkDeviceWaitIdle)nvg_device_gdpa(d)(nvg_device_vk(d), "vkDeviceWaitIdle"))(nvg_device_vk(d));
        const int before = nocopy_done;
        if (nb) nvg_args_nocopy_destroy(d, nb, nnc, nocopy_free, nmem); else free(nmem);
        if (tb) nvg_args_nocopy_destroy(d, tb, tnc, nocopy_free, tmem); else free(tmem);
        if (gb) nvg_args_nocopy_destroy(d, gb, gnc, NULL, NULL);
        nvg_device_collect(d);
        if (gmem) munmap(gmem, nlen);
        CHECK(nocopy_done == before + (nb != NULL) + (tb != NULL));   /* the app gets its pages back, once each */
    }
#endif
    if (smp) nvg_sampler_destroy(d, smp);
    if (lt) nvg_texture_destroy(d, lt);
    if (v) nvg_texture_destroy(d, v);
    if (st) nvg_texture_destroy(d, st);
    if (pt) nvg_texture_destroy(d, pt);
    nvg_buffer_destroy(d, out);
    nvg_buffer_destroy(d, lb);
    nvg_device_collect(d);
    nvg_cq_destroy(q);
    nvg_device_destroy(d);
}

/* Many small resources must not cost a driver allocation each: they share the allocator's blocks. The RM holds one
 * memory object per driver allocation, and No Man's Sky made thousands of textures and buffers (reinicio24: the
 * per-client RM table of 16384 filled up). The reference gives each image its own allocation; we group them. */
static void objects(struct nvg_device *d, struct nvg_cq *q)
{
    (void)q;
    enum { N = 2000 };
    static struct nvg_texture *t[N];
    static struct nvg_buffer *b[N];
    const struct nvg_alloc_stats s0 = nvg_device_alloc_stats(d);
    int made = 0;
    for (int i = 0; i < N; i++) {
        char why[256];
        struct nvg_texture_desc td = desc2(NVG_TEX_2D, 70 /* RGBA8Unorm */, 64, 64, 1, 1, 1, NVG_TEX_USAGE_READ, NVG_STORAGE_PRIVATE);
        if (nvg_texture_create(d, &td, &t[i], why, sizeof why)) { fprintf(stderr, "  objects: texture %d: %s\n", i, why); t[i] = NULL; break; }
        if (nvg_buffer_create(d, 4096, i & 1 ? NVG_STORAGE_SHARED : NVG_STORAGE_PRIVATE, &b[i])) { b[i] = NULL; break; }
        made++;
    }
    CHECK(made == N);
    const struct nvg_alloc_stats s1 = nvg_device_alloc_stats(d);
    /* earlier sections' dedicated memory may go back meanwhile (the allocator trims): never a negative count */
    const uint64_t before = s0.blocks + s0.dedicated, after = s1.blocks + s1.dedicated, objs = after > before ? after - before : 0;
    printf("test_textures: objects: %d textures + %d buffers in %llu new driver allocations (%llu blocks, %llu dedicated)\n", made, made,
           (unsigned long long)objs, (unsigned long long)s1.blocks, (unsigned long long)s1.dedicated);
    CHECK(objs <= 8);
    CHECK(s1.allocations >= s0.allocations + (uint64_t)made);   /* the resources are there, in those blocks */
    for (int i = 0; i < made; i++) { nvg_texture_destroy(d, t[i]); nvg_buffer_destroy(d, b[i]); }
}

int main(int argc, char **argv)
{
    char why[256];
    /* lavapipe stays loaded to the end (its blit state lives in its own globals, which LeakSanitizer scans only while
     * the module is mapped; the loader unloads it in vkDestroyInstance) */
    void *lvp = dlopen("libvulkan_lvp.so", RTLD_NOW | RTLD_NODELETE);
    (void)lvp;
    struct nvg_device_info info = { vkGetInstanceProcAddr, 0, 0, "test_textures", NULL, 0 };
    struct nvg_device *d = nvg_device_create(&info, why, sizeof why);
    if (!d) {
        printf("test_textures: no Vulkan 1.3 device here (%s): skipped\n", why);
        return 0;
    }
    printf("test_textures: device %s\n", nvg_device_caps(d)->props.deviceName);
    VkResult vr;
    struct nvg_cq *q = nvg_cq_create(nvg_device_queue(d), 0, &vr);
    CHECK(q != NULL);
    if (q) {
        /* every section, or the ones named on the command line */
        static const struct { const char *name; void (*fn)(struct nvg_device *, struct nvg_cq *); } sec[] = {
            { "refusals", refusals_q }, { "types", types_q }, { "optional", optional }, { "blits", blits }, { "views", views },
            { "linear", linear },
#ifdef TEST_WITH_ARGS
            { "linear_nocopy", linear_nocopy }, { "bytes_nocopy", bytes_nocopy },
#endif
            { "samplers", samplers_q }, { "heaps", heaps }, { "heap_lazy", heap_lazy }, { "copy_formats", copy_formats }, { "compute", compute },
            { "constexpr", constexpr_samplers }, { "ws", ws }, { "recycle", recycle }, { "y422", y422 }, { "unbacked", unbacked }, { "usage0", usage0 }, { "rebuild", rebuild }, { "objects", objects } };
        for (size_t i = 0; i < sizeof sec / sizeof *sec; i++) {
            int on = argc < 2;
            for (int a = 1; a < argc; a++) on |= !strcmp(argv[a], sec[i].name);
            if (on) sec[i].fn(d, q);
        }
        nvg_cq_destroy(q);
    }
    nvg_device_destroy(d);
    printf("test_textures: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
