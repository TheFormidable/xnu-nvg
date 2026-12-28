/* SPDX-License-Identifier: GPL-3.0-only */
/* nvg-core render: what nvg_render.c needs from the format table (nvg_core.h), in a unit of its own because nvg_core.h
 * and nvg_device.h both name a struct nvg_region and a struct nvg_texture_desc. */
#include "nvg_core.h"
#include "nvg_render_fmt.h"
int nvg_texfmt_a8_native(uint32_t *features) __attribute__((weak));   /* nvg_device.c */
#include <string.h>

int nvg_render_pixel_format(uint32_t mtl, struct nvg_render_format *out)
{
    memset(out, 0, sizeof *out);
    const struct nvg_format *f = mtl ? nvg_format_lookup(mtl) : NULL;
    if (!f) return -1;
    out->vk = f->vk;
    out->features = f->vk_features;
    if (mtl == 1 && nvg_texfmt_a8_native && nvg_texfmt_a8_native(&out->features)) out->vk = 1000470001;   /* VK_FORMAT_A8_UNORM_KHR */
    out->depth = (f->flags & NVG_FMT_HAS_DEPTH) != 0;
    out->stencil = (f->flags & NVG_FMT_HAS_STENCIL) != 0;
    out->integer = strstr(f->name, "Uint") != NULL || strstr(f->name, "Sint") != NULL;
    out->name = f->name;
    return 0;
}
