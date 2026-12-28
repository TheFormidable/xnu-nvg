/* SPDX-License-Identifier: GPL-3.0-only */
/* NVGMetal, Metal 4's machine learning (docs/METAL4.md): the library of a .mtlpackage, its pipeline and its encoder.
 * The package holds an MPSGraph package, so the network is Apple's MPSGraph running on this device (its kernels take the
 * ordinary Metal 3 compute path, and so NVIDIA's compiler), encoded into the Metal 3 command buffer a Metal 4 one
 * records into. MPSGraph is opened at run time: nothing here links it, so no process loads it unless it asks for this.
 * Binding indices: the network's inputs in order from 0, then its outputs. */
#import "NVGMTLInternal.h"
#import "NVGMTLMetal4.h"
#import <MetalPerformanceShaders/MetalPerformanceShaders.h>
#import <MetalPerformanceShadersGraph/MetalPerformanceShadersGraph.h>
#import <objc/runtime.h>
#include <dlfcn.h>

static NSError *ml_error(NSString *what)
{
    NVGMTLLog("Metal 4 ML: %s", what.UTF8String);
    return [NSError errorWithDomain:MTLLibraryErrorDomain code:MTLLibraryErrorUnsupported
                           userInfo:@{ NSLocalizedDescriptionKey: [@"Metal 4 ML: " stringByAppendingString:what] }];
}

/* a no-op -commitAndContinue: MPSGraph splits a long network over command buffers, but the one it is given here is
 * committed later, by the application, after its waits */
static void stays_open(id self, SEL sel) { (void)self; (void)sel; }

static Class mps_command_buffer(void)
{
    static Class c;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        if (!dlopen("/System/Library/Frameworks/MetalPerformanceShadersGraph.framework/MetalPerformanceShadersGraph", RTLD_LAZY)) return;
        Class base = NSClassFromString(@"MPSCommandBuffer");
        if (!base || !NSClassFromString(@"MPSGraphExecutable")) return;
        Class sub = objc_allocateClassPair(base, "NVGMTLOpenMPSCommandBuffer", 0);
        if (!sub) return;
        class_addMethod(sub, sel_registerName("commitAndContinue"), (IMP)stays_open, "v@:");
        objc_registerClassPair(sub);
        c = sub;
    });
    return c;
}

/* ---- the library ------------------------------------------------------------------------------------------------------ */
@interface NVGMTL4MLLibrary : NSObject
@property (nonatomic, strong) NSURL *graph;   /* the MPSGraph package inside */
@property (nonatomic, strong) id<MTLDevice> device;
@property (atomic, copy) NSString *label;
@end
@implementation NVGMTL4MLLibrary
- (NSArray<NSString *> *)functionNames { return @[ @"main" ]; }
- (MTLLibraryType)type { return MTLLibraryTypeExecutable; }
- (NSString *)installName { return nil; }
/* a network is not a shader function: the pipeline takes it from the library and the name */
- (id<MTLFunction>)newFunctionWithName:(NSString *)name { (void)name; return nil; }
- (id<MTLFunction>)newFunctionWithName:(NSString *)name constantValues:(MTLFunctionConstantValues *)v error:(NSError **)error
{
    (void)name; (void)v;
    if (error) *error = ml_error(@"a network has no shader functions");
    return nil;
}
@end

/* nil with no error: not a package (the caller reads it as a metallib) */
id<MTLLibrary> NVGMTL4MLLibraryOpen(id<MTLDevice> device, NSURL *url, NSError **error)
{
    NSData *m = [NSData dataWithContentsOfURL:[url URLByAppendingPathComponent:@"manifest.json"]];
    if (!m) return nil;
    NSDictionary *j = [NSJSONSerialization JSONObjectWithData:m options:0 error:NULL];
    NSDictionary *p = [j isKindOfClass:[NSDictionary class]] ? j[@"mtlpackage"] : nil;
    NSString *name = [p isKindOfClass:[NSDictionary class]] && [p[@"content"] isKindOfClass:[NSDictionary class]] ?
                     p[@"content"][@"mpspkgname"] : nil;
    if (![name isKindOfClass:[NSString class]]) { if (error) *error = ml_error(@"a package without an MPSGraph network"); return nil; }
    NVGMTL4MLLibrary *l = [NVGMTL4MLLibrary new];
    l.graph = [url URLByAppendingPathComponent:name];
    l.device = device;
    return (id<MTLLibrary>)l;
}

/* ---- element types and tensor shapes ---------------------------------------------------------------------------------- */
API_AVAILABLE(macos(26.0))
static const struct { MTLTensorDataType metal; MPSDataType mps; uint32_t bytes; } *element(NSInteger metal, NSUInteger mps)
{
    static const struct { MTLTensorDataType metal; MPSDataType mps; uint32_t bytes; } all[] = {
        { MTLTensorDataTypeFloat32, MPSDataTypeFloat32, 4 }, { MTLTensorDataTypeFloat16, MPSDataTypeFloat16, 2 },
        { (MTLTensorDataType)MTLDataTypeBFloat, MPSDataTypeBFloat16, 2 }, { MTLTensorDataTypeInt32, MPSDataTypeInt32, 4 },
        { MTLTensorDataTypeUInt32, MPSDataTypeUInt32, 4 }, { MTLTensorDataTypeInt16, MPSDataTypeInt16, 2 },
        { MTLTensorDataTypeUInt16, MPSDataTypeUInt16, 2 }, { MTLTensorDataTypeInt8, MPSDataTypeInt8, 1 },
        { MTLTensorDataTypeUInt8, MPSDataTypeUInt8, 1 } };
    for (size_t i = 0; i < sizeof all / sizeof *all; i++)
        if (metal ? all[i].metal == metal : all[i].mps == mps) return (const void *)&all[i];
    return NULL;
}

/* MPSGraph's shapes are outermost first, Metal's tensors fastest first */
static NSArray<NSNumber *> *reversed(NSArray<NSNumber *> *a) { return a.reverseObjectEnumerator.allObjects; }

API_AVAILABLE(macos(26.0))
static MTLTensorExtents *extents_of(NSArray<NSNumber *> *shape)
{
    NSInteger v[16];
    const NSArray<NSNumber *> *d = reversed(shape);
    if (d.count > 16) return nil;
    for (NSUInteger i = 0; i < d.count; i++) v[i] = d[i].integerValue;
    return [[NSClassFromString(@"MTLTensorExtents") alloc] initWithRank:d.count values:v];
}

/* ---- the pipeline ----------------------------------------------------------------------------------------------------- */
API_AVAILABLE(macos(26.0))
@interface NVGMTL4MLBinding : NSObject <MTLTensorBinding>
@property (nonatomic, copy) NSString *name;
@property (nonatomic) MTLBindingType type;
@property (nonatomic) MTLBindingAccess access;
@property (nonatomic) NSUInteger index;
@property (nonatomic, getter=isUsed) BOOL used;
@property (nonatomic, getter=isArgument) BOOL argument;
@property (nonatomic) MTLTensorDataType tensorDataType;
@property (nonatomic) MTLDataType indexType;
@property (nonatomic, strong) MTLTensorExtents *dimensions;
@end
@implementation NVGMTL4MLBinding
@end

@interface NVGMTL4MLReflection : NSObject
@property (nonatomic, copy) NSArray *bindings;
@end
@implementation NVGMTL4MLReflection
@end

API_AVAILABLE(macos(26.0))
@interface NVGMTL4MLPipeline : NSObject <MTL4MachineLearningPipelineState>
{
@public
    MPSGraphExecutable *_x;
    NSArray<MPSGraphShapedType *> *_in, *_out;
}
@property (nonatomic, strong) id<MTLDevice> device;
@property (nonatomic, copy) NSString *label;
@property (nonatomic, strong) NVGMTL4MLReflection *nvgReflection;
@end
@implementation NVGMTL4MLPipeline
- (MTL4MachineLearningPipelineReflection *)reflection { return (id)_nvgReflection; }
- (NSUInteger)intermediatesHeapSize { return 65536; }   /* MPSGraph allocates its own; the application still makes a heap */
- (NSUInteger)allocatedSize { return 0; }
@end

/* the names a CoreML package carries; a graph serialized by MPSGraph has none */
static NSArray<NSString *> *names_of(id x, NSString *ask)
{
    SEL sel = NSSelectorFromString(ask);   /* SPI: a loaded package's feedTensors are empty */
    return [x respondsToSelector:sel] ? ((id (*)(id, SEL, id))[x methodForSelector:sel])(x, sel, @"main") : nil;
}

API_AVAILABLE(macos(26.0))
id<MTL4MachineLearningPipelineState> NVGMTL4MLPipelineMake(id<MTLDevice> device, MTL4MachineLearningPipelineDescriptor *d,
                                                           NSError **error)
{
    MTL4FunctionDescriptor *fd = d.machineLearningFunctionDescriptor;
    if (![(id)fd isKindOfClass:NSClassFromString(@"MTL4LibraryFunctionDescriptor")] ||
        ![(id)((MTL4LibraryFunctionDescriptor *)fd).library isKindOfClass:[NVGMTL4MLLibrary class]]) {
        if (error) *error = ml_error(@"the function is not one of a .mtlpackage loaded by this device");
        return nil;
    }
    NVGMTL4MLLibrary *l = (NVGMTL4MLLibrary *)((MTL4LibraryFunctionDescriptor *)fd).library;
    if (!mps_command_buffer()) { if (error) *error = ml_error(@"MPSGraph cannot be opened"); return nil; }
    MPSGraphCompilationDescriptor *cd = [NSClassFromString(@"MPSGraphCompilationDescriptor") new];
    MPSGraphExecutable *x = [[NSClassFromString(@"MPSGraphExecutable") alloc] initWithMPSGraphPackageAtURL:l.graph compilationDescriptor:cd];
    NSArray *in = nil, *out = nil;
    if ([x respondsToSelector:NSSelectorFromString(@"getInputShapes")] && [x respondsToSelector:NSSelectorFromString(@"getOutputShapes")]) {
        in = [(id)x valueForKey:@"getInputShapes"];
        out = [(id)x valueForKey:@"getOutputShapes"];
    }
    if (!x || !in || !out.count) { if (error) *error = ml_error(@"MPSGraph did not load the network"); return nil; }
    NSArray<NSString *> *inNames = names_of(x, @"inputNamesForFunction:"), *outNames = names_of(x, @"outputNamesForFunction:");
    NSMutableArray *bindings = [NSMutableArray new];
    for (NSUInteger i = 0; i < in.count + out.count; i++) {
        const BOOL input = i < in.count;
        const NSUInteger k = input ? i : i - in.count;
        MPSGraphShapedType *t = input ? in[k] : out[k];
        const __typeof__(*element(0, 0)) *el = element(0, t.dataType);
        if (!el) { if (error) *error = ml_error([NSString stringWithFormat:@"element type %lu", (unsigned long)t.dataType]); return nil; }
        NSMutableArray<NSNumber *> *shape = [t.shape mutableCopy] ?: [NSMutableArray new];
        /* a dynamic input takes the dimensions the descriptor gives for its binding */
        MTLTensorExtents *given = input ? [d inputDimensionsAtBufferIndex:(NSInteger)i] : nil;
        for (NSUInteger a = 0; given && given.rank == shape.count && a < shape.count; a++)
            if (shape[a].integerValue < 0) shape[a] = @([given extentAtDimensionIndex:shape.count - 1 - a]);
        NVGMTL4MLBinding *b = [NVGMTL4MLBinding new];
        NSArray<NSString *> *names = input ? inNames : outNames;
        b.name = k < names.count ? names[k] : [NSString stringWithFormat:@"%s%lu", input ? "arg" : "out", (unsigned long)k];
        b.type = MTLBindingTypeTensor;
        b.access = input ? MTLBindingAccessReadOnly : MTLBindingAccessWriteOnly;
        b.index = i; b.used = b.argument = YES;
        b.tensorDataType = el->metal;
        b.indexType = MTLDataTypeInt;
        b.dimensions = extents_of(shape);
        [bindings addObject:b];
    }
    NVGMTL4MLPipeline *p = [NVGMTL4MLPipeline new];
    p->_x = x; p->_in = in; p->_out = out;
    p.device = device; p.label = d.label;
    p.nvgReflection = [NVGMTL4MLReflection new];
    p.nvgReflection.bindings = bindings;
    return p;
}

/* a bound tensor as MPSGraph's data; nil: why */
API_AVAILABLE(macos(26.0))
static MPSGraphTensorData *data_of(id<MTLTensor> t, MPSGraphShapedType *want, NSString **why)
{
    const __typeof__(*element(0, 0)) *el = element(t.dataType, 0);
    MTLTensorExtents *dims = t.dimensions, *strides = t.strides;
    const NSUInteger rank = dims.rank;
    if (!el || el->mps != want.dataType || rank != want.shape.count) { *why = @"a tensor of another type or rank than the network's"; return nil; }
    NSMutableArray<NSNumber *> *shape = [NSMutableArray new];
    NSInteger next = 1;
    for (NSUInteger a = 0; a < rank; a++) {
        const NSInteger n = [dims extentAtDimensionIndex:a], want_n = want.shape[rank - 1 - a].integerValue;
        const NSInteger s = strides && a < strides.rank ? [strides extentAtDimensionIndex:a] : next;
        if (want_n >= 0 && n != want_n) { *why = @"a tensor of other dimensions than the network's"; return nil; }
        /* rows may be padded (dimension 1's stride); everything else packed */
        if (a == 0 ? s != 1 : a == 1 ? s < next : s != next) { *why = @"tensor strides MPSGraph cannot take"; return nil; }
        next = s * n;
        [shape insertObject:@(n) atIndex:0];
    }
    const NSUInteger row = (NSUInteger)(rank > 1 && strides ? [strides extentAtDimensionIndex:1] : [dims extentAtDimensionIndex:0]) * el->bytes;
    Class data = NSClassFromString(@"MPSGraphTensorData");
    if (!t.bufferOffset)
        return [[data alloc] initWithMTLBuffer:t.buffer shape:shape dataType:el->mps rowBytes:row];
    if (rank > 1 && row != (NSUInteger)[dims extentAtDimensionIndex:0] * el->bytes) { *why = @"padded rows at a buffer offset"; return nil; }
    MPSNDArrayDescriptor *nd = [NSClassFromString(@"MPSNDArrayDescriptor") descriptorWithDataType:el->mps shape:shape];
    MPSNDArray *a = [[NSClassFromString(@"MPSNDArray") alloc] initWithBuffer:t.buffer offset:t.bufferOffset descriptor:nd];
    return a ? [[data alloc] initWithMPSNDArray:a] : nil;
}

/* ---- the encoder ------------------------------------------------------------------------------------------------------ */
API_AVAILABLE(macos(26.0))
@interface NVGMTL4MLEncoder : NSObject <MTL4MachineLearningCommandEncoder>
{
@public
    id<MTL4CommandBuffer> _cb;
    NVGMTL4MLPipeline *_p;
    NVGMTL4ArgumentTable *_table;
}
@property (atomic, copy) NSString *label;
@end

@implementation NVGMTL4MLEncoder
- (id<MTL4CommandBuffer>)commandBuffer { return _cb; }
- (void)setPipelineState:(id<MTL4MachineLearningPipelineState>)p { _p = (NVGMTL4MLPipeline *)p; }
- (void)setArgumentTable:(id<MTL4ArgumentTable>)t { _table = (NVGMTL4ArgumentTable *)t; }
- (void)dispatchNetworkWithIntermediatesHeap:(id<MTLHeap>)heap
{
    (void)heap;
    id<MTLCommandBuffer> inner = NVGMTL4InnerCommandBuffer(_cb);
    if (!inner || !_p || !_table) { NVGMTL4Fail(_cb, @"a network dispatched without a pipeline or an argument table"); return; }
    NSMutableArray<MPSGraphTensorData *> *in = [NSMutableArray new], *out = [NSMutableArray new];
    for (NSUInteger i = 0; i < _p->_in.count + _p->_out.count; i++) {
        const BOOL input = i < _p->_in.count;
        id t = i < NVGMTL4_BUFFERS && _table->_isID[i] ? NVGMTL4Object(NVGMTL4KindOther, _table->_buffer[i]) : nil;
        NSString *why = @"a binding of the network holds no tensor";
        MPSGraphTensorData *d = [t conformsToProtocol:@protocol(MTLTensor)] ?
            data_of(t, input ? _p->_in[i] : _p->_out[i - _p->_in.count], &why) : nil;
        if (!d) { NVGMTL4Fail(_cb, [NSString stringWithFormat:@"network binding %lu: %@", (unsigned long)i, why]); return; }
        [input ? in : out addObject:d];
    }
    MPSCommandBuffer *m = [[mps_command_buffer() alloc] initWithCommandBuffer:inner];
    [_p->_x encodeToCommandBuffer:m inputsArray:in resultsArray:out executionDescriptor:nil];
    if (m.commandBuffer != inner || inner.status != MTLCommandBufferStatusNotEnqueued)
        NVGMTL4Fail(_cb, @"MPSGraph committed the command buffer itself");
}
/* fences go on an empty copy encoder of the command buffer; hazards within it are tracked, so barriers need nothing */
- (void)updateFence:(id<MTLFence>)f afterEncoderStages:(MTLStages)s
{
    (void)s;
    id<MTLBlitCommandEncoder> e = [NVGMTL4InnerCommandBuffer(_cb) blitCommandEncoder];
    [e updateFence:f];
    [e endEncoding];
}
- (void)waitForFence:(id<MTLFence>)f beforeEncoderStages:(MTLStages)s
{
    (void)s;
    id<MTLBlitCommandEncoder> e = [NVGMTL4InnerCommandBuffer(_cb) blitCommandEncoder];
    [e waitForFence:f];
    [e endEncoding];
}
- (void)barrierAfterQueueStages:(MTLStages)a beforeStages:(MTLStages)b visibilityOptions:(MTL4VisibilityOptions)o { (void)a; (void)b; (void)o; }
- (void)barrierAfterStages:(MTLStages)a beforeQueueStages:(MTLStages)b visibilityOptions:(MTL4VisibilityOptions)o { (void)a; (void)b; (void)o; }
- (void)barrierAfterEncoderStages:(MTLStages)a beforeEncoderStages:(MTLStages)b visibilityOptions:(MTL4VisibilityOptions)o { (void)a; (void)b; (void)o; }
- (void)insertDebugSignpost:(NSString *)s { (void)s; }
- (void)pushDebugGroup:(NSString *)s { [NVGMTL4InnerCommandBuffer(_cb) pushDebugGroup:s]; }
- (void)popDebugGroup { [NVGMTL4InnerCommandBuffer(_cb) popDebugGroup]; }
- (void)endEncoding {}
@end

API_AVAILABLE(macos(26.0))
id<MTL4MachineLearningCommandEncoder> NVGMTL4MLEncoderMake(id<MTL4CommandBuffer> cb)
{
    NVGMTL4MLEncoder *e = [NVGMTL4MLEncoder new];
    e->_cb = cb;
    return e;
}
