/* SPDX-License-Identifier: Apache-2.0 */
/* nvg-core presentation: what the format table says about a pixel format (nvg_present.c). A unit of its own because
 * nvg_core.h (the table's types) and nvg_device.h / nvg_texture.h declare different structs under the same tags. */
#include <stdint.h>
#include "nvg_core.h"

int nvg_present_format(uint32_t mtl, uint32_t *vk, uint32_t *bytes, uint32_t *block_w, uint32_t *block_h, const char **name)
{
    const struct nvg_format *f = nvg_format_lookup(mtl);
    if (!f) return -1;
    *vk = f->cls == NVG_FMT_PLAIN ? f->vk : 0;   /* only plain formats are placed on a plane: no Apple-only, YUV or depth */
    *bytes = f->bytes_per_block; *block_w = f->block_w; *block_h = f->block_h; *name = f->name;
    return 0;
}
