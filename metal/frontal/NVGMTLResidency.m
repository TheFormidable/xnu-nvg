/* SPDX-License-Identifier: Apache-2.0 */
/* MTLResidencySet (macOS 15): the set Apple's apps and engines make to say which allocations the GPU needs.
 *
 * On this device every allocation is resident while it exists (the Vulkan driver pages local memory itself when
 * VK_EXT_pageable_device_local_memory is on), so a set changes no residency. What it must still do: keep its
 * allocations where they are for every command buffer that uses it (the VRAM pager may move a texture no command
 * buffer pins), and answer the protocol (allocations, counts, sizes, commit), because callers do not check for nil.
 * Without this class newResidencySetWithDescriptor: fell into the unrecognized-selector net and returned nil
 * (audit 15-dic, AUDITORIA-REFERENCIA M2). Residency sets give no hazard tracking in Metal: none is added here. */
#import "NVGMTLInternal.h"
#import "NVGMTLArguments.h"
#import <os/lock.h>
#include "nvg_texture_ext.h"

@interface NVGMTLResidencySet : NSObject <MTLResidencySet>
- (instancetype)initWithDevice:(id<MTLDevice>)device descriptor:(MTLResidencySetDescriptor *)d;
- (void)nvgPin:(struct nvg_cmd *)c;
@end

@implementation NVGMTLResidencySet {
    id<MTLDevice> _device;
    NSString *_label;
    NSMutableArray<id<MTLAllocation>> *_pending;     /* what add/remove left, applied by -commit */
    NSArray<id<MTLAllocation>> *_committed;          /* what command buffers see */
    os_unfair_lock _lock;
    BOOL _resident;
}
- (instancetype)initWithDevice:(id<MTLDevice>)device descriptor:(MTLResidencySetDescriptor *)d
{
    if (!(self = [super init])) return nil;
    _device = device;
    _label = [d.label copy];
    NSUInteger cap = d.initialCapacity;
    _pending = cap ? [NSMutableArray arrayWithCapacity:cap] : [NSMutableArray new];
    _committed = @[];
    _lock = OS_UNFAIR_LOCK_INIT;
    return self;
}
- (id<MTLDevice>)device { return _device; }
- (NSString *)label { return _label; }
- (void)requestResidency { _resident = YES; }   /* already resident: nothing to wait for */
- (void)endResidency { _resident = NO; }

static uint64_t alloc_size(id<MTLAllocation> a)
{
    if ([(id)a respondsToSelector:@selector(allocatedSize)]) return (uint64_t)[(id)a allocatedSize];
    return 0;
}
- (uint64_t)allocatedSize
{
    os_unfair_lock_lock(&_lock);
    NSArray *c = _committed;
    os_unfair_lock_unlock(&_lock);
    uint64_t s = 0;
    for (id<MTLAllocation> a in c) s += alloc_size(a);
    return s;
}
- (void)addAllocation:(id<MTLAllocation>)a
{
    if (!a) return;
    os_unfair_lock_lock(&_lock);
    if (![_pending containsObject:a]) [_pending addObject:a];
    os_unfair_lock_unlock(&_lock);
}
- (void)addAllocations:(const id<MTLAllocation> __unsafe_unretained *)a count:(NSUInteger)n
{
    for (NSUInteger i = 0; a && i < n; i++) [self addAllocation:a[i]];
}
- (void)removeAllocation:(id<MTLAllocation>)a
{
    if (!a) return;
    os_unfair_lock_lock(&_lock);
    [_pending removeObjectIdenticalTo:a];
    os_unfair_lock_unlock(&_lock);
}
- (void)removeAllocations:(const id<MTLAllocation> __unsafe_unretained *)a count:(NSUInteger)n
{
    for (NSUInteger i = 0; a && i < n; i++) [self removeAllocation:a[i]];
}
- (void)removeAllAllocations
{
    os_unfair_lock_lock(&_lock);
    [_pending removeAllObjects];
    os_unfair_lock_unlock(&_lock);
}
/* Metal: containsAllocation, allAllocations and allocationCount answer for the set as added (committed or not) */
- (BOOL)containsAllocation:(id<MTLAllocation>)a
{
    os_unfair_lock_lock(&_lock);
    BOOL r = a && [_pending indexOfObjectIdenticalTo:a] != NSNotFound;
    os_unfair_lock_unlock(&_lock);
    return r;
}
- (NSArray<id<MTLAllocation>> *)allAllocations
{
    os_unfair_lock_lock(&_lock);
    NSArray *r = [_pending copy];
    os_unfair_lock_unlock(&_lock);
    return r;
}
- (NSUInteger)allocationCount
{
    os_unfair_lock_lock(&_lock);
    NSUInteger r = _pending.count;
    os_unfair_lock_unlock(&_lock);
    return r;
}
- (void)commit
{
    os_unfair_lock_lock(&_lock);
    _committed = [_pending copy];
    os_unfair_lock_unlock(&_lock);
}
/* every committed allocation stays where it is until command buffer c is done (heaps: each resource placed in them) */
- (void)nvgPin:(struct nvg_cmd *)c
{
    if (!c) return;
    os_unfair_lock_lock(&_lock);
    NSArray *all = _committed;
    os_unfair_lock_unlock(&_lock);
    for (id a in all) {
        if ([a respondsToSelector:@selector(nvgForEachRid:)]) {
            [(id<NVGMTLTracked>)a nvgForEachRid:^(uint64_t rid) { if (rid) nvg_texture_pin_rid(c, rid); }];
        } else if ([a respondsToSelector:@selector(nvgRid)]) {
            uint64_t rid = [(id<NVGMTLTracked>)a nvgRid];
            if (rid) nvg_texture_pin_rid(c, rid);
        }
    }
}
@end

id<MTLResidencySet> NVGMTLNewResidencySet(id<MTLDevice> device, MTLResidencySetDescriptor *d, NSError **error)
{
    (void)error;
    return [[NVGMTLResidencySet alloc] initWithDevice:device descriptor:d];
}

void NVGMTLResidencyPin(struct nvg_cmd *c, NSArray *sets)
{
    for (id s in sets)
        if ([s isKindOfClass:[NVGMTLResidencySet class]]) [(NVGMTLResidencySet *)s nvgPin:c];
}

@implementation NVGMTLDevice (Residency)
- (id<MTLResidencySet>)newResidencySetWithDescriptor:(MTLResidencySetDescriptor *)d error:(NSError **)error
{
    return NVGMTLNewResidencySet(self, d, error);
}
@end
