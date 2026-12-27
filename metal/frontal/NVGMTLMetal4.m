/* SPDX-License-Identifier: GPL-3.0-only */
/* NVGMetal, Metal 4 (docs/METAL4.md): the switch, the address and resource ID tables, the command allocator and the
 * argument table. Queues, command buffers and encoders are in NVGMTLMetal4Commands.m, the compiler in
 * NVGMTLMetal4Compiler.m. supportsFamily:Metal4 is not announced yet. */
#import "NVGMTLInternal.h"
#import "NVGMTLMetal4.h"
#import <os/lock.h>
#include <stdlib.h>
#include <string.h>

BOOL NVGMTLMetal4Enabled(void)
{
    static BOOL on;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        const char *e = getenv("NVG_METAL4");
        on = e && !strcmp(e, "1") && NSClassFromString(@"MTL4ComputePipelineDescriptor") != nil;
        if (on) NVGMTLLog("Metal 4: on (NVG_METAL4=1)");
    });
    return on;
}

/* ---- address and resource ID tables --------------------------------------------------------------------------------- */
static os_unfair_lock table_lock = OS_UNFAIR_LOCK_INIT;
static NSMutableIndexSet *bases;                        /* buffer base addresses, ordered */
static NSMapTable<NSNumber *, id> *buffers, *lengths;   /* base -> weak buffer, base -> length */
static NSMapTable<NSNumber *, id> *objects[NVGMTL4KindCount];

static void tables_init_locked(void)
{
    if (bases) return;
    bases = [NSMutableIndexSet new];
    buffers = [NSMapTable strongToWeakObjectsMapTable];
    lengths = [NSMapTable strongToStrongObjectsMapTable];
    for (int i = 0; i < NVGMTL4KindCount; i++) objects[i] = [NSMapTable strongToWeakObjectsMapTable];
}

void NVGMTL4NoteBuffer(id<MTLBuffer> buffer, uint64_t address, uint64_t length)
{
    if (!buffer || !address || !length) return;
    os_unfair_lock_lock(&table_lock);
    tables_init_locked();
    [bases addIndex:(NSUInteger)address];
    [buffers setObject:buffer forKey:@(address)];
    [lengths setObject:@(length) forKey:@(address)];
    os_unfair_lock_unlock(&table_lock);
}

id<MTLBuffer> NVGMTL4Buffer(uint64_t address, NSUInteger *offset)
{
    id<MTLBuffer> found = nil;
    os_unfair_lock_lock(&table_lock);
    tables_init_locked();
    NSUInteger base = [bases indexLessThanOrEqualToIndex:(NSUInteger)address];
    /* aliased heap buffers: a smaller one may start above the one that holds the address */
    for (int tries = 0; address && base != NSNotFound && tries < 64; tries++) {
        NSNumber *key = @((uint64_t)base);
        id<MTLBuffer> b = [buffers objectForKey:key];
        if (b && address - base < [[lengths objectForKey:key] unsignedLongLongValue]) {
            found = b;
            if (offset) *offset = (NSUInteger)(address - base);
            break;
        }
        const NSUInteger below = [bases indexLessThanIndex:base];
        if (!b) { [bases removeIndex:base]; [buffers removeObjectForKey:key]; [lengths removeObjectForKey:key]; }
        base = below;
    }
    os_unfair_lock_unlock(&table_lock);
    return found;
}

void NVGMTL4NoteID(NVGMTL4Kind kind, id object, uint64_t resourceID)
{
    if (!object || !resourceID) return;
    os_unfair_lock_lock(&table_lock);
    tables_init_locked();
    [objects[kind] setObject:object forKey:@(resourceID)];
    os_unfair_lock_unlock(&table_lock);
}

id NVGMTL4Object(NVGMTL4Kind kind, uint64_t resourceID)
{
    os_unfair_lock_lock(&table_lock);
    tables_init_locked();
    id o = [objects[kind] objectForKey:@(resourceID)];
    os_unfair_lock_unlock(&table_lock);
    return o;
}

/* ---- command allocator ------------------------------------------------------------------------------------------------ */
/* The storage of a recording is the Metal 3 command buffer's own, so the allocator holds nothing. */
API_AVAILABLE(macos(26.0))
@interface NVGMTL4CommandAllocator : NSObject <MTL4CommandAllocator>
@property (nonatomic, strong) id<MTLDevice> device;
@property (nonatomic, copy) NSString *label;
@end

@implementation NVGMTL4CommandAllocator
- (uint64_t)allocatedSize { return 0; }
- (void)reset {}
@end

/* ---- argument table --------------------------------------------------------------------------------------------------- */
@implementation NVGMTL4ArgumentTable {
    id<MTLDevice> _device;
    NSString *_label;
}
- (instancetype)initWithDescriptor:(MTL4ArgumentTableDescriptor *)d device:(id<MTLDevice>)device
{
    if (!(self = [super init])) return nil;
    _device = device;
    _label = [d.label copy];
    _buffers = d.maxBufferBindCount;
    _textures = d.maxTextureBindCount;
    _samplers = d.maxSamplerStateBindCount;
    _version = 1;
    return self;
}
- (id<MTLDevice>)device { return _device; }
- (NSString *)label { return _label; }

#define CHECK(i, n) do { if ((i) >= (n)) { NVGMTLLog("Metal 4 argument table: index %lu of %lu", (unsigned long)(i), (unsigned long)(n)); return; } } while (0)
- (void)setBuffer:(uint64_t)value isID:(BOOL)isID stride:(NSUInteger)stride atIndex:(NSUInteger)i
{
    CHECK(i, _buffers);
    _buffer[i] = value; _isID[i] = isID; _stride[i] = stride; _version++;
}
- (void)setAddress:(MTLGPUAddress)a atIndex:(NSUInteger)i { [self setBuffer:a isID:NO stride:0 atIndex:i]; }
- (void)setAddress:(MTLGPUAddress)a attributeStride:(NSUInteger)s atIndex:(NSUInteger)i { [self setBuffer:a isID:NO stride:s atIndex:i]; }
- (void)setResource:(MTLResourceID)r atBufferIndex:(NSUInteger)i { [self setBuffer:r._impl isID:YES stride:0 atIndex:i]; }
- (void)setTexture:(MTLResourceID)r atIndex:(NSUInteger)i { CHECK(i, _textures); _texture[i] = r._impl; _version++; }
- (void)setSamplerState:(MTLResourceID)r atIndex:(NSUInteger)i { CHECK(i, _samplers); _sampler[i] = r._impl; _version++; }
@end

/* ---- the device's factories ------------------------------------------------------------------------------------------- */
@implementation NVGMTLDevice (Metal4Objects)
- (id<MTL4CommandAllocator>)newCommandAllocator API_AVAILABLE(macos(26.0))
{
    if (!NVGMTLMetal4Enabled()) return nil;
    NVGMTL4CommandAllocator *a = [NVGMTL4CommandAllocator new];
    a.device = self;
    return a;
}
- (id<MTL4CommandAllocator>)newCommandAllocatorWithDescriptor:(MTL4CommandAllocatorDescriptor *)d
                                                         error:(NSError **)error API_AVAILABLE(macos(26.0))
{
    NVGMTL4CommandAllocator *a = (NVGMTL4CommandAllocator *)[self newCommandAllocator];
    a.label = d.label;
    if (error) *error = a ? nil : NVGMTLError(MTLCommandBufferErrorInvalidResource, @"Metal 4 is off");
    return a;
}
- (id<MTL4ArgumentTable>)newArgumentTableWithDescriptor:(MTL4ArgumentTableDescriptor *)d
                                                  error:(NSError **)error API_AVAILABLE(macos(26.0))
{
    if (!NVGMTLMetal4Enabled() || !d || d.maxBufferBindCount > NVGMTL4_BUFFERS || d.maxTextureBindCount > NVGMTL4_TEXTURES ||
        d.maxSamplerStateBindCount > NVGMTL4_SAMPLERS) {
        if (error) *error = NVGMTLError(MTLCommandBufferErrorInvalidResource, @"argument table: Metal 4 off or over %d buffers, %d textures, %d samplers",
                                        NVGMTL4_BUFFERS, NVGMTL4_TEXTURES, NVGMTL4_SAMPLERS);
        return nil;
    }
    if (error) *error = nil;
    return [[NVGMTL4ArgumentTable alloc] initWithDescriptor:d device:self];
}
@end
