/* SPDX-License-Identifier: Apache-2.0 */
/* NVGMetal frontal, package "render": the classes other packages extend with categories in their own files.
 * Owner: the render package (NVGMTLRender.m). Textures adds NVGMTLRenderCommandEncoder (Textures) with the
 * set{Vertex,Fragment}{Texture,SamplerState} selectors; the render package defines none of those. */
#ifndef NVGMTL_RENDER_H
#define NVGMTL_RENDER_H
#import "NVGMTLInternal.h"

struct nvg_render_pipeline;

@interface NVGMTLRenderPipelineState : NSObject <MTLRenderPipelineState>
@property (nonatomic, readonly) struct nvg_render_pipeline *core;
@end

struct nvg_depth_stencil_desc;
@interface NVGMTLDepthStencilState : NSObject <MTLDepthStencilState>
- (const struct nvg_depth_stencil_desc *)desc;   /* its state (indirect commands copy it, NVGMTLIndirect.m) */
@end

@interface NVGMTLRenderCommandEncoder : NSObject <MTLRenderCommandEncoder>
- (instancetype)initWithCommandBuffer:(NVGMTLCommandBuffer *)cb;
- (struct nvg_cmd *)core;
- (NVGMTLCommandBuffer *)nvgCommandBuffer;
- (void)nvgSampleAtEnd:(MTLRenderPassDescriptor *)d;   /* counter samples of the pass, taken again after it ends */
@end
#endif
