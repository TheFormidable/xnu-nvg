/* SPDX-License-Identifier: GPL-3.0-only */
/* nvg-core render: an MTLPixelFormat as the format table has it (nvg_format_table.h: the driver's VkFormat and its
 * optimal-tiling features measured on the RTX 5050). Its own header, with no includes, because nvg_core.h (the table's
 * header) and nvg_device.h cannot be in one unit (both name a struct nvg_region and a struct nvg_texture_desc). */
#ifndef NVG_RENDER_FMT_H
#define NVG_RENDER_FMT_H
#include <stdint.h>
struct nvg_render_format { uint32_t vk, features; int depth, stencil, integer; const char *name; };
/* 0, or -1 for Invalid or a format the table lacks */
int nvg_render_pixel_format(uint32_t mtl_pixel_format, struct nvg_render_format *out);
#endif
