/* SPDX-License-Identifier: Apache-2.0 */
/* NVGMetal frontal, package "sincronización": fences, events and shared events, GPU timestamps and counters.
 * This file belongs to that package (NVGMTLInternal.h). What is here now is what M3 answered before the package began:
 * refusals that fail visibly and capability answers that promise nothing. */
#import "NVGMTLInternal.h"

/* Every resource is tracked (MTLHazardTrackingModeTracked): nvg-core already orders all work of a queue that touches
 * the same resource, so a fence inside one queue has nothing left to order. Fences across queues come with events. */
@implementation NVGMTLFence {
    __weak id<MTLDevice> _device;
    NSString *_label;
}
@synthesize label = _label;
- (instancetype)initWithDevice:(id<MTLDevice>)device { if ((self = [super init])) _device = device; return self; }
- (id<MTLDevice>)device { return _device; }
@end


@implementation NVGMTLDevice (Sync)
- (BOOL)supportsCounterSampling:(MTLCounterSamplingPoint)p { (void)p; return NO; }
- (NSArray<id<MTLCounterSet>> *)counterSets { return @[]; }
- (id<MTLFence>)newFence { return [[NVGMTLFence alloc] initWithDevice:self]; }
@end

@implementation NVGMTLComputeCommandEncoder (Sync)
- (void)updateFence:(id<MTLFence>)fence { (void)fence; }
- (void)waitForFence:(id<MTLFence>)fence { (void)fence; }
@end
@implementation NVGMTLBlitCommandEncoder (Sync)
- (void)updateFence:(id<MTLFence>)fence { (void)fence; }
- (void)waitForFence:(id<MTLFence>)fence { (void)fence; }
@end

@implementation NVGMTLCommandBuffer (Sync)
- (void)nvgSetErrorOptions:(MTLCommandBufferErrorOption)options { (void)options; }
- (MTLCommandBufferErrorOption)errorOptions { return MTLCommandBufferErrorOptionNone; }
- (id<MTLLogContainer>)logs { return nil; }
- (CFTimeInterval)kernelStartTime { return 0; }
- (CFTimeInterval)kernelEndTime { return 0; }
- (CFTimeInterval)GPUStartTime { return 0; }   /* GPU timestamps: not measured yet, so not reported */
- (CFTimeInterval)GPUEndTime { return 0; }
- (void)encodeWaitForEvent:(id<MTLEvent>)event value:(uint64_t)value
{
    (void)event;
    [self failEncoding:NVGMTLError(MTLCommandBufferErrorNotPermitted, @"events are not supported yet (wait %llu)", value)];
}
- (void)encodeSignalEvent:(id<MTLEvent>)event value:(uint64_t)value
{
    (void)event;
    [self failEncoding:NVGMTLError(MTLCommandBufferErrorNotPermitted, @"events are not supported yet (signal %llu)", value)];
}
@end
