/* SPDX-License-Identifier: Apache-2.0 */
/* NVGMetal frontal: command queues, command buffers, compute and blit encoders (NVGMetal.h). Textures, render,
 * events and fences, presentation and indirect work are categories in their packages' files (NVGMTLInternal.h). The recording is
 * nvg-core's (nvg_device: nvg_cmd, nvg_compute_*, nvg_blit_*); the queue model is nvg_queue's (Metal's enqueue order,
 * one timeline per MTLCommandQueue, completion in submission order). */
#import "NVGMTLInternal.h"
#import "NVGMTLArguments.h"
#import "NVGMTLTextures.h"

@implementation NVGMTLComputeCommandEncoder {
    NVGMTLCommandBuffer *_cb;
    struct nvg_cmd *_c;
    MTLDispatchType _type;
    NSString *_label;
}
@synthesize label = _label;
- (instancetype)initWithCommandBuffer:(NVGMTLCommandBuffer *)cb dispatchType:(MTLDispatchType)type
{
    if (!(self = [super init])) return nil;
    _cb = cb; _c = cb.cmd; _type = type;
    nvg_compute_begin(_c);
    return self;
}
- (struct nvg_cmd *)core { return _c; }
- (NVGMTLCommandBuffer *)nvgCommandBuffer { return _cb; }
- (id<MTLDevice>)device { return _cb.device; }
- (MTLDispatchType)dispatchType { return _type; }   /* concurrent runs serially: correct, not faster (yet) */
- (void)setComputePipelineState:(id<MTLComputePipelineState>)state
{
    [_cb keep:state];
    nvg_compute_set_kernel(_c, ((NVGMTLComputePipelineState *)state).kernel);
    NVGMTLBindStaticSamplers(_c, NVG_LAYOUT_COMPUTE, state);   /* its constexpr samplers at slots 16-31 */
}
- (void)setBuffer:(id<MTLBuffer>)buffer offset:(NSUInteger)offset atIndex:(NSUInteger)index
{
    [_cb keep:buffer];
    nvg_compute_set_buffer(_c, (uint32_t)index, buffer ? ((NVGMTLBuffer *)buffer).core : NULL, offset);
}
- (void)setBufferOffset:(NSUInteger)offset atIndex:(NSUInteger)index { nvg_compute_set_offset(_c, (uint32_t)index, offset); }
- (void)setBuffers:(const id<MTLBuffer> __unsafe_unretained *)buffers offsets:(const NSUInteger *)offsets withRange:(NSRange)range
{
    for (NSUInteger i = 0; i < range.length; i++) [self setBuffer:buffers[i] offset:offsets[i] atIndex:range.location + i];
}
- (void)setBytes:(const void *)bytes length:(NSUInteger)length atIndex:(NSUInteger)index
{
    nvg_compute_set_bytes(_c, (uint32_t)index, bytes, length);
}
- (void)setThreadgroupMemoryLength:(NSUInteger)length atIndex:(NSUInteger)index
{
    nvg_compute_set_threadgroup_bytes(_c, (uint32_t)index, (uint32_t)length);
}
- (void)dispatchThreadgroups:(MTLSize)groups threadsPerThreadgroup:(MTLSize)tg
{
    uint32_t g[3] = { (uint32_t)groups.width, (uint32_t)groups.height, (uint32_t)groups.depth };
    uint32_t t[3] = { (uint32_t)tg.width, (uint32_t)tg.height, (uint32_t)tg.depth };
    nvg_compute_dispatch_groups(_c, g, t);
}
- (void)dispatchThreads:(MTLSize)threads threadsPerThreadgroup:(MTLSize)tg
{
    uint32_t n[3] = { (uint32_t)threads.width, (uint32_t)threads.height, (uint32_t)threads.depth };
    uint32_t t[3] = { (uint32_t)tg.width, (uint32_t)tg.height, (uint32_t)tg.depth };
    nvg_compute_dispatch_threads(_c, n, t);
}
/* resources reached through argument buffers or addresses are read and written by every later dispatch; with every
 * bound buffer already counted that way, a useResource adds nothing M3 can use yet (argument buffers: F2) */
- (void)useResource:(id<MTLResource>)resource usage:(MTLResourceUsage)usage
{
    NVGMTLArgsUseResource(_cb, resource, usage, NVG_STAGE_COMPUTE_SHADER);   /* keeps it; an untracked object fails the command buffer */
}
- (void)useResources:(const id<MTLResource> __unsafe_unretained *)resources count:(NSUInteger)count usage:(MTLResourceUsage)usage
{
    for (NSUInteger i = 0; i < count; i++) [self useResource:resources[i] usage:usage];
}
- (void)useHeap:(id<MTLHeap>)heap { NVGMTLArgsUseHeap(_cb, heap, NVG_STAGE_COMPUTE_SHADER); }
/* a serial encoder orders every dispatch already (each is a barrier point of everything bound) */
- (void)memoryBarrierWithScope:(MTLBarrierScope)scope { (void)scope; }
- (void)memoryBarrierWithResources:(const id<MTLResource> __unsafe_unretained *)r count:(NSUInteger)n { (void)r; (void)n; }
- (void)insertDebugSignpost:(NSString *)s { (void)s; }
- (void)pushDebugGroup:(NSString *)s { (void)s; }
- (void)popDebugGroup {}
- (void)endEncoding
{
    nvg_compute_end(_c);
    [_cb endEncoder:self];
}
@end

/* ==== blit encoder ================================================================================================== */
@implementation NVGMTLBlitCommandEncoder {
    NVGMTLCommandBuffer *_cb;
    NSString *_label;
}
@synthesize label = _label;
- (instancetype)initWithCommandBuffer:(NVGMTLCommandBuffer *)cb
{
    if (!(self = [super init])) return nil;
    _cb = cb;
    return self;
}
- (struct nvg_cmd *)core { return _cb.cmd; }
- (NVGMTLCommandBuffer *)nvgCommandBuffer { return _cb; }
- (id<MTLDevice>)device { return _cb.device; }
- (void)copyFromBuffer:(id<MTLBuffer>)src sourceOffset:(NSUInteger)so toBuffer:(id<MTLBuffer>)dst destinationOffset:(NSUInteger)dof
                  size:(NSUInteger)size
{
    [_cb keep:src]; [_cb keep:dst];
    nvg_blit_copy_buffer(_cb.cmd, ((NVGMTLBuffer *)src).core, so, ((NVGMTLBuffer *)dst).core, dof, size);
}
- (void)fillBuffer:(id<MTLBuffer>)buffer range:(NSRange)range value:(uint8_t)value
{
    [_cb keep:buffer];
    nvg_blit_fill_buffer(_cb.cmd, ((NVGMTLBuffer *)buffer).core, range.location, range.length, value);
}
/* Managed buffers are coherent (nvg_buffer_create): nothing to copy back */
- (void)synchronizeResource:(id<MTLResource>)resource { (void)resource; }
- (void)insertDebugSignpost:(NSString *)s { (void)s; }
- (void)pushDebugGroup:(NSString *)s { (void)s; }
- (void)popDebugGroup {}
- (void)endEncoding { [_cb endEncoder:self]; }
@end

/* ==== command buffers =============================================================================================== */
@implementation NVGMTLCommandBuffer {
    NVGMTLDevice *_device;
    NVGMTLCommandQueue *_queue;
    struct nvg_cmd *_nvcmd;
    struct nvg_cb *_cb;             /* our own reference: status and waits after _nvcmd is released */
    BOOL _retained, _committed;
    NSMutableArray *_kept;          /* resources and pipelines the work uses (retained references) */
    NSMutableArray<MTLCommandBufferHandler> *_scheduled, *_completed;
    id _encoder;
    NSString *_label;
    NSError *_encodeError;
}
@synthesize label = _label;

- (instancetype)initWithQueue:(NVGMTLCommandQueue *)queue device:(NVGMTLDevice *)device cq:(struct nvg_cq *)cq retained:(BOOL)retained
{
    if (!(self = [super init])) return nil;
    _device = device; _queue = queue; _retained = retained;
    if (!(_nvcmd = nvg_cmd_create(device.core, cq))) { NVGMTLLog("command buffer: the queue refused (device lost or no memory)"); return nil; }
    _cb = nvg_cmd_cb(_nvcmd);
    nvg_cb_retain(_cb);
    _kept = [NSMutableArray new];
    _scheduled = [NSMutableArray new];
    _completed = [NSMutableArray new];
    return self;
}
- (void)dealloc
{
    if (_nvcmd) nvg_cmd_release(_nvcmd);   /* never committed */
    nvg_cb_release(_cb);
}
- (struct nvg_cmd *)cmd { return _nvcmd; }
- (struct nvg_cb *)queueCB { return _cb; }
- (void)keep:(id)object { if (_retained && object) [_kept addObject:object]; }
- (void)endEncoder:(id)encoder { if (_encoder == encoder) _encoder = nil; }
- (void)failEncoding:(NSError *)error { if (!_encodeError) _encodeError = error; }
- (NVGMTLDevice *)nvgDevice { return _device; }
- (BOOL)beginEncoder:(id)encoder
{
    if (_committed || _encoder) {
        NVGMTLLog("an encoder was asked for while %s", _committed ? "the command buffer is committed" : "another encoder is open");
        return NO;
    }
    _encoder = encoder;
    return YES;
}

- (id<MTLDevice>)device { return _device; }
- (id<MTLCommandQueue>)commandQueue { return _queue; }
- (BOOL)retainedReferences { return _retained; }

- (id<MTLComputeCommandEncoder>)computeCommandEncoderWithDispatchType:(MTLDispatchType)type
{
    NVGMTLComputeCommandEncoder *e = [[NVGMTLComputeCommandEncoder alloc] initWithCommandBuffer:self dispatchType:type];
    return [self beginEncoder:e] ? e : nil;
}
- (id<MTLComputeCommandEncoder>)computeCommandEncoder { return [self computeCommandEncoderWithDispatchType:MTLDispatchTypeSerial]; }
- (id<MTLComputeCommandEncoder>)computeCommandEncoderWithDescriptor:(MTLComputePassDescriptor *)d
{
    return [self computeCommandEncoderWithDispatchType:d.dispatchType];
}
- (id<MTLBlitCommandEncoder>)blitCommandEncoder
{
    NVGMTLBlitCommandEncoder *e = [[NVGMTLBlitCommandEncoder alloc] initWithCommandBuffer:self];
    return [self beginEncoder:e] ? e : nil;
}
- (id<MTLBlitCommandEncoder>)blitCommandEncoderWithDescriptor:(MTLBlitPassDescriptor *)d { (void)d; return [self blitCommandEncoder]; }
- (void)pushDebugGroup:(NSString *)s { (void)s; }
- (void)popDebugGroup {}

- (void)addScheduledHandler:(MTLCommandBufferHandler)block
{
    @synchronized(self) { if (!_committed) { [_scheduled addObject:[block copy]]; return; } }
    NVGMTLLog("addScheduledHandler after commit is ignored (Metal's rule)");
}
- (void)addCompletedHandler:(MTLCommandBufferHandler)block
{
    @synchronized(self) { if (!_committed) { [_completed addObject:[block copy]]; return; } }
    NVGMTLLog("addCompletedHandler after commit is ignored (Metal's rule)");
}

static void on_scheduled(void *ctx, struct nvg_cb *cb)
{
    (void)cb;
    NVGMTLCommandBuffer *me = (__bridge NVGMTLCommandBuffer *)ctx;
    for (MTLCommandBufferHandler h in me->_scheduled) h(me);
}
static void on_completed(void *ctx, struct nvg_cb *cb)
{
    (void)cb;
    NVGMTLCommandBuffer *me = (__bridge_transfer NVGMTLCommandBuffer *)ctx;   /* the reference commit took */
    for (MTLCommandBufferHandler h in me->_completed) h(me);
    [me->_kept removeAllObjects];
}

- (void)enqueue { if (!_committed) nvg_cb_enqueue(_cb); }
- (void)commit
{
    @synchronized(self) {
        if (_committed) { NVGMTLLog("commit of a committed command buffer"); return; }
        _committed = YES;
    }
    if (_encoder) { NVGMTLLog("commit with an open encoder: ended"); [_encoder endEncoding]; }
    nvg_cmd_commit_hooks(_nvcmd);   /* the packages' last work before submission (a failure is the command buffer's error) */
    if (nvg_cmd_error(_nvcmd) && !_encodeError)
        _encodeError = NVGMTLError(MTLCommandBufferErrorInvalidResource, @"command buffer %@: %s", _label ?: @"", nvg_cmd_error_text(_nvcmd));
    nvg_cb_on_scheduled(_cb, on_scheduled, (__bridge void *)self);
    nvg_cb_on_completed(_cb, on_completed, (__bridge_retained void *)self);
    if (nvg_cb_commit(_cb)) {
        NVGMTLLog("commit refused by the queue");
    }
    nvg_cmd_release(_nvcmd);
    _nvcmd = NULL;
}
- (void)waitUntilScheduled { if (_committed) nvg_cb_wait_scheduled(_cb); }
- (void)waitUntilCompleted { if (_committed) nvg_cb_wait_completed(_cb); }

- (MTLCommandBufferStatus)status
{
    switch (nvg_cb_status(_cb)) {
    case NVG_CB_NOT_ENQUEUED: return MTLCommandBufferStatusNotEnqueued;
    case NVG_CB_ENQUEUED: return MTLCommandBufferStatusEnqueued;
    case NVG_CB_COMMITTED: return MTLCommandBufferStatusCommitted;
    case NVG_CB_SCHEDULED: return MTLCommandBufferStatusScheduled;
    case NVG_CB_COMPLETED: return _encodeError ? MTLCommandBufferStatusError : MTLCommandBufferStatusCompleted;
    default: return MTLCommandBufferStatusError;
    }
}
- (NSError *)error
{
    if (_encodeError) return _encodeError;
    if (nvg_cb_status(_cb) == NVG_CB_ERROR)
        return [NSError errorWithDomain:MTLCommandBufferErrorDomain code:MTLCommandBufferErrorInternal
                               userInfo:@{ NSLocalizedDescriptionKey: [NSString stringWithFormat:@"the driver reported %d", nvg_cb_error(_cb)] }];
    return nil;
}
@end

/* ==== command queues ================================================================================================ */
@implementation NVGMTLCommandQueue {
    NVGMTLDevice *_device;
    struct nvg_cq *_cq;
    NSString *_label;
}
@synthesize label = _label;
- (instancetype)initWithDevice:(NVGMTLDevice *)device maxCommandBufferCount:(NSUInteger)n
{
    if (!(self = [super init])) return nil;
    _device = device;
    VkResult r;
    if (!(_cq = nvg_cq_create(nvg_device_queue(device.core), (uint32_t)MIN(n, (NSUInteger)UINT32_MAX), &r))) {
        NVGMTLLog("command queue: %d", r);
        return nil;
    }
    return self;
}
- (void)dealloc { nvg_cq_destroy(_cq); }   /* every command buffer holds the queue until it completed */
- (id<MTLDevice>)device { return _device; }
- (id<MTLCommandBuffer>)commandBuffer
{
    return [[NVGMTLCommandBuffer alloc] initWithQueue:self device:_device cq:_cq retained:YES];
}
- (id<MTLCommandBuffer>)commandBufferWithUnretainedReferences
{
    return [[NVGMTLCommandBuffer alloc] initWithQueue:self device:_device cq:_cq retained:NO];
}
- (id<MTLCommandBuffer>)commandBufferWithDescriptor:(MTLCommandBufferDescriptor *)d
{
    NVGMTLCommandBuffer *cb = [[NVGMTLCommandBuffer alloc] initWithQueue:self device:_device cq:_cq retained:d.retainedReferences];
    if (cb && [cb respondsToSelector:@selector(nvgSetErrorOptions:)]) [cb nvgSetErrorOptions:d.errorOptions];
    return cb;
}
- (void)insertDebugCaptureBoundary {}
@end
