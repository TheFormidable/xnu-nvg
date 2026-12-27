/* SPDX-License-Identifier: GPL-3.0-only */
/* nvg-core presentation: what the format table says about a pixel format (nvg_present.c). A unit of its own because
 * nvg_core.h (the table's types) and nvg_device.h / nvg_texture.h declare different structs under the same tags. */
#include <stdint.h>
#include "nvg_core.h"

int nvg_present_format(uint32_t mtl, uint32_t *vk, uint32_t *bytes, uint32_t *block_w, uint32_t *block_h, const char **name)
{
    const struct nvg_format *f = nvg_format_lookup(mtl);
    if (!f) return -1;
    *vk = f->cls == NVG_FMT_PLAIN ? f->vk : 0;   /* only plain formats are placed on a plane: no Apple-only, YUV or depth */
    /* A8Unorm has no VkFormat of its own: the texture layer keeps it as R8_UNORM (one byte, the alpha swizzle in the
     * view), so its rows are R8's for every route that copies, imports or shapes them. Without this every A8 texture
     * over a buffer or a plane was refused (K1 15-dic: 343 in WindowServer, CoreText's glyph rows of 32/64/192 B). */
    if (f->cls == NVG_FMT_PLAIN && !f->vk && f->mtl == 1 && f->bytes_per_block == 1) *vk = 9;   /* VK_FORMAT_R8_UNORM */
    *bytes = f->bytes_per_block; *block_w = f->block_w; *block_h = f->block_h; *name = f->name;
    return 0;
}
