/* SPDX-License-Identifier: Apache-2.0 */
/* Weak stand-ins for nvg_texture.h while the textures package (claude/nvgmetal-textures) is not merged: every call
 * refuses with a reason, nothing pretends to work. The package's nvg_texture.c replaces them (strong definitions win
 * at link time); delete this file when it is merged. The bundle links every metal/core/nvg_*.c, so without these the
 * presentation package's references do not link (nvgmetal-out4). */
#include "nvg_device_internal.h"
#include "nvg_texture.h"
#include <stdio.h>

#define W __attribute__((weak))
static const char NOT_YET[] = "textures are not in this build (the textures package is not merged)";

W int nvg_texture_create(struct nvg_device *d, const struct nvg_texture_desc *desc, struct nvg_texture **out, char *why, size_t why_len)
{ (void)d; (void)desc; *out = NULL; nvg_say(why, why_len, "%s", NOT_YET); return -1; }
W int nvg_texture_create_on_memory(struct nvg_device *d, const struct nvg_texture_desc *desc, VkDeviceMemory memory, uint64_t offset,
                                   uint64_t row_bytes, struct nvg_texture **out, char *why, size_t why_len)
{ (void)d; (void)desc; (void)memory; (void)offset; (void)row_bytes; *out = NULL; nvg_say(why, why_len, "%s", NOT_YET); return -1; }
W int nvg_texture_create_view(struct nvg_device *d, struct nvg_texture *parent, uint32_t pixel_format, uint32_t type, uint32_t base_mip,
                              uint32_t mips, uint32_t base_layer, uint32_t layers, uint32_t swizzle, struct nvg_texture **out,
                              char *why, size_t why_len)
{
    (void)d; (void)parent; (void)pixel_format; (void)type; (void)base_mip; (void)mips; (void)base_layer; (void)layers; (void)swizzle;
    *out = NULL; nvg_say(why, why_len, "%s", NOT_YET); return -1;
}
/* no texture can exist without the package: only NULL reaches here */
W void nvg_texture_destroy(struct nvg_device *d, struct nvg_texture *t) { (void)d; (void)t; }
W VkImageView nvg_texture_attachment_view(struct nvg_device *d, struct nvg_texture *t, uint32_t mip, uint32_t base_layer, uint32_t layers)
{ (void)d; (void)t; (void)mip; (void)base_layer; (void)layers; return VK_NULL_HANDLE; }
W int nvg_texture_replace(struct nvg_device *d, struct nvg_texture *t, uint32_t mip, uint32_t slice, const uint32_t origin[3],
                          const uint32_t size[3], const void *bytes, uint64_t bytes_per_row, uint64_t bytes_per_image, char *why, size_t why_len)
{
    (void)d; (void)t; (void)mip; (void)slice; (void)origin; (void)size; (void)bytes; (void)bytes_per_row; (void)bytes_per_image;
    nvg_say(why, why_len, "%s", NOT_YET); return -1;
}
W int nvg_texture_read(struct nvg_device *d, struct nvg_texture *t, uint32_t mip, uint32_t slice, const uint32_t origin[3],
                       const uint32_t size[3], void *bytes, uint64_t bytes_per_row, uint64_t bytes_per_image, char *why, size_t why_len)
{
    (void)d; (void)t; (void)mip; (void)slice; (void)origin; (void)size; (void)bytes; (void)bytes_per_row; (void)bytes_per_image;
    nvg_say(why, why_len, "%s", NOT_YET); return -1;
}
W int nvg_sampler_create(struct nvg_device *d, const VkSamplerCreateInfo *ci, struct nvg_sampler **out)
{ (void)d; (void)ci; *out = NULL; return -1; }
W void nvg_sampler_destroy(struct nvg_device *d, struct nvg_sampler *s) { (void)d; (void)s; }
W void nvg_blit_copy_texture(struct nvg_cmd *c, struct nvg_texture *src, uint32_t src_slice, uint32_t src_mip, const uint32_t src_origin[3],
                             const uint32_t size[3], struct nvg_texture *dst, uint32_t dst_slice, uint32_t dst_mip, const uint32_t dst_origin[3])
{
    (void)src; (void)src_slice; (void)src_mip; (void)src_origin; (void)size; (void)dst; (void)dst_slice; (void)dst_mip; (void)dst_origin;
    nvg_cmd_fail(c, -1, "%s", NOT_YET);
}
W void nvg_blit_buffer_to_texture(struct nvg_cmd *c, const struct nvg_buffer *src, uint64_t offset, uint64_t bytes_per_row,
                                  uint64_t bytes_per_image, const uint32_t size[3], struct nvg_texture *dst, uint32_t slice, uint32_t mip,
                                  const uint32_t origin[3])
{
    (void)src; (void)offset; (void)bytes_per_row; (void)bytes_per_image; (void)size; (void)dst; (void)slice; (void)mip; (void)origin;
    nvg_cmd_fail(c, -1, "%s", NOT_YET);
}
W void nvg_blit_texture_to_buffer(struct nvg_cmd *c, struct nvg_texture *src, uint32_t slice, uint32_t mip, const uint32_t origin[3],
                                  const uint32_t size[3], const struct nvg_buffer *dst, uint64_t offset, uint64_t bytes_per_row,
                                  uint64_t bytes_per_image)
{
    (void)src; (void)slice; (void)mip; (void)origin; (void)size; (void)dst; (void)offset; (void)bytes_per_row; (void)bytes_per_image;
    nvg_cmd_fail(c, -1, "%s", NOT_YET);
}
W void nvg_blit_generate_mipmaps(struct nvg_cmd *c, struct nvg_texture *t) { (void)t; nvg_cmd_fail(c, -1, "%s", NOT_YET); }
