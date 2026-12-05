/* SPDX-License-Identifier: Apache-2.0 */
/* NVGMTLDevice: the MTLDevice of NVGMetal (NVGMetal.h). Metal creates it with -initWithAcceleratorPort:; the
 * selectors here are MetalTest's census contract for the device (spec/spi-census.md §2-§3) that M3 covers: limits,
 * buffers, queues, libraries and compute pipelines. Render, textures, heaps and events come with F2. */
#import "NVGMetal.h"
#import <objc/message.h>
#import <objc/runtime.h>
#include <stdarg.h>
#include <syslog.h>
#include <unistd.h>
#include "nvg_frontal.h"

void NVGMTLLog(const char *fmt, ...)
{
    char t[768];
    va_list a; va_start(a, fmt); vsnprintf(t, sizeof t, fmt, a); va_end(a);
    syslog(LOG_NOTICE, "NVGMetal: %s", t);
}

NSError *NVGMTLError(NSInteger code, NSString *fmt, ...)
{
    va_list a; va_start(a, fmt);
    NSString *s = [[NSString alloc] initWithFormat:fmt arguments:a];
    va_end(a);
    NVGMTLLog("%s", s.UTF8String);
    return [NSError errorWithDomain:@"NVGMetal" code:code userInfo:@{ NSLocalizedDescriptionKey: s }];
}

/* the bundle's resources: air2nvvm's GLVC templates and the device templates of NVIDIA's compiler (dp/cgopts) */
static NSString *resource(NSString *name)
{
    return [[NSBundle bundleForClass:[NVGMTLDevice class]] pathForResource:name ofType:nil];
}

/* the S3 key cache: per user, outside any app's container when the sandbox allows it, else none (keys are donated
 * again in each process; nothing breaks) */
static NSString *key_cache_path(void)
{
    char dir[PATH_MAX];
    size_t n = confstr(_CS_DARWIN_USER_CACHE_DIR, dir, sizeof dir);
    if (!n || n > sizeof dir) return nil;
    NSString *d = [[NSString stringWithUTF8String:dir] stringByAppendingPathComponent:@"com.theformidable.nvgmetal"];
    if (![[NSFileManager defaultManager] createDirectoryAtPath:d withIntermediateDirectories:YES attributes:nil error:NULL]) return nil;
    return [d stringByAppendingPathComponent:@"s3keys.bin"];
}

@implementation NVGMTLDevice {
    struct nvg_frontal _f;
    struct nvg_device *_core;
    NSString *_name;
}

- (instancetype)initWithAcceleratorPort:(mach_port_t)port
{
    /* super first: returning nil before it would free an object whose base was never initialised (Metal's device list
     * builder then crashes); after it, nil is a clean refusal and Metal lists no device */
    self = [super initWithAcceleratorPort:port];
    if (!self) { NVGMTLLog("MTLIOAccelDevice refused accelerator port %u", port); return nil; }
    NSString *tpl = resource(@"templates"), *dpt = resource(@"dp-templates"), *cl = resource(@"compute-layout"), *kc = key_cache_path();
    if (!tpl || !dpt) { NVGMTLLog("no device: the bundle lacks templates or dp-templates"); return nil; }
    char why[256];
    if (nvg_frontal_open(getprogname(), tpl.fileSystemRepresentation, dpt.fileSystemRepresentation, kc.fileSystemRepresentation,
                         cl.fileSystemRepresentation, &_f, why, sizeof why)) {
        NVGMTLLog("no device for %s: %s", getprogname(), why);
        return nil;
    }
    _core = _f.device;
    const struct nvg_device_caps *caps = nvg_device_caps(_core);
    _name = [NSString stringWithUTF8String:caps->props.deviceName];
    /* Apple's limit tables are filled from featureProfile by -initLimits, which _MTLDevice offers */
    SEL il = sel_registerName("initLimits");
    if ([self respondsToSelector:il]) ((void (*)(id, SEL))objc_msgSend)(self, il);
    NVGMTLLog("device %s on accelerator port %u for %s: %llu MiB VRAM, keys %s, compute layout %s", caps->props.deviceName, port,
              getprogname(), (unsigned long long)(caps->device_local_bytes >> 20), kc ? kc.UTF8String : "not cached",
              _f.compute_layout ? "measured" : "NOT measured (compute pipelines refused)");
    return self;
}

- (void)dealloc { nvg_frontal_close(&_f); }

- (struct nvg_device *)core { return _core; }
- (struct nvg_shader *)shaderCompiler { return _f.shader; }
- (struct nvg_s3_ctx *)s3 { return _f.s3; }
- (BOOL)computeLayoutMeasured { return _f.compute_layout != 0; }

/* ---- identity and limits ----------------------------------------------------------------------------------------- */
- (NSString *)name { return _name; }
- (NSString *)vendorName { return @"NVIDIA"; }
- (BOOL)hasUnifiedMemory { return NO; }
- (BOOL)isLowPower { return NO; }
- (BOOL)isHeadless { return NO; }
- (BOOL)isRemovable { return NO; }
- (MTLSize)maxThreadsPerThreadgroup
{
    const struct nvg_device_caps *c = nvg_device_caps(_core);
    return MTLSizeMake(MIN(c->max_group_size[0], c->max_threads_per_group), MIN(c->max_group_size[1], c->max_threads_per_group),
                       MIN(c->max_group_size[2], c->max_threads_per_group));
}
- (NSUInteger)maxThreadgroupMemoryLength { return nvg_device_caps(_core)->max_threadgroup_memory; }
- (NSUInteger)maxComputeThreadgroupMemory { return nvg_device_caps(_core)->max_threadgroup_memory; }
- (NSUInteger)maxBufferLength { return (NSUInteger)nvg_device_caps(_core)->props.limits.maxStorageBufferRange; }
- (uint64_t)recommendedMaxWorkingSetSize { return nvg_device_caps(_core)->device_local_bytes; }
- (NSUInteger)currentAllocatedSize { return (NSUInteger)nvg_buffer_stats(_core).bytes; }
- (BOOL)supportsInt64 { return YES; }   /* nvg_device_create refuses a device without shaderInt64 */
- (NSUInteger)featureProfile { return 10002; }   /* Apple's profile value for a discrete Mac GPU (MetalTest's census) */
- (BOOL)supportsFamily:(MTLGPUFamily)family
{
    /* what M3 can honour; families grow with what is validated, never ahead of it (render and textures: F2) */
    switch (family) {
    case MTLGPUFamilyCommon1:
    case MTLGPUFamilyMac2:
        return YES;
    default:
        return NO;
    }
}
- (MTLArgumentBuffersTier)argumentBuffersSupport { return MTLArgumentBuffersTier1; }
- (MTLReadWriteTextureTier)readWriteTextureSupport { return MTLReadWriteTextureTierNone; }   /* textures: F2 */
- (BOOL)supportsDynamicLibraries { return NO; }
- (BOOL)supportsRenderDynamicLibraries { return NO; }
- (BOOL)supportsFunctionPointers { return NO; }
- (BOOL)supportsFunctionPointersFromRender { return NO; }
- (BOOL)supportsRaytracing { return NO; }
- (BOOL)supportsRaytracingFromRender { return NO; }
- (BOOL)supportsPrimitiveMotionBlur { return NO; }
- (BOOL)supportsBCTextureCompression { return NO; }
- (BOOL)supports32BitFloatFiltering { return NO; }
- (BOOL)supports32BitMSAA { return NO; }
- (BOOL)supportsQueryTextureLOD { return NO; }
- (BOOL)supportsPullModelInterpolation { return NO; }
- (BOOL)supportsShaderBarycentricCoordinates { return NO; }
- (BOOL)areProgrammableSamplePositionsSupported { return NO; }
- (BOOL)areRasterOrderGroupsSupported { return NO; }
- (BOOL)isDepth24Stencil8PixelFormatSupported { return NO; }
- (BOOL)supportsTextureSampleCount:(NSUInteger)n { return n == 1; }
- (BOOL)supportsVertexAmplificationCount:(NSUInteger)n { return n == 1; }
- (BOOL)supportsCounterSampling:(MTLCounterSamplingPoint)p { (void)p; return NO; }
- (NSArray<id<MTLCounterSet>> *)counterSets { return @[]; }
- (NSUInteger)maxTextureLayers { return nvg_device_caps(_core)->props.limits.maxImageArrayLayers; }
- (id)targetDeviceArchitecture { return nil; }   /* binary archives are not offered */

/* ---- queues -------------------------------------------------------------------------------------------------------- */
- (id<MTLCommandQueue>)newCommandQueue { return [self newCommandQueueWithMaxCommandBufferCount:64]; }
- (id<MTLCommandQueue>)newCommandQueueWithMaxCommandBufferCount:(NSUInteger)n
{
    return [[NVGMTLCommandQueue alloc] initWithDevice:self maxCommandBufferCount:n];
}

- (id<MTLFence>)newFence { return [[NVGMTLFence alloc] initWithDevice:self]; }

/* ---- buffers ------------------------------------------------------------------------------------------------------- */
static uint32_t storage_of(MTLResourceOptions o)
{
    switch ((o & MTLResourceStorageModeMask) >> MTLResourceStorageModeShift) {
    case MTLStorageModeShared: return NVG_STORAGE_SHARED;
    case MTLStorageModeManaged: return NVG_STORAGE_MANAGED;
    case MTLStorageModePrivate: return NVG_STORAGE_PRIVATE;
    default: return UINT32_MAX;   /* Memoryless: textures only */
    }
}
- (id<MTLBuffer>)newBufferWithLength:(NSUInteger)length options:(MTLResourceOptions)options
{
    uint32_t st = storage_of(options);
    if (!length || st == UINT32_MAX) { NVGMTLLog("newBufferWithLength:%lu options:0x%lx refused", (unsigned long)length, (unsigned long)options); return nil; }
    struct nvg_buffer *b = NULL;
    int r = nvg_buffer_create(_core, length, st, &b);
    if (r) { NVGMTLLog("newBufferWithLength:%lu failed: %d", (unsigned long)length, r); return nil; }
    return [[NVGMTLBuffer alloc] initWithDevice:self buffer:b options:options];
}
- (MTLSizeAndAlign)heapBufferSizeAndAlignWithLength:(NSUInteger)length options:(MTLResourceOptions)options
{
    (void)options;
    uint64_t size = 0, align = 0;
    MTLSizeAndAlign sa = { 0, 0 };
    if (!nvg_buffer_requirements(_core, length ? length : 1, &size, &align)) { sa.size = (NSUInteger)size; sa.align = (NSUInteger)align; }
    return sa;
}
- (id<MTLBuffer>)newBufferWithBytes:(const void *)bytes length:(NSUInteger)length options:(MTLResourceOptions)options
{
    uint32_t st = storage_of(options);
    if (st == NVG_STORAGE_PRIVATE) {   /* Metal allows it; the copy needs a GPU transfer, which M3 does not do here */
        NVGMTLLog("newBufferWithBytes into a Private buffer is not supported yet");
        return nil;
    }
    NVGMTLBuffer *b = (NVGMTLBuffer *)[self newBufferWithLength:length options:options];
    if (b) memcpy(b.contents, bytes, length);
    return b;
}
- (id<MTLBuffer>)newBufferWithBytesNoCopy:(void *)p length:(NSUInteger)length options:(MTLResourceOptions)options
                              deallocator:(void (^)(void *, NSUInteger))deallocator
{
    (void)p; (void)options; (void)deallocator;
    NVGMTLLog("newBufferWithBytesNoCopy (%lu bytes) is not supported yet (needs host memory import)", (unsigned long)length);
    return nil;
}

/* ---- libraries ----------------------------------------------------------------------------------------------------- */
- (id<MTLLibrary>)newLibraryWithData:(dispatch_data_t)data error:(NSError **)error
{
    NSData *bytes = [NSData dataWithData:(NSData *)data];
    return [[NVGMTLLibrary alloc] initWithDevice:self data:bytes error:error];
}
- (id<MTLLibrary>)newLibraryWithURL:(NSURL *)url error:(NSError **)error
{
    NSError *e = nil;
    NSData *d = [NSData dataWithContentsOfURL:url options:NSDataReadingMappedIfSafe error:&e];
    if (!d) { if (error) *error = e; return nil; }
    return [[NVGMTLLibrary alloc] initWithDevice:self data:d error:error];
}
- (id<MTLLibrary>)newLibraryWithFile:(NSString *)path error:(NSError **)error
{
    return [self newLibraryWithURL:[NSURL fileURLWithPath:path] error:error];
}
- (id<MTLLibrary>)newDefaultLibraryWithBundle:(NSBundle *)bundle error:(NSError **)error
{
    NSURL *u = [bundle URLForResource:@"default" withExtension:@"metallib"];
    if (!u) { if (error) *error = NVGMTLError(1, @"%@ has no default.metallib", bundle.bundlePath); return nil; }
    return [self newLibraryWithURL:u error:error];
}
- (id<MTLLibrary>)newDefaultLibrary { return [self newDefaultLibraryWithBundle:[NSBundle mainBundle] error:NULL]; }
/* Metal source: Apple's compiler (through _MTLDevice) makes the AIR; its container is what NVGMetal reads */
- (id<MTLLibrary>)newLibraryWithSource:(NSString *)source options:(MTLCompileOptions *)options error:(NSError **)error
{
    struct objc_super sup = { self, [MTLIOAccelDevice class] };
    id apple = ((id (*)(struct objc_super *, SEL, id, id, NSError **))objc_msgSendSuper)(&sup, _cmd, source, options, error);
    if (!apple) return nil;
    SEL s = sel_registerName("libraryDataContents");
    if (![apple respondsToSelector:s]) {
        if (error) *error = NVGMTLError(2, @"Apple's library (%s) has no libraryDataContents", object_getClassName(apple));
        return nil;
    }
    NSData *container = ((id (*)(id, SEL))objc_msgSend)(apple, s);
    if (![container isKindOfClass:[NSData class]]) {
        if (error) *error = NVGMTLError(2, @"libraryDataContents is not data");
        return nil;
    }
    return [[NVGMTLLibrary alloc] initWithDevice:self data:container error:error];
}
- (void)newLibraryWithSource:(NSString *)source options:(MTLCompileOptions *)options completionHandler:(MTLNewLibraryCompletionHandler)handler
{
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        NSError *e = nil;
        id<MTLLibrary> lib = [self newLibraryWithSource:source options:options error:&e];
        handler(lib, e);
    });
}

/* ---- compute pipelines --------------------------------------------------------------------------------------------- */
- (id<MTLComputePipelineState>)newComputePipelineStateWithFunction:(id<MTLFunction>)function error:(NSError **)error
{
    return [self newComputePipelineStateWithFunction:function options:MTLPipelineOptionNone reflection:NULL error:error];
}
- (id<MTLComputePipelineState>)newComputePipelineStateWithFunction:(id<MTLFunction>)function options:(MTLPipelineOption)options
                                                        reflection:(MTLAutoreleasedComputePipelineReflection *)reflection
                                                             error:(NSError **)error
{
    (void)options;
    if (reflection) *reflection = nil;   /* reflection objects: not offered in M3 */
    if (![(id)function isKindOfClass:[NVGMTLFunction class]]) {
        if (error) *error = NVGMTLError(3, @"function %@ is not one of this device's", function.name);
        return nil;
    }
    return NVGMTLMakeComputePipeline(self, (NVGMTLFunction *)function, nil, 0, error);
}
- (id<MTLComputePipelineState>)newComputePipelineStateWithDescriptor:(MTLComputePipelineDescriptor *)desc options:(MTLPipelineOption)options
                                                          reflection:(MTLAutoreleasedComputePipelineReflection *)reflection
                                                               error:(NSError **)error
{
    (void)options;
    if (reflection) *reflection = nil;
    id<MTLFunction> f = desc.computeFunction;
    if (![(id)f isKindOfClass:[NVGMTLFunction class]]) {
        if (error) *error = NVGMTLError(3, @"function %@ is not one of this device's", f.name);
        return nil;
    }
    if (desc.linkedFunctions.functions.count || desc.preloadedLibraries.count) {
        if (error) *error = NVGMTLError(4, @"linked functions and preloaded libraries are not supported yet");
        return nil;
    }
    return NVGMTLMakeComputePipeline(self, (NVGMTLFunction *)f, desc.label, desc.maxTotalThreadsPerThreadgroup, error);
}
- (void)newComputePipelineStateWithFunction:(id<MTLFunction>)function completionHandler:(MTLNewComputePipelineStateCompletionHandler)handler
{
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        NSError *e = nil;
        id<MTLComputePipelineState> p = [self newComputePipelineStateWithFunction:function error:&e];
        handler(p, e);
    });
}

/* ---- everything else: logged once per selector, then Apple's base decides (or Metal's doesNotRecognize) ----------- */
- (BOOL)respondsToSelector:(SEL)s
{
    BOOL r = [super respondsToSelector:s];
    if (!r) {
        static NSMutableSet *seen; static dispatch_once_t once;
        dispatch_once(&once, ^{ seen = [NSMutableSet new]; });
        NSString *k = NSStringFromSelector(s);
        @synchronized(seen) { if (![seen containsObject:k]) { [seen addObject:k]; NVGMTLLog("device asked for -%s, which NVGMetal does not offer", s ? sel_getName(s) : "?"); } }
    }
    return r;
}
@end
