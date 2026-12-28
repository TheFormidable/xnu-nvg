/* SPDX-License-Identifier: GPL-3.0-only */
/* NVGMetal, Metal 4 (docs/METAL4.md): queues, command buffers, the compute (and copy) encoder, the render encoder and
 * the counter heap, each over the Metal 3 object that already runs the work. */
#import "NVGMTLInternal.h"
#import "NVGMTLMetal4.h"
#import "NVGMTLTextures.h"
#import <objc/runtime.h>
#import <objc/message.h>
#include <stdatomic.h>


static NSError *m4_error(NSString *what)
{
    return NVGMTLError(MTLCommandBufferErrorInvalidResource, @"Metal 4: %@", what);
}

/* ---- the argument table onto a Metal 3 encoder ------------------------------------------------------------------------ */
typedef NS_ENUM(int, M4Stage) { M4Compute, M4Vertex, M4Fragment, M4Tile, M4Object, M4Mesh, M4Stages };
struct m4_setters { SEL buffer, strided, texture, sampler, accel, visible, intersection; };

static struct m4_setters m4_setters_of(M4Stage st)
{
    static const char *const prefix[M4Stages] = { "", "Vertex", "Fragment", "Tile", "Object", "Mesh" };
    static struct m4_setters all[M4Stages];
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        for (int i = 0; i < M4Stages; i++) {
            NSString *p = @(prefix[i]);
            all[i] = (struct m4_setters){
                NSSelectorFromString([NSString stringWithFormat:@"set%@Buffer:offset:atIndex:", p]),
                NSSelectorFromString([NSString stringWithFormat:@"set%@Buffer:offset:attributeStride:atIndex:", p]),
                NSSelectorFromString([NSString stringWithFormat:@"set%@Texture:atIndex:", p]),
                NSSelectorFromString([NSString stringWithFormat:@"set%@SamplerState:atIndex:", p]),
                NSSelectorFromString([NSString stringWithFormat:@"set%@AccelerationStructure:atBufferIndex:", p]),
                NSSelectorFromString([NSString stringWithFormat:@"set%@VisibleFunctionTable:atBufferIndex:", p]),
                NSSelectorFromString([NSString stringWithFormat:@"set%@IntersectionFunctionTable:atBufferIndex:", p]) };
        }
    });
    return all[st];
}

/* NO: something in the table could not be bound (why) */
static BOOL m4_apply(NVGMTL4ArgumentTable *t, id enc, M4Stage st, NSString **why)
{
    const struct m4_setters s = m4_setters_of(st);
    BOOL ok = YES;
    for (NSUInteger i = 0; i < t->_buffers; i++) {
        const uint64_t v = t->_buffer[i];
        if (!v) continue;
        if (t->_isID[i]) {
            id o = NVGMTL4Object(NVGMTL4KindOther, v);
            if ([o respondsToSelector:@selector(nvgDescriptorBuffer)]) {   /* a tensor: its descriptor, and its data in use */
                ((void (*)(id, SEL, id, NSUInteger, NSUInteger))objc_msgSend)(enc, s.buffer, [o nvgDescriptorBuffer], 0, i);
                const MTLResourceUsage u = MTLResourceUsageRead | MTLResourceUsageWrite;
                if ([enc respondsToSelector:@selector(useResource:usage:)])
                    [(id<MTLComputeCommandEncoder>)enc useResource:[o nvgDataBuffer] usage:u];
                continue;
            }
            SEL sel = [o conformsToProtocol:@protocol(MTLAccelerationStructure)] ? s.accel :
                      [o conformsToProtocol:@protocol(MTLVisibleFunctionTable)] ? s.visible :
                      [o conformsToProtocol:@protocol(MTLIntersectionFunctionTable)] ? s.intersection : NULL;
            if (!sel || ![enc respondsToSelector:sel]) { *why = [NSString stringWithFormat:@"resource at buffer %lu cannot be bound", (unsigned long)i]; ok = NO; continue; }
            ((void (*)(id, SEL, id, NSUInteger))objc_msgSend)(enc, sel, o, i);
            continue;
        }
        NSUInteger off = 0;
        id<MTLBuffer> b = NVGMTL4Buffer(v, &off);
        if (!b) { *why = [NSString stringWithFormat:@"buffer %lu: address %llx is in no live buffer", (unsigned long)i, v]; ok = NO; continue; }
        if (t->_stride[i] && [enc respondsToSelector:s.strided])
            ((void (*)(id, SEL, id, NSUInteger, NSUInteger, NSUInteger))objc_msgSend)(enc, s.strided, b, off, t->_stride[i], i);
        else
            ((void (*)(id, SEL, id, NSUInteger, NSUInteger))objc_msgSend)(enc, s.buffer, b, off, i);
    }
    for (NSUInteger i = 0; i < t->_textures; i++) {
        if (!t->_texture[i]) continue;
        id x = NVGMTL4Object(NVGMTL4KindTexture, t->_texture[i]);
        if (!x) { *why = [NSString stringWithFormat:@"texture %lu: unknown resource ID", (unsigned long)i]; ok = NO; continue; }
        ((void (*)(id, SEL, id, NSUInteger))objc_msgSend)(enc, s.texture, x, i);
    }
    for (NSUInteger i = 0; i < t->_samplers; i++) {
        if (!t->_sampler[i]) continue;
        id x = NVGMTL4Object(NVGMTL4KindSampler, t->_sampler[i]);
        if (!x) { *why = [NSString stringWithFormat:@"sampler %lu: unknown resource ID", (unsigned long)i]; ok = NO; continue; }
        ((void (*)(id, SEL, id, NSUInteger))objc_msgSend)(enc, s.sampler, x, i);
    }
    return ok;
}

/* ---- counter heap ----------------------------------------------------------------------------------------------------- */
@interface NVGMTL4CounterHeap : NSObject <MTL4CounterHeap>
@property (nonatomic, strong) id<MTLCounterSampleBuffer> samples;
@property (atomic, copy) NSString *label;
@property (nonatomic) NSUInteger count;
@end
@implementation NVGMTL4CounterHeap
- (MTL4CounterHeapType)type { return MTL4CounterHeapTypeTimestamp; }
- (NSData *)resolveCounterRange:(NSRange)r { return [_samples resolveCounterRange:r]; }
- (void)invalidateCounterRange:(NSRange)r { (void)r; }
@end

/* ---- command buffer --------------------------------------------------------------------------------------------------- */
@class NVGMTL4ComputeEncoder, NVGMTL4RenderEncoder;
/* A Metal 4 command buffer is one Metal 3 command buffer, except around a dispatch whose size the GPU writes: then what
 * came before, the dispatch and what comes after are one each. The dispatch's is left open with its state set and is
 * encoded at commit, once the parts before it have run. */
@interface NVGMTL4Part : NSObject
{
@public
    id<MTLCommandBuffer> _cb;
    id<MTLComputeCommandEncoder> _dispatch;   /* open, without its dispatch yet */
    id<MTLBuffer> _args;                      /* MTLDispatchThreadsIndirectArguments, copied by the part before */
}
@end
@implementation NVGMTL4Part
- (void)encode
{
    if (!_dispatch) return;
    const MTLDispatchThreadsIndirectArguments *a = _args.contents;
    [_dispatch dispatchThreads:MTLSizeMake(a->threadsPerGrid[0], a->threadsPerGrid[1], a->threadsPerGrid[2])
         threadsPerThreadgroup:MTLSizeMake(a->threadsPerThreadgroup[0], a->threadsPerThreadgroup[1], a->threadsPerThreadgroup[2])];
    [_dispatch endEncoding];
    _dispatch = nil;
}
- (void)dealloc { [_dispatch endEncoding]; }   /* never committed */
@end
@interface NVGMTL4CommandBuffer : NSObject <MTL4CommandBuffer>
{
@public
    id<MTLDevice> _device;
    id<MTLCommandBuffer> _inner;                 /* between begin and commit */
    NSMutableArray<NVGMTL4Part *> *_parts;       /* the ones before _inner, in order */
    __weak id<MTL4CommandEncoder> _open;
    BOOL _ended;
    NSMutableArray<id<MTLResidencySet>> *_sets;
}
@property (atomic, copy) NSString *label;
- (void)fail:(NSString *)what;
@end

/* One Metal 3 queue records every Metal 4 command buffer of a device; nothing waits on an event in it (see the queue),
 * so it never blocks. */
static id<MTLCommandQueue> m4_recording_queue(id<MTLDevice> device)
{
    static const char key;
    @synchronized (device) {
        id<MTLCommandQueue> q = objc_getAssociatedObject(device, &key);
        if (!q) {
            q = [device newCommandQueueWithMaxCommandBufferCount:1024];
            objc_setAssociatedObject(device, &key, q, OBJC_ASSOCIATION_RETAIN);
        }
        return q;
    }
}

/* ---- compute and copy encoder ----------------------------------------------------------------------------------------- */
/* A Metal 4 compute encoder also copies: it opens a Metal 3 compute or blit encoder as each call needs. */
@interface NVGMTL4ComputeEncoder : NSObject <MTL4ComputeCommandEncoder>
@property (atomic, copy) NSString *label;
- (instancetype)initWithCommandBuffer:(NVGMTL4CommandBuffer *)cb;
@end

static BOOL m4_is_copy(SEL sel)
{
    const char *n = sel_getName(sel);
    return !strncmp(n, "copyFromBuffer:", 15) || !strncmp(n, "copyFromTexture:", 16) || !strncmp(n, "fillBuffer:", 11) ||
           !strncmp(n, "generateMipmapsForTexture:", 26) || !strncmp(n, "optimizeContentsFor", 19) ||
           !strncmp(n, "copyIndirectCommandBuffer:", 26) || !strncmp(n, "resetCommandsInBuffer:", 22) ||
           !strncmp(n, "optimizeIndirectCommandBuffer:", 30);
}

@implementation NVGMTL4ComputeEncoder {
    NVGMTL4CommandBuffer *_cb;
    id<MTLComputeCommandEncoder> _compute;
    id<MTLBlitCommandEncoder> _blit;
    id<MTLAccelerationStructureCommandEncoder> _accel;
    id<MTLComputePipelineState> _pipeline;
    NVGMTL4ArgumentTable *_table;
    uint64_t _applied;                      /* the table version on _compute, 0: none */
    NSUInteger _threadgroup[31];
    BOOL _ended;
}
- (instancetype)initWithCommandBuffer:(NVGMTL4CommandBuffer *)cb
{
    if ((self = [super init])) _cb = cb;
    return self;
}
- (id<MTL4CommandBuffer>)commandBuffer { return _cb; }
- (MTLStages)stages { return MTLStageDispatch | MTLStageBlit; }
- (void)close
{
    [_compute endEncoding]; _compute = nil;
    [_blit endEncoding]; _blit = nil;
    [_accel endEncoding]; _accel = nil;
}
/* nil when ray tracing is off: the command buffer has the reason */
- (id<MTLAccelerationStructureCommandEncoder>)accel
{
    if (_accel) return _accel;
    [self close];
    _accel = [_cb->_inner accelerationStructureCommandEncoder];
    _accel.label = self.label;
    return _accel;
}
- (id<MTLComputeCommandEncoder>)compute
{
    if (_compute) return _compute;
    [self close];
    _compute = [_cb->_inner computeCommandEncoder];
    _compute.label = self.label;
    if (_pipeline) [_compute setComputePipelineState:_pipeline];
    for (NSUInteger i = 0; i < 31; i++) if (_threadgroup[i]) [_compute setThreadgroupMemoryLength:_threadgroup[i] atIndex:i];
    _applied = 0;
    return _compute;
}
- (id<MTLBlitCommandEncoder>)blit
{
    if (_blit) return _blit;
    [self close];
    _blit = [_cb->_inner blitCommandEncoder];
    _blit.label = self.label;
    return _blit;
}
- (id)forwardingTargetForSelector:(SEL)sel { return m4_is_copy(sel) ? [self blit] : nil; }
- (BOOL)respondsToSelector:(SEL)sel { return [super respondsToSelector:sel] || m4_is_copy(sel); }

- (id<MTLComputeCommandEncoder>)ready
{
    id<MTLComputeCommandEncoder> e = [self compute];
    if (_table && _applied != _table->_version) {
        NSString *why = nil;
        if (!m4_apply(_table, e, M4Compute, &why)) [_cb fail:why];
        _applied = _table->_version;
    }
    return e;
}
- (void)setComputePipelineState:(id<MTLComputePipelineState>)p { _pipeline = p; [_compute setComputePipelineState:p]; }
- (void)setArgumentTable:(id<MTL4ArgumentTable>)t { _table = (NVGMTL4ArgumentTable *)t; _applied = 0; }
- (void)setThreadgroupMemoryLength:(NSUInteger)length atIndex:(NSUInteger)i
{
    if (i >= 31) return;
    _threadgroup[i] = length;
    [_compute setThreadgroupMemoryLength:length atIndex:i];
}
/* as the Metal 3 encoder: the imageblock follows the threadgroup size */
- (void)setImageblockWidth:(NSUInteger)w height:(NSUInteger)h { [[self compute] setImageblockWidth:w height:h]; }
- (void)dispatchThreads:(MTLSize)grid threadsPerThreadgroup:(MTLSize)group { [[self ready] dispatchThreads:grid threadsPerThreadgroup:group]; }
- (void)dispatchThreadgroups:(MTLSize)groups threadsPerThreadgroup:(MTLSize)group { [[self ready] dispatchThreadgroups:groups threadsPerThreadgroup:group]; }
- (void)dispatchThreadgroupsWithIndirectBuffer:(MTLGPUAddress)a threadsPerThreadgroup:(MTLSize)group
{
    NSUInteger off = 0;
    id<MTLBuffer> b = NVGMTL4Buffer(a, &off);
    if (!b) { [_cb fail:@"indirect dispatch: unknown address"]; return; }
    [[self ready] dispatchThreadgroupsWithIndirectBuffer:b indirectBufferOffset:off threadsPerThreadgroup:group];
}
/* the grid and threadgroup sizes come from a buffer the GPU may write, and a threadgroup size is part of the compiled
 * kernel: the command buffer is split here (NVGMTL4Part) */
- (void)dispatchThreadsWithIndirectBuffer:(MTLGPUAddress)a
{
    NSUInteger off = 0;
    id<MTLBuffer> b = NVGMTL4Buffer(a, &off);
    const NSUInteger size = sizeof(MTLDispatchThreadsIndirectArguments);
    if (!b || off + size > b.length) { [_cb fail:@"indirect dispatch: unknown address"]; return; }
    NVGMTL4Part *before = [NVGMTL4Part new], *indirect = [NVGMTL4Part new];
    indirect->_args = [_cb->_device newBufferWithLength:size options:MTLResourceStorageModeShared];
    if (!indirect->_args) { [_cb fail:@"indirect dispatch: no memory"]; return; }
    [[self blit] copyFromBuffer:b sourceOffset:off toBuffer:indirect->_args destinationOffset:0 size:size];
    [self close];
    before->_cb = _cb->_inner;
    [_cb->_parts addObject:before];
    _cb->_inner = indirect->_cb = [m4_recording_queue(_cb->_device) commandBuffer];
    indirect->_dispatch = [self ready];   /* the pipeline, the table as it is now, the threadgroup memory lengths */
    _compute = nil;
    [_cb->_parts addObject:indirect];
    _cb->_inner = [m4_recording_queue(_cb->_device) commandBuffer];
}
- (void)executeCommandsInBuffer:(id<MTLIndirectCommandBuffer>)icb withRange:(NSRange)r { [[self ready] executeCommandsInBuffer:icb withRange:r]; }
- (void)executeCommandsInBuffer:(id<MTLIndirectCommandBuffer>)icb indirectBuffer:(MTLGPUAddress)a
{
    NSUInteger off = 0;
    id<MTLBuffer> b = NVGMTL4Buffer(a, &off);
    if (!b) { [_cb fail:@"indirect range: unknown address"]; return; }
    [[self ready] executeCommandsInBuffer:icb indirectBuffer:b indirectBufferOffset:off];
}
- (void)copyFromTensor:(id<MTLTensor>)src sourceOrigin:(MTLTensorExtents *)so sourceDimensions:(MTLTensorExtents *)sd
              toTensor:(id<MTLTensor>)dst destinationOrigin:(MTLTensorExtents *)d0 destinationDimensions:(MTLTensorExtents *)dd
{
    [[self blit] copyFromTensor:src sourceOrigin:so sourceDimensions:sd toTensor:dst destinationOrigin:d0 destinationDimensions:dd];
}
/* Metal 3's encoder does the work: the descriptor in its classes, the scratch range as a buffer and offset */
- (MTLAccelerationStructureDescriptor *)m3:(MTL4AccelerationStructureDescriptor *)d
{
    NSString *why = nil;
    MTLAccelerationStructureDescriptor *r = NVGMTL4ASDescriptor(_cb.device, d, &why);
    if (!r) [_cb fail:why];
    return r;
}
- (id<MTLBuffer>)bufferAt:(MTLGPUAddress)a offset:(NSUInteger *)off
{
    *off = 0;
    if (!a) return nil;
    id<MTLBuffer> b = NVGMTL4Buffer(a, off);
    if (!b) [_cb fail:@"acceleration structure: unknown address"];
    return b;
}
- (void)buildAccelerationStructure:(id<MTLAccelerationStructure>)a descriptor:(MTL4AccelerationStructureDescriptor *)d
                     scratchBuffer:(MTL4BufferRange)s
{
    MTLAccelerationStructureDescriptor *m = [self m3:d];
    NSUInteger off = 0;
    id<MTLBuffer> scratch = [self bufferAt:s.bufferAddress offset:&off];
    if (m) [[self accel] buildAccelerationStructure:a descriptor:m scratchBuffer:scratch scratchBufferOffset:off];
}
- (void)refitAccelerationStructure:(id<MTLAccelerationStructure>)a descriptor:(MTL4AccelerationStructureDescriptor *)d
                       destination:(id<MTLAccelerationStructure>)dst scratchBuffer:(MTL4BufferRange)s options:(MTLAccelerationStructureRefitOptions)o
{
    MTLAccelerationStructureDescriptor *m = [self m3:d];
    NSUInteger off = 0;
    id<MTLBuffer> scratch = [self bufferAt:s.bufferAddress offset:&off];
    if (m) [[self accel] refitAccelerationStructure:a descriptor:m destination:dst scratchBuffer:scratch scratchBufferOffset:off options:o];
}
- (void)refitAccelerationStructure:(id<MTLAccelerationStructure>)a descriptor:(MTL4AccelerationStructureDescriptor *)d
                       destination:(id<MTLAccelerationStructure>)dst scratchBuffer:(MTL4BufferRange)s
{
    [self refitAccelerationStructure:a descriptor:d destination:dst scratchBuffer:s
                             options:MTLAccelerationStructureRefitOptionVertexData | MTLAccelerationStructureRefitOptionPerPrimitiveData];
}
- (void)copyAccelerationStructure:(id<MTLAccelerationStructure>)a toAccelerationStructure:(id<MTLAccelerationStructure>)b
{ [[self accel] copyAccelerationStructure:a toAccelerationStructure:b]; }
/* Metal 4 writes the size as 64 bits, the core writes the low 32: the range is zeroed first */
- (void)writeCompactedAccelerationStructureSize:(id<MTLAccelerationStructure>)a toBuffer:(MTL4BufferRange)r
{
    NSUInteger off = 0;
    id<MTLBuffer> b = [self bufferAt:r.bufferAddress offset:&off];
    if (!b) return;
    [[self blit] fillBuffer:b range:NSMakeRange(off, 8) value:0];
    [[self accel] writeCompactedAccelerationStructureSize:a toBuffer:b offset:off];
}
- (void)copyAndCompactAccelerationStructure:(id<MTLAccelerationStructure>)a toAccelerationStructure:(id<MTLAccelerationStructure>)b
{ [[self accel] copyAndCompactAccelerationStructure:a toAccelerationStructure:b]; }
- (void)writeTimestampWithGranularity:(MTL4TimestampGranularity)g intoHeap:(id<MTL4CounterHeap>)h atIndex:(NSUInteger)i
{
    [[self compute] sampleCountersInBuffer:((NVGMTL4CounterHeap *)h).samples atSampleIndex:i withBarrier:g == MTL4TimestampGranularityPrecise];
}
/* The Metal 3 encoders are serial and track what they bind, a stricter order than any barrier asks for. */
- (void)barrierAfterQueueStages:(MTLStages)a beforeStages:(MTLStages)b visibilityOptions:(MTL4VisibilityOptions)v { (void)a; (void)b; (void)v; }
- (void)barrierAfterStages:(MTLStages)a beforeQueueStages:(MTLStages)b visibilityOptions:(MTL4VisibilityOptions)v { (void)a; (void)b; (void)v; }
- (void)barrierAfterEncoderStages:(MTLStages)a beforeEncoderStages:(MTLStages)b visibilityOptions:(MTL4VisibilityOptions)v { (void)a; (void)b; (void)v; }
- (void)updateFence:(id<MTLFence>)f afterEncoderStages:(MTLStages)s
{
    (void)s;
    if (_blit) [_blit updateFence:f]; else [[self compute] updateFence:f];
}
- (void)waitForFence:(id<MTLFence>)f beforeEncoderStages:(MTLStages)s
{
    (void)s;
    if (_blit) [_blit waitForFence:f]; else [[self compute] waitForFence:f];
}
- (void)insertDebugSignpost:(NSString *)s { [_compute insertDebugSignpost:s]; [_blit insertDebugSignpost:s]; }
- (void)pushDebugGroup:(NSString *)s { (void)s; }   /* a group may span the Metal 3 encoders */
- (void)popDebugGroup {}
- (void)endEncoding
{
    if (_ended) return;
    _ended = YES;
    [self close];
    _cb->_open = nil;
}
- (void)dealloc { if (!_ended) [self close]; }
@end

/* ---- render encoder --------------------------------------------------------------------------------------------------- */
@interface NVGMTL4RenderEncoder : NSObject <MTL4RenderCommandEncoder>
@property (atomic, copy) NSString *label;
- (instancetype)initWithCommandBuffer:(NVGMTL4CommandBuffer *)cb encoder:(id<MTLRenderCommandEncoder>)e;
@end

@implementation NVGMTL4RenderEncoder {
    NVGMTL4CommandBuffer *_cb;
    id<MTLRenderCommandEncoder> _e;
    NVGMTL4ArgumentTable *_table[M4Stages];
    uint64_t _applied[M4Stages];
    BOOL _ended;
}
- (instancetype)initWithCommandBuffer:(NVGMTL4CommandBuffer *)cb encoder:(id<MTLRenderCommandEncoder>)e
{
    if ((self = [super init])) { _cb = cb; _e = e; }
    return self;
}
- (id<MTL4CommandBuffer>)commandBuffer { return _cb; }
/* the state setters Metal 3 has with the same signature go straight to its encoder; every draw is below, because it
 * binds the argument tables first */
- (BOOL)isState:(SEL)sel
{
    const char *n = sel_getName(sel);
    return (!strncmp(n, "set", 3) && strcmp(n, "setArgumentTable:atStages:")) ||
           !strcmp(n, "tileWidth") || !strcmp(n, "tileHeight");
}
- (id)forwardingTargetForSelector:(SEL)sel { return [self isState:sel] ? _e : nil; }
- (BOOL)respondsToSelector:(SEL)sel { return [super respondsToSelector:sel] || ([self isState:sel] && [_e respondsToSelector:sel]); }

- (id<MTLRenderCommandEncoder>)ready
{
    for (int st = M4Vertex; st < M4Stages; st++) {
        NVGMTL4ArgumentTable *t = _table[st];
        if (!t || _applied[st] == t->_version) continue;
        NSString *why = nil;
        if (!m4_apply(t, _e, (M4Stage)st, &why)) [_cb fail:why];
        _applied[st] = t->_version;
    }
    return _e;
}
- (void)setArgumentTable:(id<MTL4ArgumentTable>)t atStages:(MTLRenderStages)stages
{
    const MTLRenderStages bit[M4Stages] = { 0, MTLRenderStageVertex, MTLRenderStageFragment, MTLRenderStageTile,
                                            MTLRenderStageObject, MTLRenderStageMesh };
    for (int st = M4Vertex; st < M4Stages; st++)
        if (stages & bit[st]) { _table[st] = (NVGMTL4ArgumentTable *)t; _applied[st] = 0; }
}

- (id<MTLBuffer>)buffer:(MTLGPUAddress)a offset:(NSUInteger *)off
{
    id<MTLBuffer> b = NVGMTL4Buffer(a, off);
    if (!b) [_cb fail:@"draw: unknown GPU address"];
    return b;
}
- (void)drawPrimitives:(MTLPrimitiveType)p vertexStart:(NSUInteger)s vertexCount:(NSUInteger)c
{ [[self ready] drawPrimitives:p vertexStart:s vertexCount:c]; }
- (void)drawPrimitives:(MTLPrimitiveType)p vertexStart:(NSUInteger)s vertexCount:(NSUInteger)c instanceCount:(NSUInteger)n
{ [[self ready] drawPrimitives:p vertexStart:s vertexCount:c instanceCount:n]; }
- (void)drawPrimitives:(MTLPrimitiveType)p vertexStart:(NSUInteger)s vertexCount:(NSUInteger)c instanceCount:(NSUInteger)n
          baseInstance:(NSUInteger)bi
{ [[self ready] drawPrimitives:p vertexStart:s vertexCount:c instanceCount:n baseInstance:bi]; }
- (void)drawIndexedPrimitives:(MTLPrimitiveType)p indexCount:(NSUInteger)n indexType:(MTLIndexType)t
                  indexBuffer:(MTLGPUAddress)a indexBufferLength:(NSUInteger)len
{ [self drawIndexedPrimitives:p indexCount:n indexType:t indexBuffer:a indexBufferLength:len instanceCount:1]; }
- (void)drawIndexedPrimitives:(MTLPrimitiveType)p indexCount:(NSUInteger)n indexType:(MTLIndexType)t
                  indexBuffer:(MTLGPUAddress)a indexBufferLength:(NSUInteger)len instanceCount:(NSUInteger)ic
{ [self drawIndexedPrimitives:p indexCount:n indexType:t indexBuffer:a indexBufferLength:len instanceCount:ic baseVertex:0 baseInstance:0]; }
- (void)drawIndexedPrimitives:(MTLPrimitiveType)p indexCount:(NSUInteger)n indexType:(MTLIndexType)t
                  indexBuffer:(MTLGPUAddress)a indexBufferLength:(NSUInteger)len instanceCount:(NSUInteger)ic
                   baseVertex:(NSInteger)bv baseInstance:(NSUInteger)bi
{
    (void)len;
    NSUInteger off = 0;
    id<MTLBuffer> b = [self buffer:a offset:&off];
    if (b) [[self ready] drawIndexedPrimitives:p indexCount:n indexType:t indexBuffer:b indexBufferOffset:off instanceCount:ic
                                    baseVertex:bv baseInstance:bi];
}
- (void)drawPrimitives:(MTLPrimitiveType)p indirectBuffer:(MTLGPUAddress)a
{
    NSUInteger off = 0;
    id<MTLBuffer> b = [self buffer:a offset:&off];
    if (b) [[self ready] drawPrimitives:p indirectBuffer:b indirectBufferOffset:off];
}
- (void)drawIndexedPrimitives:(MTLPrimitiveType)p indexType:(MTLIndexType)t indexBuffer:(MTLGPUAddress)a
            indexBufferLength:(NSUInteger)len indirectBuffer:(MTLGPUAddress)ia
{
    (void)len;
    NSUInteger off = 0, ioff = 0;
    id<MTLBuffer> b = [self buffer:a offset:&off], args = [self buffer:ia offset:&ioff];
    if (b && args) [[self ready] drawIndexedPrimitives:p indexType:t indexBuffer:b indexBufferOffset:off indirectBuffer:args
                                 indirectBufferOffset:ioff];
}
- (void)executeCommandsInBuffer:(id<MTLIndirectCommandBuffer>)icb withRange:(NSRange)r { [[self ready] executeCommandsInBuffer:icb withRange:r]; }
- (void)executeCommandsInBuffer:(id<MTLIndirectCommandBuffer>)icb indirectBuffer:(MTLGPUAddress)a
{
    NSUInteger off = 0;
    id<MTLBuffer> b = [self buffer:a offset:&off];
    if (b) [[self ready] executeCommandsInBuffer:icb indirectBuffer:b indirectBufferOffset:off];
}
- (void)drawMeshThreadgroups:(MTLSize)g threadsPerObjectThreadgroup:(MTLSize)o threadsPerMeshThreadgroup:(MTLSize)m
{ [[self ready] drawMeshThreadgroups:g threadsPerObjectThreadgroup:o threadsPerMeshThreadgroup:m]; }
- (void)drawMeshThreads:(MTLSize)g threadsPerObjectThreadgroup:(MTLSize)o threadsPerMeshThreadgroup:(MTLSize)m
{ [[self ready] drawMeshThreads:g threadsPerObjectThreadgroup:o threadsPerMeshThreadgroup:m]; }
- (void)drawMeshThreadgroupsWithIndirectBuffer:(MTLGPUAddress)a threadsPerObjectThreadgroup:(MTLSize)o threadsPerMeshThreadgroup:(MTLSize)m
{
    NSUInteger off = 0;
    id<MTLBuffer> b = [self buffer:a offset:&off];
    if (b) [[self ready] drawMeshThreadgroupsWithIndirectBuffer:b indirectBufferOffset:off threadsPerObjectThreadgroup:o
                                      threadsPerMeshThreadgroup:m];
}
- (void)dispatchThreadsPerTile:(MTLSize)s { [[self ready] dispatchThreadsPerTile:s]; }
/* between encoders the Metal 3 path already tracks what each pass binds; inside a pass the barrier is the encoder's */
- (void)barrierAfterQueueStages:(MTLStages)a beforeStages:(MTLStages)b visibilityOptions:(MTL4VisibilityOptions)v { (void)a; (void)b; (void)v; }
- (void)barrierAfterStages:(MTLStages)a beforeQueueStages:(MTLStages)b visibilityOptions:(MTL4VisibilityOptions)v { (void)a; (void)b; (void)v; }
- (void)barrierAfterEncoderStages:(MTLStages)a beforeEncoderStages:(MTLStages)b visibilityOptions:(MTL4VisibilityOptions)v
{
    (void)v;
    [_e memoryBarrierWithScope:MTLBarrierScopeBuffers | MTLBarrierScopeTextures
                   afterStages:(MTLRenderStages)a beforeStages:(MTLRenderStages)b];
}
- (void)updateFence:(id<MTLFence>)f afterEncoderStages:(MTLStages)s { [_e updateFence:f afterStages:(MTLRenderStages)s]; }
- (void)waitForFence:(id<MTLFence>)f beforeEncoderStages:(MTLStages)s { [_e waitForFence:f beforeStages:(MTLRenderStages)s]; }
- (void)insertDebugSignpost:(NSString *)s { [_e insertDebugSignpost:s]; }
- (void)pushDebugGroup:(NSString *)s { [_e pushDebugGroup:s]; }
- (void)popDebugGroup { [_e popDebugGroup]; }
- (void)writeTimestampWithGranularity:(MTL4TimestampGranularity)g afterStage:(MTLRenderStages)stage
                             intoHeap:(id<MTL4CounterHeap>)h atIndex:(NSUInteger)i
{
    (void)stage;
    [_e sampleCountersInBuffer:((NVGMTL4CounterHeap *)h).samples atSampleIndex:i withBarrier:g == MTL4TimestampGranularityPrecise];
}
- (void)endEncoding
{
    if (_ended) return;
    _ended = YES;
    [_e endEncoding];
    _cb->_open = nil;
}
- (void)dealloc { if (!_ended) [_e endEncoding]; }
@end

/* ---- command buffer methods ------------------------------------------------------------------------------------------- */
@implementation NVGMTL4CommandBuffer
- (id<MTLDevice>)device { return _device; }
- (void)fail:(NSString *)what
{
    NVGMTLLog("Metal 4: not done: %s", what.UTF8String);
    [(NVGMTLCommandBuffer *)_inner abandonEncoding:m4_error(what)];
}
- (void)beginCommandBufferWithAllocator:(id<MTL4CommandAllocator>)allocator
{
    (void)allocator;
    _inner = [m4_recording_queue(_device) commandBuffer];
    _inner.label = self.label;
    _parts = [NSMutableArray new];
    _ended = NO;
    _sets = [NSMutableArray new];
}
- (void)beginCommandBufferWithAllocator:(id<MTL4CommandAllocator>)allocator options:(MTL4CommandBufferOptions *)options
{
    (void)options;   /* shader logging needs a log state the Metal 3 path does not take after creation */
    [self beginCommandBufferWithAllocator:allocator];
}
- (void)endCommandBuffer
{
    [_open endEncoding];
    _ended = YES;
}
- (id<MTL4ComputeCommandEncoder>)computeCommandEncoder
{
    if (!_inner || _ended) return nil;
    NVGMTL4ComputeEncoder *e = [[NVGMTL4ComputeEncoder alloc] initWithCommandBuffer:self];
    _open = e;
    return e;
}
- (id<MTL4RenderCommandEncoder>)renderCommandEncoderWithDescriptor:(MTL4RenderPassDescriptor *)d
{
    return [self renderCommandEncoderWithDescriptor:d options:MTL4RenderEncoderOptionNone];
}
- (id<MTL4RenderCommandEncoder>)renderCommandEncoderWithDescriptor:(MTL4RenderPassDescriptor *)d
                                                           options:(MTL4RenderEncoderOptions)options
{
    if (!_inner || _ended) return nil;
    MTLRenderPassDescriptor *p = [MTLRenderPassDescriptor renderPassDescriptor];
    for (NSUInteger i = 0; i < 8; i++) p.colorAttachments[i] = d.colorAttachments[i];
    p.depthAttachment = d.depthAttachment;
    p.stencilAttachment = d.stencilAttachment;
    p.renderTargetArrayLength = d.renderTargetArrayLength;
    p.imageblockSampleLength = d.imageblockSampleLength;
    p.threadgroupMemoryLength = d.threadgroupMemoryLength;
    p.tileWidth = d.tileWidth;
    p.tileHeight = d.tileHeight;
    p.defaultRasterSampleCount = d.defaultRasterSampleCount;
    p.renderTargetWidth = d.renderTargetWidth;
    p.renderTargetHeight = d.renderTargetHeight;
    p.rasterizationRateMap = d.rasterizationRateMap;
    p.visibilityResultBuffer = d.visibilityResultBuffer;
    /* a pass split across encoders: a resumed part keeps what is there, a suspended one stores it for the next */
    NSMutableArray<MTLRenderPassAttachmentDescriptor *> *all = [NSMutableArray new];
    for (NSUInteger i = 0; i < 8; i++) if (p.colorAttachments[i].texture) [all addObject:p.colorAttachments[i]];
    if (p.depthAttachment.texture) [all addObject:p.depthAttachment];
    if (p.stencilAttachment.texture) [all addObject:p.stencilAttachment];
    for (MTLRenderPassAttachmentDescriptor *a in all) {
        if (options & MTL4RenderEncoderOptionResuming) a.loadAction = MTLLoadActionLoad;
        if (options & MTL4RenderEncoderOptionSuspending) a.storeAction = MTLStoreActionStore;
    }
    id<MTLRenderCommandEncoder> inner = [_inner renderCommandEncoderWithDescriptor:p];
    if (!inner) return nil;
    NVGMTL4RenderEncoder *e = [[NVGMTL4RenderEncoder alloc] initWithCommandBuffer:self encoder:inner];
    _open = e;
    return e;
}
- (id<MTL4MachineLearningCommandEncoder>)machineLearningCommandEncoder
{
    if (!_inner || _ended) return nil;
    id<MTL4MachineLearningCommandEncoder> e = NVGMTL4MLEncoderMake(self);
    _open = e;
    return e;
}
- (void)useResidencySet:(id<MTLResidencySet>)set { if (set) [_sets addObject:set]; }
- (void)useResidencySets:(const id<MTLResidencySet> __unsafe_unretained [])sets count:(NSUInteger)n
{
    for (NSUInteger i = 0; i < n; i++) [self useResidencySet:sets[i]];
}
- (void)pushDebugGroup:(NSString *)s { [_inner pushDebugGroup:s]; }
- (void)popDebugGroup { [_inner popDebugGroup]; }
- (void)writeTimestampIntoHeap:(id<MTL4CounterHeap>)h atIndex:(NSUInteger)i
{
    id<MTLComputeCommandEncoder> e = [_inner computeCommandEncoder];
    [e sampleCountersInBuffer:((NVGMTL4CounterHeap *)h).samples atSampleIndex:i withBarrier:YES];
    [e endEncoding];
}
- (void)resolveCounterHeap:(id<MTL4CounterHeap>)h withRange:(NSRange)range intoBuffer:(MTL4BufferRange)dst
                 waitFence:(id<MTLFence>)wait updateFence:(id<MTLFence>)update
{
    NSUInteger off = 0;
    id<MTLBuffer> b = NVGMTL4Buffer(dst.bufferAddress, &off);
    if (!b) { [self fail:@"resolveCounterHeap: unknown address"]; return; }
    id<MTLBlitCommandEncoder> e = [_inner blitCommandEncoder];
    if (wait) [e waitForFence:wait];
    [e resolveCounters:((NVGMTL4CounterHeap *)h).samples inRange:range destinationBuffer:b destinationOffset:off];
    if (update) [e updateFence:update];
    [e endEncoding];
}
@end

void NVGMTL4Fail(id<MTL4CommandBuffer> commandBuffer, NSString *what)
{
    [(NVGMTL4CommandBuffer *)commandBuffer fail:what];
}

/* ---- commit feedback -------------------------------------------------------------------------------------------------- */
id<MTLCommandBuffer> NVGMTL4InnerCommandBuffer(id commandBuffer)
{
    if (@available(macOS 26.0, *))
        if ([commandBuffer isKindOfClass:[NVGMTL4CommandBuffer class]]) return ((NVGMTL4CommandBuffer *)commandBuffer)->_inner;
    return nil;
}

@interface NVGMTL4Feedback : NSObject <MTL4CommitFeedback>
@property (nonatomic, strong) NSError *error;
@property (nonatomic) CFTimeInterval GPUStartTime, GPUEndTime;
@end
@implementation NVGMTL4Feedback
@end

/* MTL4CommitOptions has no public way to read its handlers back: keep them as they are added. */
static const char m4_handlers_key;
static void (*m4_add_handler)(id, SEL, id);
static void m4_keep_handler(id self, SEL sel, id block)
{
    @synchronized (self) {
        NSMutableArray *a = objc_getAssociatedObject(self, &m4_handlers_key);
        if (!a) { a = [NSMutableArray new]; objc_setAssociatedObject(self, &m4_handlers_key, a, OBJC_ASSOCIATION_RETAIN); }
        [a addObject:[block copy]];
    }
    m4_add_handler(self, sel, block);
}
static void m4_watch_commit_options(void)
{
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        Method m = class_getInstanceMethod(NSClassFromString(@"MTL4CommitOptions"), @selector(addFeedbackHandler:));
        if (!m) { NVGMTLLog("Metal 4: MTL4CommitOptions has no addFeedbackHandler:, commit feedback will not run"); return; }
        m4_add_handler = (void (*)(id, SEL, id))method_getImplementation(m);
        method_setImplementation(m, (IMP)m4_keep_handler);
    });
}

/* ---- command queue ---------------------------------------------------------------------------------------------------- */
/* Event waits of a Metal 4 queue are done on the CPU, on the queue's own serial dispatch queue: what the queue does after
 * one is queued behind it there. No Metal 3 queue that records work ever waits, so a wait committed before the signal it
 * needs (from another Metal 4 queue) cannot deadlock. */
@interface NVGMTL4CommandQueue : NSObject <MTL4CommandQueue>
@property (atomic, copy) NSString *label;
- (instancetype)initWithDevice:(id<MTLDevice>)device feedbackQueue:(dispatch_queue_t)feedback;
@end

@implementation NVGMTL4CommandQueue {
    id<MTLDevice> _device;
    dispatch_queue_t _feedback, _order;
    id<MTLCommandQueue> _waits;
    _Atomic int _pending;                   /* operations queued on _order */
    id<MTLCommandBuffer> _last;             /* the last committed (sparse mappings wait for it to reach the driver) */
    NSMutableArray<id<MTLResidencySet>> *_sets;
}
- (instancetype)initWithDevice:(id<MTLDevice>)device feedbackQueue:(dispatch_queue_t)feedback
{
    if (!(self = [super init])) return nil;
    static _Atomic int said;
    if (!atomic_fetch_add(&said, 1)) NVGMTLLog("Metal 4: command queue made");   /* which process takes this path */
    _device = device;
    _feedback = feedback;
    _order = dispatch_queue_create("com.xnu-nvg.metal4.queue", DISPATCH_QUEUE_SERIAL);
    _sets = [NSMutableArray new];
    return self;
}
- (id<MTLDevice>)device { return _device; }
- (void)inOrder:(void (^)(void))work
{
    if (!atomic_load(&_pending)) { work(); return; }
    atomic_fetch_add(&_pending, 1);
    dispatch_async(_order, ^{ work(); atomic_fetch_sub(&self->_pending, 1); });
}
- (void)commit:(const id<MTL4CommandBuffer> __unsafe_unretained [])cbs count:(NSUInteger)n { MTL4CommitOptions *none = nil; [self commit:cbs count:n options:none]; }
- (void)commit:(const id<MTL4CommandBuffer> __unsafe_unretained [])cbs count:(NSUInteger)n options:(MTL4CommitOptions *)options
{
    NSArray *handlers = options ? objc_getAssociatedObject(options, &m4_handlers_key) : nil;
    handlers = [handlers copy];
    NSArray *queueSets;
    @synchronized (_sets) { queueSets = [_sets copy]; }
    NSMutableArray<id<MTLCommandBuffer>> *inner = [NSMutableArray new];
    NSMutableArray<NVGMTL4Part *> *parts = [NSMutableArray new];
    BOOL late = NO;
    NVGMTL4Feedback *feedback = [NVGMTL4Feedback new];
    for (NSUInteger i = 0; i < n; i++) {
        NVGMTL4CommandBuffer *cb = (NVGMTL4CommandBuffer *)cbs[i];
        if (!cb->_inner || !cb->_ended) {
            NVGMTLLog("Metal 4: commit of a command buffer that was not recorded and ended");
            feedback.error = m4_error(@"commit of a command buffer that was not recorded and ended");
            continue;
        }
        NVGMTL4Part *last = [NVGMTL4Part new];
        last->_cb = cb->_inner;
        [cb->_parts addObject:last];
        for (NVGMTL4Part *part in cb->_parts) {
            for (id<MTLResidencySet> s in [queueSets arrayByAddingObjectsFromArray:cb->_sets]) [part->_cb useResidencySet:s];
            [inner addObject:part->_cb];
            [parts addObject:part];
            late |= part->_dispatch != nil;
        }
        cb->_parts = nil;
        cb->_inner = nil;
    }
    dispatch_queue_t fq = _feedback;
    void (^report)(void) = ^{
        void (^run)(void) = ^{ for (MTL4CommitFeedbackHandler h in handlers) h(feedback); };
        if (fq) dispatch_async(fq, run); else run();
    };
    for (id<MTLCommandBuffer> m in inner) {
        const BOOL first = m == inner.firstObject, last = m == inner.lastObject;
        [m addCompletedHandler:^(id<MTLCommandBuffer> done) {
            if (done.error && !feedback.error) feedback.error = done.error;
            if (first) feedback.GPUStartTime = done.GPUStartTime;
            if (!last) return;
            feedback.GPUEndTime = done.GPUEndTime;
            if (handlers.count) report();
        }];
    }
    void (^submit)(void) = ^{
        id<MTLCommandBuffer> previous = nil;
        for (NVGMTL4Part *part in parts) {
            if (part->_dispatch) { [previous waitUntilCompleted]; [part encode]; }   /* its size is written by now */
            [part->_cb commit];
            previous = part->_cb;
            self->_last = part->_cb;
        }
        if (!parts.count && handlers.count) report();
    };
    if (!late) { [self inOrder:submit]; return; }
    atomic_fetch_add(&_pending, 1);   /* it waits for the GPU: not on the committing thread */
    dispatch_async(_order, ^{ submit(); atomic_fetch_sub(&self->_pending, 1); });
}
- (void)signalEvent:(id<MTLEvent>)event value:(uint64_t)value
{
    id<MTLDevice> device = _device;
    [self inOrder:^{
        id<MTLCommandBuffer> c = [m4_recording_queue(device) commandBuffer];
        [c encodeSignalEvent:event value:value];
        [c commit];
    }];
}
- (void)waitForEvent:(id<MTLEvent>)event value:(uint64_t)value
{
    @synchronized (self) { if (!_waits) _waits = [_device newCommandQueue]; }
    id<MTLCommandQueue> waits = _waits;
    atomic_fetch_add(&_pending, 1);
    dispatch_async(_order, ^{
        id<MTLCommandBuffer> c = [waits commandBuffer];
        [c encodeWaitForEvent:event value:value];
        [c commit];
        [c waitUntilCompleted];
        atomic_fetch_sub(&self->_pending, 1);
    });
}
/* A drawable's writes are held by the surface from the commit of the work that draws into it; what is still queued here
 * has to be committed before the app presents. */
- (void)waitForDrawable:(id<MTLDrawable>)drawable { (void)drawable; }
- (void)signalDrawable:(id<MTLDrawable>)drawable
{
    (void)drawable;
    if (atomic_load(&_pending)) dispatch_sync(_order, ^{});
}
- (void)addResidencySet:(id<MTLResidencySet>)set { if (set) @synchronized (_sets) { [_sets addObject:set]; } }
- (void)addResidencySets:(const id<MTLResidencySet> __unsafe_unretained [])sets count:(NSUInteger)n
{
    for (NSUInteger i = 0; i < n; i++) [self addResidencySet:sets[i]];
}
- (void)removeResidencySet:(id<MTLResidencySet>)set { if (set) @synchronized (_sets) { [_sets removeObjectIdenticalTo:set]; } }
- (void)removeResidencySets:(const id<MTLResidencySet> __unsafe_unretained [])sets count:(NSUInteger)n
{
    for (NSUInteger i = 0; i < n; i++) [self removeResidencySet:sets[i]];
}
/* ---- placement sparse mappings (nvg_psparse.h) ---- */
/* The work of one call, in the queue's order: after the commits made before it have reached the driver (the core's
 * binds then run after them and before what is committed later). Never on the calling thread: a commit held by an event
 * may wait for it. */
- (void)nvgMapInOrder:(void (^)(void))work
{
    id<MTLCommandBuffer> previous = _last;
    atomic_fetch_add(&_pending, 1);
    dispatch_async(_order, ^{
        id<MTLCommandBuffer> before = self->_last ?: previous;
        [before waitUntilScheduled];
        work();
        atomic_fetch_sub(&self->_pending, 1);
    });
}
/* the heaps a resource was mapped onto stay alive with it */
static struct nvg_heap *m4_sparse_heap(id resource, id<MTLHeap> heap)
{
    static char key;
    if (![(id)heap isKindOfClass:[NVGMTLHeap class]]) return NULL;
    @synchronized (resource) {
        NSMutableSet *s = objc_getAssociatedObject(resource, &key);
        if (!s) objc_setAssociatedObject(resource, &key, s = [NSMutableSet new], OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        [s addObject:heap];
    }
    return [(NVGMTLHeap *)heap core];
}
static struct nvg_buffer *m4_sparse_buffer(id<MTLBuffer> b)
{ return [(id)b isKindOfClass:[NVGMTLBuffer class]] ? [(NVGMTLBuffer *)b core] : NULL; }
static struct nvg_texture *m4_sparse_texture(id<MTLTexture> t)
{ return [(id)t isKindOfClass:[NVGMTLTexture class]] ? [(NVGMTLTexture *)t core] : NULL; }

- (void)updateTextureMappings:(id<MTLTexture>)t heap:(id<MTLHeap>)h operations:(const MTL4UpdateSparseTextureMappingOperation [])o count:(NSUInteger)n
{
    struct nvg_texture *tex = m4_sparse_texture(t);
    struct nvg_heap *heap = h ? m4_sparse_heap(t, h) : NULL;
    NSMutableData *ops = [NSMutableData dataWithLength:n * sizeof(struct nvg_sparse_map_op)];
    struct nvg_sparse_map_op *m = ops.mutableBytes;
    for (NSUInteger i = 0; i < n; i++) {
        const BOOL map = o[i].mode == MTLSparseTextureMappingModeMap;
        if (map && !heap) { NVGMTLLog("Metal 4: sparse texture mapping without a placement heap"); return; }
        m[i] = (struct nvg_sparse_map_op){ (uint32_t)o[i].textureLevel, (uint32_t)o[i].textureSlice,
            o[i].textureRegion.origin.x, o[i].textureRegion.origin.y, o[i].textureRegion.origin.z,
            o[i].textureRegion.size.width, o[i].textureRegion.size.height, o[i].textureRegion.size.depth,
            map ? heap : NULL, map ? o[i].heapOffset : 0 };
    }
    struct nvg_device *core = ((NVGMTLDevice *)_device).core;
    [self nvgMapInOrder:^{
        char why[200];
        (void)t; (void)h;
        if (nvg_sparse_texture_update(core, tex, ops.bytes, n, why, sizeof why)) NVGMTLLog("Metal 4: sparse texture mapping: %s", why);
    }];
}
- (void)copyTextureMappingsFromTexture:(id<MTLTexture>)s toTexture:(id<MTLTexture>)d operations:(const MTL4CopySparseTextureMappingOperation [])o count:(NSUInteger)n
{
    struct nvg_texture *src = m4_sparse_texture(s), *dst = m4_sparse_texture(d);
    NSMutableData *ops = [NSMutableData dataWithLength:n * sizeof(struct nvg_sparse_copy_op)];
    struct nvg_sparse_copy_op *m = ops.mutableBytes;
    for (NSUInteger i = 0; i < n; i++)
        m[i] = (struct nvg_sparse_copy_op){ (uint32_t)o[i].sourceLevel, (uint32_t)o[i].sourceSlice,
            (uint32_t)o[i].destinationLevel, (uint32_t)o[i].destinationSlice,
            o[i].sourceRegion.origin.x, o[i].sourceRegion.origin.y, o[i].sourceRegion.origin.z,
            o[i].sourceRegion.size.width, o[i].sourceRegion.size.height, o[i].sourceRegion.size.depth,
            o[i].destinationOrigin.x, o[i].destinationOrigin.y, o[i].destinationOrigin.z };
    struct nvg_device *core = ((NVGMTLDevice *)_device).core;
    [self nvgMapInOrder:^{
        char why[200];
        (void)s; (void)d;
        if (nvg_sparse_texture_copy(core, src, dst, ops.bytes, n, why, sizeof why)) NVGMTLLog("Metal 4: sparse mapping copy: %s", why);
    }];
}
- (void)updateBufferMappings:(id<MTLBuffer>)b heap:(id<MTLHeap>)h operations:(const MTL4UpdateSparseBufferMappingOperation [])o count:(NSUInteger)n
{
    struct nvg_buffer *buf = m4_sparse_buffer(b);
    struct nvg_heap *heap = h ? m4_sparse_heap(b, h) : NULL;
    NSMutableData *ops = [NSMutableData dataWithLength:n * sizeof(struct nvg_sparse_map_op)];
    struct nvg_sparse_map_op *m = ops.mutableBytes;
    for (NSUInteger i = 0; i < n; i++) {
        const BOOL map = o[i].mode == MTLSparseTextureMappingModeMap;
        if (map && !heap) { NVGMTLLog("Metal 4: sparse buffer mapping without a placement heap"); return; }
        m[i] = (struct nvg_sparse_map_op){ .x = o[i].bufferRange.location, .w = o[i].bufferRange.length,
                                           .heap = map ? heap : NULL, .heap_tile = map ? o[i].heapOffset : 0 };
    }
    struct nvg_device *core = ((NVGMTLDevice *)_device).core;
    [self nvgMapInOrder:^{
        char why[200];
        (void)b; (void)h;
        if (nvg_sparse_buffer_update(core, buf, ops.bytes, n, why, sizeof why)) NVGMTLLog("Metal 4: sparse buffer mapping: %s", why);
    }];
}
- (void)copyBufferMappingsFromBuffer:(id<MTLBuffer>)s toBuffer:(id<MTLBuffer>)d operations:(const MTL4CopySparseBufferMappingOperation [])o count:(NSUInteger)n
{
    struct nvg_buffer *src = m4_sparse_buffer(s), *dst = m4_sparse_buffer(d);
    NSMutableData *ops = [NSMutableData dataWithLength:n * sizeof(struct nvg_sparse_copy_op)];
    struct nvg_sparse_copy_op *m = ops.mutableBytes;
    for (NSUInteger i = 0; i < n; i++)
        m[i] = (struct nvg_sparse_copy_op){ .x = o[i].sourceRange.location, .w = o[i].sourceRange.length, .dx = o[i].destinationOffset };
    struct nvg_device *core = ((NVGMTLDevice *)_device).core;
    [self nvgMapInOrder:^{
        char why[200];
        (void)s; (void)d;
        if (nvg_sparse_buffer_copy(core, src, dst, ops.bytes, n, why, sizeof why)) NVGMTLLog("Metal 4: sparse mapping copy: %s", why);
    }];
}
@end


/* ---- the device's factories ------------------------------------------------------------------------------------------- */
@implementation NVGMTLDevice (Metal4Commands)
- (id<MTL4CommandQueue>)newMTL4CommandQueue API_AVAILABLE(macos(26.0))
{
    if (!NVGMTLMetal4Enabled()) return nil;
    m4_watch_commit_options();
    return [[NVGMTL4CommandQueue alloc] initWithDevice:self feedbackQueue:nil];
}
- (id<MTL4CommandQueue>)newMTL4CommandQueueWithDescriptor:(MTL4CommandQueueDescriptor *)d
                                                    error:(NSError **)error API_AVAILABLE(macos(26.0))
{
    if (!NVGMTLMetal4Enabled()) { if (error) *error = m4_error(@"off"); return nil; }
    m4_watch_commit_options();
    NVGMTL4CommandQueue *q = [[NVGMTL4CommandQueue alloc] initWithDevice:self feedbackQueue:d.feedbackQueue];
    q.label = d.label;
    if (error) *error = nil;
    return q;
}
- (id<MTL4CommandBuffer>)newCommandBuffer API_AVAILABLE(macos(26.0))
{
    if (!NVGMTLMetal4Enabled()) return nil;
    NVGMTL4CommandBuffer *cb = [NVGMTL4CommandBuffer new];
    cb->_device = self;
    return cb;
}
- (NSUInteger)sizeOfCounterHeapEntry:(MTL4CounterHeapType)type API_AVAILABLE(macos(26.0))
{
    return type == MTL4CounterHeapTypeTimestamp ? sizeof(uint64_t) : 0;
}
- (id<MTL4CounterHeap>)newCounterHeapWithDescriptor:(MTL4CounterHeapDescriptor *)d error:(NSError **)error API_AVAILABLE(macos(26.0))
{
    if (!NVGMTLMetal4Enabled() || d.type != MTL4CounterHeapTypeTimestamp) {
        if (error) *error = m4_error(@"counter heap: off or not a timestamp heap");
        return nil;
    }
    MTLCounterSampleBufferDescriptor *sd = [MTLCounterSampleBufferDescriptor new];
    sd.counterSet = [(id<MTLDevice>)self counterSets].firstObject;
    sd.sampleCount = d.count;
    sd.storageMode = MTLStorageModeShared;
    id<MTLCounterSampleBuffer> samples = [(id<MTLDevice>)self newCounterSampleBufferWithDescriptor:sd error:error];
    if (!samples) return nil;
    NVGMTL4CounterHeap *h = [NVGMTL4CounterHeap new];
    h.samples = samples;
    h.count = d.count;
    return h;
}
@end
