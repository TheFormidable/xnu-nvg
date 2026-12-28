/* SPDX-License-Identifier: GPL-3.0-only */
/* NVGMetal frontal, ray tracing (package "rt", nvg_rt.h, metal/core/README-rt.md):
 *   MTLAccelerationStructure, MTLAccelerationStructureCommandEncoder (build, refit, copy, compacted size, copy and compact),
 *   -[MTLDevice accelerationStructureSizesWithDescriptor:], newAccelerationStructureWithSize:/WithDescriptor:,
 *   -[MTLCommandBuffer accelerationStructureCommandEncoder], setAccelerationStructure:atBufferIndex: of the compute encoder
 *   and of the render encoder's vertex and fragment stages.
 * On for applications, off for macOS's own processes (nvg_frontal.c, NVGMETAL_RAYTRACING=1/0 overrides): the proprietary
 * driver loads its CUDA module for a device with acceleration structures. Without it every call below is refused.
 * Motion is emulated (the driver offers it only to ray tracing pipelines, these are ray queries): keyframed triangles, boxes
 * and curves (nvg_rt.h: NVG_AS_GEOM_MOTION_*) and moving instances (NVG_AS_INSTANCE_*MOTION), which the shader traces one
 * after another, so a ray costs more the more instances move.
 * A heap is charged for its acceleration structures, which keep their own memory, and intersection
 * function tables bind as their buffer (NVGMTLProtocolGaps.m). */
#import "NVGMTLInternal.h"
#import "NVGMTLRayTracing.h"
#import "NVGMTLRender.h"
#import "NVGMTLMetal4.h"
#include "nvg_render.h"

static struct nvg_buffer *buffer_core(id<MTLBuffer> b)
{
    if (!b) return NULL;
    return [(id)b isKindOfClass:[NVGMTLBuffer class]] ? [(NVGMTLBuffer *)b core] : NULL;
}

/* ==== the acceleration structure ==================================================================================== */
@implementation NVGMTLAccelerationStructure {
    NVGMTLDevice *_device;
    struct nvg_as *_as;
    NSString *_label;
    id<MTLBuffer> _place;
}
@synthesize label = _label;
- (void)setNvgPlace:(id<MTLBuffer>)place { _place = place; }
- (instancetype)initWithDevice:(NVGMTLDevice *)device as:(struct nvg_as *)as
{
    if (!(self = [super init])) { nvg_as_destroy(device.core, as); return nil; }
    _device = device; _as = as;
    return self;
}
- (void)dealloc { if (_as) nvg_as_destroy(_device.core, _as); }   /* released once the GPU is done with it */
- (struct nvg_as *)core { return _as; }
- (uint64_t)nvgRid { return nvg_as_rid(_as); }
- (id<MTLDevice>)device { return _device; }
- (NSUInteger)size { return (NSUInteger)nvg_as_size(_as); }
/* the handle an argument buffer would hold: the structure's GPU address, what a shader finds at its buffer index */
- (MTLResourceID)gpuResourceID
{
    MTLResourceID r; r._impl = nvg_as_query_address(_as);
    if (NVGMTLMetal4Enabled()) NVGMTL4NoteID(NVGMTL4KindOther, self, r._impl);
    return r;
}
- (MTLResourceOptions)resourceOptions { return MTLResourceStorageModePrivate; }
- (MTLStorageMode)storageMode { return MTLStorageModePrivate; }
- (MTLCPUCacheMode)cpuCacheMode { return MTLCPUCacheModeDefaultCache; }
- (MTLHazardTrackingMode)hazardTrackingMode { return MTLHazardTrackingModeTracked; }
- (NSUInteger)allocatedSize { return (NSUInteger)nvg_as_size(_as); }
- (id<MTLHeap>)heap { return _place.heap; }
- (NSUInteger)heapOffset { return _place.heapOffset; }
- (BOOL)isAliasable { return NO; }
- (void)makeAliasable {}
- (MTLPurgeableState)setPurgeableState:(MTLPurgeableState)state { (void)state; return MTLPurgeableStateNonVolatile; }
@end

struct nvg_as *NVGMTLAccelerationStructureCore(id as)
{
    return [as isKindOfClass:[NVGMTLAccelerationStructure class]] ? [(NVGMTLAccelerationStructure *)as core] : NULL;
}

/* the layout properties are newer than some SDKs: read through KVC (MTLMatrixLayoutRowMajor = 1, column major = 0) */
static uint32_t matrix_row_major(id descriptor, NSString *key)
{
    @try { return [[descriptor valueForKey:key] integerValue] == 1 ? 1 : 0; }
    @catch (NSException *e) { return 0; }
}

/* ==== Metal's descriptors to nvg_rt's ================================================================================ */
static BOOL is_motion_curve_geometry(id g)
{
    Class k = NSClassFromString(@"MTLAccelerationStructureMotionCurveGeometryDescriptor");
    return k && [g isKindOfClass:k];
}
static BOOL is_curve_geometry(id g)
{
    Class k = NSClassFromString(@"MTLAccelerationStructureCurveGeometryDescriptor");
    return k && [g isKindOfClass:k];
}

/* a geometry's keyframe storage (vertices, boxes or control points; radii), keys entries each */
struct motion_keys { const struct nvg_buffer **v, **r; uint64_t *vo, *ro; };

static NSString *convert_keys(NSArray<MTLMotionKeyframeData *> *a, const struct nvg_buffer **v, uint64_t *o, NSUInteger keys)
{
    if (keys < 2 || a.count != keys) return [NSString stringWithFormat:@"%lu keyframes for a motionKeyframeCount of %lu", (unsigned long)a.count, (unsigned long)keys];
    for (NSUInteger i = 0; i < keys; i++) {
        if (!(v[i] = buffer_core(a[i].buffer))) return @"a keyframe's buffer is not an NVGMetal buffer";
        o[i] = a[i].offset;
    }
    return nil;
}

/* what static and moving curve geometry share, through KVC: macOS 14, the SDK may be older */
static NSString *convert_curve_shape(id g, struct nvg_as_geometry *o)
{
    id<MTLBuffer> ib = [g valueForKey:@"indexBuffer"];
    o->count = (uint32_t)[[g valueForKey:@"segmentCount"] unsignedLongValue];
    o->index = buffer_core(ib);
    o->index_offset = [[g valueForKey:@"indexBufferOffset"] unsignedLongValue];
    o->points_stride = (uint32_t)[[g valueForKey:@"controlPointStride"] unsignedLongValue];
    o->radii_stride = (uint32_t)[[g valueForKey:@"radiusStride"] unsignedLongValue];
    const long cpf = [[g valueForKey:@"controlPointFormat"] longValue], rf = [[g valueForKey:@"radiusFormat"] longValue];
    if ((cpf != MTLAttributeFormatFloat3 && cpf != MTLAttributeFormatHalf3) || (rf != MTLAttributeFormatFloat && rf != MTLAttributeFormatHalf))
        return [NSString stringWithFormat:@"curve control point format %ld or radius format %ld", cpf, rf];
    const long basis = [[g valueForKey:@"curveBasis"] longValue], points = [[g valueForKey:@"segmentControlPointCount"] longValue],
               type = [[g valueForKey:@"curveType"] longValue], caps = [[g valueForKey:@"curveEndCaps"] longValue];
    if (basis < 0 || basis > 3 || points < 2 || points > 4 || type < 0 || type > 1 || caps < 0 || caps > 2) return @"curve basis, type or end caps out of range";
    o->curve_flags = (uint32_t)NVG_AS_CURVE_FLAGS(basis, points, type, caps, cpf == MTLAttributeFormatHalf3, rf == MTLAttributeFormatHalf,
                                                 [[g valueForKey:@"indexType"] longValue] == MTLIndexTypeUInt32);
    return nil;
}

/* the matrices of motion instances (both instance descriptor classes declare them alike; the type and stride are newer
 * than some systems) */
static NSString *convert_transforms(id t, struct nvg_as_desc *o, NSString *count)
{
    if (o->instance_type != NVG_AS_INSTANCE_MOTION && o->instance_type != NVG_AS_INSTANCE_INDIRECT_MOTION) return nil;
    _Static_assert(sizeof(MTLAccelerationStructureMotionInstanceDescriptor) == 44, "motion instance layout (nvg_as_convert.comp)");
    _Static_assert(offsetof(MTLAccelerationStructureMotionInstanceDescriptor, motionTransformsStartIndex) == 20, "motion instance layout");
    if (@available(macOS 14.0, *)) {
        _Static_assert(sizeof(MTLIndirectAccelerationStructureMotionInstanceDescriptor) == 48, "indirect motion instance layout");
        _Static_assert(offsetof(MTLIndirectAccelerationStructureMotionInstanceDescriptor, motionTransformsStartIndex) == 24, "indirect motion instance layout");
    }
    const NSInteger type = [t respondsToSelector:NSSelectorFromString(@"motionTransformType")] ? [[t valueForKey:@"motionTransformType"] integerValue] : 0;
    if (type != 0 && type != 1) return [NSString stringWithFormat:@"motion transform type %ld", (long)type];
    o->transforms_component = type == 1;   /* MTLTransformTypeComponent */
    id<MTLBuffer> b = [t valueForKey:@"motionTransformBuffer"];
    o->transforms = buffer_core(b);
    if (b && !o->transforms) return @"the motion transform buffer is not an NVGMetal buffer";
    o->transforms_offset = [[t valueForKey:@"motionTransformBufferOffset"] unsignedLongValue];
    if ([t respondsToSelector:NSSelectorFromString(@"motionTransformStride")]) o->transforms_stride = (uint32_t)[[t valueForKey:@"motionTransformStride"] unsignedLongValue];
    o->ntransforms = o->transforms ? (uint32_t)[[t valueForKey:count] unsignedLongValue] : 0;
    return nil;
}

/* nil, or why a descriptor cannot be built. geoms and blas are the callers' storage for the arrays nvg_as_desc points to. */
static NSString *convert_geometry(MTLAccelerationStructureGeometryDescriptor *g, struct nvg_as_geometry *o,
                                  struct motion_keys k, NSUInteger keys)
{
    memset(o, 0, sizeof *o);
    o->opaque = g.opaque ? 1 : 0;
    o->allow_duplicate = g.allowDuplicateIntersectionFunctionInvocation ? 1 : 0;
    o->ift_offset = (uint32_t)g.intersectionFunctionTableOffset;
    if (g.primitiveDataBuffer) {
        o->data = buffer_core(g.primitiveDataBuffer);
        if (!o->data) return @"the primitive data buffer is not an NVGMetal buffer";
        o->data_offset = g.primitiveDataBufferOffset;
        o->data_size = (uint32_t)(g.primitiveDataElementSize ? g.primitiveDataElementSize : g.primitiveDataStride);
        o->data_stride = (uint32_t)(g.primitiveDataStride ? g.primitiveDataStride : g.primitiveDataElementSize);
        if (!o->data_size) return @"primitive data without an element size or stride";
    }
    if ([g isKindOfClass:[MTLAccelerationStructureMotionTriangleGeometryDescriptor class]]) {
        MTLAccelerationStructureMotionTriangleGeometryDescriptor *t = (MTLAccelerationStructureMotionTriangleGeometryDescriptor *)g;
        o->kind = NVG_AS_GEOM_MOTION_TRIANGLES;
        o->count = (uint32_t)t.triangleCount;
        NSString *why = convert_keys(t.vertexBuffers, k.v, k.vo, keys);
        if (why) return why;
        o->key_vertex = k.v; o->key_offset = k.vo; o->keys = (uint32_t)keys;
        o->vertex_stride = (uint32_t)t.vertexStride;
        o->vertex_format = t.vertexFormat == MTLAttributeFormatInvalid ? (uint32_t)MTLAttributeFormatFloat3 : (uint32_t)t.vertexFormat;
        o->index = buffer_core(t.indexBuffer);
        if (t.indexBuffer && !o->index) return @"the index buffer is not an NVGMetal buffer";
        o->index_offset = t.indexBufferOffset;
        o->index_type = (uint32_t)t.indexType;
        o->transform = buffer_core(t.transformationMatrixBuffer);
        if (t.transformationMatrixBuffer && !o->transform) return @"the transformation matrix buffer is not an NVGMetal buffer";
        o->transform_offset = t.transformationMatrixBufferOffset;
        o->transform_row_major = matrix_row_major(t, @"transformationMatrixLayout");
        return nil;
    }
    if ([g isKindOfClass:[MTLAccelerationStructureMotionBoundingBoxGeometryDescriptor class]]) {
        MTLAccelerationStructureMotionBoundingBoxGeometryDescriptor *b = (MTLAccelerationStructureMotionBoundingBoxGeometryDescriptor *)g;
        o->kind = NVG_AS_GEOM_MOTION_BOXES;
        o->count = (uint32_t)b.boundingBoxCount;
        o->boxes_stride = (uint32_t)b.boundingBoxStride;
        NSString *why = convert_keys(b.boundingBoxBuffers, k.v, k.vo, keys);
        if (why) return why;
        o->key_vertex = k.v; o->key_offset = k.vo; o->keys = (uint32_t)keys;
        return nil;
    }
    if (is_motion_curve_geometry(g)) {
        o->kind = NVG_AS_GEOM_MOTION_CURVES;
        NSString *why = convert_curve_shape(g, o);
        if (why) return why;
        if ([(id)g valueForKey:@"indexBuffer"] && !o->index) return @"the index buffer is not an NVGMetal buffer";
        o->vertex_count = (uint32_t)[[(id)g valueForKey:@"controlPointCount"] unsignedLongValue];
        why = convert_keys([(id)g valueForKey:@"controlPointBuffers"], k.v, k.vo, keys);
        if (!why) why = convert_keys([(id)g valueForKey:@"radiusBuffers"], k.r, k.ro, keys);
        if (why) return why;
        o->key_vertex = k.v; o->key_offset = k.vo; o->key_radii = k.r; o->radii_key_offset = k.ro; o->keys = (uint32_t)keys;
        return nil;
    }
    if ([g isKindOfClass:[MTLAccelerationStructureTriangleGeometryDescriptor class]]) {
        MTLAccelerationStructureTriangleGeometryDescriptor *t = (MTLAccelerationStructureTriangleGeometryDescriptor *)g;
        o->kind = NVG_AS_GEOM_TRIANGLES;
        o->count = (uint32_t)t.triangleCount;
        o->vertex = buffer_core(t.vertexBuffer);
        if (t.vertexBuffer && !o->vertex) return @"the vertex buffer is not an NVGMetal buffer";
        o->vertex_offset = t.vertexBufferOffset;
        o->vertex_stride = (uint32_t)t.vertexStride;
        o->vertex_format = t.vertexFormat == MTLAttributeFormatInvalid ? (uint32_t)MTLAttributeFormatFloat3 : (uint32_t)t.vertexFormat;
        o->index = buffer_core(t.indexBuffer);
        if (t.indexBuffer && !o->index) return @"the index buffer is not an NVGMetal buffer";
        o->index_offset = t.indexBufferOffset;
        o->index_type = (uint32_t)t.indexType;
        o->transform = buffer_core(t.transformationMatrixBuffer);
        if (t.transformationMatrixBuffer && !o->transform) return @"the transformation matrix buffer is not an NVGMetal buffer";
        o->transform_offset = t.transformationMatrixBufferOffset;
        o->transform_row_major = matrix_row_major(t, @"transformationMatrixLayout");
        return nil;
    }
    if ([g isKindOfClass:[MTLAccelerationStructureBoundingBoxGeometryDescriptor class]]) {
        MTLAccelerationStructureBoundingBoxGeometryDescriptor *b = (MTLAccelerationStructureBoundingBoxGeometryDescriptor *)g;
        o->kind = NVG_AS_GEOM_BOXES;
        o->count = (uint32_t)b.boundingBoxCount;
        o->boxes = buffer_core(b.boundingBoxBuffer);
        if (b.boundingBoxBuffer && !o->boxes) return @"the bounding box buffer is not an NVGMetal buffer";
        o->boxes_offset = b.boundingBoxBufferOffset;
        o->boxes_stride = (uint32_t)b.boundingBoxStride;
        return nil;
    }
    if (is_curve_geometry(g)) {
        id<MTLBuffer> cp = [(id)g valueForKey:@"controlPointBuffer"], rb = [(id)g valueForKey:@"radiusBuffer"];
        o->kind = NVG_AS_GEOM_CURVES;
        NSString *why = convert_curve_shape(g, o);
        if (why) return why;
        o->points = buffer_core(cp); o->radii = buffer_core(rb);
        if (!o->points || !o->radii || !o->index) return @"a curve geometry needs NVGMetal control point, radius and index buffers";
        o->points_offset = [[(id)g valueForKey:@"controlPointBufferOffset"] unsignedLongValue];
        o->radii_offset = [[(id)g valueForKey:@"radiusBufferOffset"] unsignedLongValue];
        return nil;
    }
    return [NSString stringWithFormat:@"geometry descriptor of class %s (not supported)", object_getClassName(g)];
}

static NSString *convert_descriptor(MTLAccelerationStructureDescriptor *d, struct nvg_as_desc *o, NSMutableData *geoms, NSMutableData *blas)
{
    memset(o, 0, sizeof *o);
    o->usage = (uint32_t)d.usage;
    if ([d isKindOfClass:[MTLPrimitiveAccelerationStructureDescriptor class]]) {
        MTLPrimitiveAccelerationStructureDescriptor *p = (MTLPrimitiveAccelerationStructureDescriptor *)d;
        o->type = NVG_AS_PRIMITIVE;
        NSArray<MTLAccelerationStructureGeometryDescriptor *> *a = p.geometryDescriptors;
        if (!a.count) return @"a primitive acceleration structure descriptor without geometry";
        geoms.length = a.count * sizeof(struct nvg_as_geometry);
        struct nvg_as_geometry *g = geoms.mutableBytes;
        const NSUInteger keys = p.motionKeyframeCount;   /* 1: no motion */
        const BOOL moving = keys > 1 && keys <= 64;
        if (keys > 64) return [NSString stringWithFormat:@"%lu keyframes (at most 64)", (unsigned long)keys];
        struct motion_keys all = { NULL, NULL, NULL, NULL };
        if (moving) {
            const NSUInteger total = a.count * keys;
            blas.length = 2 * total * (sizeof *all.v + sizeof *all.vo);
            all.v = blas.mutableBytes; all.r = all.v + total;
            all.vo = (uint64_t *)(void *)(all.r + total); all.ro = all.vo + total;
            o->motion_start = p.motionStartTime; o->motion_end = p.motionEndTime;
            o->motion_vanish = (p.motionStartBorderMode == MTLMotionBorderModeVanish ? NVG_AS_MOTION_VANISH_START : 0) |
                               (p.motionEndBorderMode == MTLMotionBorderModeVanish ? NVG_AS_MOTION_VANISH_END : 0);
        }
        for (NSUInteger i = 0; i < a.count; i++) {
            struct motion_keys k = { NULL, NULL, NULL, NULL };
            if (moving) k = (struct motion_keys){ all.v + i * keys, all.r + i * keys, all.vo + i * keys, all.ro + i * keys };
            NSString *why = convert_geometry(a[i], &g[i], k, keys);
            if (why) return [NSString stringWithFormat:@"geometry %lu: %@", (unsigned long)i, why];
        }
        o->geom = g; o->ngeom = (uint32_t)a.count;
        return nil;
    }
    if ([d isKindOfClass:[MTLInstanceAccelerationStructureDescriptor class]]) {
        MTLInstanceAccelerationStructureDescriptor *t = (MTLInstanceAccelerationStructureDescriptor *)d;
        o->type = NVG_AS_INSTANCE;
        o->ninstances = (uint32_t)t.instanceCount;
        o->instances = buffer_core(t.instanceDescriptorBuffer);
        if (t.instanceDescriptorBuffer && !o->instances) return @"the instance descriptor buffer is not an NVGMetal buffer";
        o->instances_offset = t.instanceDescriptorBufferOffset;
        o->instance_stride = (uint32_t)t.instanceDescriptorStride;
        o->instance_type = (uint32_t)t.instanceDescriptorType;
        o->matrix_row_major = matrix_row_major(t, @"instanceTransformationMatrixLayout");
        NSArray<id<MTLAccelerationStructure>> *a = t.instancedAccelerationStructures;
        blas.length = (a.count ? a.count : 1) * sizeof(struct nvg_as *);
        struct nvg_as **list = blas.mutableBytes;
        for (NSUInteger i = 0; i < a.count; i++) {
            if (!(list[i] = NVGMTLAccelerationStructureCore(a[i]))) return @"an instanced acceleration structure is not an NVGMetal one";
        }
        o->blas = (struct nvg_as *const *)list; o->nblas = (uint32_t)a.count;
        return convert_transforms(t, o, @"motionTransformCount");
    }
    if ([d isKindOfClass:[MTLIndirectInstanceAccelerationStructureDescriptor class]]) {
        MTLIndirectInstanceAccelerationStructureDescriptor *t = (MTLIndirectInstanceAccelerationStructureDescriptor *)d;
        o->type = NVG_AS_INSTANCE;
        o->ninstances = (uint32_t)t.maxInstanceCount;
        o->instances = buffer_core(t.instanceDescriptorBuffer);
        if (t.instanceDescriptorBuffer && !o->instances) return @"the instance descriptor buffer is not an NVGMetal buffer";
        o->instances_offset = t.instanceDescriptorBufferOffset;
        o->instance_stride = (uint32_t)t.instanceDescriptorStride;
        o->instance_type = t.instanceDescriptorType == MTLAccelerationStructureInstanceDescriptorTypeIndirectMotion ? NVG_AS_INSTANCE_INDIRECT_MOTION
                                                                                                                    : NVG_AS_INSTANCE_INDIRECT;
        o->matrix_row_major = matrix_row_major(t, @"instanceTransformationMatrixLayout");
        o->count = buffer_core(t.instanceCountBuffer);
        if (t.instanceCountBuffer && !o->count) return @"the instance count buffer is not an NVGMetal buffer";
        o->count_offset = t.instanceCountBufferOffset;
        return convert_transforms(t, o, @"maxMotionTransformCount");
    }
    return [NSString stringWithFormat:@"descriptor of class %s (motion descriptors are not supported)", object_getClassName(d)];
}

/* the objects a descriptor reads must outlive the command buffer (retainedReferences) */
static void keep_descriptor(NVGMTLCommandBuffer *cb, MTLAccelerationStructureDescriptor *d)
{
    if ([d isKindOfClass:[MTLPrimitiveAccelerationStructureDescriptor class]]) {
        for (MTLAccelerationStructureGeometryDescriptor *g in ((MTLPrimitiveAccelerationStructureDescriptor *)d).geometryDescriptors) {
            if ([g isKindOfClass:[MTLAccelerationStructureTriangleGeometryDescriptor class]]) {
                MTLAccelerationStructureTriangleGeometryDescriptor *t = (MTLAccelerationStructureTriangleGeometryDescriptor *)g;
                [cb keep:t.vertexBuffer]; [cb keep:t.indexBuffer]; [cb keep:t.transformationMatrixBuffer];
            } else if ([g isKindOfClass:[MTLAccelerationStructureMotionTriangleGeometryDescriptor class]]) {
                MTLAccelerationStructureMotionTriangleGeometryDescriptor *t = (MTLAccelerationStructureMotionTriangleGeometryDescriptor *)g;
                for (MTLMotionKeyframeData *k in t.vertexBuffers) [cb keep:k.buffer];
                [cb keep:t.indexBuffer]; [cb keep:t.transformationMatrixBuffer];
            } else if ([g isKindOfClass:[MTLAccelerationStructureMotionBoundingBoxGeometryDescriptor class]]) {
                for (MTLMotionKeyframeData *k in ((MTLAccelerationStructureMotionBoundingBoxGeometryDescriptor *)g).boundingBoxBuffers) [cb keep:k.buffer];
            } else if (is_motion_curve_geometry(g)) {
                for (NSString *name in @[ @"controlPointBuffers", @"radiusBuffers" ])
                    for (MTLMotionKeyframeData *k in [(id)g valueForKey:name]) [cb keep:k.buffer];
                [cb keep:[(id)g valueForKey:@"indexBuffer"]];
            } else if ([g isKindOfClass:[MTLAccelerationStructureBoundingBoxGeometryDescriptor class]])
                [cb keep:((MTLAccelerationStructureBoundingBoxGeometryDescriptor *)g).boundingBoxBuffer];
            else if (is_curve_geometry(g))
                for (NSString *k in @[ @"controlPointBuffer", @"radiusBuffer", @"indexBuffer" ]) [cb keep:[(NSObject *)g valueForKey:k]];
        }
    } else if ([d isKindOfClass:[MTLInstanceAccelerationStructureDescriptor class]]) {
        MTLInstanceAccelerationStructureDescriptor *t = (MTLInstanceAccelerationStructureDescriptor *)d;
        [cb keep:t.instanceDescriptorBuffer];
        for (id<MTLAccelerationStructure> a in t.instancedAccelerationStructures) [cb keep:a];
        [cb keep:t.motionTransformBuffer];
    } else if ([d isKindOfClass:[MTLIndirectInstanceAccelerationStructureDescriptor class]]) {
        MTLIndirectInstanceAccelerationStructureDescriptor *t = (MTLIndirectInstanceAccelerationStructureDescriptor *)d;
        [cb keep:t.instanceDescriptorBuffer]; [cb keep:t.instanceCountBuffer]; [cb keep:t.motionTransformBuffer];
    }
}

/* ==== the device ==================================================================================================== */
@implementation NVGMTLDevice (RayTracing)
- (BOOL)nvgRayTracingEnabled { return nvg_rt_supported(self.core); }

- (MTLAccelerationStructureSizes)accelerationStructureSizesWithDescriptor:(MTLAccelerationStructureDescriptor *)descriptor
{
    MTLAccelerationStructureSizes z = { 0, 0, 0 };
    if (![self nvgRayTracingEnabled]) { NVGMTLLogOnce("accelerationStructureSizesWithDescriptor: ray tracing is not enabled on this device (off for system processes and apps that build no acceleration structure; NVGMETAL_RAYTRACING=1 forces it)", nil); return z; }
    struct nvg_as_desc d;
    NSMutableData *geoms = [NSMutableData data], *blas = [NSMutableData data];
    NSString *why = nil;
    descriptor = NVGMTL4ASDescriptor(self, descriptor, &why);
    if (descriptor) why = convert_descriptor(descriptor, &d, geoms, blas);
    char err[256];
    struct nvg_as_sizes s;
    if (why || nvg_as_sizes(self.core, &d, &s, err, sizeof err)) {
        NVGMTLLog("accelerationStructureSizesWithDescriptor: refused: %s", why ? why.UTF8String : err);
        return z;
    }
    z.accelerationStructureSize = (NSUInteger)s.as_size;
    z.buildScratchBufferSize = (NSUInteger)s.build_scratch;
    z.refitScratchBufferSize = (NSUInteger)s.refit_scratch;
    return z;
}
- (id<MTLAccelerationStructure>)nvgNewAccelerationStructureOfSize:(uint64_t)size
{
    if (![self nvgRayTracingEnabled]) { NVGMTLLogOnce("newAccelerationStructure: ray tracing is not enabled on this device (off for system processes and apps that build no acceleration structure; NVGMETAL_RAYTRACING=1 forces it)", nil); return nil; }
    struct nvg_as *a = NULL;
    char err[256];
    if (nvg_as_create(self.core, size, &a, err, sizeof err)) { NVGMTLLog("newAccelerationStructure of %llu bytes refused: %s", (unsigned long long)size, err); return nil; }
    return [[NVGMTLAccelerationStructure alloc] initWithDevice:self as:a];
}
- (id<MTLAccelerationStructure>)newAccelerationStructureWithSize:(NSUInteger)size { return [self nvgNewAccelerationStructureOfSize:size]; }
- (id<MTLAccelerationStructure>)newAccelerationStructureWithDescriptor:(MTLAccelerationStructureDescriptor *)descriptor
{
    NSString *why = nil;
    MTLAccelerationStructureDescriptor *m3 = NVGMTL4ASDescriptor(self, descriptor, &why);
    if (!m3) { NVGMTLLog("newAccelerationStructureWithDescriptor: refused: %s", why.UTF8String); return nil; }
    descriptor = m3;
    MTLAccelerationStructureSizes z = [self accelerationStructureSizesWithDescriptor:descriptor];
    id<MTLAccelerationStructure> a = z.accelerationStructureSize ? [self nvgNewAccelerationStructureOfSize:z.accelerationStructureSize] : nil;
    if (a && [descriptor isKindOfClass:[MTLPrimitiveAccelerationStructureDescriptor class]])
        nvg_as_prepare_primitive(self.core, NVGMTLAccelerationStructureCore(a));
    return a;
}
@end

/* ==== the encoder =================================================================================================== */
@implementation NVGMTLAccelerationStructureCommandEncoder {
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
- (void)insertDebugSignpost:(NSString *)s { [_cb nvgSignpost:s]; }
- (void)pushDebugGroup:(NSString *)s { (void)s; }
- (void)popDebugGroup {}
- (void)endEncoding { [_cb endEncoder:self]; }

- (BOOL)refuse:(NSString *)why
{
    NVGMTLLog("acceleration structure encoder: %s", why.UTF8String);
    [_cb failEncoding:NVGMTLError(MTLCommandBufferErrorNotPermitted, @"acceleration structure encoder: %@", why)];
    return NO;
}
- (struct nvg_as *)asOf:(id<MTLAccelerationStructure>)a
{
    struct nvg_as *c = NVGMTLAccelerationStructureCore(a);
    if (!c) [self refuse:@"an acceleration structure that is not NVGMetal's"];
    else [_cb keep:a];
    return c;
}

- (void)buildAccelerationStructure:(id<MTLAccelerationStructure>)accelerationStructure descriptor:(MTLAccelerationStructureDescriptor *)descriptor
                     scratchBuffer:(id<MTLBuffer>)scratch scratchBufferOffset:(NSUInteger)offset
{
    struct nvg_as *dst = [self asOf:accelerationStructure];
    struct nvg_as_desc d;
    NSMutableData *geoms = [NSMutableData data], *blas = [NSMutableData data];
    NSString *why = convert_descriptor(descriptor, &d, geoms, blas);
    if (!dst) return;
    if (why) { [self refuse:why]; return; }
    keep_descriptor(_cb, descriptor);
    [_cb keep:scratch];
    nvg_as_build(_cb.cmd, dst, &d, buffer_core(scratch), offset);   /* a refusal is recorded in the command buffer */
}
- (void)refitAccelerationStructure:(id<MTLAccelerationStructure>)source descriptor:(MTLAccelerationStructureDescriptor *)descriptor
                       destination:(id<MTLAccelerationStructure>)destination scratchBuffer:(id<MTLBuffer>)scratch
                scratchBufferOffset:(NSUInteger)offset
{
    struct nvg_as *src = [self asOf:source], *dst = destination ? [self asOf:destination] : NULL;
    struct nvg_as_desc d;
    NSMutableData *geoms = [NSMutableData data], *blas = [NSMutableData data];
    NSString *why = convert_descriptor(descriptor, &d, geoms, blas);
    if (!src || (destination && !dst)) return;
    if (why) { [self refuse:why]; return; }
    keep_descriptor(_cb, descriptor);
    [_cb keep:scratch];
    nvg_as_refit(_cb.cmd, src, &d, dst, buffer_core(scratch), offset);
}
- (void)refitAccelerationStructure:(id<MTLAccelerationStructure>)source descriptor:(MTLAccelerationStructureDescriptor *)descriptor
                       destination:(id<MTLAccelerationStructure>)destination scratchBuffer:(id<MTLBuffer>)scratch
                scratchBufferOffset:(NSUInteger)offset options:(MTLAccelerationStructureRefitOptions)options
{
    if (options & ~(MTLAccelerationStructureRefitOptionVertexData | MTLAccelerationStructureRefitOptionPerPrimitiveData)) {
        [self refuse:[NSString stringWithFormat:@"refit options 0x%lx", (unsigned long)options]]; return;
    }
    [self refitAccelerationStructure:source descriptor:descriptor destination:destination scratchBuffer:scratch scratchBufferOffset:offset];
}
- (void)copyAccelerationStructure:(id<MTLAccelerationStructure>)source toAccelerationStructure:(id<MTLAccelerationStructure>)destination
{
    struct nvg_as *s = [self asOf:source], *d = [self asOf:destination];
    if (s && d) nvg_as_copy(_cb.cmd, s, d);
}
- (void)copyAndCompactAccelerationStructure:(id<MTLAccelerationStructure>)source toAccelerationStructure:(id<MTLAccelerationStructure>)destination
{
    struct nvg_as *s = [self asOf:source], *d = [self asOf:destination];
    if (s && d) nvg_as_compact(_cb.cmd, s, d);
}
- (void)writeCompactedAccelerationStructureSize:(id<MTLAccelerationStructure>)accelerationStructure toBuffer:(id<MTLBuffer>)buffer
                                          offset:(NSUInteger)offset
{
    struct nvg_as *a = [self asOf:accelerationStructure];
    [_cb keep:buffer];
    if (a) nvg_as_write_compacted_size(_cb.cmd, a, buffer_core(buffer), offset);
}
- (void)writeCompactedAccelerationStructureSize:(id<MTLAccelerationStructure>)accelerationStructure toBuffer:(id<MTLBuffer>)buffer
                                          offset:(NSUInteger)offset sizeDataType:(MTLDataType)sizeDataType
{
    if (sizeDataType != MTLDataTypeUInt) { [self refuse:@"the compacted size is written as a uint only"]; return; }
    [self writeCompactedAccelerationStructureSize:accelerationStructure toBuffer:buffer offset:offset];
}
/* everything the builds read is tracked by its own use; residency is not a concept of this device */
- (void)useResource:(id<MTLResource>)r usage:(MTLResourceUsage)usage { (void)usage; [_cb keep:r]; }
- (void)useResources:(const id<MTLResource> __unsafe_unretained *)r count:(NSUInteger)n usage:(MTLResourceUsage)usage
{
    (void)usage;
    for (NSUInteger i = 0; i < n; i++) [_cb keep:r[i]];
}
- (void)useHeap:(id<MTLHeap>)heap { [_cb keep:heap]; }
- (void)useHeaps:(const id<MTLHeap> __unsafe_unretained *)heaps count:(NSUInteger)n
{
    for (NSUInteger i = 0; i < n; i++) [_cb keep:heaps[i]];
}
@end

@implementation NVGMTLCommandBuffer (RayTracing)
- (id<MTLAccelerationStructureCommandEncoder>)accelerationStructureCommandEncoder
{
    if (!nvg_rt_supported(self.nvgDevice.core)) {
        NVGMTLLogOnce("accelerationStructureCommandEncoder: ray tracing is not enabled on this device (off for system processes and apps that build no acceleration structure; NVGMETAL_RAYTRACING=1 forces it)", nil);
        [self failEncoding:NVGMTLError(MTLCommandBufferErrorNotPermitted, @"accelerationStructureCommandEncoder: ray tracing is not enabled on this device")];
        return nil;
    }
    NVGMTLAccelerationStructureCommandEncoder *e = [[NVGMTLAccelerationStructureCommandEncoder alloc] initWithCommandBuffer:self];
    return [self beginEncoder:e] ? e : nil;
}
- (id<MTLAccelerationStructureCommandEncoder>)accelerationStructureCommandEncoderWithDescriptor:(MTLAccelerationStructurePassDescriptor *)d
{
    (void)d;
    return [self accelerationStructureCommandEncoder];
}
@end

/* ==== binding a structure to a shader ================================================================================ */
/* the structure's storage buffer sits at [[buffer(n)]]: the table's entry is its GPU address, which is what a ray query
 * takes (nvg_rt.h) */
@implementation NVGMTLComputeCommandEncoder (RayTracing)
- (void)setAccelerationStructure:(id<MTLAccelerationStructure>)as atBufferIndex:(NSUInteger)index
{
    struct nvg_as *a = NVGMTLAccelerationStructureCore(as);
    if (!a) {
        if (as) [self.nvgCommandBuffer failEncoding:NVGMTLError(MTLCommandBufferErrorInvalidResource, @"setAccelerationStructure: not an NVGMetal acceleration structure")];
        nvg_compute_set_buffer(self.core, (uint32_t)index, NULL, 0);
        return;
    }
    [self.nvgCommandBuffer keep:as];
    nvg_compute_set_buffer(self.core, (uint32_t)index, nvg_as_query_storage(a), NVG_AS_HEADER);
}
@end
@implementation NVGMTLRenderCommandEncoder (RayTracing)
- (void)nvgSetAccelerationStructure:(id<MTLAccelerationStructure>)as stage:(uint32_t)stage index:(NSUInteger)index
{
    struct nvg_as *a = NVGMTLAccelerationStructureCore(as);
    if (as && !a) { [self.nvgCommandBuffer failEncoding:NVGMTLError(MTLCommandBufferErrorInvalidResource, @"setAccelerationStructure: not an NVGMetal acceleration structure")]; return; }
    if (as) [self.nvgCommandBuffer keep:as];
    nvg_render_set_buffer(self.core, stage, (uint32_t)index, a ? nvg_as_query_storage(a) : NULL, a ? NVG_AS_HEADER : 0);
}
- (void)setVertexAccelerationStructure:(id<MTLAccelerationStructure>)as atBufferIndex:(NSUInteger)index
{
    [self nvgSetAccelerationStructure:as stage:NVG_RENDER_STAGE_VERTEX index:index];
}
- (void)setFragmentAccelerationStructure:(id<MTLAccelerationStructure>)as atBufferIndex:(NSUInteger)index
{
    [self nvgSetAccelerationStructure:as stage:NVG_RENDER_STAGE_FRAGMENT index:index];
}
@end
