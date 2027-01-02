/* SPDX-License-Identifier: GPL-3.0-only */
/* nvg-core textures package: the formats and the F0 rules (nvg_core.h) as the texture code needs them.
 *
 * nvg_core.h and nvg_device.h cannot meet in one translation unit (both name struct nvg_texture_desc and struct
 * nvg_region), so this header has neither: nvg_texture_fmt.c is the only file that includes nvg_core.h, and it answers
 * in the plain types below. Package "texturas" (owner of this file, nvg_texture_fmt.c, nvg_texture.c, nvg_texture_bind.c,
 * nvg_heap.c). */
#ifndef NVG_TEXTURE_FMT_H
#define NVG_TEXTURE_FMT_H
#include <stdint.h>

/* the same values as nvg_core.h's enum nvg_verdict */
enum { NVG_TEXFMT_OK = 0, NVG_TEXFMT_INVALID = 1, NVG_TEXFMT_UNSUPPORTED = 2, NVG_TEXFMT_PENDING = 3 };
enum { NVG_TEXFMT_DEPTH = 1, NVG_TEXFMT_STENCIL = 2, NVG_TEXFMT_STENCIL_VIEW = 4, NVG_TEXFMT_SRGB = 8,
       NVG_TEXFMT_COMPRESSED = 16,   /* BC */
       NVG_TEXFMT_A8 = 32,           /* A8Unorm: R8_UNORM read through a (0, 0, 0, R) swizzle */
       NVG_TEXFMT_INTEGER = 64,      /* Uint / Sint: no filtering, no linear blit */
       NVG_TEXFMT_STORED_AS = 128,   /* Apple's XR formats: another VkFormat of the same size holds the values; their bytes
                                      * are not Apple's, so nothing that reads or writes the raw bytes takes them */
       NVG_TEXFMT_Y422 = 256 };      /* GBGR422 / BGRG422: an RGBA8 image at full width holds what Metal's sampler returns,
                                      * the packed bytes stay beside it (nvg_y422.h); filled by the CPU only */

struct nvg_texfmt {
    uint32_t mtl;                    /* MTLPixelFormat */
    const char *name;
    uint32_t vk;                     /* VkFormat on the driver (0: none) */
    uint32_t block_w, block_h, bytes_per_block;
    uint32_t flags;                  /* NVG_TEXFMT_* */
    uint32_t features;               /* optimalTilingFeatures from the driver in use (nvg_format_from_driver); before
                                      * the first device, the table measured on the RTX 5050 */
    uint32_t srgb_pair;              /* the MTLPixelFormat that differs only in sRGB (RGBA8Unorm <-> RGBA8Unorm_sRGB), 0 */
};
/* 0, or -1 for a value that is no MTLPixelFormat NVGMetal knows */
int nvg_texfmt_get(uint32_t mtl_pixel_format, struct nvg_texfmt *out);
/* A8Unorm on VK_FORMAT_A8_UNORM_KHR (render target, shader write) when the device has it (nvg_device.c) */
int nvg_texfmt_a8_native(uint32_t *features);

/* The F0 verdict on a texture descriptor (nvg_check_texture), with A8Unorm's rule: sampled and copied as R8_UNORM with
 * a (0, 0, 0, R) swizzle; written by a shader or rendered to, it would need the shader to put alpha in R, which nothing
 * does: refused. Returns NVG_TEXFMT_*; *why is a static string. */
struct nvg_texfmt_query {
    uint32_t type, pixel_format, storage, usage;      /* MTLTextureType, MTLPixelFormat, MTLStorageMode, MTLTextureUsage */
    uint64_t width, height, depth, mipmaps, array_length, samples;
};
int nvg_texfmt_check(const struct nvg_texfmt_query *q, const char **why);
/* nvg_supports_bc() */
int nvg_texfmt_supports_bc(void);
#endif
