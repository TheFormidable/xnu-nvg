/* SPDX-License-Identifier: GPL-3.0-only */
/* NVGMetal frontal: command queues, command buffers, compute and blit encoders (NVGMetal.h). Textures, render,
 * events and fences, presentation and indirect work are categories in their packages' files (NVGMTLInternal.h). The recording is
 * nvg-core's (nvg_device: nvg_cmd, nvg_compute_*, nvg_blit_*); the queue model is nvg_queue's (Metal's enqueue order,
 * one timeline per MTLCommandQueue, completion in submission order). */
#import "NVGMTLInternal.h"
#import <objc/runtime.h>
#import "NVGMTLArguments.h"
#import "NVGMTLTextures.h"
#include <os/lock.h>

@implementation NVGMTLComputeCommandEncoder {
    NVGMTLCommandBuffer *_cb;
    struct nvg_cmd *_c;
    MTLDispatchType _type;
    NSString *_label;
    id _pipeline;            /* the bound pipeline (its stage-in variants, NVGMTLStageInVariant) */
    uint32_t _strides[31];   /* setBuffer:offset:attributeStride:atIndex: by buffer index */
    id _variant;             /* the variant whose kernel is bound, nil: the pipeline's own */
}
@synthesize label = _label;
- (instancetype)initWithCommandBuffer:(NVGMTLCommandBuffer *)cb dispatchType:(MTLDispatchType)type
{
    if (!(self = [super init])) return nil;
    _cb = cb; _c = cb.cmd; _type = type;
    nvg_compute_begin(_c);
    NVGMTLPassDumpBegin(self);   /* NVG_PASS_DUMP: inert unless asked */
    return self;
}
- (struct nvg_cmd *)core { return _c; }
- (NVGMTLCommandBuffer *)nvgCommandBuffer { return _cb; }
- (id<MTLCommandBuffer>)commandBuffer { return _cb; }   /* the encoder's command buffer (C-120: engines ask it) */
- (id<MTLDevice>)device { return _cb.device; }
- (MTLDispatchType)dispatchType { return _type; }   /* concurrent runs serially: correct, not faster (yet) */
- (void)setComputePipelineState:(id<MTLComputePipelineState>)state
{
    [_cb keep:state];
    _pipeline = state; _variant = nil;
    NVGMTLPassDumpName(self, [NSString stringWithFormat:@"kernel %@", [(NVGMTLComputePipelineState *)state nvgTraceName]]);
    if (NVGMTLHangTrace()) [_cb nvgTrace:[NSString stringWithFormat:@"kernel %@", [(NVGMTLComputePipelineState *)state nvgTraceName]]];
    nvg_compute_set_kernel(_c, ((NVGMTLComputePipelineState *)state).kernel);
    NVGMTLBindStaticSamplers(_c, NVG_LAYOUT_COMPUTE, state);   /* its constexpr samplers at slots 16-31 */
}
- (void)setBuffer:(id<MTLBuffer>)buffer offset:(NSUInteger)offset atIndex:(NSUInteger)index
{
    [_cb keep:buffer];
    NVGMTLPassDumpBuffer(self, 'k', index, buffer, offset);
    nvg_compute_set_buffer(_c, (uint32_t)index, buffer ? ((NVGMTLBuffer *)buffer).core : NULL, offset);
}
- (void)setBufferOffset:(NSUInteger)offset atIndex:(NSUInteger)index { NVGMTLPassDumpOffset(self, 'k', index, offset); nvg_compute_set_offset(_c, (uint32_t)index, offset); }
/* the stride of a stage-in layout of dynamic stride (MTLBufferLayoutStrideDynamic): the dispatch runs that variant */
static void set_stride(uint32_t *strides, NSUInteger i, NSUInteger s) { if (i < 31) strides[i] = s > UINT32_MAX ? UINT32_MAX : (uint32_t)s; }
- (void)setBuffer:(id<MTLBuffer>)b offset:(NSUInteger)o attributeStride:(NSUInteger)s atIndex:(NSUInteger)i
{
    [self setBuffer:b offset:o atIndex:i]; set_stride(_strides, i, s);
}
- (void)setBufferOffset:(NSUInteger)o attributeStride:(NSUInteger)s atIndex:(NSUInteger)i
{
    [self setBufferOffset:o atIndex:i]; set_stride(_strides, i, s);
}
- (void)setBuffers:(const id<MTLBuffer> __unsafe_unretained *)b offsets:(const NSUInteger *)o attributeStrides:(const NSUInteger *)s
         withRange:(NSRange)r
{
    for (NSUInteger k = 0; k < r.length; k++) [self setBuffer:b[k] offset:o[k] attributeStride:s ? s[k] : 0 atIndex:r.location + k];
}
- (void)setBytes:(const void *)bytes length:(NSUInteger)len attributeStride:(NSUInteger)s atIndex:(NSUInteger)i
{
    [self setBytes:bytes length:len atIndex:i]; set_stride(_strides, i, s);
}
- (BOOL)nvgPrepareDispatch
{
    if (!NVGMTLStageInIsDynamic(_pipeline)) return YES;
    NSError *e = nil;
    NVGMTLComputePipelineState *v = NVGMTLStageInVariant(_pipeline, _strides, &e);
    if (!v) {
        [_cb failEncoding:e ?: NVGMTLError(MTLCommandBufferErrorInvalidResource, @"stage-in variant could not be built")];
        return NO;
    }
    if (v != _variant) { [_cb keep:v]; _variant = v; nvg_compute_set_kernel(_c, v.kernel); }
    return YES;
}
- (void)setBuffers:(const id<MTLBuffer> __unsafe_unretained *)buffers offsets:(const NSUInteger *)offsets withRange:(NSRange)range
{
    for (NSUInteger i = 0; i < range.length; i++) [self setBuffer:buffers[i] offset:offsets[i] atIndex:range.location + i];
}
- (void)setBytes:(const void *)bytes length:(NSUInteger)length atIndex:(NSUInteger)index
{
    NVGMTLPassDumpBytes(self, 'k', index, bytes, length);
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
    if (![self nvgPrepareDispatch]) return;
    nvg_compute_dispatch_groups(_c, g, t);
}
- (void)dispatchThreads:(MTLSize)threads threadsPerThreadgroup:(MTLSize)tg
{
    uint32_t n[3] = { (uint32_t)threads.width, (uint32_t)threads.height, (uint32_t)threads.depth };
    uint32_t t[3] = { (uint32_t)tg.width, (uint32_t)tg.height, (uint32_t)tg.depth };
    if (![self nvgPrepareDispatch]) return;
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
/* stage-in (a kernel's [[stage_in]] fed by MTLStageInputOutputDescriptor, air2nvvm --stage-in): each thread fetches the
 * element of its thread_position_in_grid, so the region (which Metal uses to bound the grid the attributes cover) adds
 * nothing to what the dispatch already gives; it is taken, as the reference driver does, and logged once */
- (void)setStageInRegion:(MTLRegion)region
{
    static int said;
    if (!said++) NVGMTLLog("compute encoder: setStageInRegion (%lu,%lu %lux%lu): taken, the dispatch's grid is what is fetched",
                           (unsigned long)region.origin.x, (unsigned long)region.origin.y, (unsigned long)region.size.width, (unsigned long)region.size.height);
}
- (void)setStageInRegionWithIndirectBuffer:(id<MTLBuffer>)b indirectBufferOffset:(NSUInteger)o
{
    (void)b; (void)o;
    static int said;
    if (!said++) NVGMTLLog("compute encoder: setStageInRegionWithIndirectBuffer: taken, the dispatch's grid is what is fetched");
}
- (void)insertDebugSignpost:(NSString *)s { [_cb nvgSignpost:s]; }
- (void)pushDebugGroup:(NSString *)s { (void)s; }
- (void)popDebugGroup {}
- (void)endEncoding
{
    nvg_compute_end(_c);
    [_cb endEncoder:self];
    NVGMTLPassDumpEnd(_cb, self, "compute");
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
- (id<MTLCommandBuffer>)commandBuffer { return _cb; }   /* the encoder's command buffer (C-120: engines ask it) */
- (id<MTLDevice>)device { return _cb.device; }
- (void)copyFromBuffer:(id<MTLBuffer>)src sourceOffset:(NSUInteger)so toBuffer:(id<MTLBuffer>)dst destinationOffset:(NSUInteger)dof
                  size:(NSUInteger)size
{
    [_cb keep:src]; [_cb keep:dst];
    NVGMTL_TRACE(_cb, @"copyBuffer %lu+%lu->%lu+%lu (%lu/%lu B)", (unsigned long)so, (unsigned long)size, (unsigned long)dof,
                 (unsigned long)size, (unsigned long)src.length, (unsigned long)dst.length);
    nvg_blit_copy_buffer(_cb.cmd, ((NVGMTLBuffer *)src).core, so, ((NVGMTLBuffer *)dst).core, dof, size);
}
- (void)fillBuffer:(id<MTLBuffer>)buffer range:(NSRange)range value:(uint8_t)value
{
    [_cb keep:buffer];
    NVGMTL_TRACE(_cb, @"fillBuffer %lu+%lu of %lu", (unsigned long)range.location, (unsigned long)range.length, (unsigned long)buffer.length);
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
/* NVG_HANG_TRACE=1 (or =<process name>): every command buffer keeps the encoders and pipelines it recorded (the first 48); one that has not
 * completed 2 s after its commit is logged with them. That names the
 * work of a GPU hang (Xid 109 CTX SWITCH TIMEOUT) in any app. Off: nothing is kept. */
BOOL NVGMTLHangTrace(void)
{
    static int on = -1;
    /* "1": every process; otherwise the name of the one process to trace (getprogname, "No Man's Sky"), so the line can
     * sit in /Users/Shared/xnu-nvg/env.txt without tracing WindowServer */
    if (on < 0) { const char *e = getenv("NVG_HANG_TRACE"); on = e && (!strcmp(e, "1") || !strcmp(e, getprogname())); }
    return on == 1;
}

/* A synchronization notification (MetalFX registers one): the SPI's own shape on macOS 26, read from Apple's
 * _MTLCommandBuffer: the block gets the command buffer and what is being synchronized; YES means it is done with it */
typedef struct { int32_t type; uint64_t scope; const void *resources; uint64_t count; } NVGMTLSyncInfo;
typedef BOOL (^NVGMTLSyncBlock)(id<MTLCommandBuffer>, const NVGMTLSyncInfo *);
enum { NVGMTL_SYNC_COMMIT = 2, NVGMTL_SYNC_DEALLOC = 3 };   /* both end every notification */

@implementation NVGMTLCommandBuffer {
    NSMutableArray<NVGMTLSyncBlock> *_sync;   /* in registration order; under _hlock */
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
    /* guards _committed and the handler arrays. Never @synchronized(self): an app may hold the command buffer's own
     * monitor while it waits for it (Unity: @synchronized(cb) { addCompletedHandler; commit; waitUntilCompleted }),
     * and the submit and completion threads take this lock, so the wait never ended (Angry Birds, black window). */
    os_unfair_lock _hlock;
    NSMutableArray *_residency;   /* useResidencySet(s): pinned at commit with the queue's sets */
    NSMutableArray<NSString *> *_trace;   /* NVG_HANG_TRACE=1: encoders and pipelines, in order (nvgTrace:) */
    NSUInteger _traced;
}
@synthesize label = _label;

- (instancetype)initWithQueue:(NVGMTLCommandQueue *)queue device:(NVGMTLDevice *)device cq:(struct nvg_cq *)cq retained:(BOOL)retained
{
    if (!(self = [super init])) return nil;
    _device = device; _queue = queue; _retained = retained;
    [device nvgRecoverIfLost];   /* B5: a device a fault ended is rebuilt before anything is recorded on it */
    if (!(_nvcmd = nvg_cmd_create(device.core, cq))) { NVGMTLLog("command buffer: the queue refused (no memory)"); return nil; }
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
    if (_sync.count) [self executeSynchronizationNotifications:NVGMTL_SYNC_DEALLOC];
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
- (void)abandonEncoding:(NSError *)error
{
    [self failEncoding:error];
    if (_nvcmd) nvg_cmd_abandon(_nvcmd, error.localizedDescription.UTF8String);
}
- (void)nvgSignpost:(NSString *)s
{
    NVGMTLEncoderInfo *i = [self openInfo];
    if (i && s) [i.signposts addObject:[s copy]];
}
- (NVGMTLDevice *)nvgDevice { return _device; }
NSString *NVGMTLTraceWords(const void *p, NSUInteger n)
{
    if (!p) return @"(no contents)";
    NSMutableString *m = [NSMutableString new];
    for (NSUInteger k = 0; k + 8 <= n && k < 128; k += 8) {
        uint64_t v; memcpy(&v, (const uint8_t *)p + k, 8);
        [m appendFormat:@"%s%lu:%llx", k ? " " : "", (unsigned long)k, (unsigned long long)v];
    }
    return m;
}
- (void)nvgTrace:(NSString *)what
{
    if (!NVGMTLHangTrace() || !what) return;
    if (!_trace) _trace = [NSMutableArray new];
    if (_trace.count < 96) [_trace addObject:what];
    _traced++;
}
- (void)nvgHangCheck
{
    if (!NVGMTLHangTrace()) return;
    NSString *label = _label ?: @"(no label)";
    NSArray *trace = [_trace copy];
    NSUInteger n = _traced;
    NVGMTLCommandBuffer *me = self;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 2 * NSEC_PER_SEC), dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
        if (me.status >= MTLCommandBufferStatusCompleted) return;
        NVGMTLLog("hang trace: command buffer %s %p (status %ld) not completed 2 s after commit; %lu entries%s", label.UTF8String,
                  (__bridge void *)me, (long)me.status, (unsigned long)n, n > trace.count ? " (first 96)" : "");
        NSUInteger k = 0;   /* one line each: a log line is cut past about 1 KiB */
        for (NSString *e in trace) NVGMTLLog("hang trace: %p #%lu %s", (__bridge void *)me, (unsigned long)k++, e.UTF8String);
    });
}
- (BOOL)beginEncoder:(id)encoder
{
    if (_committed || _encoder) {
        NVGMTLLog("an encoder was asked for while %s", _committed ? "the command buffer is committed" : "another encoder is open");
        return NO;
    }
    _encoder = encoder;
    if (NVGMTLHangTrace()) {
        NSString *l = [encoder respondsToSelector:@selector(label)] ? [encoder label] : nil;
        [self nvgTrace:[NSString stringWithFormat:@"%s%s%@", object_getClassName(encoder) + 6, l ? ":" : "", l ?: @""]];
    }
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
    return NVGMTLNewResourceStateEncoder(self);   /* its mapping calls are taken and logged, its fences kept (NVGMTLProtocolGaps.m) */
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
- (void)addSynchronizationNotification:(NVGMTLSyncBlock)block
{
    NVGMTLSyncBlock h = [block copy];
    if (!h) return;
    os_unfair_lock_lock(&_hlock);
    if (!_sync) _sync = [NSMutableArray new];
    [_sync addObject:h];
    os_unfair_lock_unlock(&_hlock);
}
- (void)executeSynchronizationNotifications:(int)type
{
    os_unfair_lock_lock(&_hlock);
    NSArray<NVGMTLSyncBlock> *now = [_sync copy];
    os_unfair_lock_unlock(&_hlock);
    const NVGMTLSyncInfo info = { type, 0, NULL, 0 };
    for (NVGMTLSyncBlock h in now) {   /* outside the lock: a block encodes into this command buffer */
        if (!h(self, &info) && type != NVGMTL_SYNC_COMMIT && type != NVGMTL_SYNC_DEALLOC) continue;
        os_unfair_lock_lock(&_hlock);
        [_sync removeObjectIdenticalTo:h];
        os_unfair_lock_unlock(&_hlock);
    }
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
static void log_cb_failure(const char *why, NSString *label);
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
    NVGMTLCommandBuffer *me = (__bridge_transfer NVGMTLCommandBuffer *)ctx;   /* the reference commit took */
    if (nvg_cb_status(cb) == NVG_CB_ERROR)
        log_cb_failure(nvg_cb_error(cb) == VK_ERROR_DEVICE_LOST ? "device lost (GPU fault): command buffer completes as device removed"
                                                                : "the GPU or the queue failed it (status Error)", me->_label);
    dispatch_queue_t q = [me->_queue nvgCompletionQueue];
    NSArray *hs = take_handlers(me, me->_completed);
    if (!q) { for (MTLCommandBufferHandler h in hs) h(me); [me->_kept removeAllObjects]; return; }
    dispatch_async(q, ^{ for (MTLCommandBufferHandler h in hs) h(me); [me->_kept removeAllObjects]; });
}

/* A command buffer that ends in an error was silent: nvg_cmd_fail only kept its text (K1 13-dic, a full-screen game
 * composed black by WindowServer with no line in its log). Each distinct reason is said once per process (the text
 * up to its first digit, so sizes and ids do not make new reasons), and the count at 1, 2, 4, ... and every 1024th. */
static void log_cb_failure(const char *why, NSString *label)
{
    static os_unfair_lock lk = OS_UNFAIR_LOCK_INIT;
    static uint64_t seen[64]; static unsigned nseen; static uint64_t total;
    uint64_t h = 1469598103934665603ull;
    for (const char *c = why ? why : ""; *c && !(*c >= '0' && *c <= '9'); c++) h = (h ^ (uint8_t)*c) * 1099511628211ull;
    os_unfair_lock_lock(&lk);
    const uint64_t n = ++total;
    int fresh = 1;
    for (unsigned i = 0; i < nseen; i++) if (seen[i] == h) { fresh = 0; break; }
    if (fresh && nseen < 64) seen[nseen++] = h; else if (fresh) fresh = 0;
    os_unfair_lock_unlock(&lk);
    if (fresh || !(n & (n - 1)) || !(n % 1024))
        NVGMTLLog("command buffer %s failed (%llu so far in this process): %s", label.UTF8String ?: "", (unsigned long long)n, why ? why : "?");
}

- (void)enqueue { if (!_committed) nvg_cb_enqueue(_cb); }
- (void)useResidencySet:(id<MTLResidencySet>)set
{
    if (!set) return;
    if (!_residency) _residency = [NSMutableArray new];
    [_residency addObject:set];
}
- (void)useResidencySets:(const id<MTLResidencySet> __unsafe_unretained *)sets count:(NSUInteger)n
{
    for (NSUInteger i = 0; sets && i < n; i++) [self useResidencySet:sets[i]];
}
- (void)commit
{
    /* before it counts as committed: a notification may still encode (Apple's commit runs them there) */
    if (_sync.count) [self executeSynchronizationNotifications:NVGMTL_SYNC_COMMIT];
    os_unfair_lock_lock(&_hlock);
    BOOL again = _committed;
    _committed = YES;
    os_unfair_lock_unlock(&_hlock);
    if (again) { NVGMTLLog("commit of a committed command buffer"); return; }
    if (_encoder) { NVGMTLLog("commit with an open encoder: ended"); [_encoder endEncoding]; }
    nvg_cmd_commit_hooks(_nvcmd);   /* the packages' last work before submission (a failure is the command buffer's error) */
    NVGMTLBridgeCommit(self, _nvcmd);   /* shared events signaled after the CPU route's copies out (audit 14-dic) */
    if (nvg_cmd_error(_nvcmd) && !_encodeError)
        _encodeError = NVGMTLError(MTLCommandBufferErrorInvalidResource, @"command buffer %@: %s", _label ?: @"", nvg_cmd_error_text(_nvcmd));
    if (_encodeError)
        log_cb_failure(nvg_cmd_error(_nvcmd) ? nvg_cmd_error_text(_nvcmd) : _encodeError.localizedDescription.UTF8String, _label);
    nvg_cb_on_scheduled(_cb, on_scheduled, (__bridge void *)self);
    nvg_cb_on_completed(_cb, on_completed, (__bridge_retained void *)self);
    [self nvgHangCheck];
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
    if (nvg_cb_status(_cb) == NVG_CB_ERROR) {
        /* A lost Vulkan device (a GPU fault, Xid, that ended this process's channel) is Metal's "device removed", as
         * Apple's drivers report it; anything else the driver failed is internal. */
        int vr = nvg_cb_error(_cb);
        BOOL lost = vr == VK_ERROR_DEVICE_LOST;
        NSString *d = lost ? @"the GPU device was lost (a GPU fault ended this process's channel; see the kernel log for the Xid)"
                           : [NSString stringWithFormat:@"the driver reported %d", vr];
        return [self withInfos:[NSError errorWithDomain:MTLCommandBufferErrorDomain
                                                   code:lost ? MTLCommandBufferErrorDeviceRemoved : MTLCommandBufferErrorInternal
                                               userInfo:@{ NSLocalizedDescriptionKey: d }]
                        driver:YES];
    }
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
    NSArray *_residencySets;   /* addResidencySet(s): every command buffer of the queue uses them (under _qlock) */
}
@synthesize label = _label;
- (NSArray *)nvgResidencySets
{
    os_unfair_lock_lock(&_qlock); NSArray *r = _residencySets; os_unfair_lock_unlock(&_qlock); return r;
}
- (void)addResidencySet:(id<MTLResidencySet>)set { if (set) [self addResidencySets:&set count:1]; }
- (void)addResidencySets:(const id<MTLResidencySet> __unsafe_unretained *)sets count:(NSUInteger)n
{
    os_unfair_lock_lock(&_qlock);
    NSMutableArray *m = _residencySets ? [_residencySets mutableCopy] : [NSMutableArray new];
    for (NSUInteger i = 0; sets && i < n; i++) if (sets[i] && ![m containsObject:sets[i]]) [m addObject:sets[i]];
    _residencySets = [m copy];
    os_unfair_lock_unlock(&_qlock);
}
- (void)removeResidencySet:(id<MTLResidencySet>)set { if (set) [self removeResidencySets:&set count:1]; }
- (void)removeResidencySets:(const id<MTLResidencySet> __unsafe_unretained *)sets count:(NSUInteger)n
{
    os_unfair_lock_lock(&_qlock);
    NSMutableArray *m = [_residencySets mutableCopy];
    for (NSUInteger i = 0; sets && i < n; i++) [m removeObjectIdenticalTo:sets[i]];
    _residencySets = [m copy];
    os_unfair_lock_unlock(&_qlock);
}
- (instancetype)initWithDevice:(NVGMTLDevice *)device maxCommandBufferCount:(NSUInteger)n
{
    if (!(self = [super init])) return nil;
    _device = device;
    _maxCommandBufferCount = n ? n : 64;   /* nvg_cq_create's own default for 0 */
    /* the logical queue is made with the first command buffer: a process that only makes its queue (Core Animation in
     * every UI process does) opens no Vulkan device for it (NVGMTLDevice -core, lazy device) */
    if (!device.coreOpen) return self;
    return [self nvgCQ] ? self : nil;
}
/* the logical queue, made once (under _qlock: the first command buffers of two threads make one) */
- (struct nvg_cq *)nvgCQ
{
    os_unfair_lock_lock(&_qlock);
    struct nvg_cq *q = _cq;
    os_unfair_lock_unlock(&_qlock);
    if (q) return q;
    struct nvg_device *core = _device.core;   /* opens the device outside the lock: it may take a while */
    if (!core) return NULL;
    VkResult r = VK_SUCCESS;
    struct nvg_cq *made = nvg_cq_create(nvg_device_queue(core), (uint32_t)MIN(_maxCommandBufferCount, (NSUInteger)UINT32_MAX), &r);
    if (!made) { NVGMTLLog("command queue: %d", r); return NULL; }
    os_unfair_lock_lock(&_qlock);
    if (!_cq) { _cq = made; made = NULL; }
    q = _cq;
    os_unfair_lock_unlock(&_qlock);
    if (made) nvg_cq_destroy(made);   /* another thread made it first */
    return q;
}
- (void)dealloc { if (_cq) nvg_cq_destroy(_cq); }   /* every command buffer holds the queue until it completed */
- (id<MTLDevice>)device { return _device; }
- (id<MTLCommandBuffer>)commandBuffer
{
    struct nvg_cq *cq = [self nvgCQ];
    return cq ? [[NVGMTLCommandBuffer alloc] initWithQueue:self device:_device cq:cq retained:YES] : nil;
}
- (id<MTLCommandBuffer>)commandBufferWithUnretainedReferences
{
    struct nvg_cq *cq = [self nvgCQ];
    return cq ? [[NVGMTLCommandBuffer alloc] initWithQueue:self device:_device cq:cq retained:NO] : nil;
}
- (id<MTLCommandBuffer>)commandBufferWithDescriptor:(MTLCommandBufferDescriptor *)d
{
    struct nvg_cq *cq = [self nvgCQ];
    NVGMTLCommandBuffer *cb = cq ? [[NVGMTLCommandBuffer alloc] initWithQueue:self device:_device cq:cq retained:d.retainedReferences] : nil;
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
#import <objc/runtime.h>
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
