/* SPDX-License-Identifier: GPL-3.0-only */
/* NVGMetal, Metal 4 (docs/METAL4.md): the switch, the address and resource ID tables, the command allocator and the
 * argument table. Queues, command buffers and encoders are in NVGMTLMetal4Commands.m, the compiler in
 * NVGMTLMetal4Compiler.m. On by default on macOS 26, with supportsFamily:Metal4; NVG_METAL4=0 (environment, or a line
 * in /Users/Shared/xnu-nvg/env.txt, which also reaches WindowServer) takes both away. */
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
        const BOOL has = NSClassFromString(@"MTL4ComputePipelineDescriptor") != nil;   /* macOS 26 or later */
        on = has && !(e && !strcmp(e, "0"));
        if (has) NVGMTLLog("Metal 4: %s", on ? "on" : "off (NVG_METAL4=0)");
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

/* ==== acceleration structure descriptors ============================================================================= */
/* the buffer and offset of a range: nil for none (address 0); *why when the address is no live buffer's */
static id<MTLBuffer> m4_range(uint64_t address, NSUInteger *offset, NSString **why, NSString *what)
{
    *offset = 0;
    if (!address) return nil;
    id<MTLBuffer> b = NVGMTL4Buffer(address, offset);
    if (!b) *why = [NSString stringWithFormat:@"%@: address %llx is in no live buffer", what, address];
    return b;
}
#define RANGE(dst, src, name) do { NSUInteger o_; dst.name = m4_range(src.name.bufferAddress, &o_, why, @#name); dst.name##Offset = o_; } while (0)
#define IS(o, name) [(o) isKindOfClass:NSClassFromString(@#name)]

/* Metal 4's keyframes: a range of ranges, one per keyframe, read here (so it must be CPU visible) */
API_AVAILABLE(macos(26.0))
static NSArray<MTLMotionKeyframeData *> *m4_keys(MTL4BufferRange r, NSString **why, NSString *what)
{
    NSUInteger o = 0;
    id<MTLBuffer> list = m4_range(r.bufferAddress, &o, why, what);
    const NSUInteger n = r.length / sizeof(MTL4BufferRange);
    if (!list || !list.contents || !n || n > 64 || o + n * sizeof(MTL4BufferRange) > list.length) {
        if (!*why) *why = [NSString stringWithFormat:@"%@: not 1..64 ranges in a CPU visible buffer", what];
        return nil;
    }
    const MTL4BufferRange *ranges = (const MTL4BufferRange *)(const void *)((const uint8_t *)list.contents + o);
    NSMutableArray<MTLMotionKeyframeData *> *keys = [NSMutableArray new];
    for (NSUInteger k = 0; k < n; k++) {
        MTLMotionKeyframeData *key = [MTLMotionKeyframeData data];
        NSUInteger at = 0;
        key.buffer = m4_range(ranges[k].bufferAddress, &at, why, what);
        key.offset = at;
        if (!key.buffer) { if (!*why) *why = [NSString stringWithFormat:@"%@: a keyframe without a buffer", what]; return nil; }
        [keys addObject:key];
    }
    return keys;
}

API_AVAILABLE(macos(26.0))
static MTLAccelerationStructureGeometryDescriptor *m4_geometry(MTL4AccelerationStructureGeometryDescriptor *g, NSString **why)
{
    MTLAccelerationStructureGeometryDescriptor *r = nil;
    if (IS(g, MTL4AccelerationStructureTriangleGeometryDescriptor)) {
        MTL4AccelerationStructureTriangleGeometryDescriptor *s = (id)g;
        MTLAccelerationStructureTriangleGeometryDescriptor *t = [MTLAccelerationStructureTriangleGeometryDescriptor descriptor];
        RANGE(t, s, vertexBuffer); RANGE(t, s, indexBuffer); RANGE(t, s, transformationMatrixBuffer);
        t.vertexFormat = s.vertexFormat; t.vertexStride = s.vertexStride; t.indexType = s.indexType; t.triangleCount = s.triangleCount;
        t.transformationMatrixLayout = s.transformationMatrixLayout;
        r = t;
    } else if (IS(g, MTL4AccelerationStructureMotionTriangleGeometryDescriptor)) {
        MTL4AccelerationStructureMotionTriangleGeometryDescriptor *s = (id)g;
        MTLAccelerationStructureMotionTriangleGeometryDescriptor *t = [MTLAccelerationStructureMotionTriangleGeometryDescriptor descriptor];
        NSArray<MTLMotionKeyframeData *> *keys = m4_keys(s.vertexBuffers, why, @"vertexBuffers");
        if (!keys) return nil;
        t.vertexBuffers = keys;
        RANGE(t, s, indexBuffer); RANGE(t, s, transformationMatrixBuffer);
        t.vertexFormat = s.vertexFormat; t.vertexStride = s.vertexStride; t.indexType = s.indexType; t.triangleCount = s.triangleCount;
        t.transformationMatrixLayout = s.transformationMatrixLayout;
        r = t;
    } else if (IS(g, MTL4AccelerationStructureMotionBoundingBoxGeometryDescriptor)) {
        MTL4AccelerationStructureMotionBoundingBoxGeometryDescriptor *s = (id)g;
        MTLAccelerationStructureMotionBoundingBoxGeometryDescriptor *t = [MTLAccelerationStructureMotionBoundingBoxGeometryDescriptor descriptor];
        NSArray<MTLMotionKeyframeData *> *keys = m4_keys(s.boundingBoxBuffers, why, @"boundingBoxBuffers");
        if (!keys) return nil;
        t.boundingBoxBuffers = keys;
        t.boundingBoxStride = s.boundingBoxStride; t.boundingBoxCount = s.boundingBoxCount;
        r = t;
    } else if (IS(g, MTL4AccelerationStructureMotionCurveGeometryDescriptor)) {
        MTL4AccelerationStructureMotionCurveGeometryDescriptor *s = (id)g;
        MTLAccelerationStructureMotionCurveGeometryDescriptor *t = [MTLAccelerationStructureMotionCurveGeometryDescriptor descriptor];
        NSArray<MTLMotionKeyframeData *> *cp = m4_keys(s.controlPointBuffers, why, @"controlPointBuffers"),
                                         *rad = cp ? m4_keys(s.radiusBuffers, why, @"radiusBuffers") : nil;
        if (!cp || !rad) return nil;
        t.controlPointBuffers = cp; t.radiusBuffers = rad;
        RANGE(t, s, indexBuffer);
        t.controlPointCount = s.controlPointCount; t.controlPointStride = s.controlPointStride; t.controlPointFormat = s.controlPointFormat;
        t.radiusFormat = s.radiusFormat; t.radiusStride = s.radiusStride; t.indexType = s.indexType; t.segmentCount = s.segmentCount;
        t.segmentControlPointCount = s.segmentControlPointCount; t.curveType = s.curveType; t.curveBasis = s.curveBasis;
        t.curveEndCaps = s.curveEndCaps;
        r = t;
    } else if (IS(g, MTL4AccelerationStructureBoundingBoxGeometryDescriptor)) {
        MTL4AccelerationStructureBoundingBoxGeometryDescriptor *s = (id)g;
        MTLAccelerationStructureBoundingBoxGeometryDescriptor *t = [MTLAccelerationStructureBoundingBoxGeometryDescriptor descriptor];
        RANGE(t, s, boundingBoxBuffer);
        t.boundingBoxStride = s.boundingBoxStride; t.boundingBoxCount = s.boundingBoxCount;
        r = t;
    } else if (IS(g, MTL4AccelerationStructureCurveGeometryDescriptor)) {
        MTL4AccelerationStructureCurveGeometryDescriptor *s = (id)g;
        MTLAccelerationStructureCurveGeometryDescriptor *t = [MTLAccelerationStructureCurveGeometryDescriptor descriptor];
        RANGE(t, s, controlPointBuffer); RANGE(t, s, radiusBuffer); RANGE(t, s, indexBuffer);
        t.controlPointCount = s.controlPointCount; t.controlPointStride = s.controlPointStride; t.controlPointFormat = s.controlPointFormat;
        t.radiusFormat = s.radiusFormat; t.radiusStride = s.radiusStride; t.indexType = s.indexType; t.segmentCount = s.segmentCount;
        t.segmentControlPointCount = s.segmentControlPointCount; t.curveType = s.curveType; t.curveBasis = s.curveBasis;
        t.curveEndCaps = s.curveEndCaps;
        r = t;
    } else {
        *why = [NSString stringWithFormat:@"geometry of class %s (not supported)", object_getClassName(g)];
        return nil;
    }
    if (g.primitiveDataBuffer.bufferAddress) {
        RANGE(r, g, primitiveDataBuffer);
        r.primitiveDataStride = g.primitiveDataStride;
        r.primitiveDataElementSize = g.primitiveDataElementSize;
    }
    r.opaque = g.opaque;
    r.allowDuplicateIntersectionFunctionInvocation = g.allowDuplicateIntersectionFunctionInvocation;
    r.intersectionFunctionTableOffset = g.intersectionFunctionTableOffset;
    return r;
}

/* Metal 4's instances name their structure by resource ID: Metal 3's indirect instance descriptor, with its count in a
 * buffer of its own when the app gave a fixed one */
API_AVAILABLE(macos(26.0))
static MTLAccelerationStructureDescriptor *m4_instances(id<MTLDevice> device, id d, NSString **why)
{
    const BOOL fixed = IS(d, MTL4InstanceAccelerationStructureDescriptor);
    MTL4InstanceAccelerationStructureDescriptor *a = d;                 /* what both classes declare alike */
    MTL4IndirectInstanceAccelerationStructureDescriptor *b = d;
    const BOOL motion = a.instanceDescriptorType == MTLAccelerationStructureInstanceDescriptorTypeIndirectMotion;
    if (!motion && a.instanceDescriptorType != MTLAccelerationStructureInstanceDescriptorTypeIndirect) {
        *why = [NSString stringWithFormat:@"instance descriptor type %ld in a Metal 4 descriptor", (long)a.instanceDescriptorType];
        return nil;
    }
    MTLIndirectInstanceAccelerationStructureDescriptor *t = [MTLIndirectInstanceAccelerationStructureDescriptor descriptor];
    RANGE(t, a, instanceDescriptorBuffer);
    t.instanceDescriptorStride = a.instanceDescriptorStride;
    t.instanceDescriptorType = a.instanceDescriptorType;
    t.instanceTransformationMatrixLayout = a.instanceTransformationMatrixLayout;
    if (motion) {
        RANGE(t, a, motionTransformBuffer);
        t.motionTransformType = a.motionTransformType;
        t.motionTransformStride = a.motionTransformStride;
        t.maxMotionTransformCount = fixed ? a.motionTransformCount : b.maxMotionTransformCount;
    }
    if (fixed) {
        const uint32_t n = (uint32_t)a.instanceCount;
        t.maxInstanceCount = n;
        t.instanceCountBuffer = [device newBufferWithBytes:&n length:sizeof n options:MTLResourceStorageModeShared];
    } else {
        t.maxInstanceCount = b.maxInstanceCount;
        NSUInteger o = 0;
        t.instanceCountBuffer = m4_range(b.instanceCountBuffer.bufferAddress, &o, why, @"instanceCountBuffer");
        t.instanceCountBufferOffset = o;
    }
    return t;
}

MTLAccelerationStructureDescriptor *NVGMTL4ASDescriptor(id<MTLDevice> device, MTLAccelerationStructureDescriptor *d, NSString **why)
{
    if (@available(macOS 26.0, *)) {
        MTLAccelerationStructureDescriptor *r = nil;
        if (IS(d, MTL4PrimitiveAccelerationStructureDescriptor)) {
            MTLPrimitiveAccelerationStructureDescriptor *p = [MTLPrimitiveAccelerationStructureDescriptor descriptor];
            NSMutableArray *all = [NSMutableArray new];
            for (MTL4AccelerationStructureGeometryDescriptor *g in ((MTL4PrimitiveAccelerationStructureDescriptor *)d).geometryDescriptors) {
                MTLAccelerationStructureGeometryDescriptor *m = m4_geometry(g, why);
                if (!m || *why) return nil;
                [all addObject:m];
            }
            p.geometryDescriptors = all;
            MTL4PrimitiveAccelerationStructureDescriptor *m4 = (id)d;
            p.motionKeyframeCount = m4.motionKeyframeCount; p.motionStartTime = m4.motionStartTime; p.motionEndTime = m4.motionEndTime;
            p.motionStartBorderMode = m4.motionStartBorderMode; p.motionEndBorderMode = m4.motionEndBorderMode;
            r = p;
        } else if (IS(d, MTL4InstanceAccelerationStructureDescriptor) || IS(d, MTL4IndirectInstanceAccelerationStructureDescriptor)) {
            r = m4_instances(device, d, why);
        } else {
            return d;
        }
        r.usage = d.usage;
        return *why ? nil : r;
    }
    return d;
}
