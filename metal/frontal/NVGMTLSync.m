/* SPDX-License-Identifier: Apache-2.0 */
/* NVGMetal frontal, package "sincronización": fences, events and shared events, GPU and kernel times, sampleTimestamps
 * and the timestamp counter set. The work is nvg-core's (metal/core/nvg_sync.h, nvg_queue.h); this file translates
 * Metal's objects and calls. What NVGMetal cannot honour fails visibly:
 *  - newSharedEventHandle / newSharedEventWithHandle: return nil with the reason logged. nvg-core exports and imports
 *    the event's payload (OPAQUE_FD), but an MTLSharedEventHandle is Apple's class with a private encoding (a Mach
 *    port, sent over XPC) and the fd must travel between processes through the kernel (metal/docs/04 §4.5): both are
 *    open, so no handle is made up.
 *  - counters: only the "timestamp" set, at dispatch, blit and draw boundaries (stage boundaries would come with the
 *    pass descriptors' sample buffer attachments, which the render pass refuses).
 *  - render encoder fences and counter samples (package Angry Birds): the draws before them end their segment
 *    (nvg_render_break), the barrier or the timestamp goes into the primary command buffer between two parts of the
 *    pass, which goes on with its attachments loaded. Correct for any order of calls; a wait or a sample in the middle
 *    of a pass costs one more begin/end of the pass on the GPU.
 *  - an event or fence of another device or class ends the command buffer in error with the reason. */
#import "NVGMTLInternal.h"
#import <objc/runtime.h>
#include "nvg_sync.h"
#import "NVGMTLRender.h"
#include "nvg_render.h"

/* ==== fences ======================================================================================================== */
@interface NVGMTLFence ()
- (struct nvg_fence *)nvgFence;
@end
@implementation NVGMTLFence {
    __weak id<MTLDevice> _device;
    NSString *_label;
    struct nvg_fence _f;
}
@synthesize label = _label;
- (instancetype)initWithDevice:(id<MTLDevice>)device
{
    if ((self = [super init])) { _device = device; atomic_init(&_f.stages, 0); atomic_init(&_f.updated, 0); }
    return self;
}
- (id<MTLDevice>)device { return _device; }
- (struct nvg_fence *)nvgFence { return &_f; }
@end

/* the fence's nvg-core state, or NULL for a fence that is not NVGMetal's (the render package uses this too) */
struct nvg_fence *NVGMTLFenceCore(id<MTLFence> fence)
{
    return [(id)fence isKindOfClass:[NVGMTLFence class]] ? [(NVGMTLFence *)fence nvgFence] : NULL;
}

static void fence_wait(struct nvg_cmd *c, NVGMTLCommandBuffer *cb, id<MTLFence> fence, VkPipelineStageFlags2 before)
{
    struct nvg_fence *f = NVGMTLFenceCore(fence);
    if (!c) { NVGMTLLog("waitForFence: outside a command buffer being encoded"); return; }
    if (!f || fence.device != cb.device) {
        [cb failEncoding:NVGMTLError(MTLCommandBufferErrorInvalidResource, @"waitForFence: a fence of another device")];
        return;
    }
    nvg_cmd_fence_wait(c, f, before);                     /* a failure is recorded in the command buffer */
}
static void fence_update(NVGMTLCommandBuffer *cb, id<MTLFence> fence, VkPipelineStageFlags2 after)
{
    struct nvg_fence *f = NVGMTLFenceCore(fence);
    if (!f || fence.device != cb.device) {
        [cb failEncoding:NVGMTLError(MTLCommandBufferErrorInvalidResource, @"updateFence: a fence of another device")];
        return;
    }
    nvg_fence_update(f, after);
}

/* ==== events ======================================================================================================== */
@interface NVGMTLEvent : NSObject <MTLEvent>
- (instancetype)initWithDevice:(NVGMTLDevice *)device event:(struct nvg_event *)e;
@property (nonatomic, readonly) struct nvg_event *core;
@end
@implementation NVGMTLEvent {
    __weak NVGMTLDevice *_device;
    struct nvg_event *_e;
    NSString *_label;
}
@synthesize label = _label;
- (instancetype)initWithDevice:(NVGMTLDevice *)device event:(struct nvg_event *)e
{
    if (!(self = [super init])) { nvg_event_release(e); return nil; }
    _device = device; _e = e;
    return self;
}
- (void)dealloc { nvg_event_release(_e); }         /* command buffers and listeners keep their own references */
- (struct nvg_event *)core { return _e; }
- (id<MTLDevice>)device { return _device; }
@end

/* one notifyListener: request, until it runs */
@interface NVGMTLEventNote : NSObject
@property (nonatomic, strong) id<MTLSharedEvent> event;
@property (nonatomic, strong) MTLSharedEventListener *listener;
@property (nonatomic, copy) MTLSharedEventNotificationBlock block;
@end
@implementation NVGMTLEventNote
@end

static void note_fire(void *ctx, int status)
{
    NVGMTLEventNote *n = (__bridge_transfer NVGMTLEventNote *)ctx;
    if (status) return;                  /* device lost or gone first: Metal never runs it, nor does NVGMetal */
    id<MTLSharedEvent> ev = n.event;
    MTLSharedEventNotificationBlock block = n.block;
    dispatch_queue_t q = n.listener.dispatchQueue ?: dispatch_get_global_queue(QOS_CLASS_DEFAULT, 0);
    dispatch_async(q, ^{ block(ev, ev.signaledValue); });
}

@interface NVGMTLSharedEvent : NVGMTLEvent <MTLSharedEvent>
@end
@implementation NVGMTLSharedEvent
- (uint64_t)signaledValue
{
    VkResult r = VK_SUCCESS;
    uint64_t v = nvg_event_value(self.core, &r);
    if (r != VK_SUCCESS) NVGMTLLog("signaledValue: the driver reported %d", r);
    return v;
}
- (void)setSignaledValue:(uint64_t)value
{
    int r = nvg_event_set_value(self.core, value);
    if (r < 0) NVGMTLLog("setSignaledValue %llu: the driver reported %d", (unsigned long long)value, r);
}
- (BOOL)waitUntilSignaledValue:(uint64_t)value timeoutMS:(uint64_t)ms
{
    uint64_t ns = ms > UINT64_MAX / 1000000ull ? UINT64_MAX : ms * 1000000ull;
    int r = nvg_event_wait(self.core, value, ns);
    if (r < 0) NVGMTLLog("waitUntilSignaledValue %llu: the driver reported %d", (unsigned long long)value, r);
    return r == 0;
}
- (void)notifyListener:(MTLSharedEventListener *)listener atValue:(uint64_t)value block:(MTLSharedEventNotificationBlock)block
{
    if (!block) return;
    NVGMTLEventNote *n = [NVGMTLEventNote new];
    n.event = self; n.listener = listener; n.block = block;
    void *ctx = (__bridge_retained void *)n;
    if (nvg_event_notify(self.core, value, note_fire, ctx)) {
        (void)(__bridge_transfer NVGMTLEventNote *)ctx;
        NVGMTLLog("notifyListener at %llu: not registered (no memory or the queue's watcher is missing)", (unsigned long long)value);
    }
}
- (MTLSharedEventHandle *)newSharedEventHandle
{
    NVGMTLLog("newSharedEventHandle: not offered yet (the payload exports as an fd, %s; Apple's handle encoding and "
              "the kernel's transfer between processes are open)", nvg_event_exportable(self.core) ? "exportable" : "not exportable");
    return nil;
}
@end

/* ==== counters: the "timestamp" set ================================================================================== */
@interface NVGMTLCounter : NSObject <MTLCounter>
@end
@implementation NVGMTLCounter
- (NSString *)name { return MTLCommonCounterTimestamp; }
@end
@interface NVGMTLCounterSet : NSObject <MTLCounterSet>
@end
@implementation NVGMTLCounterSet {
    NSArray<id<MTLCounter>> *_counters;
}
- (instancetype)init { if ((self = [super init])) _counters = @[ [NVGMTLCounter new] ]; return self; }
- (NSString *)name { return MTLCommonCounterSetTimestamp; }
- (NSArray<id<MTLCounter>> *)counters { return _counters; }
@end

@interface NVGMTLCounterSampleBuffer : NSObject <MTLCounterSampleBuffer>
- (instancetype)initWithDevice:(NVGMTLDevice *)device buffer:(struct nvg_counter_buffer *)b descriptor:(MTLCounterSampleBufferDescriptor *)desc;
@property (nonatomic, readonly) struct nvg_counter_buffer *core;
@end
@implementation NVGMTLCounterSampleBuffer {
    NVGMTLDevice *_device;
    struct nvg_counter_buffer *_b;
    NSString *_label;
    MTLStorageMode _storage;
}
- (instancetype)initWithDevice:(NVGMTLDevice *)device buffer:(struct nvg_counter_buffer *)b descriptor:(MTLCounterSampleBufferDescriptor *)desc
{
    if (!(self = [super init])) { nvg_counter_buffer_destroy(device.core, b); return nil; }
    _device = device; _b = b; _label = [desc.label copy]; _storage = desc.storageMode;
    return self;
}
- (void)dealloc { nvg_counter_buffer_destroy(_device.core, _b); }   /* after the GPU is done with it */
- (struct nvg_counter_buffer *)core { return _b; }
- (id<MTLDevice>)device { return _device; }
- (NSString *)label { return _label; }
- (NSUInteger)sampleCount { return nvg_counter_buffer_count(_b); }
- (NSData *)resolveCounterRange:(NSRange)range
{
    if (_storage != MTLStorageModeShared) { NVGMTLLog("resolveCounterRange: a Private sample buffer resolves only on the GPU"); return nil; }
    if (range.location > self.sampleCount || range.length > self.sampleCount - range.location) {
        NVGMTLLog("resolveCounterRange: range %lu+%lu of %lu", (unsigned long)range.location, (unsigned long)range.length,
                  (unsigned long)self.sampleCount);
        return nil;
    }
    NSMutableData *d = [NSMutableData dataWithLength:range.length * sizeof(MTLCounterResultTimestamp)];
    int r = nvg_counter_buffer_read(_device.core, _b, (uint32_t)range.location, (uint32_t)range.length, d.mutableBytes);
    if (r) { NVGMTLLog("resolveCounterRange: the driver reported %d", r); return nil; }
    return d;
}
@end

static struct nvg_counter_buffer *sample_core(NVGMTLCommandBuffer *cb, id<MTLCounterSampleBuffer> sb)
{
    if (![(id)sb isKindOfClass:[NVGMTLCounterSampleBuffer class]] || sb.device != cb.device) {
        [cb failEncoding:NVGMTLError(MTLCommandBufferErrorInvalidResource, @"a counter sample buffer of another device")];
        return NULL;
    }
    return ((NVGMTLCounterSampleBuffer *)sb).core;
}

/* ==== device ======================================================================================================== */
@implementation NVGMTLDevice (Sync)
- (id<MTLFence>)newFence { return [[NVGMTLFence alloc] initWithDevice:self]; }
- (id<MTLEvent>)newEvent
{
    char why[160];
    struct nvg_event *e = nvg_event_create(self.core, 0, why, sizeof why);
    if (!e) { NVGMTLLog("newEvent: %s", why); return nil; }
    return [[NVGMTLEvent alloc] initWithDevice:self event:e];
}
- (id<MTLSharedEvent>)newSharedEvent
{
    char why[160];
    struct nvg_event *e = nvg_event_create(self.core, NVG_EVENT_SHARED, why, sizeof why);
    if (!e) { NVGMTLLog("newSharedEvent: %s", why); return nil; }
    return [[NVGMTLSharedEvent alloc] initWithDevice:self event:e];
}
- (id<MTLSharedEvent>)newSharedEventWithHandle:(MTLSharedEventHandle *)handle
{
    NVGMTLLog("newSharedEventWithHandle (%s): not offered yet (Apple's handle encoding and the kernel's transfer between "
              "processes are open)", handle.label.UTF8String ?: "no label");
    return nil;
}
- (BOOL)nvgTimestamps
{
    struct nvg_sync_clock clk;
    nvg_sync_clock(self.core, &clk);
    return clk.timestamps;
}
- (BOOL)supportsCounterSampling:(MTLCounterSamplingPoint)p
{
    return (p == MTLCounterSamplingPointAtDispatchBoundary || p == MTLCounterSamplingPointAtBlitBoundary ||
            p == MTLCounterSamplingPointAtDrawBoundary) && [self nvgTimestamps];
}
- (NSArray<id<MTLCounterSet>> *)counterSets
{
    static NVGMTLCounterSet *set; static dispatch_once_t once;
    dispatch_once(&once, ^{ set = [NVGMTLCounterSet new]; });
    return [self nvgTimestamps] ? @[ set ] : @[];
}
- (id<MTLCounterSampleBuffer>)newCounterSampleBufferWithDescriptor:(MTLCounterSampleBufferDescriptor *)desc error:(NSError **)error
{
    NSString *why = nil;
    if (![(id)desc.counterSet isKindOfClass:[NVGMTLCounterSet class]]) why = @"the counter set is not this device's";
    else if (desc.storageMode != MTLStorageModeShared && desc.storageMode != MTLStorageModePrivate) why = @"storage mode";
    else if (!desc.sampleCount || desc.sampleCount > (1u << 20)) why = [NSString stringWithFormat:@"sampleCount %lu", (unsigned long)desc.sampleCount];
    char w[160] = "";
    struct nvg_counter_buffer *b = why ? NULL : nvg_counter_buffer_create(self.core, (uint32_t)desc.sampleCount, w, sizeof w);
    if (!b) {
        if (!why) why = [NSString stringWithUTF8String:w];
        NVGMTLLog("newCounterSampleBuffer: %s", why.UTF8String);
        if (error) *error = [NSError errorWithDomain:MTLCounterErrorDomain code:MTLCounterSampleBufferErrorInvalid
                                            userInfo:@{ NSLocalizedDescriptionKey: why }];
        return nil;
    }
    return [[NVGMTLCounterSampleBuffer alloc] initWithDevice:self buffer:b descriptor:desc];
}
- (void)sampleTimestamps:(MTLTimestamp *)cpu gpuTimestamp:(MTLTimestamp *)gpu
{
    uint64_t c = 0, g = 0;
    if (nvg_sync_sample_timestamps(self.core, &c, &g)) {
        static dispatch_once_t once;
        dispatch_once(&once, ^{ NVGMTLLog("sampleTimestamps: no calibrated GPU clock on this device (0 is reported)"); });
        c = g = 0;
    }
    if (cpu) *cpu = c;
    if (gpu) *gpu = g;
}
@end

/* ==== encoders ====================================================================================================== */
@implementation NVGMTLComputeCommandEncoder (Sync)
- (void)updateFence:(id<MTLFence>)fence { fence_update(self.nvgCommandBuffer, fence, NVG_STAGES_COMPUTE); }
- (void)waitForFence:(id<MTLFence>)fence { fence_wait(self.core, self.nvgCommandBuffer, fence, NVG_STAGES_COMPUTE); }
- (void)sampleCountersInBuffer:(id<MTLCounterSampleBuffer>)sb atSampleIndex:(NSUInteger)index withBarrier:(BOOL)barrier
{
    struct nvg_counter_buffer *b = sample_core(self.nvgCommandBuffer, sb);
    if (b) nvg_cmd_sample_counter(self.core, b, (uint32_t)MIN(index, (NSUInteger)UINT32_MAX), barrier);
}
@end

/* inside a render pass: the draws so far run first (their segment ends), then the barrier or the timestamp in the
 * primary command buffer, then the rest of the pass (nvg_render_break). No mesh stages: the device has none enabled. */
@implementation NVGMTLRenderCommandEncoder (Sync)
- (void)updateFence:(id<MTLFence>)fence afterStages:(MTLRenderStages)stages
{
    fence_update(self.nvgCommandBuffer, fence, nvg_render_stages((uint32_t)stages, 0));
}
- (void)waitForFence:(id<MTLFence>)fence beforeStages:(MTLRenderStages)stages
{
    NVGMTLCommandBuffer *cb = self.nvgCommandBuffer;
    if (!NVGMTLFenceCore(fence) || fence.device != cb.device) {
        [cb failEncoding:NVGMTLError(MTLCommandBufferErrorInvalidResource, @"waitForFence:beforeStages: a fence of another device")];
        return;
    }
    if (nvg_render_break(self.core, "waitForFence:beforeStages:")) return;   /* the error is the command buffer's */
    fence_wait(self.core, cb, fence, nvg_render_stages((uint32_t)stages, 0));
}
- (void)sampleCountersInBuffer:(id<MTLCounterSampleBuffer>)sb atSampleIndex:(NSUInteger)index withBarrier:(BOOL)barrier
{
    struct nvg_counter_buffer *b = sample_core(self.nvgCommandBuffer, sb);
    if (!b || nvg_render_break(self.core, "sampleCountersInBuffer:atSampleIndex:withBarrier:")) return;
    [self.nvgCommandBuffer keep:sb];
    nvg_cmd_sample_counter(self.core, b, (uint32_t)MIN(index, (NSUInteger)UINT32_MAX), barrier);
}
@end

@implementation NVGMTLBlitCommandEncoder (Sync)
- (void)updateFence:(id<MTLFence>)fence { fence_update(self.nvgCommandBuffer, fence, NVG_STAGES_BLIT); }
- (void)waitForFence:(id<MTLFence>)fence { fence_wait(self.core, self.nvgCommandBuffer, fence, NVG_STAGES_BLIT); }
- (void)sampleCountersInBuffer:(id<MTLCounterSampleBuffer>)sb atSampleIndex:(NSUInteger)index withBarrier:(BOOL)barrier
{
    struct nvg_counter_buffer *b = sample_core(self.nvgCommandBuffer, sb);
    if (b) nvg_cmd_sample_counter(self.core, b, (uint32_t)MIN(index, (NSUInteger)UINT32_MAX), barrier);
}
- (void)resolveCounters:(id<MTLCounterSampleBuffer>)sb inRange:(NSRange)range destinationBuffer:(id<MTLBuffer>)dst
      destinationOffset:(NSUInteger)offset
{
    NVGMTLCommandBuffer *cb = self.nvgCommandBuffer;
    struct nvg_counter_buffer *b = sample_core(cb, sb);
    if (!b) return;
    if (![(id)dst isKindOfClass:[NVGMTLBuffer class]]) {
        [cb failEncoding:NVGMTLError(MTLCommandBufferErrorInvalidResource, @"resolveCounters: a buffer of another device")];
        return;
    }
    [cb keep:sb]; [cb keep:dst];
    nvg_cmd_resolve_counters(self.core, b, (uint32_t)MIN(range.location, (NSUInteger)UINT32_MAX),
                             (uint32_t)MIN(range.length, (NSUInteger)UINT32_MAX), ((NVGMTLBuffer *)dst).core, offset);
}
@end

/* ==== command buffers =============================================================================================== */
/* no shader logging in NVGMetal (MTLCompileOptions.enableLogging is not offered): the container is always empty */
@interface NVGMTLLogContainer : NSObject <MTLLogContainer>
@end
@implementation NVGMTLLogContainer
- (NSUInteger)countByEnumeratingWithState:(NSFastEnumerationState *)state objects:(id __unsafe_unretained [])buffer count:(NSUInteger)len
{
    (void)buffer; (void)len;
    state->state = 1;
    state->mutationsPtr = &state->extra[0];
    return 0;
}
@end

static const char kErrorOptions = 0;

@implementation NVGMTLCommandBuffer (Sync)
- (void)nvgSetErrorOptions:(MTLCommandBufferErrorOption)options
{
    objc_setAssociatedObject(self, &kErrorOptions, @(options), OBJC_ASSOCIATION_RETAIN_NONATOMIC);
}
- (MTLCommandBufferErrorOption)errorOptions
{
    return (MTLCommandBufferErrorOption)[objc_getAssociatedObject(self, &kErrorOptions) unsignedIntegerValue];
}
- (id<MTLLogContainer>)logs
{
    static NVGMTLLogContainer *empty; static dispatch_once_t once;
    dispatch_once(&once, ^{ empty = [NVGMTLLogContainer new]; });
    return empty;
}
- (CFTimeInterval)kernelStartTime { double s, e; nvg_sync_kernel_times(self.queueCB, &s, &e); return s; }
- (CFTimeInterval)kernelEndTime { double s, e; nvg_sync_kernel_times(self.queueCB, &s, &e); return e; }
/* measured GPU timestamps on the host clock (CACurrentMediaTime's); 0 while not completed or not measured */
- (CFTimeInterval)GPUStartTime { double s = 0, e = 0; nvg_sync_gpu_times(self.nvgDevice.core, self.queueCB, &s, &e); return s; }
- (CFTimeInterval)GPUEndTime { double s = 0, e = 0; nvg_sync_gpu_times(self.nvgDevice.core, self.queueCB, &s, &e); return e; }

static struct nvg_event *event_core(NVGMTLCommandBuffer *cb, id<MTLEvent> event, const char *what)
{
    if (![(id)event isKindOfClass:[NVGMTLEvent class]] || event.device != cb.device) {
        [cb failEncoding:NVGMTLError(MTLCommandBufferErrorInvalidResource, @"%s: an event of another device", what)];
        return NULL;
    }
    if (!cb.cmd) { NVGMTLLog("%s after commit: ignored (Metal's rule)", what); return NULL; }
    return ((NVGMTLEvent *)event).core;
}
- (void)encodeWaitForEvent:(id<MTLEvent>)event value:(uint64_t)value
{
    struct nvg_event *e = event_core(self, event, "encodeWaitForEvent");
    if (e) nvg_cmd_wait_event(self.cmd, e, value);       /* a failure is recorded in the command buffer */
}
- (void)encodeSignalEvent:(id<MTLEvent>)event value:(uint64_t)value
{
    struct nvg_event *e = event_core(self, event, "encodeSignalEvent");
    if (e) nvg_cmd_signal_event(self.cmd, e, value);
}
@end
