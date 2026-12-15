/* SPDX-License-Identifier: Apache-2.0 */
/* nvg-core textures package: what it offers beyond nvg_texture.h (the integrator's shared interface). Owner: package
 * "texturas" (nvg_texture.c, nvg_texture_fmt.c, nvg_heap.c). Users: the frontal (NVGMTLTextures.m), presentation
 * (nvg_texture_create_on_memory_ex), render (nvg_texture_use, nvg_stage_set_*), the device's dispatch (through the
 * argument hook the package registers).
 *
 * Rules:
 *  - Every texture with its own image is declared to the queue's hazard tracker under its rid. A view texture
 *    (nvg_texture_create_view) shares its parent's image, so it shares its parent's rid too: a hazard use made through
 *    a view must be in the parent's mips and layers. nvg_texture_use() does that mapping; use it for every hazard use of
 *    a texture.
 *  - Every shader access to a texture (set 0 and the set 2 heap) is in VK_IMAGE_LAYOUT_GENERAL: the heap's descriptors
 *    fix one layout, and GENERAL is the only one that reads and writes. Copies use TRANSFER_SRC / TRANSFER_DST.
 *  - A 3D texture has one layer for the hazard tracker (its depth slices are not layers). */
#ifndef NVG_TEXTURE_EXT_H
#define NVG_TEXTURE_EXT_H
#include "nvg_texture.h"

/* nvg_texture_create_on_memory with the external handle types the memory was imported with (VkExternalMemoryImage-
 * CreateInfo; 0 for none). row_bytes != 0: a linear 2D image whose rows are exactly row_bytes apart. With
 * VK_EXT_image_drm_format_modifier enabled on the device the pitch is given to the driver (explicit linear modifier);
 * otherwise the driver's own linear pitch must equal row_bytes, else the call fails with the reason. The memory stays
 * the caller's: nvg_texture_destroy never frees it (owns_memory = 0); free it after with nvg_dev_defer_fn. */
int nvg_texture_create_on_memory_ex(struct nvg_device *d, const struct nvg_texture_desc *desc, VkDeviceMemory memory,
                                    uint64_t offset, uint64_t row_bytes, VkExternalMemoryHandleTypeFlags handle_types,
                                    struct nvg_texture **out, char *why, size_t why_len);
/* The CPU address of a linear texture's first texel (a Shared/Managed buffer's contents + offset, a mapped IOSurface
 * plane): replace and read then copy directly, without the GPU. NULL: through the GPU. */
void nvg_texture_set_cpu(struct nvg_texture *t, void *base);

/* One hazard use of a texture, in its own mips and slices (a view's are mapped to its parent's). layout: NVG_LAYOUT_*. */
struct nvg_hz_use nvg_texture_use(const struct nvg_texture *t, uint32_t base_mip, uint32_t mips, uint32_t base_layer,
                                  uint32_t layers, uint64_t stages, uint64_t access, uint32_t layout);
/* What the texture's views are for the shaders: the sampled view (with the swizzle) and the storage view (identity
 * swizzle; VK_NULL_HANDLE without MTLTextureUsageShaderWrite). */
VkImageView nvg_texture_sampled_view(const struct nvg_texture *t);
VkImageView nvg_texture_storage_view(const struct nvg_texture *t);
/* a texture buffer's VkBufferView (MTLTextureTypeTextureBuffer), else VK_NULL_HANDLE */
VkBufferView nvg_texture_texel_view(const struct nvg_texture *t);
/* the index of the texture (or sampler) in the set 2 heap: its gpuResourceID; 0 = none */
uint32_t nvg_texture_heap_index(const struct nvg_texture *t);
/* the parent's mip and layer where this texture's mip 0, slice 0 is (0, 0 for a texture that is not a view) */
void nvg_texture_base(const struct nvg_texture *t, uint32_t *base_mip, uint32_t *base_layer);
/* allocatedSize: the bytes of memory the image takes (its own, or its range in a heap) */
uint64_t nvg_texture_allocated_size(const struct nvg_texture *t);
/* heapTextureSizeAndAlignWithDescriptor: what an image of this descriptor takes, as the driver says. -1 (why) when the
 * descriptor is refused. */
int nvg_texture_requirements(struct nvg_device *d, const struct nvg_texture_desc *desc, uint64_t *size, uint64_t *align,
                             char *why, size_t why_len);
/* minimumLinearTextureAlignmentForPixelFormat: the alignment of a linear texture's offset and row pitch, measured on
 * the driver; 0 when the format has no linear image. */
uint64_t nvg_texture_linear_alignment(struct nvg_device *d, uint32_t pixel_format);
/* An import of external memory for a linear texture (presentation): the driver's verdict, allocation size, memory
 * types and row pitch of the exact image nvg_texture_create_on_memory_ex would make; a pitch other than row_bytes is
 * refused. 0, or -1 (why). */
int nvg_texture_import_requirements(struct nvg_device *d, const struct nvg_texture_desc *desc, uint64_t row_bytes,
                                    VkExternalMemoryHandleTypeFlags ht, uint64_t *size, uint32_t *type_bits,
                                    uint64_t *row_pitch, char *why, size_t n);
/* Whether linear images are made with VK_EXT_image_drm_format_modifier (the pitch given explicitly): 1, 0, or -1 when
 * the package has no device state. */
int nvg_texture_drm_modifier(struct nvg_device *d);
/* A linear 2D texture over a buffer's memory (MTLBuffer newTextureWithDescriptor:offset:bytesPerRow:). The buffer must
 * outlive the texture (the frontal keeps it). Shares nothing with the buffer's hazard tracking: Metal leaves the
 * order between the two views of the memory to the app. */
int nvg_texture_create_on_buffer(struct nvg_device *d, const struct nvg_texture_desc *desc, const struct nvg_buffer *b,
                                 uint64_t offset, uint64_t bytes_per_row, struct nvg_texture **out, char *why, size_t why_len);
/* The same over a buffer whose memory was imported (handle_types: how, e.g. VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_
 * ALLOCATION_BIT_EXT for a no-copy buffer): Vulkan binds an image to imported memory only when the image was made for
 * that handle type; the driver's refusal comes back with its reason. */
int nvg_texture_create_on_buffer_ex(struct nvg_device *d, const struct nvg_texture_desc *desc, const struct nvg_buffer *b,
                                    uint64_t offset, uint64_t bytes_per_row, VkExternalMemoryHandleTypeFlags handle_types,
                                    struct nvg_texture **out, char *why, size_t why_len);

/* Blit options (MTLBlitOption) for the buffer <-> texture copies of a depth-stencil format. */
enum { NVG_BLIT_DEPTH_FROM_DEPTH_STENCIL = 1, NVG_BLIT_STENCIL_FROM_DEPTH_STENCIL = 2 };
void nvg_blit_buffer_to_texture_opt(struct nvg_cmd *c, const struct nvg_buffer *src, uint64_t offset, uint64_t bytes_per_row,
                                    uint64_t bytes_per_image, const uint32_t size[3], struct nvg_texture *dst, uint32_t slice,
                                    uint32_t mip, const uint32_t origin[3], uint32_t options);
void nvg_blit_texture_to_buffer_opt(struct nvg_cmd *c, struct nvg_texture *src, uint32_t slice, uint32_t mip,
                                    const uint32_t origin[3], const uint32_t size[3], const struct nvg_buffer *dst,
                                    uint64_t offset, uint64_t bytes_per_row, uint64_t bytes_per_image, uint32_t options);
/* copyFromTexture:toTexture: (every slice and level both have) */
void nvg_blit_copy_texture_all(struct nvg_cmd *c, struct nvg_texture *src, struct nvg_texture *dst);
/* The levels table of a stage (nvg_texture_blit.c): its generation (0: no storage texture with levels bound) and its
 * upload, whose GPU address the address table's entry 31 carries. */
uint32_t nvg_texture_levels_gen(struct nvg_cmd *c, int stage);
int nvg_texture_levels_table(struct nvg_cmd *c, int stage, uint64_t *addr);
/* One aspect (stencil 1: stencil, 0: depth) of a level and slice, between a texture with only that aspect and a combined one. */
void nvg_blit_copy_aspect(struct nvg_cmd *c, struct nvg_texture *src, uint32_t src_slice, uint32_t src_mip, struct nvg_texture *dst,
                          uint32_t dst_slice, uint32_t dst_mip, int stencil, uint32_t width, uint32_t height,
                          const struct nvg_buffer *via);

/* ---- samplers (MTLSamplerDescriptor) ------------------------------------------------------------------------------ */
struct nvg_sampler_desc {
    uint32_t min_filter, mag_filter;            /* MTLSamplerMinMagFilter: 0 nearest, 1 linear */
    uint32_t mip_filter;                        /* MTLSamplerMipFilter: 0 not mipmapped, 1 nearest, 2 linear */
    uint32_t max_anisotropy;                    /* 1..16 */
    uint32_t s, t, r;                           /* MTLSamplerAddressMode */
    uint32_t border;                            /* MTLSamplerBorderColor: 0 transparent black, 1 opaque black, 2 opaque white */
    uint32_t normalized;                        /* normalizedCoordinates */
    float lod_min, lod_max, lod_bias;
    uint32_t compare;                           /* MTLCompareFunction (0 Never = no comparison) */
    uint32_t reduction;                         /* MTLSamplerReductionMode: 0 weighted average, 1 minimum, 2 maximum */
    uint32_t argument_buffers;                  /* supportArgumentBuffers: an index in the set 2 heap */
};
/* 0, or a VkResult, or -1 with the reason (a mode the device does not have, a combination Metal refuses). Equal
 * descriptors share one VkSampler. */
int nvg_sampler_from_metal(struct nvg_device *d, const struct nvg_sampler_desc *desc, struct nvg_sampler **out, char *why,
                           size_t why_len);

/* ---- argument tables: setTexture / setSamplerState per stage (bands 32+n, 480+n, 160+n of nvg_binding_abi.h) -------
 * The package keeps what each stage (NVG_LAYOUT_COMPUTE / VERTEX / FRAGMENT) has bound in the command buffer and gives
 * it to the device through its argument hook (nvg_args_hook, slot NVG_EXT_TEXTURE), registered when the device's
 * texture state is made: every dispatch (and every draw of the render package) then gets the hazard uses (GENERAL, the
 * stage's shader stage, written when the texture can be written) and the descriptor writes (sampled at 32+n for every
 * texture that can be sampled, storage at 480+n for every texture that can be written, samplers at 160+n). Bindings
 * last until the encoder ends (nvg_compute_end, nvg_cmd_args_encoder_end), as in Metal. NULL unbinds. */
void nvg_stage_set_texture(struct nvg_cmd *c, int stage, uint32_t index, struct nvg_texture *t);
void nvg_stage_set_sampler(struct nvg_cmd *c, int stage, uint32_t index, const struct nvg_sampler *s);
void nvg_compute_set_texture(struct nvg_cmd *c, uint32_t index, struct nvg_texture *t);
void nvg_compute_set_sampler(struct nvg_cmd *c, uint32_t index, const struct nvg_sampler *s);
/* setSamplerState:lodMinClamp:lodMaxClamp:: the sampler of desc with these clamps (shared like any other); 0, or -1
 * with the reason. The caller releases it with nvg_sampler_destroy once the command buffer no longer needs it (the
 * frontal keeps it in the command buffer's retained objects). */
int nvg_sampler_with_lod_clamp(struct nvg_device *d, const struct nvg_sampler *s, float lod_min, float lod_max,
                               struct nvg_sampler **out, char *why, size_t why_len);
/* the command buffer takes over one reference of s and gives it back (nvg_sampler_destroy) once the GPU is done with
 * it, or when it is freed without having been committed (setSamplerState:lodMinClamp:lodMaxClamp:'s samplers) */
void nvg_cmd_keep_sampler(struct nvg_cmd *c, struct nvg_sampler *s);
/* ---- constexpr samplers (samplers a shader declares; they do not come through the Metal API) ----------------------
 * air2nvvm puts constexpr sampler k of a function at slot 16 + k of its stage's sampler band (binding 160 + 16 + k) and
 * lists it in the reflection's "resources" (kind "sampler", "words": AIR's __air_sampler_state). Slots 0-15 are the
 * app's [[sampler(n)]] (Metal allows 16), so the two never meet. */
#define NVG_STATIC_SAMPLER_FIRST 16u
/* AIR's packed sampler state as a MTLSamplerDescriptor; -1 with the reason for anything not measured (nvg_sampler.c) */
int nvg_sampler_desc_from_air(uint64_t word0, uint64_t word1, struct nvg_sampler_desc *out, char *why, size_t why_len);
struct nvg_static_samplers {
    uint32_t n;
    struct { uint32_t slot; struct nvg_sampler *s; uint64_t air; } e[32 - NVG_STATIC_SAMPLER_FIRST];
};
/* the constexpr samplers of one function from its reflection JSON (air2nvvm_out.reflect), made now: n 0 when it has
 * none; -1 with the reason when one cannot be expressed (nothing is kept then). Release with nvg_static_samplers_release
 * once no command buffer uses them (the frontal keeps them with the pipeline state). */
int nvg_static_samplers_from_reflection(struct nvg_device *d, const char *json, struct nvg_static_samplers *out, char *why,
                                        size_t why_len);
void nvg_static_samplers_release(struct nvg_device *d, struct nvg_static_samplers *ss);
/* setComputePipelineState / setRenderPipelineState: a stage's slots 16-31 become the pipeline's constexpr samplers
 * (NULL or none: cleared), until the next pipeline or the end of the encoder */
void nvg_stage_set_static_samplers(struct nvg_cmd *c, int stage, const struct nvg_static_samplers *ss);
/* The command buffer of c keeps this texture (or the texture with this resource id) where it is until it completes: the
 * encoders call it before reading a handle of it. No-ops unless the pager is on and the texture can move. */
void nvg_texture_pin(struct nvg_cmd *c, struct nvg_texture *t);
void nvg_texture_pin_rid(struct nvg_cmd *c, nvg_rid rid);
/* ---- the VRAM pager (NVG_PAGER=1; nvg_pager.h) -------------------------------------------------------------------
 * Moves cold images from VRAM to system memory when the card is short. Asks no waiting of the caller: the copy runs on
 * the device's queue and the images are swapped when it completes. nvg_texture_pager_evict returns the bytes whose move
 * it began (their VRAM is free once the copy completed and the commits made by then retired). */
uint64_t nvg_texture_pager_evict(struct nvg_device *d, uint64_t want);
int nvg_texture_pager_enabled(struct nvg_device *d);
void nvg_texture_pager_stats(struct nvg_device *d, uint64_t *moves, uint64_t *bytes, uint64_t *refused, uint64_t *failed);
/* 1 when the texture's memory is device-local (the root's, for a view) */
int nvg_texture_in_vram(const struct nvg_texture *t);

/* make the device's texture state now (and so register the argument hook): the frontal calls it when the device opens */
int nvg_texture_package_init(struct nvg_device *d);
#endif
