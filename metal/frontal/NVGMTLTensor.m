/* SPDX-License-Identifier: GPL-3.0-only */
/* NVGMetal, Metal 4 tensors (docs/METAL4.md). A tensor is a buffer of elements plus a small descriptor buffer that the
 * shader reads (the layout of shader/nvvm_graphics/air2nvvm/src/lower_tensor.cpp):
 *   { uint64 data; uint32 element bytes; uint32 rank; int32 extent[4]; int32 stride[4] (in elements) }
 * Its resource ID is the descriptor's address, which is what an argument table (or an argument buffer) hands the shader.
 * Only with Metal 4 enabled (macOS 26); MTLTensor classes are never named as classes (the bundle also loads on 15). */
#import "NVGMTLInternal.h"
#import "NVGMTLMetal4.h"

struct nvg_tensor_desc { uint64_t data; uint32_t bytes, rank; int32_t extent[4], stride[4]; };
_Static_assert(sizeof(struct nvg_tensor_desc) == 48, "the translator's descriptor");

API_AVAILABLE(macos(26.0))
static NSUInteger element_bytes(MTLTensorDataType t)
{
    switch (t) {
    case MTLTensorDataTypeFloat32: case MTLTensorDataTypeInt32: case MTLTensorDataTypeUInt32: return 4;
    case MTLTensorDataTypeFloat16: case MTLTensorDataTypeInt16: case MTLTensorDataTypeUInt16: return 2;
    case MTLTensorDataTypeInt8: case MTLTensorDataTypeUInt8: return 1;
    default: return (NSInteger)t == MTLDataTypeBFloat ? 2 : 0;
    }
}

API_AVAILABLE(macos(26.0))
static NSError *tensor_error(NSString *what)
{
    NVGMTLLog("Metal 4: not done: %s", what.UTF8String);
    return [NSError errorWithDomain:@"MTLTensorDomain" code:1   /* MTLTensorErrorInternalError; the constant itself would not bind on macOS 15 */
                           userInfo:@{ NSLocalizedDescriptionKey: what }];
}

/* extents and strides of a descriptor; packed strides where it gives none. NO: not a shape the shaders take */
API_AVAILABLE(macos(26.0))
static BOOL tensor_shape(MTLTensorDescriptor *d, BOOL packed, struct nvg_tensor_desc *t, uint64_t *length, NSString **why)
{
    MTLTensorExtents *dims = d.dimensions, *strides = packed ? nil : d.strides;
    memset(t, 0, sizeof *t);
    t->bytes = (uint32_t)element_bytes(d.dataType);
    t->rank = (uint32_t)dims.rank;
    if (!t->bytes) { *why = [NSString stringWithFormat:@"tensor data type %ld", (long)d.dataType]; return NO; }
    if (t->rank < 1 || t->rank > 4) { *why = [NSString stringWithFormat:@"tensor of rank %u", t->rank]; return NO; }
    uint64_t next = 1, last = 1;
    for (uint32_t i = 0; i < 4; i++) {
        const NSInteger e = i < t->rank ? [dims extentAtDimensionIndex:i] : 1;
        const NSInteger s = strides && i < strides.rank ? [strides extentAtDimensionIndex:i] : (NSInteger)next;
        if (e < 1 || s < 0 || e > INT32_MAX || s > INT32_MAX) { *why = @"tensor extents or strides out of range"; return NO; }
        t->extent[i] = (int32_t)e;
        t->stride[i] = i < t->rank ? (int32_t)s : 0;
        next = (uint64_t)s * (uint64_t)e;
        if (i < t->rank) last += (uint64_t)(e - 1) * (uint64_t)s;
        if (last > INT32_MAX) { *why = @"tensor of more than 2^31 elements"; return NO; }
    }
    *length = last * t->bytes;
    return YES;
}

API_AVAILABLE(macos(26.0))
static MTLTensorExtents *tensor_extents(const int32_t *v, uint32_t rank)
{
    NSInteger x[4] = { 0 };
    for (uint32_t i = 0; i < rank; i++) x[i] = v[i];
    return [[NSClassFromString(@"MTLTensorExtents") alloc] initWithRank:rank values:x];
}

API_AVAILABLE(macos(26.0))
@interface NVGMTLTensor : NSObject <MTLTensor>
{
@public
    struct nvg_tensor_desc _t;
    id<MTLBuffer> _data, _desc;
    NSUInteger _offset;
    MTLTensorDataType _type;
    MTLTensorUsage _usage;
    id<MTLDevice> _device;
}
@property (nonatomic, copy) NSString *label;
@end

@implementation NVGMTLTensor
- (instancetype)initWithDevice:(id<MTLDevice>)device descriptor:(MTLTensorDescriptor *)d shape:(struct nvg_tensor_desc)t
                          data:(id<MTLBuffer>)data offset:(NSUInteger)offset
{
    if (!(self = [super init])) return nil;
    _device = device; _data = data; _offset = offset; _type = d.dataType; _usage = d.usage; _t = t;
    _t.data = data.gpuAddress + offset;
    _desc = [device newBufferWithLength:sizeof _t options:MTLResourceStorageModeShared];
    if (!_desc || !_t.data) return nil;
    memcpy(_desc.contents, &_t, sizeof _t);
    NVGMTL4NoteID(NVGMTL4KindOther, self, _desc.gpuAddress);
    return self;
}
- (MTLResourceID)gpuResourceID { MTLResourceID r = { ._impl = _desc.gpuAddress }; return r; }
- (id<MTLBuffer>)nvgDescriptorBuffer { return _desc; }
- (id<MTLBuffer>)nvgDataBuffer { return _data; }
- (id<MTLBuffer>)buffer { return _data; }
- (NSUInteger)bufferOffset { return _offset; }
- (MTLTensorExtents *)dimensions { return tensor_extents(_t.extent, _t.rank); }
- (MTLTensorExtents *)strides { return tensor_extents(_t.stride, _t.rank); }
- (MTLTensorDataType)dataType { return _type; }
- (MTLTensorUsage)usage { return _usage; }
- (id<MTLDevice>)device { return _device; }
- (NSUInteger)allocatedSize { return _data.allocatedSize; }
- (MTLResourceOptions)resourceOptions { return _data.resourceOptions; }
- (MTLStorageMode)storageMode { return _data.storageMode; }
- (MTLCPUCacheMode)cpuCacheMode { return _data.cpuCacheMode; }
- (MTLHazardTrackingMode)hazardTrackingMode { return _data.hazardTrackingMode; }
- (MTLPurgeableState)setPurgeableState:(MTLPurgeableState)state { return [_data setPurgeableState:state]; }
- (id<MTLHeap>)heap { return nil; }
- (NSUInteger)heapOffset { return 0; }
- (BOOL)isAliasable { return NO; }
- (void)makeAliasable {}

/* a slice between the tensor and the CPU's bytes; only memory the CPU can see */
- (void)nvgCopySlice:(MTLTensorExtents *)origin size:(MTLTensorExtents *)size bytes:(char *)bytes strides:(MTLTensorExtents *)strides
              toCPU:(BOOL)toCPU
{
    char *mine = _data.storageMode == MTLStorageModePrivate ? NULL : (char *)_data.contents;
    if (!mine) { NVGMTLLog("Metal 4: not done: CPU access to a private tensor"); return; }
    NSInteger o[4] = { 0 }, n[4] = { 1, 1, 1, 1 }, s[4] = { 0 };
    for (uint32_t i = 0; i < _t.rank; i++) {
        o[i] = [origin extentAtDimensionIndex:i];
        n[i] = [size extentAtDimensionIndex:i];
        s[i] = [strides extentAtDimensionIndex:i];
        if (o[i] < 0 || n[i] < 0 || o[i] + n[i] > _t.extent[i]) { NVGMTLLog("Metal 4: not done: tensor slice out of range"); return; }
    }
    for (NSInteger d = 0; d < n[3]; d++)
        for (NSInteger c = 0; c < n[2]; c++)
            for (NSInteger b = 0; b < n[1]; b++)
                for (NSInteger a = 0; a < n[0]; a++) {
                    const NSInteger at = (o[0] + a) * _t.stride[0] + (o[1] + b) * _t.stride[1] + (o[2] + c) * _t.stride[2] +
                                         (o[3] + d) * _t.stride[3];
                    char *t = mine + _offset + at * _t.bytes, *u = bytes + (a * s[0] + b * s[1] + c * s[2] + d * s[3]) * _t.bytes;
                    memcpy(toCPU ? u : t, toCPU ? t : u, _t.bytes);
                }
}
- (void)replaceSliceOrigin:(MTLTensorExtents *)origin sliceDimensions:(MTLTensorExtents *)size withBytes:(const void *)bytes
                   strides:(MTLTensorExtents *)strides
{
    [self nvgCopySlice:origin size:size bytes:(char *)bytes strides:strides toCPU:NO];
}
- (void)getBytes:(void *)bytes strides:(MTLTensorExtents *)strides fromSliceOrigin:(MTLTensorExtents *)origin
 sliceDimensions:(MTLTensorExtents *)size
{
    [self nvgCopySlice:origin size:size bytes:bytes strides:strides toCPU:YES];
}
@end

API_AVAILABLE(macos(26.0))
static id<MTLTensor> tensor_over(id<MTLDevice> device, id<MTLBuffer> data, NSUInteger offset, MTLTensorDescriptor *d,
                                 struct nvg_tensor_desc t, uint64_t length, NSError **error)
{
    if (offset % t.bytes || offset > data.length || length > data.length - offset) {
        if (error) *error = tensor_error(@"tensor does not fit in its buffer");
        return nil;
    }
    NVGMTLTensor *x = [[NVGMTLTensor alloc] initWithDevice:device descriptor:d shape:t data:data offset:offset];
    if (!x && error) *error = tensor_error(@"tensor: no memory");
    return x;
}

@implementation NVGMTLDevice (Metal4Tensors)
- (id<MTLTensor>)newTensorWithDescriptor:(MTLTensorDescriptor *)d error:(NSError **)error API_AVAILABLE(macos(26.0))
{
    struct nvg_tensor_desc t; uint64_t length = 0; NSString *why = nil;
    if (!NVGMTLMetal4Enabled()) why = @"Metal 4 is off";
    else (void)tensor_shape(d, YES, &t, &length, &why);
    if (why) { if (error) *error = tensor_error(why); return nil; }
    const MTLResourceOptions o = d.storageMode == MTLStorageModePrivate ? MTLResourceStorageModePrivate : MTLResourceStorageModeShared;
    id<MTLBuffer> data = [self newBufferWithLength:(NSUInteger)length options:o];
    if (!data) { if (error) *error = tensor_error(@"tensor: no memory"); return nil; }
    return tensor_over(self, data, 0, d, t, length, error);
}
- (MTLSizeAndAlign)tensorSizeAndAlignWithDescriptor:(MTLTensorDescriptor *)d API_AVAILABLE(macos(26.0))
{
    struct nvg_tensor_desc t; uint64_t length = 0; NSString *why = nil;
    if (!tensor_shape(d, YES, &t, &length, &why)) return (MTLSizeAndAlign){ 0, 0 };
    return (MTLSizeAndAlign){ (NSUInteger)length, 16 };
}
@end

@implementation NVGMTLBuffer (Metal4Tensors)
- (id<MTLTensor>)newTensorWithDescriptor:(MTLTensorDescriptor *)d offset:(NSUInteger)offset error:(NSError **)error
    API_AVAILABLE(macos(26.0))
{
    struct nvg_tensor_desc t; uint64_t length = 0; NSString *why = nil;
    if (!NVGMTLMetal4Enabled()) why = @"Metal 4 is off";
    else (void)tensor_shape(d, NO, &t, &length, &why);
    if (why) { if (error) *error = tensor_error(why); return nil; }
    return tensor_over(self.device, self, offset, d, t, length, error);
}
@end

/* tensor to tensor, on the GPU: one buffer copy per run along dimension 0 (per element when either is not packed) */
@implementation NVGMTLBlitCommandEncoder (Metal4Tensors)
- (void)copyFromTensor:(id<MTLTensor>)src sourceOrigin:(MTLTensorExtents *)so sourceDimensions:(MTLTensorExtents *)sd
              toTensor:(id<MTLTensor>)dst destinationOrigin:(MTLTensorExtents *)d0 destinationDimensions:(MTLTensorExtents *)dd
    API_AVAILABLE(macos(26.0))
{
    NSString *why = nil;
    NVGMTLTensor *s = (NVGMTLTensor *)src, *d = (NVGMTLTensor *)dst;
    NSInteger from[4] = { 0 }, to[4] = { 0 }, n[4] = { 1, 1, 1, 1 };
    if (![(id)src isKindOfClass:[NVGMTLTensor class]] || ![(id)dst isKindOfClass:[NVGMTLTensor class]]) why = @"tensor copy: not NVGMetal's tensors";
    else if (s->_type != d->_type || s->_t.rank != d->_t.rank) why = @"tensor copy between different data types or ranks";
    for (uint32_t i = 0; !why && i < s->_t.rank; i++) {
        from[i] = [so extentAtDimensionIndex:i]; to[i] = [d0 extentAtDimensionIndex:i]; n[i] = [sd extentAtDimensionIndex:i];
        if (n[i] != [dd extentAtDimensionIndex:i]) why = @"tensor copy between slices of different dimensions";
        else if (from[i] < 0 || to[i] < 0 || n[i] < 0 || from[i] + n[i] > s->_t.extent[i] || to[i] + n[i] > d->_t.extent[i])
            why = @"tensor copy slice out of range";
    }
    const NSInteger run = !why && s->_t.stride[0] == 1 && d->_t.stride[0] == 1 ? n[0] : 1;
    if (!why && run && n[0] / run * n[1] * n[2] * n[3] > (1 << 20)) why = @"tensor copy of more than 2^20 runs";
    if (why) { [self.nvgCommandBuffer failEncoding:tensor_error(why)]; return; }
    if (!run) return;
    for (NSInteger i3 = 0; i3 < n[3]; i3++)
        for (NSInteger i2 = 0; i2 < n[2]; i2++)
            for (NSInteger i1 = 0; i1 < n[1]; i1++)
                for (NSInteger i0 = 0; i0 < n[0]; i0 += run) {
                    const NSInteger i[4] = { i0, i1, i2, i3 };
                    NSInteger a = 0, b = 0;
                    for (uint32_t k = 0; k < s->_t.rank; k++) {
                        a += (from[k] + i[k]) * s->_t.stride[k];
                        b += (to[k] + i[k]) * d->_t.stride[k];
                    }
                    [self copyFromBuffer:s->_data sourceOffset:s->_offset + (NSUInteger)a * s->_t.bytes toBuffer:d->_data
                       destinationOffset:d->_offset + (NSUInteger)b * d->_t.bytes size:(NSUInteger)run * s->_t.bytes];
                }
}
@end
