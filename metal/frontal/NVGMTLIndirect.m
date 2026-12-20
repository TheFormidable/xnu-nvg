/* SPDX-License-Identifier: Apache-2.0 */
/* NVGMetal frontal, indirect command buffers (package "argumentos", nvg_icb.h, README-icb.md):
 *   MTLIndirectCommandBuffer, MTLIndirectRenderCommand, MTLIndirectComputeCommand (encoded by the CPU),
 *   -[MTLDevice newIndirectCommandBufferWithDescriptor:maxCommandCount:options:],
 *   executeCommandsInBuffer:withRange: in the render and compute encoders,
 *   the blit encoder's resetCommandsInBuffer, copyIndirectCommandBuffer and optimizeIndirectCommandBuffer.
 * Kernels encode an ICB through its gpuResourceID or an argument buffer (M12 phase 2, nvg_icb_gpu.h; render ICBs run,
 * compute ones are refused for now). Refused with the reason, never pretended: ranges the GPU reads
 * (executeCommandsInBuffer:indirectBuffer:indirectBufferOffset:), patches, mesh draws, raster state set by a command,
 * attribute strides, stage-in regions and imageblocks. A refused setting marks its command: executing it fails the
 * command buffer with that reason (Metal's validation would stop there too). */
#import "NVGMTLInternal.h"
#import "NVGMTLRender.h"
#include "nvg_icb.h"
#include <stdatomic.h>

static void log_once(const char *what)
{
    static NSMutableSet<NSString *> *seen;
    static dispatch_once_t once;
    dispatch_once(&once, ^{ seen = [NSMutableSet set]; });
    NSString *k = @(what);
    BOOL first;
    @synchronized (seen) { first = ![seen containsObject:k]; if (first) [seen addObject:k]; }
    if (first) NVGMTLLog("%s", what);
}

static struct nvg_buffer *buffer_core(id<MTLBuffer> b)
{
    if (!b) return NULL;
    return [(id)b respondsToSelector:@selector(core)] ? [(NVGMTLBuffer *)b core] : NULL;
}

/* ==== the indirect command buffer ================================================================================== */
/* objects a command holds (retained here, kept by every command buffer that executes it): slot 0 its pipeline, 1 its
 * index buffer, then its buffers (vertex/kernel, then fragment, then object) */
enum { SLOT_PIPELINE = 0, SLOT_INDEX = 1, SLOT_BUFFERS = 2 };

@interface NVGMTLIndirectCommandBuffer : NSObject <MTLIndirectCommandBuffer>
- (instancetype)initWithDevice:(NVGMTLDevice *)device icb:(struct nvg_icb *)icb options:(MTLResourceOptions)options;
- (struct nvg_icb *)core;
- (uint64_t)nvgGPUAddress;
- (void)hold:(id)object slot:(NSUInteger)slot command:(NSUInteger)i;
- (void)refuse:(NSString *)why command:(NSUInteger)i;
- (void)clearCommand:(NSUInteger)i;
/* nil, or the reason a command of the range cannot run */
- (NSString *)refusalInRange:(NSRange)r;
- (void)keepRange:(NSRange)r in:(NVGMTLCommandBuffer *)cb;
- (void)copyObjectsFrom:(NVGMTLIndirectCommandBuffer *)src range:(NSRange)r to:(NSUInteger)dst;
@end

@interface NVGMTLIndirectRenderCommand : NSObject <MTLIndirectRenderCommand>
- (instancetype)initWithICB:(NVGMTLIndirectCommandBuffer *)icb index:(NSUInteger)i;
@end
@interface NVGMTLIndirectComputeCommand : NSObject <MTLIndirectComputeCommand>
- (instancetype)initWithICB:(NVGMTLIndirectCommandBuffer *)icb index:(NSUInteger)i;
@end

@implementation NVGMTLIndirectCommandBuffer {
    NVGMTLDevice *_device;
    struct nvg_icb *_icb;
    MTLResourceOptions _options;
    NSString *_label;
    NSUInteger _per;                 /* object slots per command */
    __strong id *_objs;              /* count x _per */
    __strong NSString **_why;        /* count: the refusal of each command, or nil */
}
@synthesize label = _label;
- (instancetype)initWithDevice:(NVGMTLDevice *)device icb:(struct nvg_icb *)icb options:(MTLResourceOptions)options
{
    if (!(self = [super init])) { nvg_icb_destroy(icb); return nil; }
    _device = device; _icb = icb; _options = options;
    _per = SLOT_BUFFERS + icb->nbind[0] + icb->nbind[1] + icb->nbind[2];
    _objs = (__strong id *)calloc((size_t)icb->desc.count * _per, sizeof(id));
    _why = (__strong NSString **)calloc(icb->desc.count, sizeof(id));
    if (!_objs || !_why) {
        free(_objs); free(_why); _objs = NULL; _why = NULL;
        nvg_icb_destroy(icb); _icb = NULL;
        return nil;
    }
    return self;
}
- (void)dealloc
{
    if (_objs) for (size_t k = 0; k < (size_t)_icb->desc.count * _per; k++) _objs[k] = nil;
    if (_why) for (uint32_t k = 0; k < _icb->desc.count; k++) _why[k] = nil;
    free(_objs); free(_why);
    nvg_icb_destroy(_icb);   /* every command buffer that executed it kept it: nothing in flight reads it */
}
- (struct nvg_icb *)core { return _icb; }
- (void)hold:(id)object slot:(NSUInteger)slot command:(NSUInteger)i { _objs[i * _per + slot] = object; }
- (void)refuse:(NSString *)why command:(NSUInteger)i
{
    NVGMTLLog("indirect command %lu: %s", (unsigned long)i, why.UTF8String);
    if (i < _icb->desc.count) @synchronized (self) { if (!_why[i]) _why[i] = why; }
}
- (void)clearCommand:(NSUInteger)i
{
    for (NSUInteger s = 0; s < _per; s++) _objs[i * _per + s] = nil;
    @synchronized (self) { _why[i] = nil; }
}
- (NSString *)refusalInRange:(NSRange)r
{
    @synchronized (self) {
        for (NSUInteger i = r.location; i < NSMaxRange(r) && i < _icb->desc.count; i++)
            if (_why[i]) return [NSString stringWithFormat:@"indirect command %lu: %@", (unsigned long)i, _why[i]];
    }
    return nil;
}
- (void)keepRange:(NSRange)r in:(NVGMTLCommandBuffer *)cb
{
    [cb keep:self];
    for (NSUInteger i = r.location; i < NSMaxRange(r) && i < _icb->desc.count; i++)
        for (NSUInteger s = 0; s < _per; s++) if (_objs[i * _per + s]) [cb keep:_objs[i * _per + s]];
}
- (void)copyObjectsFrom:(NVGMTLIndirectCommandBuffer *)src range:(NSRange)r to:(NSUInteger)dst
{
    /* same order as nvg_icb_blit_copy (memmove within one ICB); src's slots fit in dst's (same descriptor) */
    BOOL back = src == self && dst > r.location;
    for (NSUInteger k = 0; k < r.length; k++) {
        NSUInteger j = back ? r.length - 1 - k : k, from = r.location + j, to = dst + j;
        for (NSUInteger s = 0; s < _per; s++) _objs[to * _per + s] = s < src->_per ? src->_objs[from * src->_per + s] : nil;
        @synchronized (self) { _why[to] = src->_why[from]; }
    }
}
- (void)resetObjectsInRange:(NSRange)r { for (NSUInteger i = r.location; i < NSMaxRange(r); i++) [self clearCommand:i]; }

/* -- MTLIndirectCommandBuffer -- */
- (NSUInteger)size { return _icb->desc.count; }
/* M12 phase 2: the handle kernels get is the address of the ICB's records (nvg_icb_gpu.h), made here on first use */
- (uint64_t)nvgGPUAddress
{
    uint64_t a = nvg_icb_gpu_address(_icb);
    if (a) return a;
    char why[200];
    @synchronized (self) {
        if (nvg_icb_gpu_enable(_device.core, _icb, &a, why, sizeof why)) {
            log_once([NSString stringWithFormat:@"indirect command buffer for kernels: %s; 0 returned", why].UTF8String);
            return 0;
        }
    }
    [_device nvgICBGatherReady]; [_device nvgICBGatherComputeReady];
    return a;
}
- (MTLResourceID)gpuResourceID { MTLResourceID r; r._impl = [self nvgGPUAddress]; return r; }
/* useResource: the records kernels write (their buffer's id), nothing while the CPU alone encodes it */
- (uint64_t)nvgRid { return _icb->gpu ? _icb->gpu->rid : 0; }
- (void)resetWithRange:(NSRange)range
{
    if (NSMaxRange(range) > _icb->desc.count || range.location > _icb->desc.count) {
        NVGMTLLog("resetWithRange: [%lu, %lu) past the %u commands: nothing reset", (unsigned long)range.location,
                  (unsigned long)NSMaxRange(range), _icb->desc.count);
        return;
    }
    for (NSUInteger i = range.location; i < NSMaxRange(range); i++) { nvg_icb_reset_command(_icb, (uint32_t)i); [self clearCommand:i]; }
}
- (BOOL)cpuEncodable:(const char *)what index:(NSUInteger)i
{
    if (self.storageMode == MTLStorageModePrivate) {
        NVGMTLLog("%s:%lu of an indirect command buffer in private storage: the CPU cannot encode it", what, (unsigned long)i);
        return NO;
    }
    if (i >= _icb->desc.count) {
        NVGMTLLog("%s:%lu of an indirect command buffer of %u commands", what, (unsigned long)i, _icb->desc.count);
        return NO;
    }
    return YES;
}
- (id<MTLIndirectRenderCommand>)indirectRenderCommandAtIndex:(NSUInteger)i
{
    if (!(_icb->desc.types & NVG_ICB_RENDER_TYPES)) { NVGMTLLog("indirectRenderCommandAtIndex: of a compute indirect command buffer"); return nil; }
    return [self cpuEncodable:"indirectRenderCommandAtIndex" index:i] ? [[NVGMTLIndirectRenderCommand alloc] initWithICB:self index:i] : nil;
}
- (id<MTLIndirectComputeCommand>)indirectComputeCommandAtIndex:(NSUInteger)i
{
    if (!(_icb->desc.types & NVG_ICB_COMPUTE_TYPES)) { NVGMTLLog("indirectComputeCommandAtIndex: of a render indirect command buffer"); return nil; }
    return [self cpuEncodable:"indirectComputeCommandAtIndex" index:i] ? [[NVGMTLIndirectComputeCommand alloc] initWithICB:self index:i] : nil;
}

/* -- MTLResource -- */
- (id<MTLDevice>)device { return _device; }
- (MTLResourceOptions)resourceOptions { return _options; }
- (MTLStorageMode)storageMode { return (MTLStorageMode)((_options & MTLResourceStorageModeMask) >> MTLResourceStorageModeShift); }
- (MTLCPUCacheMode)cpuCacheMode { return (MTLCPUCacheMode)(_options & MTLResourceCPUCacheModeMask); }
- (MTLHazardTrackingMode)hazardTrackingMode { return MTLHazardTrackingModeTracked; }
- (NSUInteger)allocatedSize
{
    return (NSUInteger)_icb->desc.count * (sizeof(struct nvg_icb_cmd) + (_icb->nbind[0] + _icb->nbind[1] + _icb->nbind[2]) * sizeof(struct nvg_icb_bind));
}
- (id<MTLHeap>)heap { return nil; }
- (NSUInteger)heapOffset { return 0; }
- (BOOL)isAliasable { return NO; }
- (void)makeAliasable {}
- (MTLPurgeableState)setPurgeableState:(MTLPurgeableState)state { (void)state; return MTLPurgeableStateNonVolatile; }
@end

/* ==== commands ===================================================================================================== */
#define REFUSE(fmt, ...) [_icb refuse:[NSString stringWithFormat:fmt, ##__VA_ARGS__] command:_i]
#define CORE_OR_REFUSE(call) do { char why_[200] = ""; if ((call) != 0) REFUSE(@"%s", why_); } while (0)

@implementation NVGMTLIndirectRenderCommand {
    NVGMTLIndirectCommandBuffer *_icb;
    NSUInteger _i;
}
- (instancetype)initWithICB:(NVGMTLIndirectCommandBuffer *)icb index:(NSUInteger)i
{
    if (!(self = [super init])) return nil;
    _icb = icb; _i = i;
    return self;
}
- (void)setRenderPipelineState:(id<MTLRenderPipelineState>)p
{
    if (p && ![(id)p isKindOfClass:[NVGMTLRenderPipelineState class]]) { REFUSE(@"setRenderPipelineState: %s is not NVGMetal's", object_getClassName(p)); return; }
    if (p && !p.supportIndirectCommandBuffers) { REFUSE(@"setRenderPipelineState: a pipeline made without supportIndirectCommandBuffers"); return; }
    CORE_OR_REFUSE(nvg_icb_set_pipeline(_icb.core, (uint32_t)_i, p ? ((NVGMTLRenderPipelineState *)p).core : NULL, why_, sizeof why_));
    [_icb hold:p slot:SLOT_PIPELINE command:_i];
}
- (void)setBuffer:(id<MTLBuffer>)b offset:(NSUInteger)o atIndex:(NSUInteger)index stage:(uint32_t)s
{
    struct nvg_icb *c = _icb.core;
    static const char *const sn[3] = { "Vertex", "Fragment", "Object" };
    if (s > 2) { REFUSE(@"setBuffer: stage %u", s); return; }
    if (b && !buffer_core(b)) { REFUSE(@"set%sBuffer: %s is not NVGMetal's", sn[s], object_getClassName(b)); return; }
    if (index >= c->nbind[s]) {
        REFUSE(@"set%sBuffer:atIndex:%lu: the descriptor allows %u", sn[s], (unsigned long)index, c->nbind[s]);
        return;
    }
    CORE_OR_REFUSE(nvg_icb_set_buffer(c, (uint32_t)_i, s, (uint32_t)index, buffer_core(b), o, why_, sizeof why_));
    [_icb hold:b slot:SLOT_BUFFERS + (s > 0 ? c->nbind[0] : 0) + (s > 1 ? c->nbind[1] : 0) + index command:_i];
}
- (void)setVertexBuffer:(id<MTLBuffer>)b offset:(NSUInteger)o atIndex:(NSUInteger)i { [self setBuffer:b offset:o atIndex:i stage:NVG_ICB_STAGE_VERTEX]; }
- (void)setFragmentBuffer:(id<MTLBuffer>)b offset:(NSUInteger)o atIndex:(NSUInteger)i { [self setBuffer:b offset:o atIndex:i stage:NVG_ICB_STAGE_FRAGMENT]; }
- (void)setVertexBuffer:(id<MTLBuffer>)b offset:(NSUInteger)o attributeStride:(NSUInteger)st atIndex:(NSUInteger)i
{
    [self setBuffer:b offset:o atIndex:i stage:NVG_ICB_STAGE_VERTEX];
    CORE_OR_REFUSE(nvg_icb_set_vertex_stride(_icb.core, (uint32_t)_i, (uint32_t)i, st > UINT32_MAX ? UINT32_MAX : (uint32_t)st, why_, sizeof why_));
}
- (void)drawPrimitives:(MTLPrimitiveType)t vertexStart:(NSUInteger)s vertexCount:(NSUInteger)n instanceCount:(NSUInteger)ic
          baseInstance:(NSUInteger)bi
{
    if (s > UINT32_MAX || n > UINT32_MAX || ic > UINT32_MAX || bi > UINT32_MAX) { REFUSE(@"drawPrimitives: counts out of range"); return; }
    CORE_OR_REFUSE(nvg_icb_draw(_icb.core, (uint32_t)_i, (uint32_t)t, (uint32_t)s, (uint32_t)n, (uint32_t)ic, (uint32_t)bi, why_, sizeof why_));
}
- (void)drawIndexedPrimitives:(MTLPrimitiveType)t indexCount:(NSUInteger)n indexType:(MTLIndexType)it indexBuffer:(id<MTLBuffer>)ib
            indexBufferOffset:(NSUInteger)io instanceCount:(NSUInteger)ic baseVertex:(NSInteger)bv baseInstance:(NSUInteger)bi
{
    if (n > UINT32_MAX || ic > UINT32_MAX || bi > UINT32_MAX || bv < INT32_MIN || bv > INT32_MAX) { REFUSE(@"drawIndexedPrimitives: counts out of range"); return; }
    if (ib && !buffer_core(ib)) { REFUSE(@"drawIndexedPrimitives: index buffer %s is not NVGMetal's", object_getClassName(ib)); return; }
    CORE_OR_REFUSE(nvg_icb_draw_indexed(_icb.core, (uint32_t)_i, (uint32_t)t, (uint32_t)n, (uint32_t)it, buffer_core(ib), io,
                                        (uint32_t)ic, (int32_t)bv, (uint32_t)bi, why_, sizeof why_));
    [_icb hold:ib slot:SLOT_INDEX command:_i];
}
- (void)drawPatches:(NSUInteger)n patchStart:(NSUInteger)ps patchCount:(NSUInteger)pc patchIndexBuffer:(id<MTLBuffer>)pib
patchIndexBufferOffset:(NSUInteger)pio instanceCount:(NSUInteger)ic baseInstance:(NSUInteger)bi
  tessellationFactorBuffer:(id<MTLBuffer>)tf tessellationFactorBufferOffset:(NSUInteger)tfo
tessellationFactorBufferInstanceStride:(NSUInteger)tfs
{
    REFUSE(@"drawPatches: patch draws are not supported (no tessellation)");
}
- (void)drawIndexedPatches:(NSUInteger)n patchStart:(NSUInteger)ps patchCount:(NSUInteger)pc patchIndexBuffer:(id<MTLBuffer>)pib
    patchIndexBufferOffset:(NSUInteger)pio controlPointIndexBuffer:(id<MTLBuffer>)cib
controlPointIndexBufferOffset:(NSUInteger)cio instanceCount:(NSUInteger)ic baseInstance:(NSUInteger)bi
  tessellationFactorBuffer:(id<MTLBuffer>)tf tessellationFactorBufferOffset:(NSUInteger)tfo
tessellationFactorBufferInstanceStride:(NSUInteger)tfs
{
    REFUSE(@"drawIndexedPatches: patch draws are not supported (no tessellation)");
}
/* mesh draws (M11): the mesh function's buffers are the vertex slots, the object function's its own (maxObjectBufferBindCount) */
- (void)setObjectThreadgroupMemoryLength:(NSUInteger)l atIndex:(NSUInteger)i
{
    if (l > UINT32_MAX || i > UINT32_MAX) { REFUSE(@"setObjectThreadgroupMemoryLength: %lu at %lu out of range", (unsigned long)l, (unsigned long)i); return; }
    CORE_OR_REFUSE(nvg_icb_set_threadgroup_length(_icb.core, (uint32_t)_i, (uint32_t)i, (uint32_t)l, why_, sizeof why_));
}
- (void)setObjectBuffer:(id<MTLBuffer>)b offset:(NSUInteger)o atIndex:(NSUInteger)i { [self setBuffer:b offset:o atIndex:i stage:NVG_ICB_STAGE_OBJECT]; }
- (void)setMeshBuffer:(id<MTLBuffer>)b offset:(NSUInteger)o atIndex:(NSUInteger)i { [self setBuffer:b offset:o atIndex:i stage:NVG_ICB_STAGE_VERTEX]; }
static uint32_t icb_u32(NSUInteger v) { return v > UINT32_MAX ? UINT32_MAX : (uint32_t)v; }
- (void)drawMeshThreadgroups:(MTLSize)g threadsPerObjectThreadgroup:(MTLSize)o threadsPerMeshThreadgroup:(MTLSize)m
{
    const uint32_t groups[3] = { icb_u32(g.width), icb_u32(g.height), icb_u32(g.depth) };
    const uint32_t local[3] = { icb_u32(m.width), icb_u32(m.height), icb_u32(m.depth) };
    const uint32_t olocal[3] = { icb_u32(o.width), icb_u32(o.height), icb_u32(o.depth) };
    CORE_OR_REFUSE(nvg_icb_draw_mesh(_icb.core, (uint32_t)_i, groups, local, olocal, why_, sizeof why_));
}
- (void)drawMeshThreads:(MTLSize)t threadsPerObjectThreadgroup:(MTLSize)o threadsPerMeshThreadgroup:(MTLSize)m
{
    const NSUInteger mw = m.width ? m.width : 1, mh = m.height ? m.height : 1, md = m.depth ? m.depth : 1;
    if (t.width % mw || t.height % mh || t.depth % md) { REFUSE(@"drawMeshThreads: a thread count that is not whole mesh threadgroups"); return; }
    [self drawMeshThreadgroups:MTLSizeMake(t.width / mw, t.height / mh, t.depth / md) threadsPerObjectThreadgroup:o threadsPerMeshThreadgroup:m];
}
- (void)setBarrier { nvg_icb_set_barrier(_icb.core, (uint32_t)_i, 1); }
- (void)clearBarrier { nvg_icb_set_barrier(_icb.core, (uint32_t)_i, 0); }
/* raster state (M12, Metal 3.1): set at the command's draw, the encoder's own put back after the execution */
#define RASTER(what, ds, v, f) CORE_OR_REFUSE(nvg_icb_set_raster(_icb.core, (uint32_t)_i, what, ds, v, f, why_, sizeof why_))
- (void)setDepthStencilState:(id<MTLDepthStencilState>)s
{
    if (s && ![(id)s isKindOfClass:[NVGMTLDepthStencilState class]]) { REFUSE(@"setDepthStencilState: %s is not NVGMetal's", object_getClassName(s)); return; }
    RASTER(NVG_ICB_R_DS, s ? [(NVGMTLDepthStencilState *)s desc] : NULL, 0, NULL);
}
- (void)setDepthBias:(float)b slopeScale:(float)s clamp:(float)c { const float f[3] = { b, s, c }; RASTER(NVG_ICB_R_BIAS, NULL, 0, f); }
- (void)setDepthClipMode:(MTLDepthClipMode)m { RASTER(NVG_ICB_R_CLIP, NULL, (uint32_t)m, NULL); }
- (void)setCullMode:(MTLCullMode)m { RASTER(NVG_ICB_R_CULL, NULL, (uint32_t)m, NULL); }
- (void)setFrontFacingWinding:(MTLWinding)w { RASTER(NVG_ICB_R_WINDING, NULL, (uint32_t)w, NULL); }
- (void)setTriangleFillMode:(MTLTriangleFillMode)m { RASTER(NVG_ICB_R_FILL, NULL, (uint32_t)m, NULL); }
- (void)reset { nvg_icb_reset_command(_icb.core, (uint32_t)_i); [_icb clearCommand:_i]; }
@end

@implementation NVGMTLIndirectComputeCommand {
    NVGMTLIndirectCommandBuffer *_icb;
    NSUInteger _i;
}
- (instancetype)initWithICB:(NVGMTLIndirectCommandBuffer *)icb index:(NSUInteger)i
{
    if (!(self = [super init])) return nil;
    _icb = icb; _i = i;
    return self;
}
- (void)setComputePipelineState:(id<MTLComputePipelineState>)p
{
    if (p && ![(id)p isKindOfClass:[NVGMTLComputePipelineState class]]) { REFUSE(@"setComputePipelineState: %s is not NVGMetal's", object_getClassName(p)); return; }
    if (p && !p.supportIndirectCommandBuffers) { REFUSE(@"setComputePipelineState: a pipeline made without supportIndirectCommandBuffers"); return; }
    if (NVGMTLStageInIsDynamic(p)) { REFUSE(@"setComputePipelineState: a stage-in pipeline of dynamic stride (stage-in in indirect command buffers is not supported)"); return; }
    CORE_OR_REFUSE(nvg_icb_set_pipeline(_icb.core, (uint32_t)_i, p ? ((NVGMTLComputePipelineState *)p).kernel : NULL, why_, sizeof why_));
    [_icb hold:p slot:SLOT_PIPELINE command:_i];
}
- (void)setKernelBuffer:(id<MTLBuffer>)b offset:(NSUInteger)o atIndex:(NSUInteger)index
{
    struct nvg_icb *c = _icb.core;
    if (b && !buffer_core(b)) { REFUSE(@"setKernelBuffer: %s is not NVGMetal's", object_getClassName(b)); return; }
    if (index >= c->nbind[0]) { REFUSE(@"setKernelBuffer:atIndex:%lu: the descriptor allows %u", (unsigned long)index, c->nbind[0]); return; }
    CORE_OR_REFUSE(nvg_icb_set_buffer(c, (uint32_t)_i, NVG_ICB_STAGE_KERNEL, (uint32_t)index, buffer_core(b), o, why_, sizeof why_));
    [_icb hold:b slot:SLOT_BUFFERS + index command:_i];
}
/* a kernel's stride feeds only a stage-in layout of dynamic stride, and such a pipeline is refused in the ICB (its
 * variant is chosen per dispatch by the compute encoder): for every other kernel the buffer is what Metal binds */
- (void)setKernelBuffer:(id<MTLBuffer>)b offset:(NSUInteger)o attributeStride:(NSUInteger)st atIndex:(NSUInteger)i
{
    (void)st; [self setKernelBuffer:b offset:o atIndex:i];
}
static int size32(MTLSize s, uint32_t out[3])
{
    if (s.width > UINT32_MAX || s.height > UINT32_MAX || s.depth > UINT32_MAX) return -1;
    out[0] = (uint32_t)s.width; out[1] = (uint32_t)s.height; out[2] = (uint32_t)s.depth;
    return 0;
}
- (void)dispatch:(int)threads size:(MTLSize)size tg:(MTLSize)tg
{
    uint32_t s[3], t[3];
    if (size32(size, s) || size32(tg, t)) { REFUSE(@"%s: size out of range", threads ? "concurrentDispatchThreads" : "concurrentDispatchThreadgroups"); return; }
    CORE_OR_REFUSE(nvg_icb_dispatch(_icb.core, (uint32_t)_i, threads, s, t, why_, sizeof why_));
}
- (void)concurrentDispatchThreadgroups:(MTLSize)g threadsPerThreadgroup:(MTLSize)tg { [self dispatch:0 size:g tg:tg]; }
- (void)concurrentDispatchThreads:(MTLSize)t threadsPerThreadgroup:(MTLSize)tg { [self dispatch:1 size:t tg:tg]; }
- (void)setThreadgroupMemoryLength:(NSUInteger)l atIndex:(NSUInteger)i
{
    if (l > UINT32_MAX || i > UINT32_MAX) { REFUSE(@"setThreadgroupMemoryLength: out of range"); return; }
    CORE_OR_REFUSE(nvg_icb_set_threadgroup_length(_icb.core, (uint32_t)_i, (uint32_t)i, (uint32_t)l, why_, sizeof why_));
}
- (void)setStageInRegion:(MTLRegion)r { REFUSE(@"setStageInRegion: stage-in in indirect command buffers is not supported"); }
- (void)setImageblockWidth:(NSUInteger)w height:(NSUInteger)h { REFUSE(@"setImageblockWidth: imageblocks are not supported"); }
- (void)setBarrier { nvg_icb_set_barrier(_icb.core, (uint32_t)_i, 1); }
- (void)clearBarrier { nvg_icb_set_barrier(_icb.core, (uint32_t)_i, 0); }
- (void)reset { nvg_icb_reset_command(_icb.core, (uint32_t)_i); [_icb clearCommand:_i]; }
@end

/* ==== the device =================================================================================================== */
@implementation NVGMTLDevice (Indirect)
- (id<MTLIndirectCommandBuffer>)newIndirectCommandBufferWithDescriptor:(MTLIndirectCommandBufferDescriptor *)d
                                                       maxCommandCount:(NSUInteger)n options:(MTLResourceOptions)o
{
    MTLStorageMode st = (MTLStorageMode)((o & MTLResourceStorageModeMask) >> MTLResourceStorageModeShift);
    if (st == MTLStorageModeMemoryless) { NVGMTLLog("newIndirectCommandBufferWithDescriptor: memoryless storage refused"); return nil; }
    if (n > UINT32_MAX) { NVGMTLLog("newIndirectCommandBufferWithDescriptor: %lu commands", (unsigned long)n); return nil; }
    if ([d respondsToSelector:@selector(supportRayTracing)] && d.supportRayTracing) {
        NVGMTLLog("newIndirectCommandBufferWithDescriptor: ray tracing in indirect command buffers is not supported"); return nil;
    }
    /* supportDynamicAttributeStride: each command's setVertexBuffer:offset:attributeStride:atIndex: is replayed (nvg_icb) */
    if (d.maxVertexBufferBindCount > UINT32_MAX || d.maxFragmentBufferBindCount > UINT32_MAX || d.maxKernelBufferBindCount > UINT32_MAX) {
        NVGMTLLog("newIndirectCommandBufferWithDescriptor: buffer counts out of range"); return nil;
    }
    struct nvg_icb_desc cd = { (uint32_t)d.commandTypes, d.inheritPipelineState ? 1u : 0u, d.inheritBuffers ? 1u : 0u,
                               (uint32_t)MAX(d.maxVertexBufferBindCount, [d respondsToSelector:@selector(maxMeshBufferBindCount)] ? d.maxMeshBufferBindCount : 0),
                               (uint32_t)d.maxFragmentBufferBindCount,
                               (uint32_t)d.maxKernelBufferBindCount,
                               (uint32_t)n,
                               (uint32_t)([d respondsToSelector:@selector(maxObjectBufferBindCount)] ? MIN(d.maxObjectBufferBindCount, (NSUInteger)UINT32_MAX) : 0) };
    struct nvg_icb *icb = NULL;
    char why[200];
    if (nvg_icb_create(&cd, &icb, why, sizeof why)) {
        NVGMTLLog("newIndirectCommandBufferWithDescriptor (%lu commands, types 0x%lx): %s", (unsigned long)n,
                  (unsigned long)d.commandTypes, why);
        return nil;
    }
    return [[NVGMTLIndirectCommandBuffer alloc] initWithDevice:self icb:icb options:o];
}
@end

/* ==== executions =================================================================================================== */
/* the ICB if it is NVGMetal's and its range can run; otherwise the command buffer fails with the reason */
static NVGMTLIndirectCommandBuffer *executable(NVGMTLCommandBuffer *cb, id<MTLIndirectCommandBuffer> icb, NSRange r)
{
    if (![(id)icb isKindOfClass:[NVGMTLIndirectCommandBuffer class]]) {
        [cb failEncoding:NVGMTLError(MTLCommandBufferErrorInvalidResource, @"executeCommandsInBuffer: %s is not an NVGMetal indirect command buffer",
                                     icb ? object_getClassName(icb) : "nil")];
        return nil;
    }
    NVGMTLIndirectCommandBuffer *x = (NVGMTLIndirectCommandBuffer *)icb;
    if (r.location > UINT32_MAX || r.length > UINT32_MAX) {
        [cb failEncoding:NVGMTLError(MTLCommandBufferErrorInvalidResource, @"executeCommandsInBuffer: range out of range")];
        return nil;
    }
    NSString *why = [x refusalInRange:r];
    if (why) { [cb failEncoding:NVGMTLError(MTLCommandBufferErrorInvalidResource, @"executeCommandsInBuffer: %@", why)]; return nil; }
    [x keepRange:r in:cb];
    return x;
}

/* the candidates of a compute execution of records kernels may have written (M12 phase 2): every kernel made for ICBs
 * (kept with the command buffer), each at the threadgroup sizes an encoder normally uses (a warp, and its maximum) */
static void compute_gpu(NVGMTLComputeCommandEncoder *e, NVGMTLIndirectCommandBuffer *x, NSRange range, NVGMTLBuffer *rb, NSUInteger ro)
{
    [(NVGMTLDevice *)e.device nvgICBGatherComputeReady];
    NSArray *ps = [(NVGMTLDevice *)e.device nvgICBPipelines];   /* with an inherited pipeline the core takes the encoder's from them */
    const NSUInteger cap = ps.count + 1;
    struct nvg_kernel **cands = calloc(cap, sizeof *cands);
    uint32_t (*shapes)[3] = calloc(cap * 2, sizeof *shapes), *ns = calloc(cap, sizeof *ns);
    uint32_t n = 0, at = 0;
    if (cands && shapes && ns)
        for (id p in ps) if ([p isKindOfClass:[NVGMTLComputePipelineState class]] && ((NVGMTLComputePipelineState *)p).kernel) {
            NVGMTLComputePipelineState *c = p;
            cands[n] = c.kernel; [e.nvgCommandBuffer keep:p];
            const NSUInteger w = c.threadExecutionWidth, m = c.maxTotalThreadsPerThreadgroup;
            shapes[at][0] = (uint32_t)w; shapes[at][1] = 1; shapes[at][2] = 1; at++; ns[n] = 1;
            if (m && m != w && m <= 1024) { shapes[at][0] = (uint32_t)m; shapes[at][1] = 1; shapes[at][2] = 1; at++; ns[n] = 2; }
            n++;
        }
    if (cands && shapes && ns)
        nvg_icb_execute_compute_gpu(e.core, x.core, (uint32_t)range.location, (uint32_t)range.length, rb ? rb.core : NULL, ro,
                                    cands, (const uint32_t (*)[3])shapes, ns, n);
    else [e.nvgCommandBuffer failEncoding:NVGMTLError(MTLCommandBufferErrorInvalidResource, @"executeCommandsInBuffer: out of memory")];
    free(cands); free(shapes); free(ns);
}

@implementation NVGMTLComputeCommandEncoder (Indirect)
- (void)executeCommandsInBuffer:(id<MTLIndirectCommandBuffer>)icb withRange:(NSRange)range
{
    NVGMTLIndirectCommandBuffer *x = executable(self.nvgCommandBuffer, icb, range);
    if (!x) return;
    if (!nvg_icb_gpu_address(x.core)) { nvg_icb_execute_compute(self.core, x.core, (uint32_t)range.location, (uint32_t)range.length); return; }
    compute_gpu(self, x, range, nil, 0);
}
/* the range the GPU wrote ({location, length} as two 32-bit words): the records, mirrored for kernels if the CPU alone
 * encoded them, run through the same gather, which skips the slots outside it */
- (void)executeCommandsInBuffer:(id<MTLIndirectCommandBuffer>)icb indirectBuffer:(id<MTLBuffer>)b indirectBufferOffset:(NSUInteger)o
{
    NVGMTLIndirectCommandBuffer *x = [(id)icb isKindOfClass:[NVGMTLIndirectCommandBuffer class]] ? (NVGMTLIndirectCommandBuffer *)icb : nil;
    x = x ? executable(self.nvgCommandBuffer, icb, NSMakeRange(0, x.size)) : executable(self.nvgCommandBuffer, icb, NSMakeRange(0, 0));
    if (!x) return;
    if (![(id)b isKindOfClass:[NVGMTLBuffer class]]) {
        [self.nvgCommandBuffer failEncoding:NVGMTLError(MTLCommandBufferErrorInvalidResource,
            @"executeCommandsInBuffer:indirectBuffer: the range buffer is not an NVGMetal buffer")];
        return;
    }
    [self.nvgCommandBuffer keep:b];
    compute_gpu(self, x, NSMakeRange(0, x.size), (NVGMTLBuffer *)b, o);
}
@end

@implementation NVGMTLRenderCommandEncoder (Indirect)
- (void)executeCommandsInBuffer:(id<MTLIndirectCommandBuffer>)icb withRange:(NSRange)range
{
    NVGMTLIndirectCommandBuffer *x = executable(self.nvgCommandBuffer, icb, range);
    if (!x) return;
    if (!nvg_icb_gpu_address(x.core)) { nvg_icb_execute_render(self.core, x.core, (uint32_t)range.location, (uint32_t)range.length); return; }
    /* records kernels may have written (M12 phase 2): every pipeline made for ICBs is a candidate, kept with the command buffer */
    NSArray *ps = x.core->desc.inherit_pipeline ? @[] : [(NVGMTLDevice *)self.device nvgICBPipelines];
    void **cands = ps.count ? calloc(ps.count, sizeof(void *)) : NULL;
    uint32_t n = 0;
    for (id p in ps) if ([p isKindOfClass:[NVGMTLRenderPipelineState class]] && ((NVGMTLRenderPipelineState *)p).core) {
        cands[n++] = ((NVGMTLRenderPipelineState *)p).core; [self.nvgCommandBuffer keep:p];
    }
    nvg_icb_execute_render_gpu(self.core, x.core, (uint32_t)range.location, (uint32_t)range.length, cands, n);
    free(cands);
}
/* the range the GPU wrote: every slot goes through the gather (records mirrored if the CPU alone encoded them), which
 * skips the slots outside it */
- (void)executeCommandsInBuffer:(id<MTLIndirectCommandBuffer>)icb indirectBuffer:(id<MTLBuffer>)b indirectBufferOffset:(NSUInteger)o
{
    NVGMTLIndirectCommandBuffer *x = [(id)icb isKindOfClass:[NVGMTLIndirectCommandBuffer class]] ? (NVGMTLIndirectCommandBuffer *)icb : nil;
    x = executable(self.nvgCommandBuffer, icb, NSMakeRange(0, x ? x.size : 0));
    if (!x) return;
    if (![(id)b isKindOfClass:[NVGMTLBuffer class]]) {
        [self.nvgCommandBuffer failEncoding:NVGMTLError(MTLCommandBufferErrorInvalidResource,
            @"executeCommandsInBuffer:indirectBuffer: the range buffer is not an NVGMetal buffer")];
        return;
    }
    [self.nvgCommandBuffer keep:b];
    [(NVGMTLDevice *)self.device nvgICBGatherReady];
    NSArray *ps = x.core->desc.inherit_pipeline ? @[] : [(NVGMTLDevice *)self.device nvgICBPipelines];
    void **cands = ps.count ? calloc(ps.count, sizeof(void *)) : NULL;
    uint32_t n = 0;
    for (id p in ps) if ([p isKindOfClass:[NVGMTLRenderPipelineState class]] && ((NVGMTLRenderPipelineState *)p).core) {
        cands[n++] = ((NVGMTLRenderPipelineState *)p).core; [self.nvgCommandBuffer keep:p];
    }
    nvg_icb_execute_render_gpu_range(self.core, x.core, ((NVGMTLBuffer *)b).core, o, cands, n);
    free(cands);
}
@end

/* ==== the blit encoder: applied when encoded, in the command buffer's order with the executions ==================== */
static NVGMTLIndirectCommandBuffer *blit_icb(NVGMTLBlitCommandEncoder *e, id<MTLIndirectCommandBuffer> icb, NSRange r, const char *what)
{
    if (![(id)icb isKindOfClass:[NVGMTLIndirectCommandBuffer class]] || r.location > UINT32_MAX || r.length > UINT32_MAX) {
        [e.nvgCommandBuffer failEncoding:NVGMTLError(MTLCommandBufferErrorInvalidResource, @"%s: %s", what,
                                                     icb ? "range out of range or not an NVGMetal indirect command buffer" : "no indirect command buffer")];
        return nil;
    }
    [e.nvgCommandBuffer keep:icb];
    return (NVGMTLIndirectCommandBuffer *)icb;
}

@implementation NVGMTLBlitCommandEncoder (Indirect)
- (void)resetCommandsInBuffer:(id<MTLIndirectCommandBuffer>)icb withRange:(NSRange)r
{
    NVGMTLIndirectCommandBuffer *x = blit_icb(self, icb, r, "resetCommandsInBuffer");
    if (x && !nvg_icb_blit_reset(self.core, x.core, (uint32_t)r.location, (uint32_t)r.length)) [x resetObjectsInRange:r];
}
- (void)copyIndirectCommandBuffer:(id<MTLIndirectCommandBuffer>)src sourceRange:(NSRange)r destination:(id<MTLIndirectCommandBuffer>)dst
                 destinationIndex:(NSUInteger)di
{
    NVGMTLIndirectCommandBuffer *s = blit_icb(self, src, r, "copyIndirectCommandBuffer");
    NVGMTLIndirectCommandBuffer *d = s ? blit_icb(self, dst, NSMakeRange(di, r.length), "copyIndirectCommandBuffer") : nil;
    if (s && d && !nvg_icb_blit_copy(self.core, s.core, (uint32_t)r.location, (uint32_t)r.length, d.core, (uint32_t)di))
        [d copyObjectsFrom:s range:r to:di];
}
- (void)optimizeIndirectCommandBuffer:(id<MTLIndirectCommandBuffer>)icb withRange:(NSRange)r
{
    NVGMTLIndirectCommandBuffer *x = blit_icb(self, icb, r, "optimizeIndirectCommandBuffer");
    if (x) nvg_icb_blit_optimize(self.core, x.core, (uint32_t)r.location, (uint32_t)r.length);
}
@end
