/* SPDX-License-Identifier: GPL-3.0-only */
/* Initial native Metal 4 objects: command allocator and argument table.
 *
 * The NVGMetal command encoder records into its existing Metal 3 command buffer. That command buffer owns its encoding
 * storage, so this allocator has no separate Metal 4 heap to manage. The argument table records the MTL4 bindings but
 * is not yet consumed by an MTL4 encoder. Metal4 family support is deliberately not advertised until those adapters
 * and their execution path exist.
 */
#import "NVGMTLInternal.h"
#import <Metal/MTL4CommandAllocator.h>
#import <Metal/MTL4ArgumentTable.h>
#import <os/lock.h>
#include <errno.h>
#include <stdlib.h>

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

enum { NVGMTL4BindingEmpty = 0, NVGMTL4BindingAddress = 1, NVGMTL4BindingResource = 2 };

API_AVAILABLE(macos(26.0))
@interface NVGMTL4ArgumentTable : NSObject <MTL4ArgumentTable>
{
    id<MTLDevice> _device;
    NSString *_label;
    NSUInteger _bufferCount, _textureCount, _samplerCount;
    BOOL _supportsAttributeStrides;
    uint8_t *_bufferKinds, *_textureKinds, *_samplerKinds;
    uint64_t *_buffers, *_textures, *_samplers;
    NSUInteger *_attributeStrides;
    os_unfair_lock _lock;
}
- (nullable instancetype)initWithDescriptor:(MTL4ArgumentTableDescriptor *)descriptor device:(id<MTLDevice>)device;
- (void)setLabel:(nullable NSString *)label;
@end

@implementation NVGMTL4ArgumentTable
- (instancetype)initWithDescriptor:(MTL4ArgumentTableDescriptor *)descriptor device:(id<MTLDevice>)device
{
    if (!(self = [super init])) return nil;
    _device = device;
    _label = [descriptor.label copy];
    _bufferCount = descriptor.maxBufferBindCount;
    _textureCount = descriptor.maxTextureBindCount;
    _samplerCount = descriptor.maxSamplerStateBindCount;
    _supportsAttributeStrides = descriptor.supportAttributeStrides;
    _lock = OS_UNFAIR_LOCK_INIT;
    _bufferKinds = calloc(_bufferCount ? _bufferCount : 1, sizeof(*_bufferKinds));
    _textureKinds = calloc(_textureCount ? _textureCount : 1, sizeof(*_textureKinds));
    _samplerKinds = calloc(_samplerCount ? _samplerCount : 1, sizeof(*_samplerKinds));
    _buffers = calloc(_bufferCount ? _bufferCount : 1, sizeof(*_buffers));
    _textures = calloc(_textureCount ? _textureCount : 1, sizeof(*_textures));
    _samplers = calloc(_samplerCount ? _samplerCount : 1, sizeof(*_samplers));
    _attributeStrides = calloc(_bufferCount ? _bufferCount : 1, sizeof(*_attributeStrides));
    if (!_bufferKinds || !_textureKinds || !_samplerKinds || !_buffers || !_textures || !_samplers || !_attributeStrides) {
        free(_bufferKinds); free(_textureKinds); free(_samplerKinds);
        free(_buffers); free(_textures); free(_samplers); free(_attributeStrides);
        return nil;
    }
    return self;
}
- (void)dealloc
{
    free(_bufferKinds); free(_textureKinds); free(_samplerKinds);
    free(_buffers); free(_textures); free(_samplers); free(_attributeStrides);
}
- (id<MTLDevice>)device { return _device; }
- (NSString *)label { return _label; }
- (void)setLabel:(NSString *)label { @synchronized (self) { _label = [label copy]; } }
- (void)setAddress:(MTLGPUAddress)address atIndex:(NSUInteger)index
{
    if (index >= _bufferCount) { NVGMTLLog("Metal 4 argument table: buffer index %lu exceeds %lu", (unsigned long)index, (unsigned long)_bufferCount); return; }
    os_unfair_lock_lock(&_lock);
    _bufferKinds[index] = address ? NVGMTL4BindingAddress : NVGMTL4BindingEmpty;
    _buffers[index] = address;
    _attributeStrides[index] = 0;
    os_unfair_lock_unlock(&_lock);
}
- (void)setAddress:(MTLGPUAddress)address attributeStride:(NSUInteger)stride atIndex:(NSUInteger)index
{
    if (index >= _bufferCount || !_supportsAttributeStrides) {
        NVGMTLLog("Metal 4 argument table: stride binding %lu refused (count=%lu supported=%d)", (unsigned long)index, (unsigned long)_bufferCount, _supportsAttributeStrides);
        return;
    }
    os_unfair_lock_lock(&_lock);
    _bufferKinds[index] = address ? NVGMTL4BindingAddress : NVGMTL4BindingEmpty;
    _buffers[index] = address;
    _attributeStrides[index] = stride;
    os_unfair_lock_unlock(&_lock);
}
- (void)setResource:(MTLResourceID)resourceID atBufferIndex:(NSUInteger)index
{
    if (index >= _bufferCount) { NVGMTLLog("Metal 4 argument table: buffer index %lu exceeds %lu", (unsigned long)index, (unsigned long)_bufferCount); return; }
    os_unfair_lock_lock(&_lock);
    _bufferKinds[index] = resourceID._impl ? NVGMTL4BindingResource : NVGMTL4BindingEmpty;
    _buffers[index] = resourceID._impl;
    _attributeStrides[index] = 0;
    os_unfair_lock_unlock(&_lock);
}
- (void)setTexture:(MTLResourceID)resourceID atIndex:(NSUInteger)index
{
    if (index >= _textureCount) { NVGMTLLog("Metal 4 argument table: texture index %lu exceeds %lu", (unsigned long)index, (unsigned long)_textureCount); return; }
    os_unfair_lock_lock(&_lock);
    _textureKinds[index] = resourceID._impl ? NVGMTL4BindingResource : NVGMTL4BindingEmpty;
    _textures[index] = resourceID._impl;
    os_unfair_lock_unlock(&_lock);
}
- (void)setSamplerState:(MTLResourceID)resourceID atIndex:(NSUInteger)index
{
    if (index >= _samplerCount) { NVGMTLLog("Metal 4 argument table: sampler index %lu exceeds %lu", (unsigned long)index, (unsigned long)_samplerCount); return; }
    os_unfair_lock_lock(&_lock);
    _samplerKinds[index] = resourceID._impl ? NVGMTL4BindingResource : NVGMTL4BindingEmpty;
    _samplers[index] = resourceID._impl;
    os_unfair_lock_unlock(&_lock);
}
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

- (id<MTL4ArgumentTable>)newArgumentTableWithDescriptor:(MTL4ArgumentTableDescriptor *)descriptor
                                                  error:(NSError **)error API_AVAILABLE(macos(26.0))
{
    if (@available(macOS 26.0, *)) {
        if (!descriptor || descriptor.maxBufferBindCount > 31 || descriptor.maxTextureBindCount > 128 || descriptor.maxSamplerStateBindCount > 16) {
            if (error) *error = [NSError errorWithDomain:@"NVGMTLMetal4" code:2
                userInfo:@{NSLocalizedDescriptionKey: @"Metal 4 argument table descriptor is nil or exceeds NVGMetal binding limits (31 buffers, 128 textures, 16 samplers)"}];
            return nil;
        }
        NVGMTL4ArgumentTable *table = [[NVGMTL4ArgumentTable alloc] initWithDescriptor:descriptor device:self];
        if (!table && error) *error = [NSError errorWithDomain:NSPOSIXErrorDomain code:ENOMEM
            userInfo:@{NSLocalizedDescriptionKey: @"Metal 4 argument table allocation failed"}];
        else if (error) *error = nil;
        return table;
    }
    return nil;
}
@end
