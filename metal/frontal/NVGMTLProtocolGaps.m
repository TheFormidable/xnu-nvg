/* SPDX-License-Identifier: GPL-3.0-only */
/* NVGMetal frontal: the selectors of the macOS 15 SDK's Metal protocols that no NVGMetal class answered (audit 17-dic,
 * cause 1). Each one came back zero or nil through the forwarding net (SPI-STUB, NVGMTLDevice.m), and an app that does
 * not check crashed or drew black. The list is the SDK's own protocol declarations against these classes
 * (metal/tools/selectores/cruce_sdk.py), not another plugin's.
 *
 * Each selector does what Metal asks where this GPU can; where it cannot, it takes the call and degrades with the reason
 * in the log, never pretending a feature: tile shading is in NVGMTLTile.m; intersection function tables are made, and bind as their buffer,
 * but a kernel that calls intersect() with one is still refused by the translator until it is measured. */
#import "NVGMTLInternal.h"
#import "NVGMTLRender.h"
#import "NVGMTLTextures.h"
#import "NVGMTLRayTracing.h"
#import <objc/runtime.h>

/* ==== intersection function tables ================================================================================== */
/* The layout air2nvvm's intersectTable() reads: 31 buffer addresses ([[buffer(n)]] of an intersection function,
 * setBuffer:offset:atIndex:) padded to 32 slots, then one 64-bit function id per entry (the visible function table's ids,
 * NVGMTLFunctionTables.m). An entry with no function, an opaque-triangle or opaque-curve signature included, is 0: the
 * built-in test that accepts a triangle hit, which is what Metal does for those signatures. */
enum { NVG_IFT_BUFFERS = 31, NVG_IFT_FIRST = 32 };
@interface NVGMTLIntersectionFunctionTable : NVGMTLVisibleFunctionTable <MTLIntersectionFunctionTable>
- (instancetype)initWithDevice:(id<MTLDevice>)device functionCount:(NSUInteger)count;
@end
@implementation NVGMTLIntersectionFunctionTable {
    NSUInteger _n;
    id _kept[NVG_IFT_BUFFERS];   /* the buffers and tables named in it stay alive with it */
}
- (instancetype)initWithDevice:(id<MTLDevice>)device functionCount:(NSUInteger)count
{
    if (!(self = [super initWithDevice:device count:count + NVG_IFT_FIRST])) return nil;
    _n = count;
    return self;
}
- (void)setFunction:(id<MTLFunctionHandle>)h atIndex:(NSUInteger)i
{
    if (i >= _n) { NVGMTLLog("intersection function table: index %lu past its %lu functions", (unsigned long)i, (unsigned long)_n); return; }
    [super setFunction:h atIndex:NVG_IFT_FIRST + i];
}
- (void)setOpaqueTriangleIntersectionFunctionWithSignature:(MTLIntersectionFunctionSignature)s atIndex:(NSUInteger)i
{
    (void)s;
    if (i >= _n) { NVGMTLLog("intersection function table: index %lu past its %lu functions", (unsigned long)i, (unsigned long)_n); return; }
    [super setFunction:nil atIndex:NVG_IFT_FIRST + i];
}
- (void)setOpaqueTriangleIntersectionFunctionWithSignature:(MTLIntersectionFunctionSignature)s withRange:(NSRange)r
{
    for (NSUInteger k = 0; k < r.length; k++) [self setOpaqueTriangleIntersectionFunctionWithSignature:s atIndex:r.location + k];
}
- (void)setOpaqueCurveIntersectionFunctionWithSignature:(MTLIntersectionFunctionSignature)s atIndex:(NSUInteger)i
{
    [self setOpaqueTriangleIntersectionFunctionWithSignature:s atIndex:i];
}
- (void)setOpaqueCurveIntersectionFunctionWithSignature:(MTLIntersectionFunctionSignature)s withRange:(NSRange)r
{
    [self setOpaqueTriangleIntersectionFunctionWithSignature:s withRange:r];
}
- (void)nvgPutAddress:(uint64_t)a of:(id)o atIndex:(NSUInteger)i
{
    if (i >= NVG_IFT_BUFFERS) { NVGMTLLog("intersection function table: buffer index %lu past %d", (unsigned long)i, NVG_IFT_BUFFERS); return; }
    ((uint64_t *)self.buffer.contents)[i] = a;
    _kept[i] = o;
}
- (void)setBuffer:(id<MTLBuffer>)b offset:(NSUInteger)o atIndex:(NSUInteger)i { [self nvgPutAddress:b ? b.gpuAddress + o : 0 of:b atIndex:i]; }
- (void)setBuffers:(const id<MTLBuffer> __unsafe_unretained *)b offsets:(const NSUInteger *)o withRange:(NSRange)r
{
    for (NSUInteger k = 0; k < r.length; k++) [self setBuffer:b ? b[k] : nil offset:o ? o[k] : 0 atIndex:r.location + k];
}
- (void)setVisibleFunctionTable:(id<MTLVisibleFunctionTable>)t atBufferIndex:(NSUInteger)i
{
    id<MTLBuffer> b = [(id)t isKindOfClass:[NVGMTLVisibleFunctionTable class]] ? ((NVGMTLVisibleFunctionTable *)t).buffer : nil;
    [self nvgPutAddress:b ? b.gpuAddress : 0 of:t atIndex:i];
}
- (void)setVisibleFunctionTables:(const id<MTLVisibleFunctionTable> __unsafe_unretained *)t withBufferRange:(NSRange)r
{
    for (NSUInteger k = 0; k < r.length; k++) [self setVisibleFunctionTable:t ? t[k] : nil atBufferIndex:r.location + k];
}
@end

static id<MTLIntersectionFunctionTable> new_ift(id<MTLDevice> device, MTLIntersectionFunctionTableDescriptor *d)
{
    return [[NVGMTLIntersectionFunctionTable alloc] initWithDevice:device functionCount:d.functionCount];
}
static id<MTLBuffer> ift_buffer(id<MTLIntersectionFunctionTable> t)
{
    return [(id)t isKindOfClass:[NVGMTLIntersectionFunctionTable class]] ? ((NVGMTLIntersectionFunctionTable *)t).buffer : nil;
}

/* ==== device ======================================================================================================== */
@implementation NVGMTLDevice (ProtocolGaps)
/* macOS 15: a queue with a log state. Shader logs (os_log from a shader) are not collected: the queue is made without it */
- (id<MTLCommandQueue>)newCommandQueueWithDescriptor:(MTLCommandQueueDescriptor *)d
{
    if (d && [d respondsToSelector:@selector(logState)] && [(id)d valueForKey:@"logState"])
        NVGMTLLogOnce("newCommandQueueWithDescriptor: the descriptor's MTLLogState is not collected (shader logging); the queue is made without it", nil);
    return [self newCommandQueueWithMaxCommandBufferCount:d ? d.maxCommandBufferCount : 0];
}
/* an acceleration structure placed in a heap: the structure's size, aligned to Vulkan's 256 bytes */
- (MTLSizeAndAlign)heapAccelerationStructureSizeAndAlignWithSize:(NSUInteger)size
{
    MTLSizeAndAlign r = { (size + 255) & ~(NSUInteger)255, 256 };
    return r;
}
- (MTLSizeAndAlign)heapAccelerationStructureSizeAndAlignWithDescriptor:(MTLAccelerationStructureDescriptor *)d
{
    return [self heapAccelerationStructureSizeAndAlignWithSize:[self accelerationStructureSizesWithDescriptor:d].accelerationStructureSize];
}
@end

/* ==== heap ========================================================================================================== */
@implementation NVGMTLHeap (ProtocolGaps)
- (NSUInteger)allocatedSize { return self.currentAllocatedSize; }   /* MTLAllocation (macOS 15) */
/* The driver keeps a structure in its own allocation. The heap is charged for it with a buffer of the same size that lives
 * as long as the structure (usedSize, maxAvailableSize and a full heap behave as Metal's), as the reference accounts it;
 * only aliasing with the heap's other resources is lost. */
- (id<MTLAccelerationStructure>)newAccelerationStructureWithSize:(NSUInteger)size offset:(NSUInteger)offset
{
    NSUInteger charge = [self.nvgDevice heapAccelerationStructureSizeAndAlignWithSize:size].size;
    id<MTLBuffer> place = self.type == MTLHeapTypePlacement
        ? [self newBufferWithLength:charge options:self.resourceOptions offset:offset]
        : [self newBufferWithLength:charge options:self.resourceOptions];
    if (!place) return nil;
    id<MTLAccelerationStructure> a = [self.nvgDevice newAccelerationStructureWithSize:size];
    if (a) [(NVGMTLAccelerationStructure *)a setNvgPlace:place];
    return a;
}
- (id<MTLAccelerationStructure>)newAccelerationStructureWithDescriptor:(MTLAccelerationStructureDescriptor *)d offset:(NSUInteger)offset
{
    return [self newAccelerationStructureWithSize:[self.nvgDevice accelerationStructureSizesWithDescriptor:d].accelerationStructureSize offset:offset];
}
@end

/* ==== compute ======================================================================================================= */
@implementation NVGMTLComputePipelineState (ProtocolGaps)
- (id<MTLIntersectionFunctionTable>)newIntersectionFunctionTableWithDescriptor:(MTLIntersectionFunctionTableDescriptor *)d
{
    return new_ift(self.device, d);
}
@end

@implementation NVGMTLComputeCommandEncoder (ProtocolGaps)
/* attributeStride: NVGMTLCommands.m (stage-in variants) */
- (void)useHeaps:(const id<MTLHeap> __unsafe_unretained *)heaps count:(NSUInteger)n
{
    for (NSUInteger k = 0; k < n; k++) if (heaps[k]) [self useHeap:heaps[k]];
}
/* a kernel's explicit imageblock is threadgroup memory sized at translation (air2nvvm imageblock.cpp: the threadgroup's
 * width and height times the cell scale), as the driver of reference does; the size set here is not used */
- (void)setImageblockWidth:(NSUInteger)w height:(NSUInteger)h
{
    (void)w; (void)h;
    NVGMTLLogOnce("compute encoder: setImageblockWidth:height: taken; the imageblock follows the threadgroup size", nil);
}
- (void)setIntersectionFunctionTable:(id<MTLIntersectionFunctionTable>)t atBufferIndex:(NSUInteger)i
{
    [self setBuffer:ift_buffer(t) offset:0 atIndex:i];
}
- (void)setIntersectionFunctionTables:(const id<MTLIntersectionFunctionTable> __unsafe_unretained *)t withBufferRange:(NSRange)r
{
    for (NSUInteger k = 0; k < r.length; k++) [self setIntersectionFunctionTable:t ? t[k] : nil atBufferIndex:r.location + k];
}
@end

/* ==== render pipeline =============================================================================================== */
@implementation NVGMTLRenderPipelineState (ProtocolGaps)
static MTLMeshRenderPipelineDescriptor *mesh_desc(id p)
{
    id d = NVGMTLPipelineDescriptor(p);
    return [d isKindOfClass:[MTLMeshRenderPipelineDescriptor class]] ? d : nil;
}
static const struct nvg_device_caps *caps_of(id p)
{
    id dev = [(id<MTLRenderPipelineState>)p device];
    return [dev isKindOfClass:[NVGMTLDevice class]] ? ((NVGMTLDevice *)dev).nvgCaps : NULL;
}
static NSUInteger cap_min(NSUInteger asked, NSUInteger limit) { return asked && asked < limit ? asked : limit; }
/* a warp runs every stage */
- (NSUInteger)meshThreadExecutionWidth { return mesh_desc(self) ? 32 : 0; }
- (NSUInteger)objectThreadExecutionWidth { return mesh_desc(self).objectFunction ? 32 : 0; }
/* the descriptor's limit, within the device's (VK_EXT_mesh_shader maxMesh/TaskWorkGroupInvocations, maxMeshWorkGroupCount) */
- (NSUInteger)maxTotalThreadsPerMeshThreadgroup
{
    MTLMeshRenderPipelineDescriptor *d = mesh_desc(self);
    const struct nvg_device_caps *c = caps_of(self);
    return d && c ? cap_min(d.maxTotalThreadsPerMeshThreadgroup, c->max_mesh_invocations) : 0;
}
- (NSUInteger)maxTotalThreadsPerObjectThreadgroup
{
    MTLMeshRenderPipelineDescriptor *d = mesh_desc(self);
    const struct nvg_device_caps *c = caps_of(self);
    return d.objectFunction && c ? cap_min(d.maxTotalThreadsPerObjectThreadgroup, c->max_task_invocations) : 0;
}
- (NSUInteger)maxTotalThreadgroupsPerMeshGrid
{
    MTLMeshRenderPipelineDescriptor *d = mesh_desc(self);
    const struct nvg_device_caps *c = caps_of(self);
    return d.objectFunction && c ? cap_min(d.maxTotalThreadgroupsPerMeshGrid, c->max_mesh_groups[0]) : 0;
}
/* encoding indirect command buffers from the GPU is refused (NVGMTLIndirect.m): the id names the pipeline, nothing reads it */
- (MTLResourceID)gpuResourceID { MTLResourceID r; r._impl = (uint64_t)(uintptr_t)self.core; return r; }
- (MTLShaderValidation)shaderValidation { return MTLShaderValidationDefault; }
- (NSUInteger)imageblockMemoryLengthForDimensions:(MTLSize)d { (void)d; return 0; }   /* no imageblocks */
- (id<MTLIntersectionFunctionTable>)newIntersectionFunctionTableWithDescriptor:(MTLIntersectionFunctionTableDescriptor *)d
                                                                         stage:(MTLRenderStages)s
{
    (void)s; return new_ift(self.device, d);
}
@end

/* ==== render encoder ================================================================================================ */
@implementation NVGMTLRenderCommandEncoder (ProtocolGaps)
- (void)setVertexIntersectionFunctionTable:(id<MTLIntersectionFunctionTable>)t atBufferIndex:(NSUInteger)i
{
    [self setVertexBuffer:ift_buffer(t) offset:0 atIndex:i];
}
- (void)setFragmentIntersectionFunctionTable:(id<MTLIntersectionFunctionTable>)t atBufferIndex:(NSUInteger)i
{
    [self setFragmentBuffer:ift_buffer(t) offset:0 atIndex:i];
}
- (void)setVertexIntersectionFunctionTables:(const id<MTLIntersectionFunctionTable> __unsafe_unretained *)t withBufferRange:(NSRange)r
{
    for (NSUInteger k = 0; k < r.length; k++) [self setVertexIntersectionFunctionTable:t ? t[k] : nil atBufferIndex:r.location + k];
}
- (void)setFragmentIntersectionFunctionTables:(const id<MTLIntersectionFunctionTable> __unsafe_unretained *)t withBufferRange:(NSRange)r
{
    for (NSUInteger k = 0; k < r.length; k++) [self setFragmentIntersectionFunctionTable:t ? t[k] : nil atBufferIndex:r.location + k];
}
@end

/* ==== resource state encoder ======================================================================================== */
/* No sparse heap or texture can be made (sparseTileSizeInBytes 0, no family with them claimed), so a mapping call names a
 * texture that has no mapping to change: taken and logged once. Before 17-dic the encoder was nil and the whole command
 * buffer failed. Fences and signposts go through a blit encoder, which orders them as any other encoder's. */
@interface NVGMTLResourceStateCommandEncoder : NSObject <MTLResourceStateCommandEncoder>
- (instancetype)initWithBlit:(id<MTLBlitCommandEncoder>)blit;
@end
@implementation NVGMTLResourceStateCommandEncoder {
    id<MTLBlitCommandEncoder> _blit;
}
- (instancetype)initWithBlit:(id<MTLBlitCommandEncoder>)blit
{
    if (!(self = [super init])) return nil;
    _blit = blit;
    return self;
}
- (id<MTLDevice>)device { return _blit.device; }
- (id<MTLCommandBuffer>)commandBuffer { return [(id)_blit commandBuffer]; }   /* C-120 */
- (NSString *)label { return _blit.label; }
- (void)setLabel:(NSString *)l { _blit.label = l; }
- (void)endEncoding { [_blit endEncoding]; }
- (void)insertDebugSignpost:(NSString *)s { [_blit insertDebugSignpost:s]; }
- (void)pushDebugGroup:(NSString *)s { [_blit pushDebugGroup:s]; }
- (void)popDebugGroup { [_blit popDebugGroup]; }
- (void)updateFence:(id<MTLFence>)f { [_blit updateFence:f]; }
- (void)waitForFence:(id<MTLFence>)f { [_blit waitForFence:f]; }
static void no_sparse(const char *sel)
{
    char m[192];
    snprintf(m, sizeof m, "resource state encoder: %s taken, no sparse texture exists to map", sel);
    NVGMTLLogOnce(m, nil);
}
- (void)updateTextureMappings:(id<MTLTexture>)t mode:(const MTLSparseTextureMappingMode)mode regions:(const MTLRegion *)r
                    mipLevels:(const NSUInteger *)l slices:(const NSUInteger *)s numRegions:(NSUInteger)n
{
    (void)t; (void)mode; (void)r; (void)l; (void)s; (void)n; no_sparse("updateTextureMappings:mode:regions:mipLevels:slices:numRegions:");
}
- (void)updateTextureMapping:(id<MTLTexture>)t mode:(const MTLSparseTextureMappingMode)mode region:(const MTLRegion)r
                    mipLevel:(const NSUInteger)l slice:(const NSUInteger)s
{
    (void)t; (void)mode; (void)r; (void)l; (void)s; no_sparse("updateTextureMapping:mode:region:mipLevel:slice:");
}
- (void)updateTextureMapping:(id<MTLTexture>)t mode:(const MTLSparseTextureMappingMode)mode indirectBuffer:(id<MTLBuffer>)b
        indirectBufferOffset:(NSUInteger)o
{
    (void)t; (void)mode; (void)b; (void)o; no_sparse("updateTextureMapping:mode:indirectBuffer:indirectBufferOffset:");
}
- (void)moveTextureMappingsFromTexture:(id<MTLTexture>)src sourceSlice:(NSUInteger)ss sourceLevel:(NSUInteger)sl
                         sourceOrigin:(MTLOrigin)so sourceSize:(MTLSize)sz toTexture:(id<MTLTexture>)dst
                     destinationSlice:(NSUInteger)ds destinationLevel:(NSUInteger)dl destinationOrigin:(MTLOrigin)dorg
{
    (void)src; (void)ss; (void)sl; (void)so; (void)sz; (void)dst; (void)ds; (void)dl; (void)dorg;
    no_sparse("moveTextureMappingsFromTexture:...");
}
@end

id<MTLResourceStateCommandEncoder> NVGMTLNewResourceStateEncoder(NVGMTLCommandBuffer *cb)
{
    id<MTLBlitCommandEncoder> blit = [cb blitCommandEncoder];
    return blit ? [[NVGMTLResourceStateCommandEncoder alloc] initWithBlit:blit] : nil;
}
