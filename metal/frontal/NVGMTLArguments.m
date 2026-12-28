/* SPDX-License-Identifier: GPL-3.0-only */
/* NVGMetal frontal, package "argumentos": argument encoders, useResource/useHeap, indirect dispatch, no-copy buffers,
 * reflection, and the refusals of what NVGMetal does not offer (indirect command buffers, dynamic libraries, function
 * pointers). Binary archives are package 7's (NVGMTLPipelineCache.m). The work is nvg-core's (metal/core/nvg_args.h); design and limits: README-args.md.
 *
 * Capability answers stay those of M3 until the GPU probe (tools/nvgmetal_args.m) passes on the RTX: argument buffers
 * Tier 1, no function pointers, no dynamic libraries, no indirect command buffers. */
#import "NVGMTLInternal.h"
#import "NVGMTLArguments.h"
#if __has_include("NVGMTLTextures.h")
#import "NVGMTLRayTracing.h"   /* acceleration structures in useResource */
#import "NVGMTLTextures.h"   /* NVGMTLTextureOnBuffer: textures over no-copy buffers */
#import "NVGMTLMetal4.h"
#endif
#import <objc/runtime.h>
#include <stdatomic.h>
#include "nvg_args.h"
#include "nvg_sealed.h"   /* the copy-once rule for no-copy ranges */
#include "air2nvvm_api.h"
#include "nvg_shader.h"   /* nvg_shader_keep_refused */

/* each kind of refusal logged once per process (an app may call it every frame) */
/* ==== no-copy buffers ============================================================================================== */
/* A Shared buffer over the app's own pages. Not an NVGMTLBuffer subclass: that class destroys its nvg_buffer itself,
 * and this one must free the import and run the app's deallocator after the GPU (nvg_args_nocopy_destroy). It answers
 * -core like NVGMTLBuffer, which is all the encoders send. */
@interface NVGMTLNoCopyBuffer : NSObject <MTLBuffer, NVGMTLTracked>
- (instancetype)initWithDevice:(NVGMTLDevice *)device buffer:(struct nvg_buffer *)b import:(struct nvg_nocopy *)nc
                       options:(MTLResourceOptions)options deallocator:(void (^)(void *, NSUInteger))deallocator;
- (struct nvg_buffer *)core;
@end

struct dealloc_ctx { void *block; void *p; NSUInteger length; };   /* block: CFBridgingRetain'd, or NULL */
static void run_deallocator(void *x)
{
    struct dealloc_ctx *c = x;
    if (c->block) {
        void (^b)(void *, NSUInteger) = (void (^)(void *, NSUInteger))CFBridgingRelease(c->block);
        b(c->p, c->length);
    }
    free(c);
}

@implementation NVGMTLNoCopyBuffer {
    NVGMTLDevice *_device;
    struct nvg_buffer *_b;
    struct nvg_nocopy *_nc;
    MTLResourceOptions _options;
    void (^_deallocator)(void *, NSUInteger);
    NSString *_label;
}
@synthesize label = _label;
- (instancetype)initWithDevice:(NVGMTLDevice *)device buffer:(struct nvg_buffer *)b import:(struct nvg_nocopy *)nc
                       options:(MTLResourceOptions)options deallocator:(void (^)(void *, NSUInteger))deallocator
{
    if (!(self = [super init])) {
        nvg_args_nocopy_destroy(device.core, b, nc, NULL, NULL);
        return nil;
    }
    _device = device; _b = b; _nc = nc; _options = options; _deallocator = [deallocator copy];
    return self;
}
- (void)dealloc
{
    struct dealloc_ctx *c = calloc(1, sizeof *c);
    if (c) {
        c->p = _b->contents; c->length = (NSUInteger)_b->length;
        c->block = _deallocator ? (void *)CFBridgingRetain(_deallocator) : NULL;
    } else NVGMTLLog("no-copy buffer: no memory for its deallocator, which will not run");
    /* the buffer goes now (once the GPU is done), the imported pages after it, then the app gets them back */
    nvg_args_nocopy_destroy(_device.core, _b, _nc, c ? run_deallocator : NULL, c);
}
- (struct nvg_buffer *)core { return _b; }
- (uint64_t)nvgRid { return _b->rid; }
- (id<MTLDevice>)device { return _device; }
- (NSUInteger)length { return (NSUInteger)_b->length; }
- (void *)contents { return _b->contents; }
/* B5: an address read here may be kept (the app's own tables, an argument buffer): a rebuild may not move it */
- (uint64_t)gpuAddress
{
    nvg_buffer_name_address(_b);
    if (NVGMTLMetal4Enabled()) NVGMTL4NoteBuffer((id<MTLBuffer>)self, _b->address, _b->length);
    return _b->address;
}
- (MTLResourceID)gpuResourceID { MTLResourceID r; r._impl = _b->rid; return r; }
- (MTLResourceOptions)resourceOptions { return _options; }
- (MTLStorageMode)storageMode { return (MTLStorageMode)((_options & MTLResourceStorageModeMask) >> MTLResourceStorageModeShift); }
- (MTLCPUCacheMode)cpuCacheMode { return (MTLCPUCacheMode)(_options & MTLResourceCPUCacheModeMask); }
- (MTLHazardTrackingMode)hazardTrackingMode { return MTLHazardTrackingModeTracked; }
- (NSUInteger)allocatedSize { return (NSUInteger)_b->length; }
- (id<MTLHeap>)heap { return nil; }
- (NSUInteger)heapOffset { return 0; }
- (BOOL)isAliasable { return NO; }
- (void)makeAliasable {}
- (MTLPurgeableState)setPurgeableState:(MTLPurgeableState)state { (void)state; return MTLPurgeableStateNonVolatile; }
- (void)didModifyRange:(NSRange)range { (void)range; }   /* the app's pages, coherent */
- (void)addDebugMarker:(NSString *)marker range:(NSRange)range { (void)marker; (void)range; }
- (void)removeAllDebugMarkers {}
/* a linear texture over the app's pages: the image is made for host-allocation memory, which Vulkan requires to bind it
 * to the imported pages (package Angry Birds; the driver's refusal is logged with its reason) */
- (id<MTLTexture>)newTextureWithDescriptor:(MTLTextureDescriptor *)d offset:(NSUInteger)o bytesPerRow:(NSUInteger)r
{
#if __has_include("NVGMTLTextures.h")
    return NVGMTLTextureOnBuffer(self, _b, d, o, r, VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT);
#else
    (void)d; (void)o; (void)r;
    NVGMTLLogOnce("a texture over a no-copy buffer needs the textures package", nil);
    return nil;
#endif
}
/* The host-imported buffer is a separate class, not a subclass of NVGMTLBuffer.
 * Mirror the private linear-texture contract without losing its external handle type. */
- (id<MTLTexture>)newLinearTextureWithDescriptor:(MTLTextureDescriptor *)d offset:(NSUInteger)o
                                   bytesPerRow:(NSUInteger)r bytesPerImage:(NSUInteger)bpi
{
    if (d.depth > 1 || d.arrayLength > 1) {
        NVGMTLLog("no-copy newLinearTextureWithDescriptor: %lux%lux%lu, %lu layers: only one image (bytesPerImage %lu)",
                  (unsigned long)d.width, (unsigned long)d.height, (unsigned long)d.depth,
                  (unsigned long)d.arrayLength, (unsigned long)bpi);
        return nil;
    }
    return [self newTextureWithDescriptor:d offset:o bytesPerRow:r];
}
/* Preserve host-allocation handle type for an alias. A restricted snapshot
 * can still work when the driver's linear-image requirements refuse it. */
- (id<MTLTexture>)newTiledTextureWithDescriptor:(MTLTextureDescriptor *)d offset:(NSUInteger)o bytesPerRow:(NSUInteger)r
{
#if __has_include("NVGMTLTextures.h")
    return NVGMTLTiledBacking(self, _b, d, o, r, VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT);
#else
    (void)d; (void)o; (void)r; return nil;
#endif
}
- (id<MTLBuffer>)newRemoteBufferViewForDevice:(id<MTLDevice>)device { (void)device; return nil; }
- (id<MTLBuffer>)remoteStorageBuffer { return nil; }
@end

/* ==== argument encoders ============================================================================================ */
@interface NVGMTLArgumentEncoder : NSObject <MTLArgumentEncoder>
- (instancetype)initWithDevice:(id<MTLDevice>)device layout:(struct nvg_arg_layout *)l;
@end

@implementation NVGMTLArgumentEncoder {
    id<MTLDevice> _device;
    struct nvg_arg_layout *_l;      /* owned */
    id<MTLBuffer> _buffer;
    uint8_t *_base;                 /* _buffer.contents + the encoding's offset, or NULL */
    NSUInteger _room;               /* bytes of _buffer from _base */
    NSString *_label;
}
@synthesize label = _label;
- (instancetype)initWithDevice:(id<MTLDevice>)device layout:(struct nvg_arg_layout *)l
{
    if (!(self = [super init])) { free(l); return nil; }
    _device = device; _l = l;
    return self;
}
- (void)dealloc { free(_l); }
- (id<MTLDevice>)device { return _device; }
- (NSUInteger)encodedLength { return _l->length; }
- (NSUInteger)alignment { return _l->alignment; }

- (void)setArgumentBuffer:(id<MTLBuffer>)buffer offset:(NSUInteger)offset
{
    _buffer = buffer; _base = NULL; _room = 0;
    if (!buffer) return;
    uint8_t *p = buffer.contents;
    if (!p) { NVGMTLLogOnce("an argument buffer the CPU cannot write (Private) given to an MTLArgumentEncoder", nil); return; }
    if (offset > buffer.length || buffer.length - offset < _l->length) {
        NVGMTLLog("argument buffer: %lu bytes at offset %lu do not fit a buffer of %lu: nothing is encoded", (unsigned long)_l->length,
                  (unsigned long)offset, (unsigned long)buffer.length);
        return;
    }
    _base = p + offset; _room = buffer.length - offset;
}
- (void)setArgumentBuffer:(id<MTLBuffer>)buffer startOffset:(NSUInteger)start arrayElement:(NSUInteger)element
{
    NSUInteger stride = (_l->length + _l->alignment - 1) / _l->alignment * _l->alignment;
    [self setArgumentBuffer:buffer offset:start + element * stride];
}

/* the element of [[id(index)]] if it holds kind (NVG_DT_POINTER / TEXTURE / SAMPLER, or 0 for a constant) */
- (uint8_t *)slot:(NSUInteger)index kind:(uint32_t)kind what:(const char *)what
{
    if (!_base) { NVGMTLLogOnce("MTLArgumentEncoder used without an argument buffer", nil); return NULL; }
    uint32_t off = 0;
    const struct nvg_arg_member *m = index <= UINT32_MAX ? nvg_args_find(_l, (uint32_t)index, &off) : NULL;
    int handle = m && (m->data_type == NVG_DT_POINTER || m->data_type == NVG_DT_TEXTURE || m->data_type == NVG_DT_SAMPLER);
    if (!m || (kind ? m->data_type != kind : handle)) {
        NVGMTLLog("MTLArgumentEncoder %s at index %lu: the encoder holds %s there", what, (unsigned long)index,
                  m ? "another kind of argument" : "nothing");
        return NULL;
    }
    return _base + off;
}
- (void)setBuffer:(id<MTLBuffer>)buffer offset:(NSUInteger)offset atIndex:(NSUInteger)index
{
    uint8_t *p = [self slot:index kind:NVG_DT_POINTER what:"setBuffer"];
    if (p) nvg_args_put64(p, 0, buffer ? buffer.gpuAddress + offset : 0);
}
- (void)setBuffers:(const id<MTLBuffer> __unsafe_unretained *)buffers offsets:(const NSUInteger *)offsets withRange:(NSRange)range
{
    for (NSUInteger i = 0; i < range.length; i++) [self setBuffer:buffers[i] offset:offsets[i] atIndex:range.location + i];
}
/* a texture's and a sampler's handle is its gpuResourceID: the heap index in the low word (NVGMTLArguments.h) */
- (void)setTexture:(id<MTLTexture>)texture atIndex:(NSUInteger)index
{
    uint8_t *p = [self slot:index kind:NVG_DT_TEXTURE what:"setTexture"];
    if (p) nvg_args_put64(p, 0, texture ? texture.gpuResourceID._impl : 0);
}
- (void)setTextures:(const id<MTLTexture> __unsafe_unretained *)textures withRange:(NSRange)range
{
    for (NSUInteger i = 0; i < range.length; i++) [self setTexture:textures[i] atIndex:range.location + i];
}
- (void)setSamplerState:(id<MTLSamplerState>)sampler atIndex:(NSUInteger)index
{
    uint8_t *p = [self slot:index kind:NVG_DT_SAMPLER what:"setSamplerState"];
    if (p) nvg_args_put64(p, 0, sampler ? sampler.gpuResourceID._impl : 0);
}
- (void)setSamplerStates:(const id<MTLSamplerState> __unsafe_unretained *)samplers withRange:(NSRange)range
{
    for (NSUInteger i = 0; i < range.length; i++) [self setSamplerState:samplers[i] atIndex:range.location + i];
}
- (void *)constantDataAtIndex:(NSUInteger)index { return [self slot:index kind:0 what:"constantDataAtIndex"]; }

/* what the layouts never hold (nvg_args_layout refuses those arguments with the reason) */
/* M12 phase 2: what kernels that encode indirect commands read, 64 bits each: a pipeline state's gpuResourceID, an ICB's
 * records' address (NVGMTLIndirect.m) */
- (void)setRenderPipelineState:(id<MTLRenderPipelineState>)p atIndex:(NSUInteger)i
{
    uint8_t *s = [self slot:i kind:NVG_DT_POINTER what:"setRenderPipelineState"];
    if (s) nvg_args_put64(s, 0, p ? p.gpuResourceID._impl : 0);
}
- (void)setRenderPipelineStates:(const id<MTLRenderPipelineState> __unsafe_unretained *)p withRange:(NSRange)r
{
    for (NSUInteger k = 0; k < r.length; k++) [self setRenderPipelineState:p[k] atIndex:r.location + k];
}
- (void)setComputePipelineState:(id<MTLComputePipelineState>)p atIndex:(NSUInteger)i
{
    uint8_t *s = [self slot:i kind:NVG_DT_POINTER what:"setComputePipelineState"];
    if (s) nvg_args_put64(s, 0, p ? p.gpuResourceID._impl : 0);
}
- (void)setComputePipelineStates:(const id<MTLComputePipelineState> __unsafe_unretained *)p withRange:(NSRange)r
{
    for (NSUInteger k = 0; k < r.length; k++) [self setComputePipelineState:p[k] atIndex:r.location + k];
}
- (void)setIndirectCommandBuffer:(id<MTLIndirectCommandBuffer>)b atIndex:(NSUInteger)i
{
    uint8_t *s = [self slot:i kind:NVG_DT_POINTER what:"setIndirectCommandBuffer"];
    if (s) nvg_args_put64(s, 0, b ? b.gpuResourceID._impl : 0);
}
- (void)setIndirectCommandBuffers:(const id<MTLIndirectCommandBuffer> __unsafe_unretained *)b withRange:(NSRange)r
{
    for (NSUInteger k = 0; k < r.length; k++) [self setIndirectCommandBuffer:b[k] atIndex:r.location + k];
}
- (void)setAccelerationStructure:(id<MTLAccelerationStructure>)a atIndex:(NSUInteger)i
{
    uint8_t *s = [self slot:i kind:NVG_DT_POINTER what:"setAccelerationStructure"];
    struct nvg_as *as = a ? NVGMTLAccelerationStructureCore(a) : NULL;
    if (s) nvg_args_put64(s, 0, as ? nvg_as_query_address(as) : 0);
}
/* M5: a table is its buffer's address (NVGMTLFunctionTables.m) */
- (void)setVisibleFunctionTable:(id<MTLVisibleFunctionTable>)t atIndex:(NSUInteger)i
{
    [self setBuffer:[(id)t isKindOfClass:[NVGMTLVisibleFunctionTable class]] ? ((NVGMTLVisibleFunctionTable *)t).buffer : nil offset:0 atIndex:i];
}
- (void)setVisibleFunctionTables:(const id<MTLVisibleFunctionTable> __unsafe_unretained *)t withRange:(NSRange)r
{
    for (NSUInteger k = 0; k < r.length; k++) [self setVisibleFunctionTable:t ? t[k] : nil atIndex:r.location + k];
}
/* M36: a table is its buffer's address */
- (void)setIntersectionFunctionTable:(id<MTLIntersectionFunctionTable>)t atIndex:(NSUInteger)i
{
    uint8_t *s = [self slot:i kind:NVG_DT_POINTER what:"setIntersectionFunctionTable"];
    if (s) nvg_args_put64(s, 0, t ? t.gpuResourceID._impl : 0);
}
- (void)setIntersectionFunctionTables:(const id<MTLIntersectionFunctionTable> __unsafe_unretained *)t withRange:(NSRange)r
{
    for (NSUInteger k = 0; k < r.length; k++) [self setIntersectionFunctionTable:t ? t[k] : nil atIndex:r.location + k];
}
- (id<MTLArgumentEncoder>)newArgumentEncoderForBufferAtIndex:(NSUInteger)index
{
    NVGMTLLog("newArgumentEncoderForBufferAtIndex:%lu: a nested argument buffer's encoder comes from its function "
              "(newArgumentEncoderWithBufferIndex:), not from an encoder", (unsigned long)index);
    return nil;
}
@end

/* ==== reflection =================================================================================================== */
/* air2nvvm's reflection of one function, read once and kept with it */
@interface NVGMTLReflectBox : NSObject
@property (nonatomic, readonly) struct nvg_reflect *r;
@end
@implementation NVGMTLReflectBox { struct nvg_reflect _r; }
- (struct nvg_reflect *)r { return &_r; }
- (void)dealloc { nvg_reflect_free(&_r); }
@end

static const void *kReflectKey = &kReflectKey;

static NVGMTLReflectBox *reflect(NVGMTLFunction *f, NSString **why)
{
    NVGMTLReflectBox *box = objc_getAssociatedObject(f, kReflectKey);
    if (box) return box;
    const char *entry = f.name.UTF8String, *fc = f.fcArgument.UTF8String;
    /* --link-auto: a vertex, mesh or fragment function's varyings get locations as the pipeline gives them (nvg_shader);
     * without it air2nvvm refuses any varying that is not [[user(...)]]-linked ("no --link location") */
    const char *argv[8] = { "--entry", entry, "--link-auto", "--heap-index", "raw", "--info-local" };   /* NVGMetal's heap (as nvg_shader) */
    int argc = 6;   /* --info-local: a mesh/object threadgroup size comes with the draw */
    if (fc) { argv[argc++] = "--fc"; argv[argc++] = fc; }
    struct air2nvvm_out o;
    int rr = air2nvvm_translate(f.air.bytes, f.air.length, argc, argv, &o);
    if (rr != AIR2NVVM_OK || !o.reflect) {
        nvg_shader_keep_refused(f.air.bytes, f.air.length, argc, argv, "reflection", o.error ? o.error : "no reflection");
        *why = [NSString stringWithFormat:@"air2nvvm: %s", o.error ? o.error : "no reflection"];
        air2nvvm_out_free(&o);
        return nil;
    }
    box = [NVGMTLReflectBox new];
    char err[200];
    int pe = nvg_reflect_parse(o.reflect, strlen(o.reflect), box.r, err, sizeof err);
    air2nvvm_out_free(&o);
    if (pe) { *why = [NSString stringWithFormat:@"reflection: %s", err]; return nil; }
    objc_setAssociatedObject(f, kReflectKey, box, OBJC_ASSOCIATION_RETAIN);   /* two threads may both read it: same result */
    return box;
}

id<MTLArgumentEncoder> NVGMTLArgsFunctionEncoder(NVGMTLFunction *function, NSUInteger index)
{
    NSString *why = nil;
    NVGMTLReflectBox *box = reflect(function, &why);
    if (!box) { NVGMTLLog("argument encoder of %s [[buffer(%lu)]]: %s", function.name.UTF8String, (unsigned long)index, why.UTF8String); return nil; }
    char err[200];
    struct nvg_arg_layout *l = index <= UINT32_MAX ? nvg_reflect_arg_layout(box.r, (uint32_t)index, err, sizeof err) : NULL;
    if (!l) {
        NVGMTLLog("argument encoder of %s [[buffer(%lu)]]: %s", function.name.UTF8String, (unsigned long)index,
                  index <= UINT32_MAX ? err : "index out of range");
        return nil;
    }
    return [[NVGMTLArgumentEncoder alloc] initWithDevice:function.device layout:l];
}

/* MTLDataType of a texture's component type ("texture2d<float, sample>" -> Float) */
static MTLDataType texture_data_type(const char *t) { return (MTLDataType)nvg_reflect_texture_data_type(t); }   /* C-119 */

/* ---- the members of a buffer's struct (MTLStructType, MTLStructMember, MTLArrayType) ------------------------------ */
/* Apple gives these classes no public initializer: subclasses that answer every getter from air2nvvm's reflection
 * (air.struct_type_info of every buffer: name, offset, type, element size and array length of each member, and the
 * members of a member that is itself a struct). */
@interface NVGMTLStructType : MTLStructType
- (instancetype)initWithMembers:(const struct nvg_reflect_member *)m count:(uint32_t)n;
@end

/* a texture inside an argument buffer (MTLTextureReferenceType): its type, component type, access and depth, as a
 * texture argument's (C-119: engines build their argument buffers from these) */
@interface NVGMTLTextureRef : MTLTextureReferenceType
- (instancetype)initWithMember:(const struct nvg_reflect_member *)m;
@end
@implementation NVGMTLTextureRef { MTLTextureType _tt; MTLDataType _dt; MTLBindingAccess _access; BOOL _depth; }
- (instancetype)initWithMember:(const struct nvg_reflect_member *)m
{
    if (!(self = [super init])) return nil;
    _tt = m->texture_type != UINT32_MAX ? (MTLTextureType)m->texture_type : MTLTextureType2D;
    _dt = texture_data_type(m->type_name);
    _access = (MTLBindingAccess)m->access;
    _depth = nvg_reflect_texture_is_depth(m->type_name) != 0;
    return self;
}
- (MTLDataType)dataType { return MTLDataTypeTexture; }
- (MTLTextureType)textureType { return _tt; }
- (MTLDataType)textureDataType { return _dt; }
- (MTLBindingAccess)access { return _access; }
- (BOOL)isDepthTexture { return _depth; }
@end

/* SEL-002: MTLPointerType of a buffer (nvg_reflect_arg_pointer / nvg_reflect_member_pointer): what it points at, the
 * element's size and alignment, and whether that is an argument buffer (apps that encode argument buffers by reflection
 * look for elementIsArgumentBuffer) */
@interface NVGMTLPointerType : MTLPointerType
- (instancetype)initWithPointer:(const struct nvg_reflect_pointer *)p structType:(MTLStructType *)st;
@end
@implementation NVGMTLPointerType { struct nvg_reflect_pointer _p; MTLStructType *_struct; }
- (instancetype)initWithPointer:(const struct nvg_reflect_pointer *)p structType:(MTLStructType *)st
{
    if (!(self = [super init])) return nil;
    _p = *p; _struct = st;
    return self;
}
- (MTLDataType)dataType { return MTLDataTypePointer; }
- (MTLDataType)elementType { return _p.element_type ? (MTLDataType)_p.element_type : MTLDataTypeNone; }
- (MTLBindingAccess)access { return (MTLBindingAccess)_p.access; }
- (NSUInteger)alignment { return _p.alignment; }
- (NSUInteger)dataSize { return _p.data_size; }
- (BOOL)elementIsArgumentBuffer { return _p.is_argument_buffer != 0; }
- (MTLStructType *)elementStructType { return _struct; }
- (MTLArrayType *)elementArrayType { return nil; }
@end

@interface NVGMTLArrayType : MTLArrayType
- (instancetype)initWithMember:(const struct nvg_reflect_member *)m;
@end
@implementation NVGMTLArrayType { MTLDataType _element; NSUInteger _length, _stride; MTLStructType *_struct; NVGMTLTextureRef *_tex; }
- (instancetype)initWithMember:(const struct nvg_reflect_member *)m
{
    if (!(self = [super init])) return nil;
    if (m->nmembers) { _element = MTLDataTypeStruct; _struct = [[NVGMTLStructType alloc] initWithMembers:m->members count:m->nmembers]; }
    else if (m->kind == NVG_ARG_TEXTURE) { _element = MTLDataTypeTexture; _tex = [[NVGMTLTextureRef alloc] initWithMember:m]; }
    else _element = m->data_type ? (MTLDataType)m->data_type : MTLDataTypeNone;
    uint32_t st = m->size, n = nvg_reflect_member_array_length(m, &st);   /* C-119: metal::array of handles too */
    _length = n ? n : m->count; _stride = st;
    return self;
}
- (MTLDataType)dataType { return MTLDataTypeArray; }
- (MTLDataType)elementType { return _element; }
- (NSUInteger)arrayLength { return _length; }
- (NSUInteger)stride { return _stride; }
- (NSUInteger)argumentIndexStride { return 0; }
- (MTLStructType *)elementStructType { return _struct; }
- (MTLArrayType *)elementArrayType { return nil; }
- (MTLTextureReferenceType *)elementTextureReferenceType { return _tex; }
- (MTLPointerType *)elementPointerType { return nil; }
@end

@interface NVGMTLStructMember : MTLStructMember
- (instancetype)initWithMember:(const struct nvg_reflect_member *)m;
@end
@implementation NVGMTLStructMember { NSString *_name; NSUInteger _offset, _index; MTLDataType _type; NVGMTLArrayType *_array; MTLStructType *_struct; NVGMTLTextureRef *_tex; NVGMTLPointerType *_ptr; }
- (instancetype)initWithMember:(const struct nvg_reflect_member *)m
{
    if (!(self = [super init])) return nil;
    _name = [NSString stringWithUTF8String:m->name];
    _offset = m->offset;
    _index = m->id >= 0 ? (NSUInteger)m->id : 0;
    if (nvg_reflect_member_array_length(m, NULL)) { _type = MTLDataTypeArray; _array = [[NVGMTLArrayType alloc] initWithMember:m]; }
    else if (m->nmembers) { _type = MTLDataTypeStruct; _struct = [[NVGMTLStructType alloc] initWithMembers:m->members count:m->nmembers]; }
    else if (m->kind == NVG_ARG_TEXTURE) { _type = MTLDataTypeTexture; _tex = [[NVGMTLTextureRef alloc] initWithMember:m]; }
    else if (m->kind == NVG_ARG_SAMPLER) _type = MTLDataTypeSampler;
    else if (m->kind == NVG_ARG_BUFFER) {
        _type = MTLDataTypePointer;
        struct nvg_reflect_pointer p;
        if (!nvg_reflect_member_pointer(m, &p)) _ptr = [[NVGMTLPointerType alloc] initWithPointer:&p structType:nil];
    }
    else _type = m->data_type ? (MTLDataType)m->data_type : MTLDataTypeNone;
    return self;
}
- (NSString *)name { return _name; }
- (NSUInteger)offset { return _offset; }
- (MTLDataType)dataType { return _type; }
- (NSUInteger)argumentIndex { return _index; }
- (MTLStructType *)structType { return _struct; }
- (MTLArrayType *)arrayType { return _array; }
- (MTLTextureReferenceType *)textureReferenceType { return _tex; }
- (MTLPointerType *)pointerType { return _ptr; }
@end

@implementation NVGMTLStructType { NSArray<MTLStructMember *> *_members; }
- (instancetype)initWithMembers:(const struct nvg_reflect_member *)m count:(uint32_t)n
{
    if (!(self = [super init])) return nil;
    NSMutableArray<MTLStructMember *> *a = [NSMutableArray arrayWithCapacity:n];
    for (uint32_t i = 0; i < n; i++) [a addObject:[[NVGMTLStructMember alloc] initWithMember:&m[i]]];
    _members = a;
    return self;
}
- (MTLDataType)dataType { return MTLDataTypeStruct; }
- (NSArray<MTLStructMember *> *)members { return _members; }
- (MTLStructMember *)memberByName:(NSString *)name
{
    for (MTLStructMember *m in _members) if ([m.name isEqualToString:name]) return m;
    return nil;
}
@end

/* the struct of a buffer argument with members, else nil */
static MTLStructType *buffer_struct(const struct nvg_reflect_arg *a)
{
    return a->kind == NVG_ARG_BUFFER && a->nmembers ? [[NVGMTLStructType alloc] initWithMembers:a->members count:a->nmembers] : nil;
}

/* One binding of a function (MTLBinding and the protocol of its kind). Argument buffers keep their function, so
 * newArgumentEncoderWithBufferBinding: can make their encoder. */
@interface NVGMTLBinding : NSObject <MTLBufferBinding, MTLTextureBinding, MTLThreadgroupBinding>
- (instancetype)initWithArgument:(const struct nvg_reflect_arg *)a function:(NVGMTLFunction *)f;
@property (nonatomic, readonly) NVGMTLFunction *function;
@end
@implementation NVGMTLBinding {
    NSString *_name;
    MTLBindingType _type;
    MTLBindingAccess _access;
    NSUInteger _index, _alignment, _size, _count;
    MTLDataType _dataType;
    MTLTextureType _textureType;
    BOOL _depth;
    NVGMTLFunction *_fn;
    MTLStructType *_struct;
    NVGMTLPointerType *_ptr;
}
- (instancetype)initWithArgument:(const struct nvg_reflect_arg *)a function:(NVGMTLFunction *)f
{
    if (!(self = [super init])) return nil;
    _name = [NSString stringWithUTF8String:a->name];
    _type = (MTLBindingType)a->kind;
    _access = (MTLBindingAccess)a->access;
    _index = a->index; _alignment = a->alignment; _size = a->data_size; _count = a->count ? a->count : 1;
    _dataType = a->data_type ? (MTLDataType)a->data_type : (a->indirect || a->nmembers) ? MTLDataTypeStruct : MTLDataTypeNone;
    _textureType = a->texture_type != UINT32_MAX ? (MTLTextureType)a->texture_type : MTLTextureType2D;
    if (a->kind == NVG_ARG_TEXTURE) {
        _dataType = texture_data_type(a->type_name);
        _depth = nvg_reflect_texture_is_depth(a->type_name) != 0;
    }
    if (a->kind == NVG_ARG_BUFFER && a->indirect) _fn = f;
    _struct = buffer_struct(a);
    struct nvg_reflect_pointer p;
    if (!nvg_reflect_arg_pointer(a, &p)) _ptr = [[NVGMTLPointerType alloc] initWithPointer:&p structType:_struct];
    return self;
}
- (NVGMTLFunction *)function { return _fn; }
- (NSString *)name { return _name; }
- (MTLBindingType)type { return _type; }
- (MTLBindingAccess)access { return _access; }
- (NSUInteger)index { return _index; }
- (BOOL)isUsed { return YES; }       /* air2nvvm lists the arguments the function declares and reaches */
- (BOOL)isArgument { return YES; }
- (NSUInteger)bufferAlignment { return _alignment; }
- (NSUInteger)bufferDataSize { return _size; }
- (MTLDataType)bufferDataType { return _dataType; }
- (MTLStructType *)bufferStructType { return _struct; }
- (MTLPointerType *)bufferPointerType { return _ptr; }
- (MTLTextureType)textureType { return _textureType; }
- (MTLDataType)textureDataType { return _dataType; }
- (BOOL)isDepthTexture { return _depth; }
- (NSUInteger)arrayLength { return _count; }
- (NSUInteger)threadgroupMemoryAlignment { return _alignment; }
- (NSUInteger)threadgroupMemoryDataSize { return _size; }
@end

NSArray<id<MTLBinding>> *NVGMTLArgsBindings(NVGMTLFunction *function, NSError **error)
{
    NSString *why = nil;
    NVGMTLReflectBox *box = reflect(function, &why);
    if (!box || !box.r->has_arguments) {
        if (error) *error = NVGMTLError(MTLLibraryErrorUnsupported, @"reflection of %@: %@", function.name,
                                        why ? why : @"air2nvvm gave no arguments");
        return nil;
    }
    NSMutableArray<id<MTLBinding>> *b = [NSMutableArray arrayWithCapacity:box.r->nargs];
    for (uint32_t i = 0; i < box.r->nargs; i++) {
        if (box.r->args[i].kind > NVG_ARG_SAMPLER) continue;   /* only the four kinds MTLBindingType names */
        [b addObject:[[NVGMTLBinding alloc] initWithArgument:&box.r->args[i] function:function]];
    }
    return b;
}

/* One argument as the deprecated MTLArgument (vertexArguments, fragmentArguments, MTLComputePipelineReflection.arguments):
 * what older engines read (Asphalt 8+ looks its uniforms up by name in bufferStructType.members). */
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
@interface NVGMTLArgument : MTLArgument
- (instancetype)initWithBinding:(NVGMTLBinding *)b;
@end
@implementation NVGMTLArgument { NVGMTLBinding *_b; }
- (instancetype)initWithBinding:(NVGMTLBinding *)b
{
    if (!(self = [super init])) return nil;
    _b = b;
    return self;
}
- (NSString *)name { return _b.name; }
- (MTLArgumentType)type { return (MTLArgumentType)_b.type; }        /* Buffer, ThreadgroupMemory, Texture, Sampler: the same values */
- (MTLArgumentAccess)access { return (MTLArgumentAccess)_b.access; }  /* ReadOnly, ReadWrite, WriteOnly: the same values */
- (NSUInteger)index { return _b.index; }
- (BOOL)isActive { return YES; }
- (NSUInteger)bufferAlignment { return _b.bufferAlignment; }
- (NSUInteger)bufferDataSize { return _b.bufferDataSize; }
- (MTLDataType)bufferDataType { return _b.bufferDataType; }
- (MTLStructType *)bufferStructType { return _b.bufferStructType; }
- (MTLPointerType *)bufferPointerType { return _b.bufferPointerType; }
- (NSUInteger)threadgroupMemoryAlignment { return _b.threadgroupMemoryAlignment; }
- (NSUInteger)threadgroupMemoryDataSize { return _b.threadgroupMemoryDataSize; }
- (MTLTextureType)textureType { return _b.textureType; }
- (MTLDataType)textureDataType { return _b.textureDataType; }
- (BOOL)isDepthTexture { return [_b isDepthTexture]; }
- (NSUInteger)arrayLength { return _b.arrayLength; }
@end

NSArray<MTLArgument *> *NVGMTLArgsArguments(NVGMTLFunction *function, NSError **error)
{
    NSArray<id<MTLBinding>> *b = NVGMTLArgsBindings(function, error);
    if (!b) return nil;
    NSMutableArray<MTLArgument *> *a = [NSMutableArray arrayWithCapacity:b.count];
    for (id<MTLBinding> x in b) [a addObject:[[NVGMTLArgument alloc] initWithBinding:(NVGMTLBinding *)x]];
    return a;
}
#pragma clang diagnostic pop

@interface NVGMTLComputeReflection : MTLComputePipelineReflection
- (instancetype)initWithBindings:(NSArray<id<MTLBinding>> *)bindings arguments:(NSArray *)arguments;
@end
@implementation NVGMTLComputeReflection { NSArray<id<MTLBinding>> *_bindingList; NSArray *_args; }
- (instancetype)initWithBindings:(NSArray<id<MTLBinding>> *)bindings arguments:(NSArray *)arguments
{
    if (!(self = [super init])) return nil;
    _bindingList = bindings; _args = arguments;
    return self;
}
- (NSArray<id<MTLBinding>> *)bindings { return _bindingList; }
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
- (NSArray<MTLArgument *> *)arguments { return _args; }   /* the same bindings as MTLArgument (NVGMTLArgsArguments) */
#pragma clang diagnostic pop
@end

MTLComputePipelineReflection *NVGMTLArgsComputeReflection(NVGMTLFunction *function, NSError **error)
{
    NSArray<id<MTLBinding>> *b = NVGMTLArgsBindings(function, error);
    if (!b) return nil;
    NSMutableArray *a = [NSMutableArray arrayWithCapacity:b.count];
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    for (id<MTLBinding> x in b) [a addObject:[[NVGMTLArgument alloc] initWithBinding:(NVGMTLBinding *)x]];
#pragma clang diagnostic pop
    return [[NVGMTLComputeReflection alloc] initWithBindings:b arguments:a];
}

/* ==== useResource / useHeap ======================================================================================== */
static int rid_of(id r, uint64_t *rid)
{
    if ([r isKindOfClass:[NVGMTLBuffer class]]) { *rid = ((NVGMTLBuffer *)r).core->rid; return 1; }
    if ([r respondsToSelector:@selector(nvgRid)]) { *rid = [(id<NVGMTLTracked>)r nvgRid]; return 1; }
    return 0;
}

void NVGMTLArgsUseResource(NVGMTLCommandBuffer *cb, id<MTLResource> resource, MTLResourceUsage usage, uint64_t stages)
{
    if (!resource) return;
    [cb keep:resource];
    NVGMTLPassDumpUse(cb, resource, usage, NO);   /* NVG_PASS_DUMP */
    struct nvg_as *as = NVGMTLAccelerationStructureCore(resource);
    if (as) { nvg_as_use(cb.cmd, as); return; }     /* ray tracing package: a structure a shader traces */
    uint64_t rid = 0;
    if (!rid_of(resource, &rid)) {
        [cb failEncoding:NVGMTLError(MTLCommandBufferErrorInvalidResource, @"useResource of a %s, which NVGMetal does not track",
                                     object_getClassName(resource))];
        return;
    }
    if (!rid) return;   /* an indirect command buffer only the CPU encodes: no GPU memory to order (M12) */
    nvg_args_use(cb.cmd, rid, (uint32_t)usage & (NVG_USAGE_READ | NVG_USAGE_WRITE | NVG_USAGE_SAMPLE), stages);
}

void NVGMTLArgsUseHeap(NVGMTLCommandBuffer *cb, id<MTLHeap> heap, uint64_t stages)
{
    if (!heap) return;
    [cb keep:heap];
    NVGMTLPassDumpUse(cb, heap, 0, YES);   /* NVG_PASS_DUMP */
    struct nvg_cmd *c = cb.cmd;
    /* a heap's resources are read and written: Metal gives no usage for useHeap */
    const uint32_t usage = NVG_USAGE_READ | NVG_USAGE_WRITE;
    if ([heap respondsToSelector:@selector(nvgForEachRid:)]) {
        [(id<NVGMTLTracked>)heap nvgForEachRid:^(uint64_t rid) { nvg_args_use(c, rid, usage, stages); }];
        return;
    }
    uint64_t rid = 0;
    if (!rid_of(heap, &rid)) {
        [cb failEncoding:NVGMTLError(MTLCommandBufferErrorInvalidResource, @"useHeap of a %s, which NVGMetal does not track",
                                     object_getClassName(heap))];
        return;
    }
    nvg_args_use(c, rid, usage, stages);
}

uint64_t NVGMTLArgsRenderStages(MTLRenderStages s)
{
    uint64_t b = 0;
    if (s & MTLRenderStageVertex) b |= NVG_STAGE_VERTEX_SHADER;
    if (s & MTLRenderStageFragment) b |= NVG_STAGE_FRAGMENT_SHADER;
    if (s & MTLRenderStageObject) b |= NVG_STAGE_TASK_SHADER;
    if (s & MTLRenderStageMesh) b |= NVG_STAGE_MESH_SHADER;
    if (s & MTLRenderStageTile) b |= NVG_STAGE_FRAGMENT_SHADER;   /* tile shaders are refused by render; never less ordered */
    return b;
}

/* ==== the device =================================================================================================== */
/* runs the caller's deallocator of a no-copy range NVGMetal copied, when the copy goes */
@interface NVGMTLNoCopyRelease : NSObject
@property (nonatomic) void *pointer;
@property (nonatomic) NSUInteger length;
@property (nonatomic, copy) void (^block)(void *, NSUInteger);
@end
@implementation NVGMTLNoCopyRelease
- (void)dealloc { if (_block) _block(_pointer, _length); }
@end
static char kNoCopyReleaseKey;

/* K1 24H241 18:03: WindowServer's 66 MB and 16 MB read-only no-copy ranges: the ICD will not import them and then
 * refused a Shared copy of that size (-2, with no call to the RM; small ones work). Their copy goes to video memory
 * instead, in 4 MB pieces; -contents stays the caller's pages, which are read only, so both keep the same bytes. */
@interface NVGMTLUploadedBuffer : NVGMTLBuffer {
@public
    void *_pages;
}
@end
@implementation NVGMTLUploadedBuffer
- (void *)contents { return _pages; }
@end
static id<MTLBuffer> uploaded_copy(NVGMTLDevice *device, void *p, NSUInteger length, MTLResourceOptions options)
{
    struct nvg_buffer *b = NULL;
    if (nvg_buffer_create(device.core, length, NVG_STORAGE_PRIVATE, &b)) return nil;
    NVGMTLUploadedBuffer *dst = [[NVGMTLUploadedBuffer alloc] initWithDevice:device buffer:b options:options];
    if (!dst) return nil;
    dst->_pages = p;
    const NSUInteger piece = length < (4u << 20) ? length : (4u << 20);
    id<MTLBuffer> stage = [device newBufferWithLength:piece options:MTLResourceStorageModeShared];
    id<MTLCommandQueue> q = stage ? [device newCommandQueue] : nil;
    if (!q) return nil;
    for (NSUInteger at = 0; at < length; at += piece) {
        const NSUInteger n = length - at < piece ? length - at : piece;
        memcpy(stage.contents, (const uint8_t *)p + at, n);
        id<MTLCommandBuffer> cb = [q commandBuffer];
        id<MTLBlitCommandEncoder> blit = [cb blitCommandEncoder];
        [blit copyFromBuffer:stage sourceOffset:0 toBuffer:dst destinationOffset:at size:n];
        [blit endEncoding];
        [cb commit];
        [cb waitUntilCompleted];
        if (cb.status != MTLCommandBufferStatusCompleted) return nil;
    }
    return dst;
}

@implementation NVGMTLDevice (Arguments)
/* Tier 2 (gpuResourceID and gpuAddress written by the app) is implemented; it is announced once the GPU probe passes.
 * argumentBuffersSupport is package P6's (NVGMTLCaps.m): Tier 2 when the claim ARGBUF_TIER2 has that run. */
/* supportsDynamicLibraries / supportsRenderDynamicLibraries: claim DYNAMIC_LIBRARIES (NVGMTLCaps.m) */
/* supportsFunctionPointers / supportsFunctionPointersFromRender: claim FUNCTION_POINTERS (NVGMTLCaps.m) */
/* supportsRaytracing / supportsRaytracingFromRender: claim RAYTRACING (NVGMTLCaps.m); motion blur (moving geometry and
 * instances, emulated: NVGMTLRayTracing.m) comes with it */
- (BOOL)supportsPrimitiveMotionBlur { return self.supportsRaytracing; }
- (id)targetDeviceArchitecture { return nil; }   /* no Apple GPU architecture: NVGMetal's archives are its own (package 7) */

- (id<MTLArgumentEncoder>)newArgumentEncoderWithArguments:(NSArray<MTLArgumentDescriptor *> *)arguments
{
    NSUInteger n = arguments.count;
    struct nvg_arg_desc *a = n ? calloc(n, sizeof *a) : NULL;
    if (n && !a) { NVGMTLLog("newArgumentEncoderWithArguments: out of memory"); return nil; }
    for (NSUInteger i = 0; i < n; i++) {
        MTLArgumentDescriptor *x = arguments[i];
        if (x.index > UINT32_MAX || x.arrayLength > UINT32_MAX || x.constantBlockAlignment > UINT32_MAX) {
            free(a); NVGMTLLog("newArgumentEncoderWithArguments: argument %lu out of range", (unsigned long)i); return nil;
        }
        a[i] = (struct nvg_arg_desc){ (uint32_t)x.dataType, (uint32_t)x.index, (uint32_t)x.arrayLength, (uint32_t)x.access,
                                      (uint32_t)x.textureType, (uint32_t)x.constantBlockAlignment };
    }
    char why[200];
    struct nvg_arg_layout *l = n <= UINT32_MAX ? nvg_args_layout(a, (uint32_t)n, why, sizeof why) : NULL;
    free(a);
    if (!l) { NVGMTLLog("newArgumentEncoderWithArguments: %s", why); return nil; }
    return [[NVGMTLArgumentEncoder alloc] initWithDevice:self layout:l];
}
- (id<MTLArgumentEncoder>)newArgumentEncoderWithBufferBinding:(id<MTLBufferBinding>)binding
{
    if ([(id)binding isKindOfClass:[NVGMTLBinding class]] && ((NVGMTLBinding *)binding).function)
        return NVGMTLArgsFunctionEncoder(((NVGMTLBinding *)binding).function, binding.index);
    NVGMTLLog("newArgumentEncoderWithBufferBinding: %s is not an argument buffer binding of an NVGMetal function",
              binding ? object_getClassName(binding) : "nil");
    return nil;
}

- (id<MTLBuffer>)newBufferWithBytesNoCopy:(void *)p length:(NSUInteger)length options:(MTLResourceOptions)options
                              deallocator:(void (^)(void *, NSUInteger))deallocator
{
    MTLStorageMode st = (MTLStorageMode)((options & MTLResourceStorageModeMask) >> MTLResourceStorageModeShift);
    if (st != MTLStorageModeShared && st != MTLStorageModeManaged) {
        NVGMTLLog("newBufferWithBytesNoCopy: storage mode %lu refused (the app's pages are shared memory)", (unsigned long)st);
        return nil;
    }
    /* K1 24H241 (2026-12-10): WindowServer's 4K no-copy buffers (66 MB) are pages the ICD will not import (-2), and a
     * nil here left SkyLight without its composite. The reference driver copies such a range once when it is mapped read only
     * and privately (nothing but a protection change can alter its bytes, so the copy stays exact); the same rule here,
     * in nvg_sealed.h. The copy is a Shared buffer of NVGMetal's own; the caller's deallocator runs when it goes. */
    /* K1 24H241 (16:03): the same 66 MB range was read only but not sealed (shared or with a pager), and nil left
     * SkyLight without its composite again. A read-only range is copied once too: if another task changes those pages
     * later, this buffer keeps the first bytes (the reference driver resyncs such a range at every submission; not done here). */
    /* K1 24H241 (18:28): the protection is read before any import. The ICD always asks to write the pages, so an import
     * of a read-only range cannot work, and the vkAllocateMemory right after the refused one answered -2 as well: the
     * copy and the 1920x1080 texture that followed were lost. */
    const BOOL sealed = nvg_seal_range_here(p, length);
    char how[160] = "";
    if (!sealed && !nvg_seal_readonly_here(p, length, how, sizeof how)) {
        id<MTLBuffer> b = [self nvgImportBytesNoCopy:p length:length options:options deallocator:deallocator];
        if (!b) NVGMTLLog("newBufferWithBytesNoCopy (%lu bytes at %p): not imported, and the pages are writable or not mapped (%s): no copy",
                          (unsigned long)length, p, how);
        return b;
    }
    MTLResourceOptions own = (options & ~MTLResourceStorageModeMask) | MTLResourceStorageModeShared;
    id<MTLBuffer> copy = [self newBufferWithBytes:p length:length options:own];
    if (!copy && (copy = uploaded_copy(self, p, length, own)))
        NVGMTLLog("newBufferWithBytesNoCopy (%lu bytes at %p): copied to video memory", (unsigned long)length, p);
    if (!copy) { NVGMTLLog("newBufferWithBytesNoCopy (%lu bytes at %p): the copy failed too", (unsigned long)length, p); return nil; }
    if (deallocator) {
        NVGMTLNoCopyRelease *rel = [NVGMTLNoCopyRelease new];
        rel.pointer = p; rel.length = length; rel.block = deallocator;
        objc_setAssociatedObject(copy, &kNoCopyReleaseKey, rel, OBJC_ASSOCIATION_RETAIN);
    }
    static _Atomic int said;
    if (atomic_fetch_add(&said, 1) < 4)
        NVGMTLLog("newBufferWithBytesNoCopy (%lu bytes at %p): %s: copied once%s%s",
                  (unsigned long)length, p, sealed ? "read only and private" : "read only, shared", sealed ? "" : "; ", how);
    return copy;
}
/* the import alone: newTextureWithBytesNoCopy needs the caller's pages themselves, never a copy */
- (id<MTLBuffer>)nvgImportBytesNoCopy:(void *)p length:(NSUInteger)length options:(MTLResourceOptions)options
                          deallocator:(void (^)(void *, NSUInteger))deallocator
{
    struct nvg_buffer *b = NULL;
    struct nvg_nocopy *nc = NULL;
    char why[200];
    int r = nvg_args_buffer_nocopy(self.core, p, length, &b, &nc, why, sizeof why);
    if (r) { NVGMTLLog("newBufferWithBytesNoCopy (%lu bytes at %p): %s", (unsigned long)length, p, why); return nil; }
    return [[NVGMTLNoCopyBuffer alloc] initWithDevice:self buffer:b import:nc options:options deallocator:deallocator];
}

/* M6: a library compiled as MTLLibraryTypeDynamic, or read from its .metallib. Its functions are linked into each
 * pipeline that names it in preloadedLibraries (or whose library was compiled against it), as the driver of reference
 * does it: statically, at pipeline creation (NVGMTLLinkFunction) */
- (id<MTLDynamicLibrary>)newDynamicLibrary:(id<MTLLibrary>)library error:(NSError **)error
{ if (error) *error = nil;
    if (![(id)library isKindOfClass:[NVGMTLLibrary class]]) {
        if (error) *error = NVGMTLError(MTLDynamicLibraryErrorInvalidFile, @"newDynamicLibrary: the library is not one of this device's");
        return nil;
    }
    NVGMTLLibrary *l = (NVGMTLLibrary *)library;
    if (l.type != MTLLibraryTypeDynamic) {
        if (error) *error = NVGMTLError(MTLDynamicLibraryErrorInvalidFile, @"newDynamicLibrary (%@): not a library of type Dynamic",
                                        library.label ? library.label : @"library");
        return nil;
    }
    return [[NVGMTLDynamicLibrary alloc] initWithDevice:self library:l];
}
- (id<MTLDynamicLibrary>)newDynamicLibraryWithURL:(NSURL *)url error:(NSError **)error
{ if (error) *error = nil;
    NSError *e = nil;
    NVGMTLLibrary *l = (NVGMTLLibrary *)[self newLibraryWithURL:url error:&e];
    if (!l) {
        if (error) *error = NVGMTLError(MTLDynamicLibraryErrorInvalidFile, @"newDynamicLibraryWithURL (%@): %@", url.path,
                                        e.localizedDescription ?: @"unreadable");
        return nil;
    }
    if (!l.nvgInstallName) l.nvgInstallName = url.path;
    return [self newDynamicLibrary:l error:error];
}
@end

/* ==== the compute encoder ========================================================================================== */
@implementation NVGMTLComputeCommandEncoder (Arguments)
- (void)dispatchThreadgroupsWithIndirectBuffer:(id<MTLBuffer>)b indirectBufferOffset:(NSUInteger)o threadsPerThreadgroup:(MTLSize)tg
{
    NVGMTLCommandBuffer *cb = self.nvgCommandBuffer;
    if (!b) { [cb failEncoding:NVGMTLError(MTLCommandBufferErrorInvalidResource, @"indirect dispatch without a buffer")]; return; }
    [cb keep:b];
    if (tg.width > UINT32_MAX || tg.height > UINT32_MAX || tg.depth > UINT32_MAX) {
        [cb failEncoding:NVGMTLError(MTLCommandBufferErrorInvalidResource, @"indirect dispatch: threadgroup size out of range")];
        return;
    }
    const uint32_t t[3] = { (uint32_t)tg.width, (uint32_t)tg.height, (uint32_t)tg.depth };
    if (![self nvgPrepareDispatch]) return;
    nvg_args_dispatch_indirect(self.core, ((NVGMTLBuffer *)b).core, o, t);
}
/* executeCommandsInBuffer: NVGMTLIndirect.m */
/* setVisibleFunctionTable(s):atBufferIndex: NVGMTLFunctionTables.m */
@end

/* ==== the render encoder (package "render", NVGMTLRender.h): its draws ask every hook, both stages ================= */
#if __has_include("NVGMTLRender.h")
#import "NVGMTLRender.h"
#import "NVGMTLMetal4.h"
@implementation NVGMTLRenderCommandEncoder (Arguments)
static const MTLRenderStages kBothStages = MTLRenderStageVertex | MTLRenderStageFragment;
- (void)useResource:(id<MTLResource>)r usage:(MTLResourceUsage)usage { [self useResource:r usage:usage stages:kBothStages]; }
- (void)useResource:(id<MTLResource>)r usage:(MTLResourceUsage)usage stages:(MTLRenderStages)stages
{
    NVGMTL_TRACE(self.nvgCommandBuffer, @"useResource %s %p usage %lu stages %lu", r ? object_getClassName(r) : "nil", (__bridge void *)r,
                 (unsigned long)usage, (unsigned long)stages);
    NVGMTLArgsUseResource(self.nvgCommandBuffer, r, usage, NVGMTLArgsRenderStages(stages));
}
- (void)useResources:(const id<MTLResource> __unsafe_unretained *)r count:(NSUInteger)n usage:(MTLResourceUsage)usage
{
    for (NSUInteger i = 0; i < n; i++) [self useResource:r[i] usage:usage stages:kBothStages];
}
- (void)useResources:(const id<MTLResource> __unsafe_unretained *)r count:(NSUInteger)n usage:(MTLResourceUsage)usage
              stages:(MTLRenderStages)stages
{
    for (NSUInteger i = 0; i < n; i++) [self useResource:r[i] usage:usage stages:stages];
}
- (void)useHeap:(id<MTLHeap>)heap { [self useHeap:heap stages:kBothStages]; }
- (void)useHeap:(id<MTLHeap>)heap stages:(MTLRenderStages)stages
{
    NVGMTLArgsUseHeap(self.nvgCommandBuffer, heap, NVGMTLArgsRenderStages(stages));
}
- (void)useHeaps:(const id<MTLHeap> __unsafe_unretained *)h count:(NSUInteger)n { for (NSUInteger i = 0; i < n; i++) [self useHeap:h[i] stages:kBothStages]; }
- (void)useHeaps:(const id<MTLHeap> __unsafe_unretained *)h count:(NSUInteger)n stages:(MTLRenderStages)stages
{
    for (NSUInteger i = 0; i < n; i++) [self useHeap:h[i] stages:stages];
}
/* executeCommandsInBuffer: NVGMTLIndirect.m */
@end
#endif

/* ==== dynamic libraries (M6) ======================================================================================== */
@implementation NVGMTLDynamicLibrary {
    id<MTLDevice> _device;
}
@synthesize label = _label;
- (instancetype)initWithDevice:(id<MTLDevice>)device library:(NVGMTLLibrary *)library
{
    if (!(self = [super init])) return nil;
    _device = device; _library = library; _label = library.label;
    return self;
}
- (id<MTLDevice>)device { return _device; }
- (NSString *)installName { return _library.nvgInstallName ?: @""; }
/* the container, as Apple's compiler reads a dynamic library of MTLCompileOptions.libraries to resolve the extern
 * functions of the source it links against it (as the reference driver's dylib answers it) */
- (dispatch_data_t)airData NS_RETURNS_RETAINED   /* Metal releases what it gets (+1): vissum ronda 19, zombie OS_dispatch_data */
{
    NSData *d = _library.data;
    return d.length ? dispatch_data_create(d.bytes, d.length, NULL, DISPATCH_DATA_DESTRUCTOR_DEFAULT) : dispatch_data_empty;
}
- (BOOL)serializeToURL:(NSURL *)url error:(NSError **)error
{
    NSError *e = nil;
    if ([_library.data writeToURL:url options:NSDataWritingAtomic error:&e]) { if (error) *error = nil; return YES; }
    if (error) *error = NVGMTLError(MTLDynamicLibraryErrorUnsupported, @"serializeToURL (%@): %@", url.path, e.localizedDescription);
    return NO;
}
@end
