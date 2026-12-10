/* SPDX-License-Identifier: Apache-2.0 */
/* First native Metal 4 object: command allocator.
 *
 * The NVGMetal command encoder records into its existing Metal 3 command buffer. That command buffer owns its encoding
 * storage, so this allocator has no separate Metal 4 heap to manage. It remains a standalone object until the MTL4
 * command-buffer/queue adapters are implemented; Metal4 family support is deliberately not advertised here.
 */
#import "NVGMTLInternal.h"
#import <Metal/MTL4CommandAllocator.h>

API_AVAILABLE(macos(26.0))
@interface NVGMTL4CommandAllocator : NSObject <MTL4CommandAllocator>
{
    id<MTLDevice> _device;
    NSString *_label;
}
- (instancetype)initWithDevice:(id<MTLDevice>)device;
- (void)setLabel:(nullable NSString *)label;
@end

@implementation NVGMTL4CommandAllocator
- (instancetype)initWithDevice:(id<MTLDevice>)device
{
    if ((self = [super init])) _device = device;
    return self;
}
- (id<MTLDevice>)device { return _device; }
- (NSString *)label { return _label; }
- (void)setLabel:(NSString *)label { _label = [label copy]; }
- (uint64_t)allocatedSize { return 0; }
- (void)reset { /* The backing Metal 3 command buffer owns and releases its recording storage. */ }
@end

@implementation NVGMTLDevice (Metal4Allocator)
- (id<MTL4CommandAllocator>)newCommandAllocator API_AVAILABLE(macos(26.0))
{
    if (@available(macOS 26.0, *)) {
        return [[NVGMTL4CommandAllocator alloc] initWithDevice:self];
    }
    return nil;
}

- (id<MTL4CommandAllocator>)newCommandAllocatorWithDescriptor:(MTL4CommandAllocatorDescriptor *)descriptor
                                                         error:(NSError **)error API_AVAILABLE(macos(26.0))
{
    if (@available(macOS 26.0, *)) {
        if (!descriptor) {
            if (error) *error = [NSError errorWithDomain:@"NVGMTLMetal4"
                                                    code:1
                                                userInfo:@{NSLocalizedDescriptionKey: @"Metal 4 command allocator descriptor is nil"}];
            return nil;
        }
        NVGMTL4CommandAllocator *allocator = (NVGMTL4CommandAllocator *)[self newCommandAllocator];
        allocator.label = descriptor.label;
        if (error) *error = nil;
        return allocator;
    }
    return nil;
}
@end
