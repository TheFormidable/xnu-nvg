/* SPDX-License-Identifier: Apache-2.0 */
/* NVGMetal frontal: buffers, libraries, functions and compute pipelines (NVGMetal.h). */
#import "NVGMetal.h"
#include <pthread.h>
#include "nvg_binding_abi.h"
#include "nvg_s3_pipeline.h"
#include "nvg_shader.h"

/* ==== buffers ====================================================================================================== */
@implementation NVGMTLBuffer {
    NVGMTLDevice *_device;
    struct nvg_buffer *_b;
    MTLResourceOptions _options;
    NSString *_label;
}
@synthesize label = _label;
- (instancetype)initWithDevice:(NVGMTLDevice *)device buffer:(struct nvg_buffer *)b options:(MTLResourceOptions)options
{
    if (!(self = [super init])) { nvg_buffer_destroy(device.core, b); return nil; }
    _device = device; _b = b; _options = options;
    return self;
}
- (void)dealloc { nvg_buffer_destroy(_device.core, _b); }   /* released once the GPU is done with it */
- (struct nvg_buffer *)core { return _b; }
- (id<MTLDevice>)device { return _device; }
- (NSUInteger)length { return (NSUInteger)_b->length; }
- (void *)contents { return _b->contents; }
- (uint64_t)gpuAddress { return _b->address; }
- (MTLResourceID)gpuResourceID { MTLResourceID r; r._impl = _b->rid; return r; }
- (MTLResourceOptions)resourceOptions { return _options; }
- (MTLStorageMode)storageMode { return (MTLStorageMode)((_options & MTLResourceStorageModeMask) >> MTLResourceStorageModeShift); }
- (MTLCPUCacheMode)cpuCacheMode { return (MTLCPUCacheMode)(_options & MTLResourceCPUCacheModeMask); }
- (MTLHazardTrackingMode)hazardTrackingMode { return MTLHazardTrackingModeTracked; }   /* every resource is tracked */
- (NSUInteger)allocatedSize { return (NSUInteger)_b->al.size; }
- (id<MTLHeap>)heap { return nil; }
- (NSUInteger)heapOffset { return 0; }
- (BOOL)isAliasable { return NO; }
- (void)makeAliasable {}
- (MTLPurgeableState)setPurgeableState:(MTLPurgeableState)state { (void)state; return MTLPurgeableStateNonVolatile; }
/* Managed is placed in coherent memory (nvg_buffer_create): the CPU's writes are visible without a copy */
- (void)didModifyRange:(NSRange)range { (void)range; }
- (void)addDebugMarker:(NSString *)marker range:(NSRange)range { (void)marker; (void)range; }
- (void)removeAllDebugMarkers {}
- (id<MTLTexture>)newTextureWithDescriptor:(MTLTextureDescriptor *)d offset:(NSUInteger)o bytesPerRow:(NSUInteger)bpr
{
    (void)d; (void)o; (void)bpr;
    NVGMTLLog("buffer textures are not supported yet (F2)");
    return nil;
}
- (id<MTLBuffer>)newRemoteBufferViewForDevice:(id<MTLDevice>)device { (void)device; return nil; }
- (id<MTLBuffer>)remoteStorageBuffer { return nil; }
@end

/* ==== functions ===================================================================================================== */
@implementation NVGMTLFunction {
    NVGMTLDevice *_device;
    NSString *_name, *_label;
    MTLFunctionType _type;
    NSData *_air;
}
@synthesize label = _label;
- (instancetype)initWithDevice:(NVGMTLDevice *)device name:(NSString *)name type:(MTLFunctionType)type air:(NSData *)air
{
    if (!(self = [super init])) return nil;
    _device = device; _name = name; _type = type; _air = air;
    return self;
}
- (id<MTLDevice>)device { return _device; }
- (NSString *)name { return _name; }
- (MTLFunctionType)functionType { return _type; }
- (NSData *)air { return _air; }
- (NSString *)fcArgument { return nil; }
- (MTLFunctionOptions)options { return MTLFunctionOptionNone; }
- (MTLPatchType)patchType { return MTLPatchTypeNone; }
- (NSInteger)patchControlPointCount { return -1; }
- (NSArray<MTLVertexAttribute *> *)vertexAttributes { return nil; }
- (NSArray<MTLAttribute *> *)stageInputAttributes { return nil; }
- (NSDictionary<NSString *, MTLFunctionConstant *> *)functionConstantsDictionary { return @{}; }
- (id<MTLArgumentEncoder>)newArgumentEncoderWithBufferIndex:(NSUInteger)i
{
    NVGMTLLog("argument encoders are not supported yet (buffer %lu of %s)", (unsigned long)i, _name.UTF8String);
    return nil;
}
- (id<MTLArgumentEncoder>)newArgumentEncoderWithBufferIndex:(NSUInteger)i reflection:(MTLAutoreleasedArgument *)r
{
    if (r) *r = nil;
    return [self newArgumentEncoderWithBufferIndex:i];
}
@end

/* ==== libraries ===================================================================================================== */
@implementation NVGMTLLibrary {
    NVGMTLDevice *_device;
    NSData *_data;                  /* owns the bytes every function's AIR points into */
    struct nvg_mtlb _m;
    NSString *_label;
    NSArray<NSString *> *_names;
}
@synthesize label = _label;
- (instancetype)initWithDevice:(NVGMTLDevice *)device data:(NSData *)data error:(NSError **)error
{
    if (!(self = [super init])) return nil;
    _device = device; _data = data;
    const char *why = NULL;
    if (nvg_mtlb_parse(data.bytes, data.length, &_m, &why)) {
        if (error) *error = NVGMTLError(MTLLibraryErrorUnsupported, @"not a Metal library NVGMetal can read: %s", why);
        return nil;
    }
    NSMutableArray *n = [NSMutableArray arrayWithCapacity:_m.count];
    for (uint32_t i = 0; i < _m.count; i++) {
        if (nvg_mtlb_function_type(_m.fn[i].kind)) [n addObject:[NSString stringWithUTF8String:_m.fn[i].name]];
    }
    _names = n;
    return self;
}
- (void)dealloc { nvg_mtlb_free(&_m); }
- (id<MTLDevice>)device { return _device; }
- (NSArray<NSString *> *)functionNames { return _names; }
- (MTLLibraryType)type { return MTLLibraryTypeExecutable; }
- (NSString *)installName { return nil; }
- (id<MTLFunction>)newFunctionWithName:(NSString *)name
{
    const struct nvg_mtlb_function *f = nvg_mtlb_find(&_m, name.UTF8String);
    uint32_t t = f ? nvg_mtlb_function_type(f->kind) : 0;
    if (!t) return nil;
    NSData *air = [_data subdataWithRange:NSMakeRange((NSUInteger)(f->air - (const uint8_t *)_data.bytes), f->air_size)];
    return [[NVGMTLFunction alloc] initWithDevice:_device name:name type:(MTLFunctionType)t air:air];
}
- (id<MTLFunction>)newFunctionWithName:(NSString *)name constantValues:(MTLFunctionConstantValues *)values error:(NSError **)error
{
    (void)values;
    if (error) *error = NVGMTLError(MTLLibraryErrorUnsupported, @"function constants are not supported yet (%@)", name);
    return nil;
}
- (void)newFunctionWithName:(NSString *)name constantValues:(MTLFunctionConstantValues *)values
          completionHandler:(void (^)(id<MTLFunction>, NSError *))handler
{
    NSError *e = nil;
    id<MTLFunction> f = [self newFunctionWithName:name constantValues:values error:&e];
    handler(f, e);
}
- (id<MTLFunction>)newFunctionWithDescriptor:(MTLFunctionDescriptor *)d error:(NSError **)error
{
    if (d.constantValues) return [self newFunctionWithName:d.name constantValues:d.constantValues error:error];
    id<MTLFunction> f = [self newFunctionWithName:d.name];
    if (!f && error) *error = NVGMTLError(MTLLibraryErrorFunctionNotFound, @"no function %@ in the library", d.name);
    return f;
}
@end

/* ==== compute pipelines ============================================================================================== */
/* what a kernel variant is built from (nvg_kernel_build_fn): the function's AIR through nvg_shader into S3 */
struct kernel_src {
    struct nvg_shader *shader;
    struct nvg_s3_ctx *s3;
    struct nvg_s3_id layout_id;
    const void *air; size_t air_len;
    char entry[256];
    char error[512];
};

static VkResult build_variant(void *ctx, VkPipelineLayout layout, const uint32_t local[3], const uint32_t tg_len[NVG_TG_SLOTS],
                              VkPipeline *out)
{
    struct kernel_src *k = ctx;
    char tg[NVG_TG_SLOTS * 24] = "", *p = tg;
    for (unsigned i = 0; i < NVG_TG_SLOTS; i++)
        if (tg_len[i]) p += snprintf(p, (size_t)(tg + sizeof tg - p), "%s%u=%u", p == tg ? "" : ",", i, tg_len[i]);
    const char *argv[2] = { "--tg-len", tg };
    struct nvg_shader_fn fn = { k->air, k->air_len, k->entry, { local[0], local[1], local[2] }, tg[0] ? 2 : 0, argv };
    VkComputePipelineCreateInfo ci = { VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO, NULL, 0,
                                       { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_COMPUTE_BIT,
                                         VK_NULL_HANDLE, k->entry, NULL },
                                       layout, VK_NULL_HANDLE, 0 };
    char *err = NULL;
    /* one compile at a time per process: the compiler and the S3 key cache are shared by every pipeline */
    static pthread_mutex_t compile_mu = PTHREAD_MUTEX_INITIALIZER;
    pthread_mutex_lock(&compile_mu);
    VkResult r = nvg_shader_compute_pipeline(k->shader, k->s3, &ci, &k->layout_id, &fn, out, &err);
    pthread_mutex_unlock(&compile_mu);
    if (r) {
        snprintf(k->error, sizeof k->error, "%s (%ux%ux%u): %s", k->entry, local[0], local[1], local[2], err ? err : "no reason");
        NVGMTLLog("kernel %s", k->error);
    }
    free(err);
    return r;
}

@implementation NVGMTLComputePipelineState {
    NVGMTLDevice *_device;
    NVGMTLFunction *_function;     /* keeps the AIR alive */
    struct kernel_src _src;
    struct nvg_kernel *_kernel;
    NSString *_label;
    NSUInteger _max;
}
- (void)dealloc { if (_kernel) nvg_kernel_destroy(_device.core, _kernel); }
- (struct nvg_kernel *)kernel { return _kernel; }
- (id<MTLDevice>)device { return _device; }
- (NSString *)label { return _label; }
- (NSUInteger)maxTotalThreadsPerThreadgroup { return _max; }
- (NSUInteger)threadExecutionWidth { return 32; }   /* a warp */
- (NSUInteger)staticThreadgroupMemoryLength { return 0; }   /* reported once air2nvvm's reflection is wired in */
- (BOOL)supportIndirectCommandBuffers { return NO; }
- (MTLResourceID)gpuResourceID { MTLResourceID r; r._impl = (uint64_t)(uintptr_t)_kernel; return r; }
- (NSUInteger)imageblockMemoryLengthForDimensions:(MTLSize)d { (void)d; return 0; }
- (MTLShaderValidation)shaderValidation { return MTLShaderValidationDefault; }

static NVGMTLComputePipelineState *make(NVGMTLDevice *device, NVGMTLFunction *function, NSString *label, NSUInteger max_threads,
                                        NSError **error)
{
    if (function.functionType != MTLFunctionTypeKernel) {
        if (error) *error = NVGMTLError(5, @"%@ is not a kernel", function.name);
        return nil;
    }
    NVGMTLComputePipelineState *p = [NVGMTLComputePipelineState new];
    p->_device = device; p->_function = function; p->_label = label;
    struct kernel_src *k = &p->_src;
    k->shader = device.shaderCompiler; k->s3 = device.s3;
    k->air = function.air.bytes; k->air_len = function.air.length;
    snprintf(k->entry, sizeof k->entry, "%s", function.name.UTF8String);
    const VkDescriptorSetLayoutCreateInfo *set0; const VkPushConstantRange *push;
    nvg_device_compute_layout(device.core, &set0, &push);
    nvg_s3_layout_id(1, &set0, 1, push, &k->layout_id);
    const struct nvg_device_caps *caps = nvg_device_caps(device.core);
    p->_max = caps->max_threads_per_group;
    if (max_threads && max_threads < p->_max) p->_max = max_threads;
    if (!(p->_kernel = nvg_kernel_create(device.core, build_variant, k, 0))) {
        if (error) *error = NVGMTLError(6, @"no memory for %@", function.name);
        return nil;
    }
    /* one variant now, so a function the compiler refuses fails here and not at its first dispatch; the warp's width
     * is the size most kernels dispatch with, and any other size gets its own variant on first use */
    uint32_t local[3] = { (uint32_t)MIN((NSUInteger)32, p->_max), 1, 1 };
    VkPipeline pipe;
    VkResult r = nvg_kernel_variant(p->_kernel, local, NULL, &pipe);
    if (r) {
        if (error) *error = NVGMTLError(MTLLibraryErrorCompileFailure, @"compute pipeline %@: %s (%d)", function.name,
                                        k->error[0] ? k->error : "refused", r);
        return nil;
    }
    return p;
}
@end

NVGMTLComputePipelineState *NVGMTLMakeComputePipeline(NVGMTLDevice *device, NVGMTLFunction *function, NSString *label,
                                                      NSUInteger maxThreads, NSError **error)
{
    return make(device, function, label, maxThreads, error);
}
