/* SPDX-License-Identifier: GPL-3.0-only */
/* NVGMetal frontal, package "texturas": textures, samplers, heaps, texture blits and the textures and samplers of the
 * compute (and render) encoders. The work is nvg-core's (metal/core: nvg_texture, nvg_texture_blit, nvg_sampler,
 * nvg_heap; README-textures.md); these classes translate Metal's calls and keep the objects alive.
 *
 * Rules kept here: a descriptor or call NVGMetal cannot honour fails visibly (nil with an NSError where Metal has one,
 * else a log line and nil; a refused encoder call ends the command buffer in MTLCommandBufferStatusError with the
 * reason); capability answers say YES only for what was validated on the GPU (the probe tools/nvgmetal_textures.m). */
#import "NVGMTLTextures.h"
#import "NVGMTLMetal4.h"
#import "NVGMTLArguments.h"   /* nvgImportBytesNoCopy */
#import <objc/runtime.h>
#include "air2nvvm_api.h"
#include "nvg_shader.h"   /* nvg_shader_keep_refused */
#include "nvg_texture_fmt.h"
#import <IOSurface/IOSurface.h>

/* MTLSharedTextureHandle SPI (as Apple's drivers use it): made over an IOSurface, read back from it */
@interface MTLSharedTextureHandle (NVGMTLSPI)
- (instancetype)initWithIOSurface:(IOSurfaceRef)surface label:(NSString *)label;
- (IOSurfaceRef)ioSurface;
- (MTLPixelFormat)pixelFormat;
@end
#if defined(__has_include)
#if __has_include("NVGMTLRender.h")
#import "NVGMTLRender.h"
#define NVGMTL_HAVE_RENDER 1
#endif
#endif

/* what the classes of this file say to each other */
@interface NVGMTLTexture ()
- (void)nvgSetParent:(id<MTLTexture>)p level:(NSUInteger)l slice:(NSUInteger)s;
- (void)nvgSetBuffer:(id<MTLBuffer>)b offset:(NSUInteger)o bytesPerRow:(NSUInteger)bpr;
- (void)nvgSetHeap:(id<MTLHeap>)h offset:(NSUInteger)o;
@end
@interface NVGMTLHeap ()
- (instancetype)initWithDevice:(NVGMTLDevice *)device heap:(struct nvg_heap *)h descriptor:(MTLHeapDescriptor *)d;
@end

/* ---- descriptors -------------------------------------------------------------------------------------------------- */
static uint32_t storage_mode(MTLStorageMode m)
{
    switch (m) {
    case MTLStorageModeShared: return NVG_STORAGE_SHARED;
    case MTLStorageModeManaged: return NVG_STORAGE_MANAGED;
    case MTLStorageModePrivate: return NVG_STORAGE_PRIVATE;
    /* Memoryless (an app that asks for it where Apple GPUs keep it in tile memory): a Private image, as the reference does;
     * its contents are never read back by a correct app, so nothing tells the two apart. supportsMemorylessRenderTargets
     * stays NO (no tile memory to save) */
    case MTLStorageModeMemoryless: return NVG_STORAGE_PRIVATE;
    default: return 3;   /* unknown: nvg_texfmt_check refuses it with the reason */
    }
}

static uint32_t pack_swizzle(MTLTextureSwizzleChannels s)
{
    if (s.red == MTLTextureSwizzleRed && s.green == MTLTextureSwizzleGreen && s.blue == MTLTextureSwizzleBlue &&
        s.alpha == MTLTextureSwizzleAlpha)
        return 0;
    return (uint32_t)s.red | (uint32_t)s.green << 8 | (uint32_t)s.blue << 16 | (uint32_t)s.alpha << 24;
}

BOOL NVGMTLTextureDesc(MTLTextureDescriptor *d, struct nvg_texture_desc *o, NSError **error)
{
    memset(o, 0, sizeof *o);
    MTLTextureUsage u = d.usage;
     if (d.compressionType != MTLTextureCompressionTypeLossless) {
        if (error) *error = NVGMTLError(20, @"lossy texture compression is an Apple-silicon feature NVGMetal does not have");
        return NO;
    }
    o->type = (uint32_t)d.textureType;
    o->pixel_format = (uint32_t)d.pixelFormat;
    o->width = (uint32_t)d.width; o->height = (uint32_t)d.height; o->depth = (uint32_t)d.depth;
    o->mip_levels = (uint32_t)d.mipmapLevelCount; o->array_length = (uint32_t)d.arrayLength;
    o->sample_count = (uint32_t)d.sampleCount;
    o->usage = (uint32_t)(u & (MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite | MTLTextureUsageRenderTarget |
                               MTLTextureUsagePixelFormatView | MTLTextureUsageShaderAtomic));
    o->storage = storage_mode(d.storageMode);
    o->swizzle = pack_swizzle(d.swizzle);
    if (@available(macOS 26.0, *))
        if (d.placementSparsePageSize) {
            if (d.placementSparsePageSize != MTLSparsePageSize64 || d.storageMode != MTLStorageModePrivate) {
                if (error) *error = NVGMTLError(20, @"placement sparse textures: 64 KiB pages and Private storage only (the driver's)");
                return NO;
            }
            o->sparse = 1;
        }
    return YES;
}

static MTLResourceOptions options_of(MTLStorageMode s, MTLCPUCacheMode c, MTLHazardTrackingMode h)
{
    return ((MTLResourceOptions)s << MTLResourceStorageModeShift) | ((MTLResourceOptions)c << MTLResourceCPUCacheModeShift) |
           ((MTLResourceOptions)h << MTLResourceHazardTrackingModeShift);
}

/* ---- MTLTexture ----------------------------------------------------------------------------------------------------- */
@implementation NVGMTLTexture {
    NVGMTLDevice *_device;
    struct nvg_texture *_t;
    MTLTextureDescriptor *_desc;
    NSString *_label;
    id<MTLTexture> _parent;          /* a view: the texture it was made from (kept alive) */
    NSUInteger _parentLevel, _parentSlice;
    id<MTLBuffer> _buffer;           /* a texture over a buffer: the buffer (kept alive) */
    id _owner;                       /* newTextureWithBytesNoCopy: the import of the app's pages (kept alive, not shown) */
    NSUInteger _bufferOffset, _bufferBPR;
    id<MTLHeap> _heap;               /* a heap's texture */
    NSUInteger _heapOffset;
}

- (instancetype)initWithDevice:(NVGMTLDevice *)device texture:(struct nvg_texture *)t descriptor:(MTLTextureDescriptor *)d
{
    if (!(self = [super init])) return nil;
    _device = device; _t = t; _desc = [d copy];
    return self;
}
- (void)nvgSetParent:(id<MTLTexture>)p level:(NSUInteger)l slice:(NSUInteger)s { _parent = p; _parentLevel = l; _parentSlice = s; }
- (void)nvgSetBuffer:(id<MTLBuffer>)b offset:(NSUInteger)o bytesPerRow:(NSUInteger)bpr { _buffer = b; _bufferOffset = o; _bufferBPR = bpr; }
- (void)nvgSetHeap:(id<MTLHeap>)h offset:(NSUInteger)o { _heap = h; _heapOffset = o; }
- (void)nvgSetOwner:(id)owner { _owner = owner; }
- (void)destroyCore { if (_t) nvg_texture_destroy(_device.core, _t); _t = NULL; }
- (void)dealloc { [self destroyCore]; }
- (struct nvg_texture *)core { return _t; }
- (NVGMTLDevice *)nvgDevice { return _device; }
- (uint64_t)nvgRid { return _t ? _t->rid : 0; }

- (id<MTLDevice>)device { return _device; }
- (NSString *)label { return _label; }
- (void)setLabel:(NSString *)label { _label = [label copy]; }
- (MTLTextureType)textureType { return _desc.textureType; }
- (MTLPixelFormat)pixelFormat { return _desc.pixelFormat; }
- (NSUInteger)width { return _desc.width; }
- (NSUInteger)height { return _desc.height; }
- (NSUInteger)depth { return _desc.depth; }
- (NSUInteger)mipmapLevelCount { return _desc.mipmapLevelCount; }
- (NSUInteger)sampleCount { return _desc.sampleCount; }
- (NSUInteger)arrayLength { return _desc.arrayLength; }
- (MTLTextureUsage)usage { return _desc.usage; }
- (MTLTextureSwizzleChannels)swizzle { return _desc.swizzle; }
/* MTLTextureSPI, sent by CoreImage (iconservicesagent, PB6/M38) without respondsToSelector:: the four channels packed
 * one per byte, red lowest, as the reference answers (identity = 0x05040302). WAS: 0 from the SPI-STUB net, which reads
 * as "every channel zero". */
- (uint32_t)swizzleKey
{
    MTLTextureSwizzleChannels c = [self swizzle];
    return (uint32_t)c.red | (uint32_t)c.green << 8 | (uint32_t)c.blue << 16 | (uint32_t)c.alpha << 24;
}
- (MTLStorageMode)storageMode { return _desc.storageMode; }
- (MTLCPUCacheMode)cpuCacheMode { return _desc.cpuCacheMode; }
- (MTLHazardTrackingMode)hazardTrackingMode { return MTLHazardTrackingModeTracked; }   /* every resource is tracked */
- (MTLResourceOptions)resourceOptions { return options_of(_desc.storageMode, _desc.cpuCacheMode, MTLHazardTrackingModeTracked); }
- (BOOL)isFramebufferOnly { return NO; }
- (BOOL)isShareable { return NO; }
- (BOOL)isSparse { return self.core && self.core->desc.sparse; }
- (NSUInteger)firstMipmapInTail
{
    uint32_t lod, tile[3];
    uint64_t bytes;
    nvg_sparse_texture_info(self.core, &lod, &bytes, tile);
    return lod;
}
- (NSUInteger)tailSizeInBytes
{
    uint32_t lod, tile[3];
    uint64_t bytes;
    nvg_sparse_texture_info(self.core, &lod, &bytes, tile);
    return (NSUInteger)bytes;
}
- (BOOL)allowGPUOptimizedContents { return YES; }
- (MTLTextureCompressionType)compressionType { return MTLTextureCompressionTypeLossless; }
- (id<MTLTexture>)parentTexture { return _parent; }
- (NSUInteger)parentRelativeLevel { return _parentLevel; }
- (NSUInteger)parentRelativeSlice { return _parentSlice; }
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
- (id<MTLResource>)rootResource   /* deprecated in Metal, still answered */
{
    if (_parent) return _parent.rootResource;
    return _buffer ? (id<MTLResource>)_buffer : (id<MTLResource>)self;
}
#pragma clang diagnostic pop
- (id<MTLBuffer>)buffer { return _buffer; }
- (NSUInteger)bufferOffset { return _bufferOffset; }
- (NSUInteger)bufferBytesPerRow { return _bufferBPR; }
- (IOSurfaceRef)iosurface { return NULL; }
- (NSUInteger)iosurfacePlane { return 0; }
- (id<MTLHeap>)heap { return _heap; }
- (NSUInteger)heapOffset { return _heapOffset; }
- (NSUInteger)allocatedSize { return _t ? (NSUInteger)nvg_texture_allocated_size(_t) : 0; }
- (BOOL)nvgInVideoMemory { return _t && nvg_texture_in_vram(_t); }   /* for the probes (tools/probe_diag.h) */
- (BOOL)isAliasable { return _t && nvg_heap_texture_is_aliasable(_t); }
- (void)makeAliasable { if (_heap && _t) nvg_heap_texture_make_aliasable(_t); }
- (MTLPurgeableState)setPurgeableState:(MTLPurgeableState)state { (void)state; return MTLPurgeableStateNonVolatile; }
/* the set 2 heap index (what air2nvvm reads from an argument buffer's handle) in the low 32 bits; the rid's low 32
 * bits above it, for logs */
- (MTLResourceID)gpuResourceID
{
    MTLResourceID r;
    r._impl = _t ? ((uint64_t)(uint32_t)_t->rid << 32) | nvg_texture_heap_index(_t) : 0;
    if (NVGMTLMetal4Enabled()) NVGMTL4NoteID(NVGMTL4KindTexture, self, r._impl);
    return r;
}

/* ---- CPU access ---- */
static void region_of(MTLRegion r, uint32_t o[3], uint32_t s[3])
{
    o[0] = (uint32_t)r.origin.x; o[1] = (uint32_t)r.origin.y; o[2] = (uint32_t)r.origin.z;
    s[0] = (uint32_t)r.size.width; s[1] = (uint32_t)r.size.height; s[2] = (uint32_t)r.size.depth;
}
- (void)replaceRegion:(MTLRegion)region mipmapLevel:(NSUInteger)level slice:(NSUInteger)slice withBytes:(const void *)bytes
          bytesPerRow:(NSUInteger)bpr bytesPerImage:(NSUInteger)bpi
{
    uint32_t o[3], s[3];
    char why[256];
    region_of(region, o, s);
    if (!_t || nvg_texture_replace(_device.core, _t, (uint32_t)level, (uint32_t)slice, o, s, bytes, bpr, bpi, why, sizeof why))
        NVGMTLLog("replaceRegion on %s (level %lu, slice %lu) refused: %s", _label ? _label.UTF8String : "a texture",
                  (unsigned long)level, (unsigned long)slice, _t ? why : "no texture");
}
- (void)replaceRegion:(MTLRegion)region mipmapLevel:(NSUInteger)level withBytes:(const void *)bytes bytesPerRow:(NSUInteger)bpr
{
    [self replaceRegion:region mipmapLevel:level slice:0 withBytes:bytes bytesPerRow:bpr bytesPerImage:bpr * region.size.height];
}
- (void)getBytes:(void *)bytes bytesPerRow:(NSUInteger)bpr bytesPerImage:(NSUInteger)bpi fromRegion:(MTLRegion)region
     mipmapLevel:(NSUInteger)level slice:(NSUInteger)slice
{
    uint32_t o[3], s[3];
    char why[256];
    region_of(region, o, s);
    if (!_t || nvg_texture_read(_device.core, _t, (uint32_t)level, (uint32_t)slice, o, s, bytes, bpr, bpi, why, sizeof why))
        NVGMTLLog("getBytes from %s (level %lu, slice %lu) refused: %s", _label ? _label.UTF8String : "a texture",
                  (unsigned long)level, (unsigned long)slice, _t ? why : "no texture");
}
- (void)getBytes:(void *)bytes bytesPerRow:(NSUInteger)bpr fromRegion:(MTLRegion)region mipmapLevel:(NSUInteger)level
{
    [self getBytes:bytes bytesPerRow:bpr bytesPerImage:bpr * region.size.height fromRegion:region mipmapLevel:level slice:0];
}

/* ---- views ---- */
- (id<MTLTexture>)newTextureViewWithPixelFormat:(MTLPixelFormat)pf textureType:(MTLTextureType)type levels:(NSRange)levels
                                         slices:(NSRange)slices swizzle:(MTLTextureSwizzleChannels)swizzle
{
    if (!_t) return nil;
    struct nvg_texture *v = NULL;
    char why[256];
    uint32_t sw = pack_swizzle(swizzle);
    if (nvg_texture_create_view(_device.core, _t, (uint32_t)pf, (uint32_t)type, (uint32_t)levels.location, (uint32_t)levels.length,
                                (uint32_t)slices.location, (uint32_t)slices.length, sw, &v, why, sizeof why)) {
        NVGMTLLog("newTextureView (format %lu, type %lu) refused: %s", (unsigned long)pf, (unsigned long)type, why);
        return nil;
    }
    MTLTextureDescriptor *d = [_desc copy];
    d.pixelFormat = pf; d.textureType = type;
    NSUInteger one = 1;
    d.width = MAX(_desc.width >> levels.location, one);
    d.height = MAX(_desc.height >> levels.location, one);
    d.depth = type == MTLTextureType3D ? MAX(_desc.depth >> levels.location, one) : 1;
    d.mipmapLevelCount = levels.length;
    NSUInteger faces = (type == MTLTextureTypeCube || type == MTLTextureTypeCubeArray) ? 6 : 1;
    d.arrayLength = type == MTLTextureType3D ? 1 : MAX(slices.length / faces, one);
    d.swizzle = swizzle;
    NVGMTLTexture *t = [[NVGMTLTexture alloc] initWithDevice:_device texture:v descriptor:d];
    [t nvgSetParent:self level:levels.location slice:slices.location];
    return t;
}
- (id<MTLTexture>)newTextureViewWithPixelFormat:(MTLPixelFormat)pf textureType:(MTLTextureType)type levels:(NSRange)levels
                                         slices:(NSRange)slices
{
    MTLTextureSwizzleChannels ident = MTLTextureSwizzleChannelsMake(MTLTextureSwizzleRed, MTLTextureSwizzleGreen, MTLTextureSwizzleBlue,
                                                                    MTLTextureSwizzleAlpha);
    return [self newTextureViewWithPixelFormat:pf textureType:type levels:levels slices:slices swizzle:ident];
}
- (id<MTLTexture>)newTextureViewWithPixelFormat:(MTLPixelFormat)pf
{
    NSUInteger slices = _t ? (_desc.textureType == MTLTextureType3D ? 1 : _t->layers) : 1;
    return [self newTextureViewWithPixelFormat:pf textureType:_desc.textureType levels:NSMakeRange(0, _desc.mipmapLevelCount)
                                        slices:NSMakeRange(0, slices)];
}
- (MTLSharedTextureHandle *)newSharedTextureHandle
{
    /* only a texture over an IOSurface can be shared (newSharedTextureWithDescriptor: makes them so) */
    IOSurfaceRef s = [self iosurface];   /* NULL here; the IOSurface subclass (NVGMTLSurfaceTexture) answers its own */
    if (!s || self.parentTexture) { NVGMTLLog("newSharedTextureHandle: not a shared texture (no IOSurface of its own)"); return nil; }
    if (![MTLSharedTextureHandle instancesRespondToSelector:@selector(initWithIOSurface:label:)]) {
        NVGMTLLog("newSharedTextureHandle: this Metal has no -[MTLSharedTextureHandle initWithIOSurface:label:]"); return nil; }
    return [[MTLSharedTextureHandle alloc] initWithIOSurface:s label:self.label];
}
- (id<MTLTexture>)remoteStorageTexture { return nil; }
- (id<MTLTexture>)newRemoteTextureViewForDevice:(id<MTLDevice>)device { (void)device; return nil; }
@end

/* ---- MTLSamplerState ------------------------------------------------------------------------------------------------ */
@implementation NVGMTLSamplerState {
    NVGMTLDevice *_device;
    struct nvg_sampler *_s;
    NSString *_label;
}
- (instancetype)initWithDevice:(NVGMTLDevice *)device sampler:(struct nvg_sampler *)s label:(NSString *)label
{
    if (!(self = [super init])) return nil;
    _device = device; _s = s; _label = [label copy];
    return self;
}
- (void)dealloc { nvg_sampler_destroy(_device.core, _s); }
- (struct nvg_sampler *)core { return _s; }
- (id<MTLDevice>)device { return _device; }
- (NSString *)label { return _label; }
/* the set 2 heap's sampler index (supportArgumentBuffers), 0 without one */
- (MTLResourceID)gpuResourceID
{
    MTLResourceID r; r._impl = _s->id;
    if (NVGMTLMetal4Enabled()) NVGMTL4NoteID(NVGMTL4KindSampler, self, r._impl);
    return r;
}
@end

/* ---- MTLHeap -------------------------------------------------------------------------------------------------------- */
@class NVGMTLHeap;
/* a buffer made in a heap: an NVGMTLBuffer whose range goes back to the heap when it goes */
@interface NVGMTLHeapBuffer : NVGMTLBuffer
- (instancetype)initWithHeap:(NVGMTLHeap *)heap buffer:(struct nvg_buffer *)b options:(MTLResourceOptions)options
                      offset:(uint64_t)offset size:(uint64_t)size;
@end

@implementation NVGMTLHeap {
    NVGMTLDevice *_device;
    struct nvg_heap *_h;
    MTLHeapDescriptor *_desc;
    NSString *_label;
    NSHashTable *_resources;         /* weak: what was made in it (nvgForEachRid) */
}
- (instancetype)initWithDevice:(NVGMTLDevice *)device heap:(struct nvg_heap *)h descriptor:(MTLHeapDescriptor *)d
{
    if (!(self = [super init])) return nil;
    _device = device; _h = h; _desc = [d copy];
    _resources = [NSHashTable weakObjectsHashTable];
    return self;
}
- (void)dealloc { nvg_heap_destroy(_device.core, _h); }   /* the memory follows its last resource */
- (struct nvg_heap *)core { return _h; }
- (NVGMTLDevice *)nvgDevice { return _device; }
- (uint64_t)nvgRid { return 0; }   /* the heap itself is not a tracked resource: its resources are (nvgForEachRid) */
- (void)nvgForEachRid:(void (^)(uint64_t rid))block
{
    NSArray *all;
    @synchronized (self) { all = _resources.allObjects; }
    for (id r in all) {
        uint64_t rid = [r isKindOfClass:[NVGMTLTexture class]] ? [(NVGMTLTexture *)r nvgRid]
                     : [r isKindOfClass:[NVGMTLBuffer class]] ? ((NVGMTLBuffer *)r).core->rid : 0;
        if (rid) block(rid);
    }
}
- (id<MTLDevice>)device { return _device; }
- (NSString *)label { return _label; }
- (void)setLabel:(NSString *)label { _label = [label copy]; }
- (MTLStorageMode)storageMode { return _desc.storageMode; }
- (MTLCPUCacheMode)cpuCacheMode { return _desc.cpuCacheMode; }
- (MTLHazardTrackingMode)hazardTrackingMode { return MTLHazardTrackingModeTracked; }   /* nvg_heap.h: tracked */
- (MTLResourceOptions)resourceOptions { return options_of(_desc.storageMode, _desc.cpuCacheMode, MTLHazardTrackingModeTracked); }
- (MTLHeapType)type { return _desc.type; }
- (NSUInteger)size { return (NSUInteger)nvg_heap_size(_h); }
- (NSUInteger)usedSize { return (NSUInteger)nvg_heap_used(_h); }
- (NSUInteger)currentAllocatedSize { return (NSUInteger)nvg_heap_allocated(_h); }
- (NSUInteger)maxAvailableSizeWithAlignment:(NSUInteger)alignment { return (NSUInteger)nvg_heap_max_available(_h, alignment); }
- (MTLPurgeableState)setPurgeableState:(MTLPurgeableState)state { (void)state; return MTLPurgeableStateNonVolatile; }

- (id<MTLBuffer>)nvgBufferWithLength:(NSUInteger)length options:(MTLResourceOptions)options offset:(uint64_t)offset
{
    MTLStorageMode sm = (MTLStorageMode)((options & MTLResourceStorageModeMask) >> MTLResourceStorageModeShift);
    if (sm != _desc.storageMode) {
        NVGMTLLog("heap buffer with storage mode %lu in a heap of %lu: Metal requires the heap's", (unsigned long)sm, (unsigned long)_desc.storageMode);
        return nil;
    }
    struct nvg_buffer *b = NULL;
    uint64_t off = 0;
    char why[256];
    if (nvg_heap_new_buffer(_device.core, _h, length, offset, &b, &off, why, sizeof why)) {
        NVGMTLLog("heap buffer of %lu bytes refused: %s", (unsigned long)length, why);
        return nil;
    }
    NVGMTLHeapBuffer *r = [[NVGMTLHeapBuffer alloc] initWithHeap:self buffer:b
                                                         options:options_of(_desc.storageMode, _desc.cpuCacheMode, MTLHazardTrackingModeTracked)
                                                          offset:off size:nvg_heap_buffer_size(_device.core, length)];
    @synchronized (self) { [_resources addObject:r]; }
    return r;
}
- (id<MTLBuffer>)newBufferWithLength:(NSUInteger)length options:(MTLResourceOptions)options
{
    return [self nvgBufferWithLength:length options:options offset:NVG_HEAP_AUTO_OFFSET];
}
- (id<MTLBuffer>)newBufferWithLength:(NSUInteger)length options:(MTLResourceOptions)options offset:(NSUInteger)offset
{
    return [self nvgBufferWithLength:length options:options offset:offset];
}
- (id<MTLTexture>)nvgTextureWithDescriptor:(MTLTextureDescriptor *)d offset:(uint64_t)offset
{
    struct nvg_texture_desc td;
    NSError *e = nil;
    if (!NVGMTLTextureDesc(d, &td, &e)) return nil;
    if (d.storageMode != _desc.storageMode) {
        NVGMTLLog("heap texture with storage mode %lu in a heap of %lu: Metal requires the heap's", (unsigned long)d.storageMode, (unsigned long)_desc.storageMode);
        return nil;
    }
    struct nvg_texture *t = NULL;
    uint64_t off = 0;
    char why[256];
    if (nvg_heap_new_texture(_device.core, _h, &td, offset, &t, &off, why, sizeof why)) {
        NVGMTLLog("heap texture refused: %s", why);
        return nil;
    }
    NVGMTLTexture *r = [[NVGMTLTexture alloc] initWithDevice:_device texture:t descriptor:d];
    [r nvgSetHeap:self offset:off];
    @synchronized (self) { [_resources addObject:r]; }
    return r;
}
- (id<MTLTexture>)newTextureWithDescriptor:(MTLTextureDescriptor *)d { return [self nvgTextureWithDescriptor:d offset:NVG_HEAP_AUTO_OFFSET]; }
- (id<MTLTexture>)newTextureWithDescriptor:(MTLTextureDescriptor *)d offset:(NSUInteger)offset { return [self nvgTextureWithDescriptor:d offset:offset]; }
/* acceleration structures: made outside the heap's memory (NVGMTLProtocolGaps.m, the offset variants) */
- (id<MTLAccelerationStructure>)newAccelerationStructureWithSize:(NSUInteger)size
{
    return [(id)self newAccelerationStructureWithSize:size offset:0];
}
- (id<MTLAccelerationStructure>)newAccelerationStructureWithDescriptor:(MTLAccelerationStructureDescriptor *)d
{
    return [(id)self newAccelerationStructureWithDescriptor:d offset:0];
}
@end

@implementation NVGMTLHeapBuffer {
    NVGMTLHeap *_heap;
    uint64_t _offset, _size;
    BOOL _aliasable;
}
- (instancetype)initWithHeap:(NVGMTLHeap *)heap buffer:(struct nvg_buffer *)b options:(MTLResourceOptions)options
                      offset:(uint64_t)offset size:(uint64_t)size
{
    if (!(self = [super initWithDevice:heap.nvgDevice buffer:b options:options])) return nil;
    _heap = heap; _offset = offset; _size = size;
    return self;
}
/* the range first (once the GPU is done), then NVGMTLBuffer's dealloc releases the buffer */
- (void)dealloc { nvg_heap_buffer_release(_heap.nvgDevice.core, _heap.core, _offset, _size, _aliasable); }
- (id<MTLHeap>)heap { return _heap; }
- (NSUInteger)heapOffset { return (NSUInteger)_offset; }
- (NSUInteger)allocatedSize { return (NSUInteger)_size; }
- (BOOL)isAliasable { return _aliasable; }
- (void)makeAliasable
{
    if (_aliasable) return;
    _aliasable = YES;
    nvg_heap_make_aliasable(_heap.core, _offset, _size);
}
@end

/* ---- the device's textures, samplers and heaps ---------------------------------------------------------------------- */
static BOOL package_ready(NVGMTLDevice *device)
{
    if (!nvg_texture_package_init(device.core)) return YES;
    NVGMTLLog("textures: the driver lacks an image entry point, or no memory");
    return NO;
}

static id<MTLTexture> texture_on_buffer(id<MTLBuffer> buffer, struct nvg_buffer *core, MTLTextureDescriptor *d, NSUInteger offset,
                                        NSUInteger bpr, VkExternalMemoryHandleTypeFlags handle_types, uint32_t flags, BOOL hidden,
                                        const char *what);

@implementation NVGMTLDevice (Textures)
/* MTLDevice SPI that CoreAnimation calls (MetalContext::update_texture): a texture straight over the app's pages, rows
 * packed tight (blocks for a compressed format), one level. The pages are imported like newBufferWithBytesNoCopy
 * (VK_EXT_external_memory_host: page-aligned pointer and length) and the linear image is placed on them; nothing is
 * copied. The deallocator runs once the texture is gone and the GPU is done with it, and never when this returns nil. */
- (id<MTLTexture>)newTextureWithBytesNoCopy:(void *)bytes length:(NSUInteger)length descriptor:(MTLTextureDescriptor *)d
                                deallocator:(void (^)(void *, NSUInteger))deallocator
{
    struct nvg_texture_desc td;
    NSError *e = nil;
    if (!package_ready(self) || !NVGMTLTextureDesc(d, &td, &e)) {
        NVGMTLLog("newTextureWithBytesNoCopy: %s", e ? e.localizedDescription.UTF8String : "the textures package is not ready");
        return nil;
    }
    struct nvg_texfmt f;
    if (nvg_texfmt_get(td.pixel_format, &f) || !f.vk || !f.block_w || !f.block_h) {
        NVGMTLLog("newTextureWithBytesNoCopy: pixel format %lu has no Vulkan format", (unsigned long)d.pixelFormat);
        return nil;
    }
    if (d.textureType != MTLTextureType2D || d.mipmapLevelCount > 1 || d.arrayLength > 1 || d.sampleCount > 1) {
        NVGMTLLog("newTextureWithBytesNoCopy: a texture over the app's bytes is 2D, one level, one slice, one sample "
                  "(type %lu, %lu levels)", (unsigned long)d.textureType, (unsigned long)d.mipmapLevelCount);
        return nil;
    }
    NSUInteger bpr = (d.width + f.block_w - 1) / f.block_w * f.bytes_per_block, rows = (d.height + f.block_h - 1) / f.block_h;
    if (length < bpr * rows) {
        NVGMTLLog("newTextureWithBytesNoCopy: %lu bytes hold less than %lu rows of %lu bytes", (unsigned long)length,
                  (unsigned long)rows, (unsigned long)bpr);
        return nil;
    }
    MTLStorageMode sm = d.storageMode;
    if (sm != MTLStorageModeShared && sm != MTLStorageModeManaged) {
        NVGMTLLog("newTextureWithBytesNoCopy: storage mode %lu refused (the app's pages are shared memory)", (unsigned long)sm);
        return nil;
    }
    /* the app's deallocator only for a texture that exists: the import below runs its block when it goes */
    __block BOOL made = NO;
    void (^dl)(void *, NSUInteger) = deallocator ? ^(void *p, NSUInteger n) { if (made) deallocator(p, n); } : nil;
    MTLResourceOptions opt = (MTLResourceOptions)sm << MTLResourceStorageModeShift | (MTLResourceOptions)d.cpuCacheMode << MTLResourceCPUCacheModeShift;
    id<MTLBuffer> b = [self nvgImportBytesNoCopy:bytes length:length options:opt deallocator:dl];   /* logs its refusal; never a copy */
    if (!b) return nil;
    /* the import answers -core like NVGMTLBuffer (an nvg_buffer over the imported pages) */
    struct nvg_buffer *core = [(NVGMTLBuffer *)b core];
    id<MTLTexture> t = texture_on_buffer(b, core, d, 0, bpr, VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT,
                                         (uint32_t)NVG_TEX_USAGE_LINEAR_BLOCKS, YES, "newTextureWithBytesNoCopy");
    made = t != nil;
    return t;
}
- (id<MTLTexture>)newTextureWithDescriptor:(MTLTextureDescriptor *)d
{
    struct nvg_texture_desc td;
    NSError *e = nil;
    if (!package_ready(self) || !NVGMTLTextureDesc(d, &td, &e)) return nil;
    struct nvg_texture *t = NULL;
    char why[256];
    int r = nvg_texture_create(self.core, &td, &t, why, sizeof why);
    if (r) { NVGMTLLog("newTextureWithDescriptor (%lu, format %lu, %lux%lux%lu) refused: %s", (unsigned long)d.textureType,
                       (unsigned long)d.pixelFormat, (unsigned long)d.width, (unsigned long)d.height, (unsigned long)d.depth, why);
             return nil; }
    return [[NVGMTLTexture alloc] initWithDevice:self texture:t descriptor:d];
}
/* Shared textures (cross-process, audit 15-dic M4): as on Apple's drivers, the texture lives in an IOSurface (the
 * surface's VRAM through NVGA, the same import as WindowServer's textures), and its handle carries the surface. Only
 * 2D, one level, one slice, one sample, uncompressed formats: what an IOSurface can describe. */
static NSDictionary *shared_surface_props(MTLTextureDescriptor *d, const char **why)
{
    struct nvg_texfmt f;
    if (d.textureType != MTLTextureType2D || d.mipmapLevelCount != 1 || d.arrayLength != 1 || d.sampleCount != 1 ||
        d.depth != 1) { *why = "only 2D, one level, one slice, one sample"; return nil; }
    if (nvg_texfmt_get((uint32_t)d.pixelFormat, &f) || f.block_w != 1 || f.block_h != 1 || !f.bytes_per_block ||
        (f.flags & (NVG_TEXFMT_COMPRESSED | NVG_TEXFMT_STORED_AS))) { *why = "a pixel format an IOSurface cannot hold"; return nil; }
    if (!d.width || !d.height || d.width > 16384 || d.height > 16384) { *why = "size"; return nil; }
    size_t row = IOSurfaceAlignProperty(kIOSurfaceBytesPerRow, (size_t)d.width * f.bytes_per_block);
    size_t alloc = IOSurfaceAlignProperty(kIOSurfaceAllocSize, row * (size_t)d.height);
    return @{ (__bridge NSString *)kIOSurfaceWidth: @(d.width), (__bridge NSString *)kIOSurfaceHeight: @(d.height),
              (__bridge NSString *)kIOSurfaceBytesPerElement: @(f.bytes_per_block), (__bridge NSString *)kIOSurfaceBytesPerRow: @(row),
              (__bridge NSString *)kIOSurfaceAllocSize: @(alloc) };
}
- (NSDictionary *)copyIOSurfaceSharedTextureProperties:(MTLTextureDescriptor *)d
{
    const char *why = "";
    NSDictionary *p = d ? shared_surface_props(d, &why) : nil;
    if (!p) NVGMTLLog("copyIOSurfaceSharedTextureProperties: %s", why);
    return p;
}
- (id<MTLTexture>)newSharedTextureWithDescriptor:(MTLTextureDescriptor *)d
{
    const char *why = "no descriptor";
    NSDictionary *p = d ? shared_surface_props(d, &why) : nil;
    if (!p) { NVGMTLLog("newSharedTextureWithDescriptor refused: %s", why); return nil; }
    IOSurfaceRef s = IOSurfaceCreate((__bridge CFDictionaryRef)p);
    if (!s) { NVGMTLLog("newSharedTextureWithDescriptor: IOSurfaceCreate failed"); return nil; }
    id<MTLTexture> t = [self newTextureWithDescriptor:d iosurface:s plane:0];
    CFRelease(s);
    return t;
}
- (id<MTLTexture>)newSharedTextureWithHandle:(MTLSharedTextureHandle *)h
{
    IOSurfaceRef s = NULL;
    if (h && [h respondsToSelector:@selector(ioSurface)]) s = [h ioSurface];
    if (!s) { NVGMTLLog("newSharedTextureWithHandle: the handle carries no IOSurface"); return nil; }
    MTLPixelFormat pf = MTLPixelFormatBGRA8Unorm;
    if ([h respondsToSelector:@selector(pixelFormat)]) pf = [h pixelFormat];
    MTLTextureDescriptor *d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:pf width:IOSurfaceGetWidth(s)
                                                                                height:IOSurfaceGetHeight(s) mipmapped:NO];
    d.usage = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite | MTLTextureUsageRenderTarget;
    d.storageMode = MTLStorageModeShared;
    return [self newTextureWithDescriptor:d iosurface:s plane:0];
}

- (id<MTLSamplerState>)newSamplerStateWithDescriptor:(MTLSamplerDescriptor *)m
{
    if (!package_ready(self)) return nil;
    struct nvg_sampler_desc s = { (uint32_t)m.minFilter, (uint32_t)m.magFilter, (uint32_t)m.mipFilter, (uint32_t)m.maxAnisotropy,
                                  (uint32_t)m.sAddressMode, (uint32_t)m.tAddressMode, (uint32_t)m.rAddressMode,
                                  (uint32_t)m.borderColor, m.normalizedCoordinates ? 1u : 0u, m.lodMinClamp, m.lodMaxClamp, 0.0f,
                                  (uint32_t)m.compareFunction, 0, m.supportArgumentBuffers ? 1u : 0u };
    /* lodBias and reductionMode are newer than some SDKs: read them only where the descriptor has them */
    if ([m respondsToSelector:NSSelectorFromString(@"lodBias")]) s.lod_bias = [[m valueForKey:@"lodBias"] floatValue];
    if ([m respondsToSelector:NSSelectorFromString(@"reductionMode")]) s.reduction = [[m valueForKey:@"reductionMode"] unsignedIntValue];
    if ([m respondsToSelector:NSSelectorFromString(@"lodAverage")] && [[m valueForKey:@"lodAverage"] boolValue])
        NVGMTLLog("sampler lodAverage is iOS-only in Metal: ignored as on a Mac GPU");
    struct nvg_sampler *out = NULL;
    char why[256];
    if (nvg_sampler_from_metal(self.core, &s, &out, why, sizeof why)) {
        NVGMTLLog("newSamplerStateWithDescriptor refused: %s", why);
        return nil;
    }
    return [[NVGMTLSamplerState alloc] initWithDevice:self sampler:out label:m.label];
}

static struct nvg_heap_info heap_info(MTLHeapDescriptor *d)
{
    struct nvg_heap_info i = { d.size, storage_mode(d.storageMode), (uint32_t)d.type };
    return i;
}
- (id<MTLHeap>)newHeapWithDescriptor:(MTLHeapDescriptor *)d
{
    if (!package_ready(self)) return nil;
    struct nvg_heap_info hi = heap_info(d);
    struct nvg_heap *h = NULL;
    char why[256];
    if (nvg_heap_create(self.core, &hi, &h, why, sizeof why)) { NVGMTLLog("newHeapWithDescriptor (%lu bytes) refused: %s", (unsigned long)d.size, why); return nil; }
    return [[NVGMTLHeap alloc] initWithDevice:self heap:h descriptor:d];
}
- (MTLSizeAndAlign)heapTextureSizeAndAlignWithDescriptor:(MTLTextureDescriptor *)d
{
    MTLSizeAndAlign sa = { 0, 0 };
    struct nvg_texture_desc td;
    uint64_t size = 0, align = 0;
    char why[256];
    if (package_ready(self) && NVGMTLTextureDesc(d, &td, NULL)) {
        if (!nvg_texture_requirements(self.core, &td, &size, &align, why, sizeof why)) { sa.size = (NSUInteger)size; sa.align = (NSUInteger)align; }
        else NVGMTLLog("heapTextureSizeAndAlignWithDescriptor: %s", why);
    }
    return sa;
}
- (NSUInteger)minimumLinearTextureAlignmentForPixelFormat:(MTLPixelFormat)pf
{
    if (!package_ready(self)) return 0;
    /* CoreAnimation sizes the rows of the IOSurfaces it makes by this answer. The proprietary driver lays a linear
     * image's rows out at multiples of 128 bytes (and refuses another pitch, native/inproc/test_linear_pitch.c, K1
     * 24H241), so a surface at the default 64-byte rows takes the copy route, two copies a frame. The reference driver answers
     * no less than 256, Apple's own ruler on the dGPUs, for the same reason. */
    const NSUInteger a = (NSUInteger)nvg_texture_linear_alignment(self.core, (uint32_t)pf);
    return a && a < 256 ? 256 : a;
}
- (NSUInteger)minimumTextureBufferAlignmentForPixelFormat:(MTLPixelFormat)pf
{
    /* texture buffers are refused for now (README-textures.md); the answer is still the device's */
    NSUInteger a = (NSUInteger)self.nvgCaps->props.limits.minTexelBufferOffsetAlignment;
    return a ? a : [self minimumLinearTextureAlignmentForPixelFormat:pf];
}

/* capability answers: YES only for what the GPU probe validated (README-textures.md); the host test is not enough.
 * readWriteTextureSupport, supportsBCTextureCompression and supportsTextureSampleCount: package P6, NVGMTLCaps.m */
- (BOOL)supports32BitFloatFiltering { return NO; }
- (BOOL)supports32BitMSAA { return NO; }
- (BOOL)supportsQueryTextureLOD { return NO; }
- (BOOL)isDepth24Stencil8PixelFormatSupported { return NO; }
- (NSUInteger)maxTextureLayers { return self.nvgCaps->props.limits.maxImageArrayLayers; }
@end

/* ---- textures over a buffer ----------------------------------------------------------------------------------------- */
/* a linear texture over a buffer's memory; flags: usage bits of nvg-core's own (NVG_TEX_USAGE_LINEAR_BLOCKS); hidden: the buffer is kept but not the texture's
 * -buffer (newTextureWithBytesNoCopy's import) */
static id<MTLTexture> texture_on_buffer(id<MTLBuffer> buffer, struct nvg_buffer *core, MTLTextureDescriptor *d, NSUInteger offset,
                                        NSUInteger bpr, VkExternalMemoryHandleTypeFlags handle_types, uint32_t flags, BOOL hidden,
                                        const char *what)
{
    NVGMTLDevice *device = (NVGMTLDevice *)buffer.device;
    struct nvg_texture_desc td;
    NSError *e = nil;
    if (!package_ready(device) || !NVGMTLTextureDesc(d, &td, &e)) return nil;
    td.usage |= flags;
    if (d.storageMode != buffer.storageMode) {
        NVGMTLLog("%s: a buffer's texture takes the buffer's storage mode (%lu, not %lu)", what, (unsigned long)buffer.storageMode,
                  (unsigned long)d.storageMode);
        return nil;
    }
    struct nvg_texture *t = NULL;
    char why[256];
    if (nvg_texture_create_on_buffer_ex(device.core, &td, core, offset, bpr, handle_types, &t, why, sizeof why)) {
        /* rows or offset the driver cannot alias: a private image kept in step with the buffer (NVGMTLPresent.m) */
        id<MTLTexture> v = hidden ? nil : NVGMTLBufferView(buffer, core, d, &td, offset, bpr, why);
        if (v) { [(NVGMTLTexture *)v nvgSetBuffer:buffer offset:offset bytesPerRow:bpr]; return v; }
        NVGMTLLog("%s (format %lu, %lux%lu, offset %lu, bytesPerRow %lu) refused: %s", what, (unsigned long)d.pixelFormat,
                  (unsigned long)d.width, (unsigned long)d.height, (unsigned long)offset, (unsigned long)bpr, why);
        return nil;
    }
    if (buffer.contents) nvg_texture_set_cpu(t, (uint8_t *)buffer.contents + offset);   /* replace / getBytes copy directly */
    NVGMTLTexture *r = [[NVGMTLTexture alloc] initWithDevice:device texture:t descriptor:d];
    if (hidden) [r nvgSetOwner:buffer];   /* keeps the buffer (and its memory) alive */
    else [r nvgSetBuffer:buffer offset:offset bytesPerRow:bpr];
    return r;
}
id<MTLTexture> NVGMTLTextureOnBuffer(id<MTLBuffer> buffer, struct nvg_buffer *core, MTLTextureDescriptor *d, NSUInteger offset,
                                     NSUInteger bpr, VkExternalMemoryHandleTypeFlags handle_types)
{
    return texture_on_buffer(buffer, core, d, offset, bpr, handle_types, 0, NO, "newTextureWithDescriptor:offset:bytesPerRow:");
}

/* levels 1.. of a snapshot from its level 0, waited here: the caller samples the texture as soon as it has it */
static BOOL tiled_mips(id<MTLDevice> device, id<MTLTexture> t)
{
    static id<MTLCommandQueue> q; static id<MTLDevice> qdev; static dispatch_once_t once;
    dispatch_once(&once, ^{ qdev = device; q = [device newCommandQueue]; });
    id<MTLCommandBuffer> cb = [(qdev == device ? q : [device newCommandQueue]) commandBuffer];
    id<MTLBlitCommandEncoder> e = [cb blitCommandEncoder];
    if (!cb || !e) return NO;
    [e generateMipmapsForTexture:t];
    [e endEncoding];
    [cb commit];
    [cb waitUntilCompleted];
    return cb.status == MTLCommandBufferStatusCompleted;
}

/* TiledBacking requests may describe linear client pixels from which the
 * driver must make a texture. The reference driver's behavior is a reference for this API,
 * not a claim that Apple or NVIDIA tiled byte layouts are interchangeable.
 * Restrict the non-aliasing fallback to explicitly sampled color data. The
 * buffer holds level 0 only; the other levels of a mipmapped descriptor (Core
 * Animation, a 144x144 icon with 8 levels) are made from it by the GPU, as the
 * reference fills them. The core reports failure instead of returning blank data. */
id<MTLTexture> NVGMTLTiledBacking(id<MTLBuffer> buffer, struct nvg_buffer *core, MTLTextureDescriptor *d,
                                  NSUInteger offset, NSUInteger bpr, VkExternalMemoryHandleTypeFlags handle_types)
{
    if (!d || !core || !buffer) return nil;
    /* SkyLight and CA pass a default descriptor (Managed on this arch) with a Shared buffer: the texture takes the buffer's
     * mode. Without this every tiled backing fell to the snapshot, and the render-target ones got nil (K1 12-12). */
    if (d.storageMode != buffer.storageMode) {
        d = [d copy];
        d.storageMode = buffer.storageMode;
    }
    id<MTLTexture> alias = NVGMTLTextureOnBuffer(buffer, core, d, offset, bpr, handle_types);
    if (alias) return alias;

    const NSUInteger allowed = MTLTextureUsageShaderRead | MTLTextureUsagePixelFormatView;
    const void *base = buffer.contents;
    struct nvg_texfmt f;
    if (!base || d.textureType != MTLTextureType2D || d.depth != 1 || d.arrayLength != 1 ||
        d.sampleCount != 1 || !d.mipmapLevelCount || !d.width || !d.height ||
        d.width > UINT32_MAX || d.height > UINT32_MAX ||
        !(d.usage & MTLTextureUsageShaderRead) || (d.usage & ~allowed) ||
        nvg_texfmt_get((uint32_t)d.pixelFormat, &f) || !f.vk ||
        f.block_w != 1 || f.block_h != 1 || !f.bytes_per_block ||
        (f.flags & (NVG_TEXFMT_DEPTH | NVG_TEXFMT_STENCIL))) {
        NVGMTLLog("tiled backing: alias refused, unsupported snapshot (fmt %lu usage %#lx %lux%lu mips %lu)",
                  (unsigned long)d.pixelFormat, (unsigned long)d.usage, (unsigned long)d.width,
                  (unsigned long)d.height, (unsigned long)d.mipmapLevelCount);
        return nil;
    }
    /* Last row needs its texels, not the unused padding at the end. */
    const uint64_t row = (uint64_t)d.width * f.bytes_per_block;
    if (offset > buffer.length || row > buffer.length - offset || bpr < row ||
        (d.height - 1) > (buffer.length - offset - row) / bpr) {
        NVGMTLLog("tiled backing: source range exceeds buffer");
        return nil;
    }
    MTLTextureDescriptor *desc = [d copy];
    desc.storageMode = MTLStorageModeShared;
    NVGMTLDevice *device = (NVGMTLDevice *)buffer.device;
    struct nvg_texture_desc td;
    NSError *e = nil;
    if (!NVGMTLTextureDesc(desc, &td, &e)) return nil;
    struct nvg_texture *t = NULL;
    char why[256];
    int rc = nvg_texture_create(device.core, &td, &t, why, sizeof why);
    if (!rc) {
        const uint32_t origin[3] = {0, 0, 0}, size[3] = {(uint32_t)d.width, (uint32_t)d.height, 1};
        rc = nvg_texture_replace(device.core, t, 0, 0, origin, size,
                                 (const uint8_t *)base + offset, bpr, 0, why, sizeof why);
    }
    if (rc) {
        if (t) nvg_texture_destroy(device.core, t);
        NVGMTLLog("tiled backing: upload refused (%d): %s", rc, why);
        return nil;
    }
    NVGMTLTexture *result = [[NVGMTLTexture alloc] initWithDevice:device texture:t descriptor:desc];
    if (!result) { nvg_texture_destroy(device.core, t); return nil; }
    if (desc.mipmapLevelCount > 1 && !tiled_mips(device, result)) {
        NVGMTLLog("tiled backing: the other %lu levels of %lux%lu (format %lu) could not be made",
                  (unsigned long)desc.mipmapLevelCount - 1, (unsigned long)d.width, (unsigned long)d.height, (unsigned long)d.pixelFormat);
        return nil;
    }
    NVGMTLLog("tiled backing: independent sampled texture %lux%lu, source pitch %lu (not a buffer alias)",
              (unsigned long)d.width, (unsigned long)d.height, (unsigned long)bpr);
    return result;
}

@implementation NVGMTLBuffer (Textures)
- (id<MTLTexture>)newTextureWithDescriptor:(MTLTextureDescriptor *)d offset:(NSUInteger)offset bytesPerRow:(NSUInteger)bpr
{
    return NVGMTLTextureOnBuffer(self, self.core, d, offset, bpr, 0);
}
/* MTLBufferSPI (QuartzCore copy_image_to_texture): a linear texture on the buffer. bytesPerImage only matters for more
 * than one image; the texture on a buffer is a single 2D image here, so any other spacing is refused, not ignored. */
- (id<MTLTexture>)newLinearTextureWithDescriptor:(MTLTextureDescriptor *)d offset:(NSUInteger)offset bytesPerRow:(NSUInteger)bpr
                                   bytesPerImage:(NSUInteger)bpi
{
    if (d.depth > 1 || d.arrayLength > 1) {
        NVGMTLLog("newLinearTextureWithDescriptor: %lux%lux%lu, %lu layers: only one image on a buffer (bytesPerImage %lu)",
                  (unsigned long)d.width, (unsigned long)d.height, (unsigned long)d.depth, (unsigned long)d.arrayLength, (unsigned long)bpi);
        return nil;
    }
    return NVGMTLTextureOnBuffer(self, self.core, d, offset, bpr, 0);
}
/* MTLBufferSPI (SkyLight MetalTiledBacking). */
- (id<MTLTexture>)newTiledTextureWithDescriptor:(MTLTextureDescriptor *)d offset:(NSUInteger)offset bytesPerRow:(NSUInteger)bpr
{
    return NVGMTLTiledBacking(self, self.core, d, offset, bpr, 0);
}
@end

/* ---- encoders ------------------------------------------------------------------------------------------------------- */
/* the core texture of a Metal texture, or NULL with the command buffer failed (a texture of another device) */
static struct nvg_texture *core_texture(NVGMTLCommandBuffer *cb, id<MTLTexture> t, const char *what)
{
    if (!t) return NULL;
    if (![(id)t isKindOfClass:[NVGMTLTexture class]] || !((NVGMTLTexture *)t).core) {
        [cb failEncoding:NVGMTLError(21, @"%s: a texture NVGMetal did not make (%@)", what, NSStringFromClass([(id)t class]))];
        return NULL;
    }
    [cb keep:t];
    return ((NVGMTLTexture *)t).core;
}
static struct nvg_buffer *core_buffer(NVGMTLCommandBuffer *cb, id<MTLBuffer> b, const char *what)
{
    /* NoCopyBuffer owns its host import separately, but implements the
     * same core-buffer contract. Accept it without accepting arbitrary
     * Objective-C objects or a buffer owned by another device. */
    Class nc = objc_getClass("NVGMTLNoCopyBuffer");
    if (!b || (![(id)b isKindOfClass:[NVGMTLBuffer class]] && !(nc && [(id)b isKindOfClass:nc])) ||
        b.device != cb.device || ![(NVGMTLBuffer *)b core]) {
        [cb failEncoding:NVGMTLError(21, @"%s: invalid or foreign NVGMetal buffer", what)];
        return NULL;
    }
    [cb keep:b];
    return [(NVGMTLBuffer *)b core];
}
static const struct nvg_sampler *core_sampler(NVGMTLCommandBuffer *cb, id<MTLSamplerState> s, const char *what)
{
    if (!s) return NULL;
    if (![(id)s isKindOfClass:[NVGMTLSamplerState class]]) {
        [cb failEncoding:NVGMTLError(21, @"%s: a sampler NVGMetal did not make", what)];
        return NULL;
    }
    [cb keep:s];
    return ((NVGMTLSamplerState *)s).core;
}
static void set_texture(NVGMTLCommandBuffer *cb, struct nvg_cmd *c, int stage, id<MTLTexture> t, NSUInteger index)
{
    struct nvg_texture *ct = core_texture(cb, t, "setTexture");
    if (t && !ct) return;
    nvg_stage_set_texture(c, stage, (uint32_t)index, ct);
}
static void set_sampler(NVGMTLCommandBuffer *cb, struct nvg_cmd *c, int stage, id<MTLSamplerState> s, NSUInteger index)
{
    if (index >= NVG_STATIC_SAMPLER_FIRST) {   /* Metal's 16; slots 16-31 hold the pipeline's constexpr samplers */
        [cb failEncoding:NVGMTLError(22, @"setSamplerState at index %lu: Metal has %u sampler slots", (unsigned long)index, NVG_STATIC_SAMPLER_FIRST)];
        return;
    }
    const struct nvg_sampler *cs = core_sampler(cb, s, "setSamplerState");
    if (s && !cs) return;
    nvg_stage_set_sampler(c, stage, (uint32_t)index, cs);
}
/* setSamplerState:lodMinClamp:lodMaxClamp: — the sampler with those clamps, kept by the command buffer until the GPU is
 * done with it */
static void set_sampler_lod(NVGMTLCommandBuffer *cb, struct nvg_cmd *c, int stage, id<MTLSamplerState> s, float lo, float hi,
                            NSUInteger index)
{
    if (index >= NVG_STATIC_SAMPLER_FIRST) {
        [cb failEncoding:NVGMTLError(22, @"setSamplerState:lodMinClamp:lodMaxClamp: at index %lu: Metal has %u sampler slots",
                                     (unsigned long)index, NVG_STATIC_SAMPLER_FIRST)];
        return;
    }
    const struct nvg_sampler *cs = core_sampler(cb, s, "setSamplerState:lodMinClamp:lodMaxClamp:");
    if (!cs) { if (!s) nvg_stage_set_sampler(c, stage, (uint32_t)index, NULL); return; }
    struct nvg_sampler *l = NULL;
    char why[256];
    if (nvg_sampler_with_lod_clamp(cb.nvgDevice.core, cs, lo, hi, &l, why, sizeof why)) {
        [cb failEncoding:NVGMTLError(22, @"setSamplerState:lodMinClamp:%g lodMaxClamp:%g: %s", lo, hi, why)];
        return;
    }
    nvg_cmd_keep_sampler(c, l);
    nvg_stage_set_sampler(c, stage, (uint32_t)index, l);
}

@implementation NVGMTLComputeCommandEncoder (Textures)
- (void)setTexture:(id<MTLTexture>)texture atIndex:(NSUInteger)index
{
    set_texture(self.nvgCommandBuffer, self.core, NVG_LAYOUT_COMPUTE, texture, index);
    NVGMTLPassDumpBind(self, texture, NO);   /* NVG_PASS_DUMP: a texture the kernel may write */
}
- (void)setTextures:(const id<MTLTexture> __unsafe_unretained *)textures withRange:(NSRange)range
{
    for (NSUInteger i = 0; i < range.length; i++) {
        set_texture(self.nvgCommandBuffer, self.core, NVG_LAYOUT_COMPUTE, textures[i], range.location + i);
        NVGMTLPassDumpBind(self, textures[i], NO);
    }
}
- (void)setSamplerState:(id<MTLSamplerState>)sampler atIndex:(NSUInteger)index
{
    set_sampler(self.nvgCommandBuffer, self.core, NVG_LAYOUT_COMPUTE, sampler, index);
}
- (void)setSamplerStates:(const id<MTLSamplerState> __unsafe_unretained *)samplers withRange:(NSRange)range
{
    for (NSUInteger i = 0; i < range.length; i++) set_sampler(self.nvgCommandBuffer, self.core, NVG_LAYOUT_COMPUTE, samplers[i], range.location + i);
}
- (void)setSamplerState:(id<MTLSamplerState>)sampler lodMinClamp:(float)lo lodMaxClamp:(float)hi atIndex:(NSUInteger)index
{
    set_sampler_lod(self.nvgCommandBuffer, self.core, NVG_LAYOUT_COMPUTE, sampler, lo, hi, index);
}
- (void)setSamplerStates:(const id<MTLSamplerState> __unsafe_unretained *)samplers lodMinClamps:(const float *)lo
            lodMaxClamps:(const float *)hi withRange:(NSRange)range
{
    for (NSUInteger i = 0; i < range.length; i++)
        set_sampler_lod(self.nvgCommandBuffer, self.core, NVG_LAYOUT_COMPUTE, samplers[i], lo[i], hi[i], range.location + i);
}
@end

#ifdef NVGMTL_HAVE_RENDER
@implementation NVGMTLRenderCommandEncoder (Textures)
- (void)setVertexTexture:(id<MTLTexture>)t atIndex:(NSUInteger)i
{
    NVGMTL_TRACE(self.nvgCommandBuffer, @"vertex texture %lu fmt %lu %lux%lu id %llx", (unsigned long)i, (unsigned long)t.pixelFormat,
                 (unsigned long)t.width, (unsigned long)t.height, (unsigned long long)t.gpuResourceID._impl);
    set_texture(self.nvgCommandBuffer, self.core, NVG_LAYOUT_VERTEX, t, i);
}
- (void)setFragmentTexture:(id<MTLTexture>)t atIndex:(NSUInteger)i
{
    NVGMTL_TRACE(self.nvgCommandBuffer, @"fragment texture %lu fmt %lu %lux%lu id %llx", (unsigned long)i, (unsigned long)t.pixelFormat,
                 (unsigned long)t.width, (unsigned long)t.height, (unsigned long long)t.gpuResourceID._impl);
    set_texture(self.nvgCommandBuffer, self.core, NVG_LAYOUT_FRAGMENT, t, i);
}
- (void)setVertexTextures:(const id<MTLTexture> __unsafe_unretained *)t withRange:(NSRange)r
{
    for (NSUInteger i = 0; i < r.length; i++) set_texture(self.nvgCommandBuffer, self.core, NVG_LAYOUT_VERTEX, t[i], r.location + i);
}
- (void)setFragmentTextures:(const id<MTLTexture> __unsafe_unretained *)t withRange:(NSRange)r
{
    for (NSUInteger i = 0; i < r.length; i++) set_texture(self.nvgCommandBuffer, self.core, NVG_LAYOUT_FRAGMENT, t[i], r.location + i);
}
- (void)setVertexSamplerState:(id<MTLSamplerState>)s atIndex:(NSUInteger)i
{
    NVGMTL_TRACE(self.nvgCommandBuffer, @"vertex sampler %lu id %llx", (unsigned long)i, (unsigned long long)s.gpuResourceID._impl);
    set_sampler(self.nvgCommandBuffer, self.core, NVG_LAYOUT_VERTEX, s, i);
}
- (void)setFragmentSamplerState:(id<MTLSamplerState>)s atIndex:(NSUInteger)i
{
    NVGMTL_TRACE(self.nvgCommandBuffer, @"fragment sampler %lu id %llx", (unsigned long)i, (unsigned long long)s.gpuResourceID._impl);
    set_sampler(self.nvgCommandBuffer, self.core, NVG_LAYOUT_FRAGMENT, s, i);
}
/* MTLRenderCommandEncoderSPI (QuartzCore CA::OGL::MetalContext::draw, no respondsToSelector:): both bindings at once */
- (void)setFragmentTexture:(id<MTLTexture>)t atTextureIndex:(NSUInteger)ti samplerState:(id<MTLSamplerState>)s atSamplerIndex:(NSUInteger)si
{
    set_texture(self.nvgCommandBuffer, self.core, NVG_LAYOUT_FRAGMENT, t, ti);
    set_sampler(self.nvgCommandBuffer, self.core, NVG_LAYOUT_FRAGMENT, s, si);
}
- (void)setVertexSamplerStates:(const id<MTLSamplerState> __unsafe_unretained *)s withRange:(NSRange)r
{
    for (NSUInteger i = 0; i < r.length; i++) set_sampler(self.nvgCommandBuffer, self.core, NVG_LAYOUT_VERTEX, s[i], r.location + i);
}
- (void)setFragmentSamplerStates:(const id<MTLSamplerState> __unsafe_unretained *)s withRange:(NSRange)r
{
    for (NSUInteger i = 0; i < r.length; i++) set_sampler(self.nvgCommandBuffer, self.core, NVG_LAYOUT_FRAGMENT, s[i], r.location + i);
}
- (void)setVertexSamplerState:(id<MTLSamplerState>)s lodMinClamp:(float)lo lodMaxClamp:(float)hi atIndex:(NSUInteger)i
{
    set_sampler_lod(self.nvgCommandBuffer, self.core, NVG_LAYOUT_VERTEX, s, lo, hi, i);
}
- (void)setFragmentSamplerState:(id<MTLSamplerState>)s lodMinClamp:(float)lo lodMaxClamp:(float)hi atIndex:(NSUInteger)i
{
    set_sampler_lod(self.nvgCommandBuffer, self.core, NVG_LAYOUT_FRAGMENT, s, lo, hi, i);
}
- (void)setVertexSamplerStates:(const id<MTLSamplerState> __unsafe_unretained *)s lodMinClamps:(const float *)lo
                  lodMaxClamps:(const float *)hi withRange:(NSRange)r
{
    for (NSUInteger i = 0; i < r.length; i++) set_sampler_lod(self.nvgCommandBuffer, self.core, NVG_LAYOUT_VERTEX, s[i], lo[i], hi[i], r.location + i);
}
- (void)setFragmentSamplerStates:(const id<MTLSamplerState> __unsafe_unretained *)s lodMinClamps:(const float *)lo
                    lodMaxClamps:(const float *)hi withRange:(NSRange)r
{
    for (NSUInteger i = 0; i < r.length; i++) set_sampler_lod(self.nvgCommandBuffer, self.core, NVG_LAYOUT_FRAGMENT, s[i], lo[i], hi[i], r.location + i);
}
/* the mesh stage reads set 0 as the vertex stage does (nvg_device's mesh_layout; the two never share a pipeline) */
- (void)setMeshTexture:(id<MTLTexture>)t atIndex:(NSUInteger)i { set_texture(self.nvgCommandBuffer, self.core, NVG_LAYOUT_VERTEX, t, i); }
- (void)setMeshTextures:(const id<MTLTexture> __unsafe_unretained *)t withRange:(NSRange)r
{
    for (NSUInteger i = 0; i < r.length; i++) set_texture(self.nvgCommandBuffer, self.core, NVG_LAYOUT_VERTEX, t[i], r.location + i);
}
- (void)setMeshSamplerState:(id<MTLSamplerState>)s atIndex:(NSUInteger)i { set_sampler(self.nvgCommandBuffer, self.core, NVG_LAYOUT_VERTEX, s, i); }
- (void)setMeshSamplerStates:(const id<MTLSamplerState> __unsafe_unretained *)s withRange:(NSRange)r
{
    for (NSUInteger i = 0; i < r.length; i++) set_sampler(self.nvgCommandBuffer, self.core, NVG_LAYOUT_VERTEX, s[i], r.location + i);
}
- (void)setMeshSamplerState:(id<MTLSamplerState>)s lodMinClamp:(float)lo lodMaxClamp:(float)hi atIndex:(NSUInteger)i
{
    set_sampler_lod(self.nvgCommandBuffer, self.core, NVG_LAYOUT_VERTEX, s, lo, hi, i);
}
- (void)setMeshSamplerStates:(const id<MTLSamplerState> __unsafe_unretained *)s lodMinClamps:(const float *)lo
                lodMaxClamps:(const float *)hi withRange:(NSRange)r
{
    for (NSUInteger i = 0; i < r.length; i++) set_sampler_lod(self.nvgCommandBuffer, self.core, NVG_LAYOUT_VERTEX, s[i], lo[i], hi[i], r.location + i);
}
/* the object stage (M11): set 3 of the object layout (nvg_render_object_layout) */
- (void)setObjectTexture:(id<MTLTexture>)t atIndex:(NSUInteger)i { set_texture(self.nvgCommandBuffer, self.core, NVG_LAYOUT_OBJECT, t, i); }
- (void)setObjectTextures:(const id<MTLTexture> __unsafe_unretained *)t withRange:(NSRange)r
{
    for (NSUInteger i = 0; i < r.length; i++) set_texture(self.nvgCommandBuffer, self.core, NVG_LAYOUT_OBJECT, t[i], r.location + i);
}
- (void)setObjectSamplerState:(id<MTLSamplerState>)s atIndex:(NSUInteger)i { set_sampler(self.nvgCommandBuffer, self.core, NVG_LAYOUT_OBJECT, s, i); }
- (void)setObjectSamplerStates:(const id<MTLSamplerState> __unsafe_unretained *)s withRange:(NSRange)r
{
    for (NSUInteger i = 0; i < r.length; i++) set_sampler(self.nvgCommandBuffer, self.core, NVG_LAYOUT_OBJECT, s[i], r.location + i);
}
- (void)setObjectSamplerState:(id<MTLSamplerState>)s lodMinClamp:(float)lo lodMaxClamp:(float)hi atIndex:(NSUInteger)i
{
    set_sampler_lod(self.nvgCommandBuffer, self.core, NVG_LAYOUT_OBJECT, s, lo, hi, i);
}
- (void)setObjectSamplerStates:(const id<MTLSamplerState> __unsafe_unretained *)s lodMinClamps:(const float *)lo
                  lodMaxClamps:(const float *)hi withRange:(NSRange)r
{
    for (NSUInteger i = 0; i < r.length; i++) set_sampler_lod(self.nvgCommandBuffer, self.core, NVG_LAYOUT_OBJECT, s[i], lo[i], hi[i], r.location + i);
}
@end
#endif

static void origin3(MTLOrigin o, uint32_t v[3]) { v[0] = (uint32_t)o.x; v[1] = (uint32_t)o.y; v[2] = (uint32_t)o.z; }
static void size3(MTLSize s, uint32_t v[3]) { v[0] = (uint32_t)s.width; v[1] = (uint32_t)s.height; v[2] = (uint32_t)s.depth; }
static uint32_t blit_options(MTLBlitOption o)
{
    return (o & MTLBlitOptionDepthFromDepthStencil) ? NVG_BLIT_DEPTH_FROM_DEPTH_STENCIL
         : (o & MTLBlitOptionStencilFromDepthStencil) ? NVG_BLIT_STENCIL_FROM_DEPTH_STENCIL : 0;
}

@implementation NVGMTLBlitCommandEncoder (Textures)
- (void)copyFromTexture:(id<MTLTexture>)src sourceSlice:(NSUInteger)ss sourceLevel:(NSUInteger)sl sourceOrigin:(MTLOrigin)so
             sourceSize:(MTLSize)size toTexture:(id<MTLTexture>)dst destinationSlice:(NSUInteger)ds
       destinationLevel:(NSUInteger)dl destinationOrigin:(MTLOrigin)dorg
{
    struct nvg_texture *a = core_texture(self.nvgCommandBuffer, src, "copyFromTexture"), *b = core_texture(self.nvgCommandBuffer, dst, "copyFromTexture");
    if (!a || !b) return;
    uint32_t o1[3], s[3], o2[3];
    origin3(so, o1); size3(size, s); origin3(dorg, o2);
    NVGMTL_TRACE(self.nvgCommandBuffer, @"copyTex fmt %lu %lux%lu s%lu l%lu (%u,%u,%u)+%ux%ux%u -> fmt %lu %lux%lu s%lu l%lu (%u,%u,%u)", (unsigned long)src.pixelFormat,
                 (unsigned long)src.width, (unsigned long)src.height, (unsigned long)ss, (unsigned long)sl, o1[0], o1[1], o1[2], s[0], s[1],
                 s[2], (unsigned long)dst.pixelFormat, (unsigned long)dst.width, (unsigned long)dst.height, (unsigned long)ds,
                 (unsigned long)dl, o2[0], o2[1], o2[2]);
    nvg_blit_copy_texture(self.core, a, (uint32_t)ss, (uint32_t)sl, o1, s, b, (uint32_t)ds, (uint32_t)dl, o2);
}
- (void)copyFromTexture:(id<MTLTexture>)src sourceSlice:(NSUInteger)ss sourceLevel:(NSUInteger)sl toTexture:(id<MTLTexture>)dst
       destinationSlice:(NSUInteger)ds destinationLevel:(NSUInteger)dl sliceCount:(NSUInteger)nslices levelCount:(NSUInteger)nlevels
{
    struct nvg_texture *a = core_texture(self.nvgCommandBuffer, src, "copyFromTexture"), *b = core_texture(self.nvgCommandBuffer, dst, "copyFromTexture");
    if (!a || !b) return;
    NVGMTL_TRACE(self.nvgCommandBuffer, @"copyTex slices fmt %lu %lux%lu -> fmt %lu, %lu slices %lu levels", (unsigned long)src.pixelFormat, (unsigned long)src.width,
                 (unsigned long)src.height, (unsigned long)dst.pixelFormat, (unsigned long)nslices, (unsigned long)nlevels);
    for (NSUInteger l = 0; l < nlevels; l++)
        for (NSUInteger k = 0; k < nslices; k++) {
            NSUInteger one = 1, w = MAX(src.width >> (sl + l), one), h = MAX(src.height >> (sl + l), one);
            NSUInteger dep = src.textureType == MTLTextureType3D ? MAX(src.depth >> (sl + l), one) : 1;
            uint32_t o[3] = { 0, 0, 0 }, s[3] = { (uint32_t)w, (uint32_t)h, (uint32_t)dep };
            nvg_blit_copy_texture(self.core, a, (uint32_t)(ss + k), (uint32_t)(sl + l), o, s, b, (uint32_t)(ds + k), (uint32_t)(dl + l), o);
        }
}
- (void)copyFromTexture:(id<MTLTexture>)src toTexture:(id<MTLTexture>)dst
{
    struct nvg_texture *a = core_texture(self.nvgCommandBuffer, src, "copyFromTexture"), *b = core_texture(self.nvgCommandBuffer, dst, "copyFromTexture");
    if (a && b) NVGMTL_TRACE(self.nvgCommandBuffer, @"copyTex all fmt %lu %lux%lux%lu -> fmt %lu", (unsigned long)src.pixelFormat, (unsigned long)src.width,
                             (unsigned long)src.height, (unsigned long)src.mipmapLevelCount, (unsigned long)dst.pixelFormat);
    if (a && b) nvg_blit_copy_texture_all(self.core, a, b);
}
- (void)copyFromBuffer:(id<MTLBuffer>)src sourceOffset:(NSUInteger)off sourceBytesPerRow:(NSUInteger)bpr
     sourceBytesPerImage:(NSUInteger)bpi sourceSize:(MTLSize)size toTexture:(id<MTLTexture>)dst
        destinationSlice:(NSUInteger)slice destinationLevel:(NSUInteger)level destinationOrigin:(MTLOrigin)o
                 options:(MTLBlitOption)options
{
    struct nvg_buffer *b = core_buffer(self.nvgCommandBuffer, src, "copyFromBuffer:toTexture:");
    struct nvg_texture *t = core_texture(self.nvgCommandBuffer, dst, "copyFromBuffer:toTexture:");
    if (!b || !t) return;
    uint32_t s[3], org[3];
    size3(size, s); origin3(o, org);
    NVGMTL_TRACE(self.nvgCommandBuffer, @"buf->tex off %lu bpr %lu bpi %lu %ux%ux%u -> fmt %lu %lux%lu s%lu l%lu (%u,%u,%u) opt %lu (buf %lu B)", (unsigned long)off,
                 (unsigned long)bpr, (unsigned long)bpi, s[0], s[1], s[2], (unsigned long)dst.pixelFormat, (unsigned long)dst.width,
                 (unsigned long)dst.height, (unsigned long)slice, (unsigned long)level, org[0], org[1], org[2], (unsigned long)options,
                 (unsigned long)src.length);
    nvg_blit_buffer_to_texture_opt(self.core, b, off, bpr, bpi, s, t, (uint32_t)slice, (uint32_t)level, org, blit_options(options));
}
- (void)copyFromBuffer:(id<MTLBuffer>)src sourceOffset:(NSUInteger)off sourceBytesPerRow:(NSUInteger)bpr
     sourceBytesPerImage:(NSUInteger)bpi sourceSize:(MTLSize)size toTexture:(id<MTLTexture>)dst
        destinationSlice:(NSUInteger)slice destinationLevel:(NSUInteger)level destinationOrigin:(MTLOrigin)o
{
    [self copyFromBuffer:src sourceOffset:off sourceBytesPerRow:bpr sourceBytesPerImage:bpi sourceSize:size toTexture:dst
        destinationSlice:slice destinationLevel:level destinationOrigin:o options:MTLBlitOptionNone];
}
- (void)copyFromTexture:(id<MTLTexture>)src sourceSlice:(NSUInteger)slice sourceLevel:(NSUInteger)level sourceOrigin:(MTLOrigin)o
             sourceSize:(MTLSize)size toBuffer:(id<MTLBuffer>)dst destinationOffset:(NSUInteger)off
 destinationBytesPerRow:(NSUInteger)bpr destinationBytesPerImage:(NSUInteger)bpi options:(MTLBlitOption)options
{
    struct nvg_texture *t = core_texture(self.nvgCommandBuffer, src, "copyFromTexture:toBuffer:");
    struct nvg_buffer *b = core_buffer(self.nvgCommandBuffer, dst, "copyFromTexture:toBuffer:");
    if (!b || !t) return;
    uint32_t s[3], org[3];
    size3(size, s); origin3(o, org);
    NVGMTL_TRACE(self.nvgCommandBuffer, @"tex->buf fmt %lu %lux%lu s%lu l%lu (%u,%u,%u)+%ux%ux%u -> off %lu bpr %lu bpi %lu (buf %lu B)", (unsigned long)src.pixelFormat,
                 (unsigned long)src.width, (unsigned long)src.height, (unsigned long)slice, (unsigned long)level, org[0], org[1], org[2],
                 s[0], s[1], s[2], (unsigned long)off, (unsigned long)bpr, (unsigned long)bpi, (unsigned long)dst.length);
    nvg_blit_texture_to_buffer_opt(self.core, t, (uint32_t)slice, (uint32_t)level, org, s, b, off, bpr, bpi, blit_options(options));
}
- (void)copyFromTexture:(id<MTLTexture>)src sourceSlice:(NSUInteger)slice sourceLevel:(NSUInteger)level sourceOrigin:(MTLOrigin)o
             sourceSize:(MTLSize)size toBuffer:(id<MTLBuffer>)dst destinationOffset:(NSUInteger)off
 destinationBytesPerRow:(NSUInteger)bpr destinationBytesPerImage:(NSUInteger)bpi
{
    [self copyFromTexture:src sourceSlice:slice sourceLevel:level sourceOrigin:o sourceSize:size toBuffer:dst destinationOffset:off
   destinationBytesPerRow:bpr destinationBytesPerImage:bpi options:MTLBlitOptionNone];
}
- (void)generateMipmapsForTexture:(id<MTLTexture>)texture
{
    struct nvg_texture *t = core_texture(self.nvgCommandBuffer, texture, "generateMipmapsForTexture");
    if (t) NVGMTL_TRACE(self.nvgCommandBuffer, @"mipmaps fmt %lu %lux%lux%lu levels %lu", (unsigned long)texture.pixelFormat, (unsigned long)texture.width,
                        (unsigned long)texture.height, (unsigned long)texture.depth, (unsigned long)texture.mipmapLevelCount);
    if (t) nvg_blit_generate_mipmaps(self.core, t);
}
/* Managed textures live in device memory and every CPU access goes through a completed copy: nothing to synchronize */
- (void)synchronizeTexture:(id<MTLTexture>)texture slice:(NSUInteger)slice level:(NSUInteger)level
{
    (void)slice; (void)level; [self.nvgCommandBuffer keep:texture];
}
- (void)optimizeContentsForGPUAccess:(id<MTLTexture>)texture { (void)texture; }
- (void)optimizeContentsForGPUAccess:(id<MTLTexture>)texture slice:(NSUInteger)slice level:(NSUInteger)level { (void)texture; (void)slice; (void)level; }
- (void)optimizeContentsForCPUAccess:(id<MTLTexture>)texture { (void)texture; }
- (void)optimizeContentsForCPUAccess:(id<MTLTexture>)texture slice:(NSUInteger)slice level:(NSUInteger)level { (void)texture; (void)slice; (void)level; }
- (void)resetTextureAccessCounters:(id<MTLTexture>)t region:(MTLRegion)r mipLevel:(NSUInteger)l slice:(NSUInteger)s
{
    (void)t; (void)r; (void)l; (void)s;
    [self.nvgCommandBuffer failEncoding:NVGMTLError(23, @"texture access counters (sparse textures) are not supported")];
}
- (void)getTextureAccessCounters:(id<MTLTexture>)t region:(MTLRegion)r mipLevel:(NSUInteger)l slice:(NSUInteger)s
                   resetCounters:(BOOL)reset countersBuffer:(id<MTLBuffer>)b countersBufferOffset:(NSUInteger)o
{
    (void)t; (void)r; (void)l; (void)s; (void)reset; (void)b; (void)o;
    [self.nvgCommandBuffer failEncoding:NVGMTLError(23, @"texture access counters (sparse textures) are not supported")];
}
@end

/* ---- constexpr samplers ------------------------------------------------------------------------------------------- */
@interface NVGMTLStaticSamplers : NSObject {
@public
    struct nvg_static_samplers ss;
}
@property (nonatomic, strong) NVGMTLDevice *device;
@end
@implementation NVGMTLStaticSamplers
- (void)dealloc { nvg_static_samplers_release(_device.core, &ss); }
@end

static const void *kStaticSamplersKey = &kStaticSamplersKey;
static const char kStageKey[NVG_LAYOUT_STAGES];   /* the pipeline's samplers of each NVG_LAYOUT_* stage */

/* the function's constexpr samplers from its reflection (air2nvvm without templates, as the pipeline will compile it:
 * its entry and function constants), made once and kept with the function */
static NVGMTLStaticSamplers *static_samplers(NVGMTLDevice *device, NVGMTLFunction *f, NSError **error)
{
    NVGMTLStaticSamplers *box = objc_getAssociatedObject(f, kStaticSamplersKey);
    if (box) return box;
    const char *fc = f.fcArgument.UTF8String;
    /* --link-auto: a vertex or fragment function's varyings need locations to translate; only the sampler entries of
     * the reflection are read here, so whichever locations air2nvvm picks do not matter (nvg_shader links for real) */
    const char *argv[8] = { "--entry", f.name.UTF8String, "--link-auto", "--heap-index", "raw", "--info-local" };   /* NVGMetal's heap (as nvg_shader) */
    int argc = 6;   /* --info-local: a mesh/object threadgroup size comes with the draw */
    if (fc) { argv[argc++] = "--fc"; argv[argc++] = fc; }
    struct air2nvvm_out o;
    int r = air2nvvm_translate(f.air.bytes, f.air.length, argc, argv, &o);
    if (r != AIR2NVVM_OK || !o.reflect) {
        nvg_shader_keep_refused(f.air.bytes, f.air.length, argc, argv, "reflection", o.error ? o.error : "no reflection");
        if (error) *error = NVGMTLError(MTLLibraryErrorCompileFailure, @"%@: air2nvvm: %s", f.name, o.error ? o.error : "no reflection");
        air2nvvm_out_free(&o);
        return nil;
    }
    box = [NVGMTLStaticSamplers new];
    box.device = device;
    char why[256];
    int pe = nvg_static_samplers_from_reflection(device.core, o.reflect, &box->ss, why, sizeof why);
    air2nvvm_out_free(&o);
    if (pe) {
        NVGMTLLog("%s: %s", f.name.UTF8String, why);
        if (error) *error = NVGMTLError(MTLLibraryErrorCompileFailure, @"%@: %s", f.name, why);
        return nil;
    }
    objc_setAssociatedObject(f, kStaticSamplersKey, box, OBJC_ASSOCIATION_RETAIN);   /* two threads may both make it: same result */
    return box;
}

BOOL NVGMTLAttachStaticSamplers(id pipeline, int stage, NVGMTLDevice *device, NVGMTLFunction *function, NSError **error)
{
    if (!pipeline || !function || stage < 0 || stage >= NVG_LAYOUT_STAGES) return YES;
    NVGMTLStaticSamplers *box = static_samplers(device, function, error);
    if (!box) return NO;
    if (box->ss.n) objc_setAssociatedObject(pipeline, &kStageKey[stage], box, OBJC_ASSOCIATION_RETAIN);
    return YES;
}

void NVGMTLBindStaticSamplers(struct nvg_cmd *c, int stage, id pipeline)
{
    if (stage < 0 || stage >= NVG_LAYOUT_STAGES) return;
    NVGMTLStaticSamplers *box = pipeline ? objc_getAssociatedObject(pipeline, &kStageKey[stage]) : nil;
    nvg_stage_set_static_samplers(c, stage, box ? &box->ss : NULL);
}


/* ---- diagnostics for the GPU probe (nvgmetal_textures --only ws-req) ------------------------------------------------ */
/* The driver's verdict on the linear images IOSurface planes become: for each CA format, two widths, five heights and
 * the tight / 64 / 128 / 256-byte row pitches, the allocation size and row pitch the exact image would need
 * (nvg_texture_import_requirements, OPAQUE_FD import). Changes nothing; looked up by the probe with dlsym. */
__attribute__((visibility("default"))) NSString *NVGMTLLinearRequirementsReport(id<MTLDevice> device)
{
    if (![device isKindOfClass:[NVGMTLDevice class]]) return nil;
    struct nvg_device *d = ((NVGMTLDevice *)device).core;
    if (!d) return nil;   /* a lazy device that did not open */
    NSMutableString *s = [NSMutableString string];
    [s appendFormat:@"ws-req    caps.drm_format_modifier %u, textures use it %d\n", nvg_device_caps(d)->drm_format_modifier,
                    nvg_texture_drm_modifier(d)];
    static const struct { uint32_t fmt, bpp; const char *name; } f[] = {
        { 80, 4, "BGRA8" }, { 81, 4, "BGRA8s" }, { 115, 8, "RGBA16F" }, { 94, 4, "BGR10A2" }, { 10, 1, "R8" }, { 30, 2, "RG8" } };
    static const uint32_t widths[] = { 1920, 200 }, heights[] = { 96, 1080, 1440, 2160, 1001 }, aligns[] = { 1, 64, 128, 256 };
    for (size_t i = 0; i < sizeof f / sizeof *f; i++)
        for (size_t w = 0; w < sizeof widths / sizeof *widths; w++)
            for (size_t h = 0; h < sizeof heights / sizeof *heights; h++) {
                uint64_t last = 0;
                for (size_t a = 0; a < sizeof aligns / sizeof *aligns; a++) {
                    uint64_t tight = (uint64_t)widths[w] * f[i].bpp, bpr = (tight + aligns[a] - 1) / aligns[a] * aligns[a];
                    if (bpr == last) continue;
                    last = bpr;
                    struct nvg_texture_desc td = { NVG_TEX_2D, f[i].fmt, widths[w], heights[h], 1, 1, 1, 1,
                                                   NVG_TEX_USAGE_READ | NVG_TEX_USAGE_RENDER_TARGET | NVG_TEX_USAGE_PIXEL_FORMAT_VIEW,
                                                   NVG_STORAGE_SHARED, 0 };
                    uint64_t size = 0, pitch = 0;
                    uint32_t bits = 0;
                    char why[256] = "";
                    int r = nvg_texture_import_requirements(d, &td, bpr, VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT, &size, &bits,
                                                            &pitch, why, sizeof why);
                    [s appendFormat:@"ws-req    %-7s %4ux%-4u bpr %5llu (align %3u): size %9llu = %llu rows of the pitch, pitch %5llu, types 0x%x, %s%s\n",
                                    f[i].name, widths[w], heights[h], (unsigned long long)bpr, aligns[a], (unsigned long long)size,
                                    pitch ? (unsigned long long)((size + pitch - 1) / pitch) : 0ull, (unsigned long long)pitch, bits,
                                    r ? "REFUSED: " : "ok", r ? why : ""];
                }
            }
    /* K1 28/29 SecurityAgent: exact recorded shapes and aligned comparison, with the actual usage 0x5.
     * Only queries image creation/requirements; no memory import or submit. */
    static const struct { uint32_t w, h, bpr; } k1[] = {
        {13, 16, 64}, {263, 110, 1088}
    };
    for (size_t i = 0; i < sizeof k1 / sizeof *k1; i++) {
        for (unsigned aligned = 0; aligned < 2; aligned++) {
            const uint32_t bpr = aligned ? (k1[i].bpr + 127u) & ~127u : k1[i].bpr;
            struct nvg_texture_desc td = { NVG_TEX_2D, 94, k1[i].w, k1[i].h, 1, 1, 1, 1,
                                           NVG_TEX_USAGE_READ | NVG_TEX_USAGE_RENDER_TARGET, NVG_STORAGE_SHARED, 0 };
            uint64_t size = 0, pitch = 0;
            uint32_t bits = 0;
            char why[256] = "";
            int r = nvg_texture_import_requirements(d, &td, bpr, VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT,
                                                    &size, &bits, &pitch, why, sizeof why);
            [s appendFormat:@"ws-req-k1 BGR10A2 %ux%u usage 0x5 asked %u pitch %llu alloc %llu types 0x%x %s%s\n",
                            k1[i].w, k1[i].h, bpr, (unsigned long long)pitch, (unsigned long long)size,
                            bits, r ? "REFUSED: " : "ok", r ? why : ""];
        }
    }
    return s;
}
