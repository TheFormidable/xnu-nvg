/* SPDX-License-Identifier: Apache-2.0 */
/* NVGMetal frontal: command queues, command buffers, compute and blit encoders (NVGMetal.h). Textures, render,
 * events and fences, presentation and indirect work are categories in their packages' files (NVGMTLInternal.h). The recording is
 * nvg-core's (nvg_device: nvg_cmd, nvg_compute_*, nvg_blit_*); the queue model is nvg_queue's (Metal's enqueue order,
 * one timeline per MTLCommandQueue, completion in submission order). */
#import "NVGMTLInternal.h"
#import "NVGMTLArguments.h"
#import "NVGMTLTextures.h"
#include <os/lock.h>
#include <stdlib.h>
#include <string.h>
#import <objc/message.h>
#import <objc/runtime.h>
#include "nvg_latency.h"
#include "nvg_sync.h"

@interface NVGMTLCommandQueue (NVGLatency)
- (void)nvgRecordLatencySample:(const struct nvg_latency_sample *)sample;
@end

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
/* stage-in (a kernel's [[stage_in]] fed by MTLStageInputOutputDescriptor): not supported, the pipeline is refused */
- (void)setStageInRegion:(MTLRegion)region
{
    (void)region;
    NVGMTLLog("compute encoder: setStageInRegion: stage-in is not supported");
    [_cb failEncoding:NVGMTLError(MTLCommandBufferErrorNotPermitted, @"compute encoder: setStageInRegion: stage-in is not supported")];
}
- (void)setStageInRegionWithIndirectBuffer:(id<MTLBuffer>)b indirectBufferOffset:(NSUInteger)o
{
    (void)b; (void)o;
    NVGMTLLog("compute encoder: setStageInRegionWithIndirectBuffer: stage-in is not supported");
    [_cb failEncoding:NVGMTLError(MTLCommandBufferErrorNotPermitted, @"compute encoder: setStageInRegionWithIndirectBuffer: stage-in is not supported")];
}
- (void)insertDebugSignpost:(NSString *)s { [_cb nvgSignpost:s]; }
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
- (void)insertDebugSignpost:(NSString *)s { [_cb nvgSignpost:s]; }
- (void)pushDebugGroup:(NSString *)s { (void)s; }
- (void)popDebugGroup {}
- (void)endEncoding { [_cb endEncoder:self]; }
@end

/* ==== encoder infos (MTLCommandBufferErrorOptionEncoderExecutionStatus) ============================================== */
/* One per encoder of a command buffer whose descriptor asked for the encoders' execution status: its label (taken when
 * it ends), its signposts, and its state once the command buffer ended in error. The states say only what NVGMetal
 * knows: the encoder where the error was recorded is Faulted; with an encoding error the queue still ran what was
 * recorded, so encoders before it are Completed, and so are those after it unless the error stopped the recording
 * (an nvg-core error), then Pending; after an error the driver reported, which NVGMetal cannot place in an encoder,
 * every state is Unknown. */
@interface NVGMTLEncoderInfo : NSObject <MTLCommandBufferEncoderInfo>
@property (nonatomic, strong) id encoder;               /* until it ends */
@property (nonatomic, strong) NSString *label;            /* the protocol's attributes; set from a copy */
@property (nonatomic, strong) NSMutableArray<NSString *> *signposts;
@property (nonatomic) MTLCommandEncoderErrorState errorState;
@end
@implementation NVGMTLEncoderInfo
- (NSArray<NSString *> *)debugSignposts { return [self.signposts copy] ?: @[]; }
@end

/* ==== command buffers =============================================================================================== */
static uint64_t nvg_latency_seconds_ns(CFTimeInterval seconds)
{
    if (!(seconds > 0.0) || seconds > 1.0e10) return 0;
    return (uint64_t)(seconds * 1000000000.0);
}

static void nvg_latency_record_drawable(NVGMTLCommandQueue *queue, NVGMTLDevice *device,
                                        struct nvg_cb *cb, uint64_t cpu_begin_ns,
                                        uint64_t target_ns, id<MTLDrawable> drawable)
{
    /* A command buffer is not a frame unless Metal associated it with a drawable. */
    if (!cpu_begin_ns || !drawable) return;
    struct nvg_latency_sample sample = { 0 };
    sample.cpu_begin_ns = cpu_begin_ns;

    double submit_start = 0.0, submit_end = 0.0;
    nvg_sync_kernel_times(cb, &submit_start, &submit_end);
    sample.cpu_submit_ns = nvg_latency_seconds_ns(submit_end);

    double gpu_start = 0.0, gpu_end = 0.0;
    if (nvg_sync_gpu_times(device.core, cb, &gpu_start, &gpu_end) == 0) {
        sample.gpu_begin_ns = nvg_latency_seconds_ns(gpu_start);
        sample.gpu_end_ns = nvg_latency_seconds_ns(gpu_end);
    }

    sample.present_target_ns = target_ns;
    SEL presentedTime = sel_registerName("presentedTime");
    if (drawable && [(id)drawable respondsToSelector:presentedTime]) {
        CFTimeInterval actual = ((CFTimeInterval (*)(id, SEL))objc_msgSend)(drawable, presentedTime);
        sample.present_actual_ns = nvg_latency_seconds_ns(actual);
    }
    if (sample.cpu_submit_ns || sample.gpu_end_ns || sample.present_actual_ns)
        [queue nvgRecordLatencySample:&sample];
}

@interface NVGLatencyPresentationContext : NSObject
- (instancetype)initWithQueue:(NVGMTLCommandQueue *)queue device:(NVGMTLDevice *)device
                    commandBuffer:(struct nvg_cb *)cb cpuBegin:(uint64_t)cpuBegin target:(uint64_t)target;
- (void)recordDrawable:(id<MTLDrawable>)drawable;
@end
@implementation NVGLatencyPresentationContext {
    NVGMTLCommandQueue *_queue;
    NVGMTLDevice *_device;
    struct nvg_cb *_cb;
    uint64_t _cpuBeginNS, _targetNS;
}
- (instancetype)initWithQueue:(NVGMTLCommandQueue *)queue device:(NVGMTLDevice *)device
                commandBuffer:(struct nvg_cb *)cb cpuBegin:(uint64_t)cpuBegin target:(uint64_t)target
{
    if (!(self = [super init])) return nil;
    _queue = queue; _device = device; _cb = cb; _cpuBeginNS = cpuBegin; _targetNS = target;
    if (_cb) nvg_cb_retain(_cb);
    return self;
}
- (void)dealloc { if (_cb) nvg_cb_release(_cb); }
- (void)recordDrawable:(id<MTLDrawable>)drawable
{
    nvg_latency_record_drawable(_queue, _device, _cb, _cpuBeginNS, _targetNS, drawable);
}
@end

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
    NSMutableArray<NVGMTLEncoderInfo *> *_infos;   /* with MTLCommandBufferErrorOptionEncoderExecutionStatus only */
    NSInteger _faulted;                            /* index in _infos of the encoder the error was recorded in, or -1 */
    BOOL _faultStopsRecording;                     /* an nvg-core error: nothing after it was recorded */
    uint64_t _latencyCPUStartNS;
    uint64_t _latencyPresentTargetNS;
    id<MTLDrawable> _latencyDrawable;
    BOOL _latencyPresentedHandlerRegistered;
    /* guards _committed and the handler arrays. Never @synchronized(self): an app may hold the command buffer's own
     * monitor while it waits for it (Unity: @synchronized(cb) { addCompletedHandler; commit; waitUntilCompleted }),
     * and the submit and completion threads take this lock, so the wait never ended (Angry Birds, black window). */
    os_unfair_lock _hlock;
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
    _faulted = -1;
    _hlock = OS_UNFAIR_LOCK_INIT;
    return self;
}
- (void)dealloc
{
    if (_nvcmd) nvg_cmd_release(_nvcmd);   /* never committed */
    if (_cb) nvg_cb_release(_cb);          /* NULL when init failed before the queue made it (29th K1, SecurityAgent) */
}
- (struct nvg_cmd *)cmd { return _nvcmd; }
- (struct nvg_cb *)queueCB { return _cb; }
- (void)keep:(id)object { if (_retained && object) [_kept addObject:object]; }
/* the open encoder's info, when infos are kept */
- (NVGMTLEncoderInfo *)openInfo
{
    NVGMTLEncoderInfo *i = _infos.lastObject;
    return i && i.encoder ? i : nil;
}
/* the first error recorded while an encoder is open is that encoder's fault */
- (void)noteFault:(BOOL)core
{
    if (_faulted >= 0 || !_infos) return;
    if ([self openInfo]) { _faulted = (NSInteger)_infos.count - 1; _faultStopsRecording = core; }
}
- (void)endEncoder:(id)encoder
{
    if (_encoder != encoder) return;
    if (_nvcmd && nvg_cmd_error(_nvcmd)) [self noteFault:YES];
    NVGMTLEncoderInfo *i = [self openInfo];
    if (i) { i.label = [[encoder label] copy]; i.encoder = nil; }
    _encoder = nil;
}
- (void)failEncoding:(NSError *)error
{
    if (_encodeError) return;
    _encodeError = error;
    [self noteFault:NO];
}
- (void)nvgSignpost:(NSString *)s
{
    NVGMTLEncoderInfo *i = [self openInfo];
    if (i && s) [i.signposts addObject:[s copy]];
}
- (NVGMTLDevice *)nvgDevice { return _device; }

- (void)nvgSetPresentationTarget:(CFTimeInterval)target drawable:(id<MTLDrawable>)drawable
{
    _latencyPresentTargetNS = nvg_latency_seconds_ns(target);
    _latencyDrawable = drawable;
    SEL addPresentedHandler = sel_registerName("addPresentedHandler:");
    if (drawable && [(id)drawable respondsToSelector:addPresentedHandler]) {
        NVGLatencyPresentationContext *context =
            [[NVGLatencyPresentationContext alloc] initWithQueue:_queue device:_device commandBuffer:_cb
                                                       cpuBegin:_latencyCPUStartNS target:_latencyPresentTargetNS];
        if (context) {
            void (^handler)(id<MTLDrawable>) = ^(id<MTLDrawable> presented) { [context recordDrawable:presented]; };
            ((void (*)(id, SEL, id))objc_msgSend)(drawable, addPresentedHandler, handler);
            _latencyPresentedHandlerRegistered = YES;
            /* The drawable retains the presentation block, and that block retains the context,
             * which retains this command buffer. Do not also retain the drawable from the
             * command buffer: that would form commandBuffer -> drawable -> block -> context
             * -> commandBuffer and keep the command buffer/queue slot alive forever. */
            _latencyDrawable = nil;
        }
    }
}

- (void)nvgRecordLatency
{
    nvg_latency_record_drawable(_queue, _device, _cb, _latencyCPUStartNS,
                                _latencyPresentTargetNS, _latencyDrawable);
}
- (BOOL)beginEncoder:(id)encoder
{
    if (_committed || _encoder) {
        NVGMTLLog("an encoder was asked for while %s", _committed ? "the command buffer is committed" : "another encoder is open");
        return NO;
    }
    if (!_latencyCPUStartNS) _latencyCPUStartNS = nvg_host_ns();
    _encoder = encoder;
    if (self.errorOptions & MTLCommandBufferErrorOptionEncoderExecutionStatus) {
        if (!_infos) _infos = [NSMutableArray new];
        NVGMTLEncoderInfo *i = [NVGMTLEncoderInfo new];
        i.encoder = encoder;
        i.signposts = [NSMutableArray new];
        [_infos addObject:i];
    }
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
/* sparse textures: none (sparseTileSizeInBytes is 0, no family with them is claimed): nothing to map */
- (id<MTLResourceStateCommandEncoder>)resourceStateCommandEncoder
{
    NVGMTLLog("resourceStateCommandEncoder: sparse textures are not supported");
    [self failEncoding:NVGMTLError(MTLCommandBufferErrorNotPermitted, @"resourceStateCommandEncoder: sparse textures are not supported")];
    return nil;
}
- (id<MTLResourceStateCommandEncoder>)resourceStateCommandEncoderWithDescriptor:(MTLResourceStatePassDescriptor *)d
{
    (void)d;
    return [self resourceStateCommandEncoder];
}
- (void)pushDebugGroup:(NSString *)s { (void)s; }
- (void)popDebugGroup {}

- (void)addScheduledHandler:(MTLCommandBufferHandler)block
{
    MTLCommandBufferHandler h = [block copy];
    os_unfair_lock_lock(&_hlock);
    BOOL late = _committed;
    if (!late) [_scheduled addObject:h];
    os_unfair_lock_unlock(&_hlock);
    if (!late) return;
    NVGMTLLog("addScheduledHandler after commit is ignored (Metal's rule)");
}
- (void)addCompletedHandler:(MTLCommandBufferHandler)block
{
    MTLCommandBufferHandler h = [block copy];
    os_unfair_lock_lock(&_hlock);
    BOOL late = _committed;
    if (!late) [_completed addObject:h];
    os_unfair_lock_unlock(&_hlock);
    if (!late) return;
    NVGMTLLog("addCompletedHandler after commit is ignored (Metal's rule)");
}

/* Metal drops a handler once it has run. Here the arrays outlived the command buffer's completion, so a handler that
 * captures the command buffer (or an array holding it, as MetalTest's scene does with the frame's buffers) was a retain
 * cycle: the command buffer never deallocated, its queue slot (cq->alive) never came back, and after max_alive (64)
 * buffers nvg_cb_create waited forever (K1 12-dic, scene hang, no Xid). Handlers run from the array's own copy and the
 * array is emptied before they do. */
static NSArray *take_handlers(NVGMTLCommandBuffer *me, NSMutableArray *a)
{
    os_unfair_lock_lock(&me->_hlock);
    NSArray *h = [a copy]; [a removeAllObjects];
    os_unfair_lock_unlock(&me->_hlock);
    return h;
}
static void on_scheduled(void *ctx, struct nvg_cb *cb)
{
    (void)cb;
    NVGMTLCommandBuffer *me = (__bridge NVGMTLCommandBuffer *)ctx;
    dispatch_queue_t q = [me->_queue nvgCompletionQueue];
    NSArray *hs = take_handlers(me, me->_scheduled);
    if (!q) { for (MTLCommandBufferHandler h in hs) h(me); return; }
    /* MTLCommandQueueSPI completionQueue: the handlers run on the caller's queue (SkyLight CompositorMetal sets one) */
    NVGMTLCommandBuffer *keep = me;
    dispatch_async(q, ^{ for (MTLCommandBufferHandler h in hs) h(keep); });
}
static void on_completed(void *ctx, struct nvg_cb *cb)
{
    (void)cb;
    NVGMTLCommandBuffer *me = (__bridge_transfer NVGMTLCommandBuffer *)ctx;   /* the reference commit took */
    if (!me->_latencyPresentedHandlerRegistered) [me nvgRecordLatency];
    dispatch_queue_t q = [me->_queue nvgCompletionQueue];
    NSArray *hs = take_handlers(me, me->_completed);
    if (!q) { for (MTLCommandBufferHandler h in hs) h(me); [me->_kept removeAllObjects]; return; }
    dispatch_async(q, ^{ for (MTLCommandBufferHandler h in hs) h(me); [me->_kept removeAllObjects]; });
}

- (void)enqueue { if (!_committed) nvg_cb_enqueue(_cb); }
- (void)commit
{
    os_unfair_lock_lock(&_hlock);
    BOOL again = _committed;
    _committed = YES;
    os_unfair_lock_unlock(&_hlock);
    if (again) { NVGMTLLog("commit of a committed command buffer"); return; }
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
/* MTLCommandBufferSPI: Apple's GL renderer commits this way; there is no hold to keep, so it is a commit */
- (void)commitAndHold { [self commit]; }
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
/* the encoders' infos with their states (MTLCommandBufferEncoderInfoErrorKey), see NVGMTLEncoderInfo */
- (NSArray<id<MTLCommandBufferEncoderInfo>> *)encoderInfosForDriverError:(BOOL)driver
{
    BOOL done = nvg_cb_status(_cb) == NVG_CB_COMPLETED;
    NSUInteger k = 0;
    for (NVGMTLEncoderInfo *i in _infos) {
        MTLCommandEncoderErrorState st = MTLCommandEncoderErrorStateUnknown;
        if (!driver) {
            if ((NSInteger)k == _faulted) st = MTLCommandEncoderErrorStateFaulted;
            else if (!done) st = MTLCommandEncoderErrorStatePending;
            else if (_faulted >= 0 && (NSInteger)k > _faulted && _faultStopsRecording) st = MTLCommandEncoderErrorStatePending;
            else st = MTLCommandEncoderErrorStateCompleted;
        }
        i.errorState = st;
        k++;
    }
    return [_infos copy];
}
- (NSError *)withInfos:(NSError *)e driver:(BOOL)driver
{
    if (!_infos.count) return e;
    NSMutableDictionary *u = [e.userInfo mutableCopy] ?: [NSMutableDictionary new];
    u[MTLCommandBufferEncoderInfoErrorKey] = [self encoderInfosForDriverError:driver];
    return [NSError errorWithDomain:e.domain code:e.code userInfo:u];
}
- (NSError *)error
{
    if (_encodeError) return [self withInfos:_encodeError driver:NO];
    if (nvg_cb_status(_cb) == NVG_CB_ERROR)
        return [self withInfos:[NSError errorWithDomain:MTLCommandBufferErrorDomain code:MTLCommandBufferErrorInternal
                                               userInfo:@{ NSLocalizedDescriptionKey: [NSString stringWithFormat:@"the driver reported %d", nvg_cb_error(_cb)] }]
                        driver:YES];
    return nil;
}
@end

/* ==== command queues ================================================================================================ */
@implementation NVGMTLCommandQueue {
    NVGMTLDevice *_device;
    struct nvg_cq *_cq;
    NSString *_label;
    unsigned int _gpuPriority, _bgGpuPriority;
    dispatch_queue_t _completionQueue;   /* MTLCommandQueueSPI: where scheduled/completed handlers run (nil: our own thread) */
    dispatch_queue_t _submissionQueue;   /* MTLCommandQueueSPI: kept and returned (see -setSubmissionQueue:) */
    os_unfair_lock _qlock;               /* the two above; not @synchronized(self): apps may hold the queue's monitor while they wait */
    NSUInteger _maxCommandBufferCount;
    unsigned long long _qosLevel;
    int _backgroundTrackingPID;
    BOOL _openGLQueue;
    struct nvg_latency_controller _latency;
    os_unfair_lock _latencyLock;
}
@synthesize label = _label;
- (instancetype)initWithDevice:(NVGMTLDevice *)device maxCommandBufferCount:(NSUInteger)n
{
    if (!(self = [super init])) return nil;
    _device = device;
    _latencyLock = OS_UNFAIR_LOCK_INIT;
    nvg_latency_init(&_latency);
    NSUInteger maxInFlight = n ? n : 64;
    /* Opt-in desktop pacing: cap only WindowServer's implicit queue depth. Explicit app requests remain untouched. */
    const char *lowLatency = getenv("NVG_LOW_LATENCY");
    if (!n && NVGMTLIsCompositor() && lowLatency && (!strcmp(lowLatency, "1") || !strcmp(lowLatency, "desktop"))) {
        maxInFlight = 3;
        NVGMTLLog("desktop low-latency mode enabled: implicit maxCommandBufferCount=3");
    }
    _maxCommandBufferCount = maxInFlight;
    VkResult r;
    if (!(_cq = nvg_cq_create(nvg_device_queue(device.core), (uint32_t)MIN(maxInFlight, (NSUInteger)UINT32_MAX), &r))) {
        NVGMTLLog("command queue: %d", r);
        return nil;
    }
    return self;
}
- (void)dealloc { nvg_cq_destroy(_cq); }
- (void)nvgRecordLatencySample:(const struct nvg_latency_sample *)sample
{
    if (!sample) return;
    os_unfair_lock_lock(&_latencyLock);
    const int result = nvg_latency_record(&_latency, sample);
    const uint64_t frames = _latency.frames;
    const uint64_t cpu = _latency.cpu_ewma_ns;
    const uint64_t gpu = _latency.gpu_ewma_ns;
    const uint64_t missed = _latency.missed_deadlines;
    os_unfair_lock_unlock(&_latencyLock);
    if (result) return;
    /* One bounded summary per 120 completed command buffers, not a per-frame log stream. */
    if (frames && frames % 120u == 0u)
        NVGMTLLog("latency queue sample: frames=%llu cpu_record_ewma=%.3fms gpu_ewma=%.3fms missed_deadlines=%llu",
                  (unsigned long long)frames, (double)cpu / 1.0e6, (double)gpu / 1.0e6,
                  (unsigned long long)missed);
}   /* every command buffer holds the queue until it completed */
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
/* MTLCommandQueueSPI priorities (RenderBox: RB::Device::command_queue reads both right after newCommandQueue; 21st K1
 * crashed SecurityAgent on the missing selector). The NVGA command path has no priority bands
 * (supportPriorityBand = NO): the value a caller sets is kept and returned, and changes no scheduling. */
- (unsigned int)getGPUPriority { return _gpuPriority; }
- (void)setGPUPriority:(unsigned int)p { _gpuPriority = p; }
- (unsigned int)getBackgroundGPUPriority { return _bgGpuPriority; }
- (void)setBackgroundGPUPriority:(unsigned int)p { _bgGpuPriority = p; }
/* MTLCommandQueueSPI completionQueue (26th K1: SkyLight CompositorMetal::new_compositor sets it, WindowServer aborted
 * on the missing selector). The command buffers of this queue deliver their scheduled and completed handlers there, in
 * order (dispatch_async from the queue's completion thread); nil restores delivery on that thread. */
- (dispatch_queue_t)completionQueue { os_unfair_lock_lock(&_qlock); dispatch_queue_t q = _completionQueue; os_unfair_lock_unlock(&_qlock); return q; }
- (void)setCompletionQueue:(dispatch_queue_t)q { os_unfair_lock_lock(&_qlock); _completionQueue = q; os_unfair_lock_unlock(&_qlock); }
- (dispatch_queue_t)nvgCompletionQueue { return [self completionQueue]; }
/* The rest of MTLCommandQueueSPI (27th K1: CompositorMetal::new_compositor sets submissionQueue right after
 * completionQueue). Values that only describe the queue are kept and returned. Features this queue does not have
 * (profiling, statistics, skip-render, disabled execution) stay off: a request to turn one on is logged and the getter
 * keeps saying off, so nobody is told it happened. */
- (dispatch_queue_t)submissionQueue { os_unfair_lock_lock(&_qlock); dispatch_queue_t q = _submissionQueue; os_unfair_lock_unlock(&_qlock); return q; }
- (void)setSubmissionQueue:(dispatch_queue_t)q
{
    /* Submission runs on the physical queue's submit thread, in commit order (nvg_queue). The caller's queue is kept so
     * the getter answers what was set; commit does not move to it. */
    os_unfair_lock_lock(&_qlock); _submissionQueue = q; os_unfair_lock_unlock(&_qlock);
}
- (NSUInteger)maxCommandBufferCount { return _maxCommandBufferCount; }
- (unsigned long long)qosLevel { return _qosLevel; }
- (void)setQosLevel:(unsigned long long)q { _qosLevel = q; }
- (int)backgroundTrackingPID { return _backgroundTrackingPID; }
- (void)setBackgroundTrackingPID:(int)pid { _backgroundTrackingPID = pid; }
- (BOOL)isOpenGLQueue { return _openGLQueue; }
- (void)setIsOpenGLQueue:(BOOL)v { _openGLQueue = v; }
- (void)setOpenGLQueue:(BOOL)v { _openGLQueue = v; }
- (BOOL)isProfilingEnabled { return NO; }
- (BOOL)profilingEnabled { return NO; }
- (void)setProfilingEnabled:(BOOL)v { if (v) NVGMTLLog("command queue: profiling is not available, it stays off"); }
- (NSDictionary *)profilingResults { return nil; }
- (BOOL)isStatEnabled { return NO; }
- (BOOL)statEnabled { return NO; }
- (void)setStatEnabled:(BOOL)v { if (v) NVGMTLLog("command queue: GPU statistics are not available, they stay off"); }
- (unsigned long long)statOptions { return 0; }
- (void)setStatOptions:(unsigned long long)o { if (o) NVGMTLLog("command queue: GPU statistics are not available (options 0x%llx ignored)", o); }
- (BOOL)skipRender { return NO; }
- (void)setSkipRender:(BOOL)v { if (v) NVGMTLLog("command queue: skipRender is not available, commands still run"); }
- (BOOL)executionEnabled { return YES; }
- (BOOL)isExecutionEnabled { return YES; }
- (void)setExecutionEnabled:(BOOL)v { if (!v) NVGMTLLog("command queue: disabling execution is not available, commands still run"); }
@end

/* ==== SPI that MPS and the system read (K1 24H241, 16:25) ============================================================
 * WindowServer's window-effects blur (MPSImage, desktop_window_effects_update) asked a command buffer for -userDictionary
 * and an encoder for -globalTraceObjectID; the forwarding net answered zero and MPS then threw on a block it took for its
 * array (NSInvalidArgumentException, SIGABRT). As the reference driver does: a command buffer has a dictionary of its own, made
 * on first use, and every NVGMetal object a trace id of its own, stable for its life. */
#include <os/lock.h>
static unsigned long long NVGMTLTraceID(id o, SEL _cmd)
{
    (void)_cmd;
    static char key;
    static unsigned long long next = 1;
    static os_unfair_lock lock = OS_UNFAIR_LOCK_INIT;
    os_unfair_lock_lock(&lock);
    NSNumber *n = objc_getAssociatedObject(o, &key);
    if (!n) { n = @(next++); objc_setAssociatedObject(o, &key, n, OBJC_ASSOCIATION_RETAIN_NONATOMIC); }
    os_unfair_lock_unlock(&lock);
    return n.unsignedLongLongValue;
}
static NSMutableDictionary *NVGMTLUserDictionary(id o, SEL _cmd)
{
    (void)_cmd;
    static char key;
    static os_unfair_lock lock = OS_UNFAIR_LOCK_INIT;   /* not @synchronized(o): the app may hold o's monitor */
    os_unfair_lock_lock(&lock);
    NSMutableDictionary *d = objc_getAssociatedObject(o, &key);
    if (!d) { d = [NSMutableDictionary new]; objc_setAssociatedObject(o, &key, d, OBJC_ASSOCIATION_RETAIN_NONATOMIC); }
    os_unfair_lock_unlock(&lock);
    return d;
}
__attribute__((constructor)) static void NVGMTLAddTraceSPI(void)
{
    static const char *const classes[] = {
        "NVGMTLDevice", "NVGMTLCommandQueue", "NVGMTLCommandBuffer", "NVGMTLComputeCommandEncoder", "NVGMTLBlitCommandEncoder",
        "NVGMTLRenderCommandEncoder", "NVGMTLParallelRenderCommandEncoder", "NVGMTLAccelerationStructureCommandEncoder",
        "NVGMTLBuffer", "NVGMTLNoCopyBuffer", "NVGMTLTexture", "NVGMTLSurfaceTexture", "NVGMTLHeap", "NVGMTLSamplerState",
        "NVGMTLLibrary", "NVGMTLFunction", "NVGMTLComputePipelineState", "NVGMTLRenderPipelineState", "NVGMTLDepthStencilState",
        "NVGMTLFence", "NVGMTLEvent", "NVGMTLSharedEvent", "NVGMTLAccelerationStructure", "NVGMTLArgumentEncoder" };
    for (size_t i = 0; i < sizeof classes / sizeof *classes; i++) {
        Class c = objc_getClass(classes[i]);
        if (c) class_addMethod(c, @selector(globalTraceObjectID), (IMP)NVGMTLTraceID, "Q@:");   /* keeps a method the class has */
    }
    Class cb = objc_getClass("NVGMTLCommandBuffer");
    if (cb) class_addMethod(cb, @selector(userDictionary), (IMP)NVGMTLUserDictionary, "@@:");
}
