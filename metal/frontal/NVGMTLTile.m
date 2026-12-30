/* SPDX-License-Identifier: GPL-3.0-only */
/* NVGMetal frontal: tile shading. Vulkan has no tile memory, so a tile function is a compute kernel over the colour
 * attachments as storage images (air2nvvm --tile), run between two segments of the render pass (nvg_render_tile_begin /
 * end). What the kernel cannot carry exactly (explicit imageblock layouts, threadgroup imageblock memory, multisampled or
 * layered passes) is refused with the reason. supportsTileShaders stays NO: only Apple GPU families have the feature.
 * What the application binds to the tile stage is in NVGMTLTileBindings.inc. */
#import "NVGMTLInternal.h"
#import "NVGMTLRender.h"
#import "NVGMTLTextures.h"
#import "NVGMTLRayTracing.h"
#import <objc/runtime.h>
#include "nvg_render.h"

enum { NVG_TILE_TEXTURE_BASE = 120 };   /* air2nvvm's kTileTextureBase */

#include "NVGMTLTileBindings.inc"

@implementation NVGMTLRenderCommandEncoder (Tile)
- (void)nvgSetTilePipeline:(NVGMTLRenderPipelineState *)p { tile_stage(self)->pipeline = p; }
- (void)nvgSetTileWidth:(NSUInteger)w height:(NSUInteger)h
{
    objc_setAssociatedObject(self, @selector(tileWidth), @(w ?: 32), OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    objc_setAssociatedObject(self, @selector(tileHeight), @(h ?: 32), OBJC_ASSOCIATION_RETAIN_NONATOMIC);
}
- (NSUInteger)tileWidth { return [objc_getAssociatedObject(self, @selector(tileWidth)) unsignedIntegerValue] ?: 32; }
- (NSUInteger)tileHeight { return [objc_getAssociatedObject(self, @selector(tileHeight)) unsignedIntegerValue] ?: 32; }
- (void)dispatchThreadsPerTile:(MTLSize)tg
{
    NVGMTLTileStage *s = tile_stage(self);
    if (!s->pipeline) { [self refuse:@"dispatchThreadsPerTile: with no tile pipeline set"]; return; }
    NSError *e = nil;
    NVGMTLComputePipelineState *kernel = [s->pipeline nvgTileKernelWidth:self.tileWidth height:self.tileHeight error:&e];
    if (!kernel) { [self refuse:[NSString stringWithFormat:@"dispatchThreadsPerTile: %@", e.localizedDescription]]; return; }
    struct nvg_cmd *c = self.core;
    uint32_t w = 0, h = 0;
    struct nvg_texture *att[8];
    char why[200];
    if (nvg_render_tile_begin(c, s->pipeline.nvgTileSamples, &w, &h, att, why, sizeof why)) { [self refuse:@(why)]; return; }
    /* the compute encoder's own setters, on the compute state nvg_render_tile_begin opened; it is not an encoder of the
     * command buffer and is never ended */
    NVGMTLComputeCommandEncoder *ce = [[NVGMTLComputeCommandEncoder alloc] initWithCommandBuffer:self.nvgCommandBuffer
                                                                                   dispatchType:MTLDispatchTypeSerial];
    [ce setComputePipelineState:kernel];
    /* the tile function's color(i) is the attachment i maps to (setColorAttachmentMap) */
    for (uint32_t i = 0; i < 8; i++) {
        const uint32_t at = [self nvgColorAt:i tile:s->pipeline];
        if (at < 8 && att[at]) nvg_compute_set_texture(c, NVG_TILE_TEXTURE_BASE + i, att[at]);
    }
    for (NSNumber *k in s->bytes) { NSData *d = s->bytes[k]; [ce setBytes:d.bytes length:d.length atIndex:k.unsignedIntegerValue]; }
    for (NSNumber *k in s->buffers) { NSArray *b = s->buffers[k]; [ce setBuffer:b[0] offset:[b[1] unsignedIntegerValue] atIndex:k.unsignedIntegerValue]; }
    for (NSNumber *k in s->textures) [ce setTexture:s->textures[k] atIndex:k.unsignedIntegerValue];
    for (NSNumber *k in s->threadgroup) [ce setThreadgroupMemoryLength:[s->threadgroup[k] unsignedIntegerValue] atIndex:k.unsignedIntegerValue];
    for (NSNumber *k in s->samplers) {
        NSArray *m = s->samplers[k];
        if (m.count == 3) [ce setSamplerState:m[0] lodMinClamp:[m[1] floatValue] lodMaxClamp:[m[2] floatValue] atIndex:k.unsignedIntegerValue];
        else [ce setSamplerState:m[0] atIndex:k.unsignedIntegerValue];
    }
    for (NSNumber *k in s->tables) [ce setVisibleFunctionTable:s->tables[k] atBufferIndex:k.unsignedIntegerValue];
    for (NSNumber *k in s->intersections) [ce setIntersectionFunctionTable:s->intersections[k] atBufferIndex:k.unsignedIntegerValue];
    for (NSNumber *k in s->structures) [ce setAccelerationStructure:s->structures[k] atBufferIndex:k.unsignedIntegerValue];
    const NSUInteger tw = self.tileWidth, th = self.tileHeight;
    [ce dispatchThreadgroups:MTLSizeMake((w + tw - 1) / tw, (h + th - 1) / th, 1) threadsPerThreadgroup:tg];
    nvg_render_tile_end(c);
}
@end
