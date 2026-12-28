/* SPDX-License-Identifier: GPL-3.0-only */
/* NVGMetal frontal, package "render": the classes other packages extend with categories in their own files.
 * Owner: the render package (NVGMTLRender.m). Textures adds NVGMTLRenderCommandEncoder (Textures) with the
 * set{Vertex,Fragment}{Texture,SamplerState} selectors; the render package defines none of those. */
#ifndef NVGMTL_RENDER_H
#define NVGMTL_RENDER_H
#import "NVGMTLInternal.h"

struct nvg_render_pipeline;

@interface NVGMTLRenderPipelineState : NSObject <MTLRenderPipelineState>
@property (nonatomic, readonly) struct nvg_render_pipeline *core;
/* a tile pipeline's kernel for the pass's tile size, built once per size */
@property (nonatomic) BOOL nvgIdentityColorMap;   /* a Metal 4 pipeline that ignores setColorAttachmentMap */
- (uint32_t)nvgTileSamples;   /* the descriptor's rasterSampleCount */
- (NVGMTLComputePipelineState *)nvgTileKernelWidth:(NSUInteger)w height:(NSUInteger)h error:(NSError **)error;
@end

struct nvg_depth_stencil_desc;
@interface NVGMTLDepthStencilState : NSObject <MTLDepthStencilState>
- (const struct nvg_depth_stencil_desc *)desc;   /* its state (indirect commands copy it, NVGMTLIndirect.m) */
@end

@interface NVGMTLRenderCommandEncoder : NSObject <MTLRenderCommandEncoder>
- (instancetype)initWithCommandBuffer:(NVGMTLCommandBuffer *)cb;
- (struct nvg_cmd *)core;
- (NVGMTLCommandBuffer *)nvgCommandBuffer;
- (void)refuse:(NSString *)what;   /* the command buffer fails with the reason */
- (void)nvgSampleAtEnd:(MTLRenderPassDescriptor *)d;   /* counter samples of the pass, taken again after it ends */
- (void)nvgResetState;   /* a parallel encoder's next sub-encoder: Metal's defaults, in the core and here */
@end
@interface NVGMTLRenderCommandEncoder (ColorMap)
- (uint32_t)nvgColorAt:(uint32_t)logical tile:(id)pipeline;   /* the attachment a tile pipeline's color(logical) is */
@end
@interface NVGMTLRenderCommandEncoder (Tile)   /* NVGMTLTile.m */
- (void)nvgSetTilePipeline:(NVGMTLRenderPipelineState *)p;
- (void)nvgSetTileWidth:(NSUInteger)w height:(NSUInteger)h;   /* the pass descriptor's; 0: 32 */
@end
#endif
