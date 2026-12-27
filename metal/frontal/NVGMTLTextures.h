/* SPDX-License-Identifier: GPL-3.0-only */
/* NVGMetal frontal, package "texturas": the classes of textures, samplers and heaps (NVGMTLTextures.m), for the other
 * packages: presentation subclasses NVGMTLTexture for its IOSurface textures, render reads -core for attachments and
 * resolves, arguments reads -core / -gpuResourceID for argument buffers. */
#ifndef NVGMTL_TEXTURES_H
#define NVGMTL_TEXTURES_H
#import "NVGMTLInternal.h"
#include "nvg_texture_ext.h"
#include "nvg_heap.h"

/* MTLTextureDescriptor -> nvg_texture_desc. NO (with *error) for a value Metal has and NVGMetal does not map. */
BOOL NVGMTLTextureDesc(MTLTextureDescriptor *d, struct nvg_texture_desc *out, NSError **error);

@interface NVGMTLTexture : NSObject <MTLTexture>
/* takes over t (destroyed in -destroyCore when the object goes); d: the descriptor it was made from (copied) */
- (instancetype)initWithDevice:(NVGMTLDevice *)device texture:(struct nvg_texture *)t descriptor:(MTLTextureDescriptor *)d;
- (struct nvg_texture *)core;
- (NVGMTLDevice *)nvgDevice;
- (uint64_t)nvgRid;   /* the hazard tracker's id (a view's is its root's); 0 = none */
/* called by dealloc: nvg_texture_destroy(device.core, core). A subclass that owns more (an IOSurface's memory)
 * overrides it and calls super. */
- (void)destroyCore;
- (void)nvgSetOwner:(id)owner;   /* kept alive with the texture, not shown (newTextureWithBytesNoCopy) */
@end

/* MTLBuffer newTextureWithDescriptor:offset:bytesPerRow: for a buffer of this device whose nvg_buffer is core:
 * handle_types says how its memory was imported (0: the device's own memory; a no-copy buffer:
 * VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT). The texture keeps the buffer. nil with the reason logged. */
id<MTLTexture> NVGMTLTextureOnBuffer(id<MTLBuffer> buffer, struct nvg_buffer *core, MTLTextureDescriptor *d, NSUInteger offset,
                                     NSUInteger bpr, VkExternalMemoryHandleTypeFlags handle_types);

/* Private tiled-backing SPI: checked linear alias first, then an independent
 * uploaded read-only 2D texture. No writeback or Apple-specific tiling claim. */
id<MTLTexture> NVGMTLTiledBacking(id<MTLBuffer> buffer, struct nvg_buffer *core, MTLTextureDescriptor *d,
                                  NSUInteger offset, NSUInteger bpr, VkExternalMemoryHandleTypeFlags handle_types);

@interface NVGMTLSamplerState : NSObject <MTLSamplerState>
- (instancetype)initWithDevice:(NVGMTLDevice *)device sampler:(struct nvg_sampler *)s label:(NSString *)label;
- (struct nvg_sampler *)core;
@end

@interface NVGMTLHeap : NSObject <MTLHeap>
- (struct nvg_heap *)core;
- (NVGMTLDevice *)nvgDevice;
/* package "argumentos" (useHeap:): the rid of each resource made in the heap that is still alive */
- (void)nvgForEachRid:(void (^)(uint64_t rid))block;
- (uint64_t)nvgRid;   /* 0: the heap is not a tracked resource itself */
@end

/* ---- constexpr samplers ------------------------------------------------------------------------------------------
 * The samplers a function declares itself do not come through the Metal API: air2nvvm binds constexpr sampler k at
 * slot 16 + k of the stage's sampler band and lists its AIR state in the reflection. The pipeline constructors call
 * NVGMTLAttachStaticSamplers for each stage's function (NO with *error when one cannot be expressed: the pipeline is
 * refused), and setComputePipelineState / setRenderPipelineState call NVGMTLBindStaticSamplers for each stage. The
 * samplers are made once per function and live as long as it (each pipeline keeps its functions). stage: NVG_LAYOUT_*. */
BOOL NVGMTLAttachStaticSamplers(id pipeline, int stage, NVGMTLDevice *device, NVGMTLFunction *function, NSError **error);
void NVGMTLBindStaticSamplers(struct nvg_cmd *c, int stage, id pipeline);
/* a texture over a buffer by the copy route, when the alias is refused (refusal: why); nil with the reason logged
 * (NVGMTLPresent.m) */
struct nvg_texture_desc;
id<MTLTexture> NVGMTLBufferView(id<MTLBuffer> buffer, struct nvg_buffer *core, MTLTextureDescriptor *d,
                                const struct nvg_texture_desc *td, NSUInteger offset, NSUInteger bpr, const char *refusal);
#endif
