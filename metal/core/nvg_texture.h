/* SPDX-License-Identifier: GPL-3.0-only */
/* nvg-core textures: the interface the packages of the parallel build share.
 *
 * Owner of this header: the integrator (thread "Arrancar escritorio acelerado y juego Metal"). Implementation
 * (nvg_texture.c): package "texturas". Users: "render" (attachments, render-target views), "presentación" (textures
 * over memory imported from an IOSurface through NVGAccelerator), "argumentos" (handles in argument buffers).
 * A change to a declaration here goes through the integrator, so no package builds on a shape another one changed.
 *
 * Rules: Metal's pixel formats come from nvg_format_table.h, with the features the driver in use reports for each one
 * (nvg_format_from_driver, at device creation); a format the driver does not offer is refused, never emulated silently. Every image is declared to the queue's
 * hazard tracker (nvg_hz_add_image) when it is made and removed when its deferred release runs. */
#ifndef NVG_TEXTURE_H
#define NVG_TEXTURE_H
#include "nvg_device.h"

enum nvg_texture_type {   /* MTLTextureType */
    NVG_TEX_1D = 0, NVG_TEX_1D_ARRAY = 1, NVG_TEX_2D = 2, NVG_TEX_2D_ARRAY = 3, NVG_TEX_2D_MS = 4, NVG_TEX_CUBE = 5,
    NVG_TEX_CUBE_ARRAY = 6, NVG_TEX_3D = 7, NVG_TEX_2D_MS_ARRAY = 8, NVG_TEX_BUFFER = 9
};
enum {                    /* MTLTextureUsage bits */
    NVG_TEX_USAGE_READ = 1, NVG_TEX_USAGE_WRITE = 2, NVG_TEX_USAGE_RENDER_TARGET = 4, NVG_TEX_USAGE_PIXEL_FORMAT_VIEW = 16,
    /* not Metal's: a linear texture may be block-compressed (newTextureWithBytesNoCopy, images handed over as they
     * are); Metal's buffer textures (newTextureWithDescriptor:offset:bytesPerRow:) stay uncompressed. The frontal
     * never passes this bit from an app's descriptor. */
    NVG_TEX_USAGE_ATOMIC = 0x20,   /* MTLTextureUsageShaderAtomic; gated by format and AIR support */
    NVG_TEX_USAGE_LINEAR_BLOCKS = (int)0x80000000u
};

struct nvg_texture_desc {
    uint32_t type;                 /* enum nvg_texture_type */
    uint32_t pixel_format;         /* MTLPixelFormat */
    uint32_t width, height, depth;
    uint32_t mip_levels, array_length, sample_count;
    uint32_t usage;                /* NVG_TEX_USAGE_* */
    uint32_t storage;              /* enum nvg_storage; Memoryless: refused until the render package says otherwise */
    uint32_t swizzle;              /* MTLTextureSwizzleChannels packed r | g << 8 | b << 16 | a << 24; 0 = identity */
    uint32_t sparse;               /* placement sparse: no memory of its own (nvg_psparse.h), made with NVG_TEX_MEM_SPARSE */
};

struct nvg_texture {
    nvg_rid rid;                   /* hazard tracking and gpuResourceID */
    struct nvg_texture_desc desc;
    VkImage image;
    VkImageView view;              /* the whole texture as the shaders see it (the type's view) */
    VkFormat format;
    VkImageAspectFlags aspect;
    uint32_t mips, layers;         /* the hazard tracker's shape: cube faces count as layers */
    int owns_memory;               /* 0 for a texture over memory it does not own (an IOSurface, a heap, a parent) */
    struct nvg_allocation al;
    struct nvg_texture *parent;    /* a view texture: the texture whose image it shares (kept alive by it) */
    void *package;                 /* the textures package's own state */
};

/* A texture with its own memory. 0, or a VkResult (< 0), or -1 for a descriptor Metal or the device refuses (why). */
int nvg_texture_create(struct nvg_device *d, const struct nvg_texture_desc *desc, struct nvg_texture **out, char *why, size_t why_len);
int nvg_texture_is_storage(const struct nvg_texture *);   /* shaders can write it as it is */
/* A texture over memory the caller owns and keeps alive longer than the texture: an IOSurface plane imported by the
 * presentation package (VkDeviceMemory from VkImportMemoryFdInfoKHR), a heap's range. row_bytes: the linear layout's
 * row pitch, or 0 for an optimal-tiling image. */
int nvg_texture_create_on_memory(struct nvg_device *d, const struct nvg_texture_desc *desc, VkDeviceMemory memory,
                                 uint64_t offset, uint64_t row_bytes, struct nvg_texture **out, char *why, size_t why_len);
/* A view of another texture (newTextureViewWithPixelFormat:textureType:levels:slices:). */
int nvg_texture_create_view(struct nvg_device *d, struct nvg_texture *parent, uint32_t pixel_format, uint32_t type,
                            uint32_t base_mip, uint32_t mips, uint32_t base_layer, uint32_t layers, uint32_t swizzle,
                            struct nvg_texture **out, char *why, size_t why_len);
/* Released once the GPU is done with every command buffer submitted so far that may use it. */
void nvg_texture_destroy(struct nvg_device *d, struct nvg_texture *t);
/* A view of one mip level and slice range for a render attachment (the render package's use); cached on the
 * texture, destroyed with it. VK_NULL_HANDLE on failure. */
VkImageView nvg_texture_attachment_view(struct nvg_device *d, struct nvg_texture *t, uint32_t mip, uint32_t base_layer,
                                        uint32_t layers);

/* CPU access (replaceRegion / getBytes): Shared and Managed linear textures directly, the others through a copy on
 * the device's queue that completes before return. 0, or a VkResult, or -1 (why). */
int nvg_texture_replace(struct nvg_device *d, struct nvg_texture *t, uint32_t mip, uint32_t slice, const uint32_t origin[3],
                        const uint32_t size[3], const void *bytes, uint64_t bytes_per_row, uint64_t bytes_per_image,
                        char *why, size_t why_len);
int nvg_texture_read(struct nvg_device *d, struct nvg_texture *t, uint32_t mip, uint32_t slice, const uint32_t origin[3],
                     const uint32_t size[3], void *bytes, uint64_t bytes_per_row, uint64_t bytes_per_image,
                     char *why, size_t why_len);

/* Samplers (MTLSamplerDescriptor, as the frontal translates it). */
struct nvg_sampler { VkSampler sampler; uint64_t id; };
int nvg_sampler_create(struct nvg_device *d, const VkSamplerCreateInfo *ci, struct nvg_sampler **out);
void nvg_sampler_destroy(struct nvg_device *d, struct nvg_sampler *s);

/* Blits that involve textures, recorded in a command buffer (nvg_blit_* for buffers is in nvg_device.h). */
void nvg_blit_copy_texture(struct nvg_cmd *c, struct nvg_texture *src, uint32_t src_slice, uint32_t src_mip,
                           const uint32_t src_origin[3], const uint32_t size[3], struct nvg_texture *dst, uint32_t dst_slice,
                           uint32_t dst_mip, const uint32_t dst_origin[3]);
void nvg_blit_buffer_to_texture(struct nvg_cmd *c, const struct nvg_buffer *src, uint64_t offset, uint64_t bytes_per_row,
                                uint64_t bytes_per_image, const uint32_t size[3], struct nvg_texture *dst, uint32_t slice,
                                uint32_t mip, const uint32_t origin[3]);
void nvg_blit_texture_to_buffer(struct nvg_cmd *c, struct nvg_texture *src, uint32_t slice, uint32_t mip,
                                const uint32_t origin[3], const uint32_t size[3], const struct nvg_buffer *dst, uint64_t offset,
                                uint64_t bytes_per_row, uint64_t bytes_per_image);
void nvg_blit_generate_mipmaps(struct nvg_cmd *c, struct nvg_texture *t);
#endif
