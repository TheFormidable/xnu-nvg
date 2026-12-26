/* SPDX-License-Identifier: GPL-3.0-only */
/* NVGMetal frontal, package "sincronización": fences, events and shared events, GPU and kernel times, sampleTimestamps
 * and the timestamp counter set. The work is nvg-core's (metal/core/nvg_sync.h, nvg_queue.h); this file translates
 * Metal's objects and calls. What NVGMetal cannot honour fails visibly:
 *  - shared events are Apple's (_MTLSharedEvent, an IOSurfaceSharedEvent: a kernel object of IOSurfaceRoot, not of the
 *    GPU), made by Metal.framework's own newSharedEvent / newSharedEventWithHandle: / newSharedEventWithMachPort:, so
 *    handles, Mach ports, listeners and the CPU side work between processes as on any Mac. This is what CoreAnimation
 *    and WindowServer exchange: a drawable's IOSurface carries such events (IOSurfaceAppendTransaction), and SkyLight
 *    waits on and signals them on the compositor's command buffers (D6 census, metal/core/README-sync.md).
 *    encodeSignalEvent / encodeWaitForEvent on one of them are bridged through the host, never assumed: the signal
 *    is a timeline of NVGMetal's own whose completion the queue's watcher turns into setSignaledValue:; the wait is a
 *    timeline the command buffer waits for (held without stopping other queues), which the event's listener signals
 *    once the value is reached. MTLEvent (newEvent) stays a GPU-only timeline.
 *  - counters: only the "timestamp" set, at dispatch, blit and draw boundaries (stage boundaries would come with the
 *    pass descriptors' sample buffer attachments, which the render pass refuses).
 *  - render encoder fences and counter samples (package Angry Birds): the draws before them end their segment
 *    (nvg_render_break), the barrier or the timestamp goes into the primary command buffer between two parts of the
 *    pass, which goes on with its attachments loaded. Correct for any order of calls; a wait or a sample in the middle
 *    of a pass costs one more begin/end of the pass on the GPU.
 *  - an event or fence of another device or class ends the command buffer in error with the reason. */
#import "NVGMTLInternal.h"
#import <objc/runtime.h>
#include "nvg_live.h"
#include "nvg_sync.h"
#include "nvg_present.h"
#include <stdatomic.h>
#import "NVGMTLRayTracing.h"
#import "NVGMTLRender.h"
#include "nvg_render.h"

/* Metal.framework implements these in MTLIOAccelDevice's superclass (_MTLDevice): declared for [super ...] */
@interface MTLIOAccelDevice (NVGAppleSharedEvents)
- (id<MTLSharedEvent>)newSharedEvent;
- (id<MTLSharedEvent>)newSharedEventWithHandle:(MTLSharedEventHandle *)handle;
@end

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

/* ==== Apple's shared events: the bridge through the host =========================================================== */
static BOOL apple_shared(id<MTLEvent> ev)
{
    return ev && ![(id)ev isKindOfClass:[NVGMTLEvent class]] && [(id)ev conformsToProtocol:@protocol(MTLSharedEvent)];
}
static MTLSharedEventListener *bridge_listener(void)
{
    static MTLSharedEventListener *l; static dispatch_once_t once;
    dispatch_once(&once, ^{
        l = [[MTLSharedEventListener alloc] initWithDispatchQueue:dispatch_queue_create("nvgmetal.shared-event-bridge", NULL)];
    });
    return l;
}

/* one bridged signal: the Apple event and its value, until the command buffer's work before it completes */
@interface NVGMTLBridgeSignal : NSObject { @public _Atomic int deferred; struct nvg_event *internal; }
@property (nonatomic, strong) id<MTLSharedEvent> event;
@property (nonatomic) uint64_t value;
@end
@implementation NVGMTLBridgeSignal
@end
/* A bridged signal only raises the event. Signals that NVGMTLBridgeCommit moved after a command buffer's copies out
 * (P3) can land after a later command buffer's own signal on the same event (its work had no copies out and completed at
 * the GPU's point): setting the value as is moved the event back (N+1, then N), and WindowServer, which reads the newest
 * frame by the value, showed an older one again: progress bars that went back (boot Apple logo, QuickTime, K1 14-dic). */
static void bridge_set(id<MTLSharedEvent> ev, uint64_t v)
{
    @synchronized (ev) { if (ev.signaledValue < v) ev.signaledValue = v; }
}
/* Per event: how many signals wait for copies out, and the highest later signal held behind them. A later command
 * buffer's signal must not wake WindowServer before an earlier one's pixels are in the IOSurface (Metal orders the
 * signals of a queue): it is held until the deferred ones before it have fired. */
@interface NVGMTLBridgeOrder : NSObject { @public unsigned pending; uint64_t held; }
@end
@implementation NVGMTLBridgeOrder
@end
static char order_key;
static NVGMTLBridgeOrder *bridge_order(id<MTLSharedEvent> ev)
{
    @synchronized (ev) {
        NVGMTLBridgeOrder *o = objc_getAssociatedObject(ev, &order_key);
        if (!o) { o = [NVGMTLBridgeOrder new]; objc_setAssociatedObject(ev, &order_key, o, OBJC_ASSOCIATION_RETAIN_NONATOMIC); }
        return o;
    }
}
/* a signal at the GPU's point: held when deferred ones are pending on the event */
static void bridge_now(id<MTLSharedEvent> ev, uint64_t v)
{
    NVGMTLBridgeOrder *o = bridge_order(ev);
    @synchronized (o) {
        if (o->pending) { if (v > o->held) o->held = v; return; }
    }
    bridge_set(ev, v);
}
/* a deferred signal after its copies out: then whatever was held, once none is pending */
static void bridge_deferred_done(id<MTLSharedEvent> ev, uint64_t v)
{
    NVGMTLBridgeOrder *o = bridge_order(ev);
    uint64_t held = 0;
    @synchronized (o) {
        if (o->pending) o->pending--;
        if (!o->pending) { held = o->held; o->held = 0; }
    }
    bridge_set(ev, v);
    if (held) bridge_set(ev, held);
}
static void bridge_fire(void *ctx, int status)
{
    NVGMTLBridgeSignal *b = (__bridge_transfer NVGMTLBridgeSignal *)ctx;
    if (status) nvg_event_release(b->internal); else nvg_event_recycle(b->internal);   /* reached: for the next signal */
    if (atomic_load(&b->deferred)) return;      /* NVGMTLBridgeCommit moved it after the CPU route's copies out */
    if (status) {   /* the device was lost or destroyed before the work ran: the value is not signaled (as in Metal) */
        NVGMTLLog("encodeSignalEvent %llu on a shared event: not signaled, the work before it never completed",
                  (unsigned long long)b.value);
        return;
    }
    bridge_now(b.event, b.value);
}
static void bridge_remember(NVGMTLCommandBuffer *cb, NVGMTLBridgeSignal *b);   /* below, with NVGMTLBridgeCommit */
static void bridge_signal(NVGMTLCommandBuffer *cb, id<MTLSharedEvent> ev, uint64_t value)
{
    char why[160];
    uint64_t at = 0;
    struct nvg_event *t = nvg_event_transient(cb.nvgDevice.core, &at, why, sizeof why);
    if (!t) {
        [cb failEncoding:NVGMTLError(MTLCommandBufferErrorInternal, @"encodeSignalEvent on a shared event: %s", why)];
        return;
    }
    if (nvg_cmd_signal_event(cb.cmd, t, at)) { nvg_event_release(t); return; }   /* failure recorded in the buffer */
    NVGMTLBridgeSignal *b = [NVGMTLBridgeSignal new];
    b.event = ev; b.value = value;
    b->internal = t;
    bridge_remember(cb, b);
    void *ctx = (__bridge_retained void *)b;
    if (nvg_event_notify(t, at, bridge_fire, ctx)) {
        (void)(__bridge_transfer NVGMTLBridgeSignal *)ctx;
        nvg_event_release(t);
        [cb failEncoding:NVGMTLError(MTLCommandBufferErrorInternal, @"encodeSignalEvent on a shared event: the queue's "
                                                                     @"watcher did not take the notification")];
    }
}

/* The bridged signals of a command buffer, until its commit (NVGMTLBridgeCommit). */
static char bridge_key;
static void bridge_remember(NVGMTLCommandBuffer *cb, NVGMTLBridgeSignal *b)
{
    NSMutableArray *l = objc_getAssociatedObject(cb, &bridge_key);
    if (!l) { l = [NSMutableArray new]; objc_setAssociatedObject(cb, &bridge_key, l, OBJC_ASSOCIATION_RETAIN_NONATOMIC); }
    [l addObject:b];
}
static void bridge_after(void *ctx)
{
    NVGMTLBridgeSignal *b = (__bridge_transfer NVGMTLBridgeSignal *)ctx;
    bridge_deferred_done(b.event, b.value);
}
/* After the commit hooks, before submission: when the command buffer writes IOSurface planes by the CPU route (P3), the
 * pixels reach the plane's pages only after the GPU, on the completion thread. Another process (WindowServer) that waits
 * on the shared event must not be woken before that, or it reads the old pixels: every bridged signal of this command
 * buffer then fires after the copies out (nvg_present_after_out), as a drawable of a P3 texture does. Without copies
 * out the signals stay where they are (at the GPU's point of the signal). */
void NVGMTLBridgeCommit(NVGMTLCommandBuffer *cb, struct nvg_cmd *c)
{
    NSMutableArray *l = objc_getAssociatedObject(cb, &bridge_key);
    if (!l) return;
    objc_setAssociatedObject(cb, &bridge_key, nil, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    if (!c || !nvg_present_cpu_outs(c)) return;
    static struct nvg_live live;   /* NVG_BRIDGE_AFTER_P3=0 (nvg_live.h, live): the signals stay at the GPU's point */
    const int off = nvg_live_off(&live, "NVG_BRIDGE_AFTER_P3");
    if (off) return;
    for (NVGMTLBridgeSignal *b in l) {
        atomic_store(&b->deferred, 1);
        NVGMTLBridgeOrder *o = bridge_order(b.event);
        @synchronized (o) { o->pending++; }
        void *ctx = (__bridge_retained void *)b;
        if (nvg_present_after_out(c, bridge_after, ctx)) {   /* no memory: the signal stays at the GPU's point */
            (void)(__bridge_transfer NVGMTLBridgeSignal *)ctx;
            uint64_t held = 0;
            @synchronized (o) { if (o->pending) o->pending--; if (!o->pending) { held = o->held; o->held = 0; } }
            if (held) bridge_set(b.event, held);
            atomic_store(&b->deferred, 0);
        }
    }
}
static void bridge_wait(NVGMTLCommandBuffer *cb, id<MTLSharedEvent> ev, uint64_t value)
{
    if (ev.signaledValue >= value) return;       /* already there: nothing to wait for */
    NVGMTLDevice *dev = cb.nvgDevice;
    char why[160];
    uint64_t at = 0;
    struct nvg_event *w = nvg_event_transient(dev.core, &at, why, sizeof why);
    if (!w) {
        [cb failEncoding:NVGMTLError(MTLCommandBufferErrorInternal, @"encodeWaitForEvent on a shared event: %s", why)];
        return;
    }
    if (nvg_cmd_wait_event(cb.cmd, w, at)) { nvg_event_release(w); return; }
    /* the listener releases the wait; it keeps the device (and so the timeline) alive until the value comes */
    [ev notifyListener:bridge_listener() atValue:value block:^(id<MTLSharedEvent> e, uint64_t v) {
        (void)e; (void)v; (void)dev;
        int r = nvg_event_set_value(w, at);
        if (r) { NVGMTLLog("encodeWaitForEvent on a shared event: releasing the wait failed (%d)", r); nvg_event_release(w); }
        else nvg_event_recycle(w);
    }];
}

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

/* A render pass's sampleBufferAttachments (Unity names one on every pass, Angry Birds K1 12-dic: refusing the pass left
 * the game black). The samples are real GPU timestamps taken outside the pass: the start indices (vertex and fragment)
 * before it begins, after the work before it (barrier), and the end indices once it has ended. Stage boundaries inside
 * a pass are not sampled one by one (supportsCounterSampling: StageBoundary stays NO): each pair brackets the whole
 * pass, which contains both stages. MTLCounterDontSample skips its index. */
void NVGMTLSampleRenderPass(NVGMTLCommandBuffer *cb, MTLRenderPassDescriptor *d, BOOL atEnd)
{
    for (NSUInteger i = 0; i < 4; i++) {
        MTLRenderPassSampleBufferAttachmentDescriptor *a = d.sampleBufferAttachments[i];
        id<MTLCounterSampleBuffer> sb = a.sampleBuffer;
        if (!sb) continue;
        const NSUInteger idx[2] = { atEnd ? a.endOfVertexSampleIndex : a.startOfVertexSampleIndex,
                                    atEnd ? a.endOfFragmentSampleIndex : a.startOfFragmentSampleIndex };
        struct nvg_counter_buffer *b = NULL;
        for (int k = 0; k < 2; k++) {
            if (idx[k] == MTLCounterDontSample) continue;
            if (!b && !(b = sample_core(cb, sb))) return;
            [cb keep:sb];
            nvg_cmd_sample_counter(cb.cmd, b, (uint32_t)MIN(idx[k], (NSUInteger)UINT32_MAX), 1);
        }
    }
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
/* Apple's shared events (see the top of this file): Metal.framework's implementation, which does not touch the
 * accelerator. Spelled out so that the choice is explicit and a missing implementation is logged, never guessed. */
- (id<MTLSharedEvent>)newSharedEvent
{
    if (![MTLIOAccelDevice instancesRespondToSelector:_cmd]) { NVGMTLLog("newSharedEvent: Metal.framework has none"); return nil; }
    return [super newSharedEvent];
}
- (id<MTLSharedEvent>)newSharedEventWithHandle:(MTLSharedEventHandle *)handle
{
    if (![MTLIOAccelDevice instancesRespondToSelector:_cmd]) {
        NVGMTLLog("newSharedEventWithHandle: Metal.framework has none");
        return nil;
    }
    return [super newSharedEventWithHandle:handle];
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
{ if (error) *error = nil;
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
/* SEL-003: Metal's SPI for the GPU timestamp rate: the driver's ticks per second (1e9 / timestampPeriod), 0 when command
 * buffers write no timestamps on this device */
- (uint64_t)getTimestampFrequency
{
    struct nvg_sync_clock k;
    nvg_sync_clock(self.core, &k);
    return nvg_sync_timestamp_hz(&k);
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

@implementation NVGMTLAccelerationStructureCommandEncoder (Sync)
- (void)updateFence:(id<MTLFence>)fence { fence_update(self.nvgCommandBuffer, fence, NVG_STAGE_AS_BUILD); }
- (void)waitForFence:(id<MTLFence>)fence { fence_wait(self.core, self.nvgCommandBuffer, fence, NVG_STAGE_AS_BUILD); }
- (void)sampleCountersInBuffer:(id<MTLCounterSampleBuffer>)sb atSampleIndex:(NSUInteger)index withBarrier:(BOOL)barrier
{
    struct nvg_counter_buffer *b = sample_core(self.nvgCommandBuffer, sb);
    if (b) nvg_cmd_sample_counter(self.core, b, (uint32_t)MIN(index, (NSUInteger)UINT32_MAX), barrier);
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
    return ((NVGMTLEvent *)event).core;
}
- (void)encodeWaitForEvent:(id<MTLEvent>)event value:(uint64_t)value
{
    if (!self.cmd) { NVGMTLLog("encodeWaitForEvent after commit: ignored (Metal's rule)"); return; }
    NVGMTL_TRACE(self, @"waitEvent %s %p >= %llu (now %llu)", apple_shared(event) ? "apple" : "nvg", (__bridge void *)event,
                 (unsigned long long)value, [(id)event conformsToProtocol:@protocol(MTLSharedEvent)]
                     ? (unsigned long long)((id<MTLSharedEvent>)event).signaledValue : 0ULL);
    if (apple_shared(event)) { bridge_wait(self, (id<MTLSharedEvent>)event, value); return; }
    struct nvg_event *e = event_core(self, event, "encodeWaitForEvent");
    if (e) nvg_cmd_wait_event(self.cmd, e, value);       /* a failure is recorded in the command buffer */
}
- (void)encodeSignalEvent:(id<MTLEvent>)event value:(uint64_t)value
{
    if (!self.cmd) { NVGMTLLog("encodeSignalEvent after commit: ignored (Metal's rule)"); return; }
    NVGMTL_TRACE(self, @"signalEvent %s %p = %llu", apple_shared(event) ? "apple" : "nvg", (__bridge void *)event, (unsigned long long)value);
    if (apple_shared(event)) { bridge_signal(self, (id<MTLSharedEvent>)event, value); return; }
    struct nvg_event *e = event_core(self, event, "encodeSignalEvent");
    if (e) nvg_cmd_signal_event(self.cmd, e, value);
}
/* SkyLight's MetalContext::Flush calls it (D6 census): commit, then return once the command buffer has its place in
 * the device's queue (a command buffer held on an event counts, as Metal's kernel holds it) */
- (void)commitAndWaitUntilSubmitted
{
    [self commit];
    struct nvg_cb *q = self.queueCB;
    if (!q || nvg_cb_status(q) < NVG_CB_COMMITTED) return;
    /* outside WindowServer (Apple's OpenGL renderer flushes ~100 times a frame) the place on the submit list is enough:
     * no sleep until the submit thread wakes; NVG_GL_FAST_FLUSH=0 waits for the submit thread as before */
    static int fast = -1;
    if (fast < 0) {
        const char *e = getenv("NVG_GL_FAST_FLUSH");
        fast = !NVGMTLIsCompositor() && !(e && e[0] == '0');
    }
    if (fast) nvg_cb_wait_placed(q);
    else nvg_cb_wait_submitted(q);
}
@end
