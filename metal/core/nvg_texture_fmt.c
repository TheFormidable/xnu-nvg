/* SPDX-License-Identifier: GPL-3.0-only */
/* nvg-core textures package: formats and rules (nvg_texture_fmt.h). The only file of the package that includes
 * nvg_core.h. */
#include "nvg_texture_fmt.h"
#include "nvg_core.h"
#include <string.h>

static int is_integer(const char *name)
{
    size_t n = strlen(name);
    return (n > 4 && (!strcmp(name + n - 4, "Uint") || !strcmp(name + n - 4, "Sint")));
}

static uint32_t srgb_pair(const struct nvg_format *f)
{
    char want[64];
    size_t n = strlen(f->name);
    if (n + 6 >= sizeof want) return 0;
    if (f->flags & NVG_FMT_SRGB) {
        if (n < 5 || strcmp(f->name + n - 5, "_sRGB")) return 0;
        memcpy(want, f->name, n - 5); want[n - 5] = 0;
    } else {
        memcpy(want, f->name, n); memcpy(want + n, "_sRGB", 6);
    }
    for (size_t i = 0; i < nvg_format_count(); i++) {
        const struct nvg_format *g = nvg_format_at(i);
        if (!strcmp(g->name, want) && g->vk && g->vk_features) return g->mtl;
    }
    return 0;
}

/* audit 14-dic: the device has VK_FORMAT_A8_UNORM_KHR as a render target (nvg_device.c, VK_KHR_maintenance5). One GPU per
 * process: the last device made decides. */
/* defined by nvg_device.c; a build of the formats alone (host tests) has none: R8 + swizzle */
int nvg_texfmt_a8_native(uint32_t *features) __attribute__((weak));
static int a8_on(uint32_t *features) { return nvg_texfmt_a8_native ? nvg_texfmt_a8_native(features) : 0; }

int nvg_texfmt_get(uint32_t mtl, struct nvg_texfmt *out)
{
    const struct nvg_format *f = nvg_format_lookup(mtl);
    memset(out, 0, sizeof *out);
    if (!f) return -1;
    out->mtl = f->mtl; out->name = f->name; out->vk = f->vk;
    out->block_w = f->block_w; out->block_h = f->block_h; out->bytes_per_block = f->bytes_per_block;
    out->features = f->vk_features;
    if (f->flags & NVG_FMT_HAS_DEPTH) out->flags |= NVG_TEXFMT_DEPTH;
    if (f->flags & NVG_FMT_HAS_STENCIL) out->flags |= NVG_TEXFMT_STENCIL;
    if (f->flags & NVG_FMT_STENCIL_VIEW) out->flags |= NVG_TEXFMT_STENCIL_VIEW;
    if (f->flags & NVG_FMT_SRGB) out->flags |= NVG_TEXFMT_SRGB;
    if (f->flags & NVG_FMT_STORED_AS) out->flags |= NVG_TEXFMT_STORED_AS;
    if (f->cls == NVG_FMT_BC) out->flags |= NVG_TEXFMT_COMPRESSED;
    if (is_integer(f->name) || (f->flags & NVG_FMT_STENCIL_VIEW) || f->mtl == 253 /* Stencil8 */) out->flags |= NVG_TEXFMT_INTEGER;
    if (mtl == 1 && a8_on(&out->features)) {
        out->vk = 1000470001;          /* VK_FORMAT_A8_UNORM_KHR: alpha in alpha, rendered and written as Metal does */
    } else if (mtl == 1) {             /* A8Unorm: R8_UNORM's row, read through a swizzle */
        const struct nvg_format *r8 = nvg_format_lookup(10);
        out->flags |= NVG_TEXFMT_A8;
        out->vk = r8 ? r8->vk : 0;
        out->features = r8 ? r8->vk_features : 0;
    }
    if (mtl == 240 || mtl == 241) {    /* packed 4:2:2: the driver has no such format (n8), so RGBA8 holds the samples */
        const struct nvg_format *rgba8 = nvg_format_lookup(70);
        out->flags |= NVG_TEXFMT_Y422;
        out->vk = rgba8 ? rgba8->vk : 0;
        out->features = rgba8 ? rgba8->vk_features : 0;
    }
    if (f->cls == NVG_FMT_PLAIN || f->cls == NVG_FMT_BC) out->srgb_pair = srgb_pair(f);
    return 0;
}

int nvg_texfmt_check(const struct nvg_texfmt_query *q, const char **why)
{
    struct nvg_texture_desc d = { q->type, q->pixel_format, q->storage, q->usage, q->width, q->height, q->depth, q->mipmaps,
                                  q->array_length, q->samples, 0, 0 };
    if (q->pixel_format == 1) {        /* A8Unorm: R8Unorm's rules, then its own */
        if (!a8_on(NULL) && q->usage & (NVG_MTL_USAGE_SHADER_WRITE | NVG_MTL_USAGE_SHADER_ATOMIC | NVG_MTL_USAGE_RENDER_TARGET)) {
            *why = "A8Unorm is stored as R8 and read through a (0, 0, 0, R) swizzle; a shader write or a render target "
                   "would need the shader to put alpha in R, which NVGMetal does not do";
            return NVG_TEXFMT_UNSUPPORTED;
        }
        d.pixel_format = 10;
    }
    if (q->pixel_format == 240 || q->pixel_format == 241) {   /* GBGR422 / BGRG422: RGBA8's rules, then their own */
        if (q->usage & (NVG_MTL_USAGE_SHADER_WRITE | NVG_MTL_USAGE_SHADER_ATOMIC | NVG_MTL_USAGE_RENDER_TARGET | NVG_MTL_USAGE_PIXEL_FORMAT_VIEW)) {
            *why = "GBGR422/BGRG422 are kept as RGBA8 samples filled from the packed bytes by the CPU: shader writes, render "
                   "targets and pixel-format views would leave the packed bytes behind (Metal itself only samples them)";
            return NVG_TEXFMT_UNSUPPORTED;
        }
        if ((q->type != NVG_MTL_TEXTURE_2D && q->type != NVG_MTL_TEXTURE_2D_ARRAY) || q->mipmaps > 1 || q->samples > 1) {
            *why = "GBGR422/BGRG422: one level of a 2D texture or 2D array, one sample";
            return NVG_TEXFMT_UNSUPPORTED;
        }
        d.pixel_format = 70;
    }
    struct nvg_check c = nvg_check_texture(&d);
    *why = c.why;
    return (int)c.verdict;
}

int nvg_texfmt_supports_bc(void) { return nvg_supports_bc(); }
