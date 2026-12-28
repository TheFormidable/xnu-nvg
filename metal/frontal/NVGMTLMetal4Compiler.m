/* SPDX-License-Identifier: GPL-3.0-only */
/* NVGMetal, Metal 4 (docs/METAL4.md): MTL4Compiler. Its descriptors become Metal 3 ones and take the device's own
 * pipeline path (the same AIR -> NVVM -> NVIDIA compiler). */
#import "NVGMTLInternal.h"
#import "NVGMTLMetal4.h"
#import "NVGMTLRender.h"
#import <objc/runtime.h>


static NSError *m4c_error(NSString *what)
{
    return [NSError errorWithDomain:MTLLibraryErrorDomain code:MTLLibraryErrorUnsupported
                           userInfo:@{ NSLocalizedDescriptionKey: [@"Metal 4: " stringByAppendingString:what] }];
}

#define IS(o, name) [(o) isKindOfClass:NSClassFromString(@#name)]

static id<MTLFunction> m4_function(MTL4FunctionDescriptor *d, NSError **error)
{
    if (!d) return nil;
    MTL4SpecializedFunctionDescriptor *special = nil;
    if (IS(d, MTL4SpecializedFunctionDescriptor)) {
        special = (MTL4SpecializedFunctionDescriptor *)d;
        d = special.functionDescriptor;
    }
    if (IS(d, MTL4StitchedFunctionDescriptor)) {   /* Metal 3's stitched library of the one graph over its functions */
        MTL4StitchedFunctionDescriptor *s = (MTL4StitchedFunctionDescriptor *)d;
        NSMutableArray<id<MTLFunction>> *parts = [NSMutableArray new];
        for (MTL4FunctionDescriptor *one in s.functionDescriptors) {
            id<MTLFunction> f = m4_function(one, error);
            if (!f) return nil;
            [parts addObject:f];
        }
        if (!parts.count || !s.functionGraph) {
            if (error) *error = m4c_error(@"a stitched function without a graph or functions");
            return nil;
        }
        MTLStitchedLibraryDescriptor *sd = [MTLStitchedLibraryDescriptor new];
        sd.functionGraphs = @[ s.functionGraph ];
        sd.functions = parts;
        return [[parts.firstObject.device newLibraryWithStitchedDescriptor:sd error:error] newFunctionWithName:s.functionGraph.functionName];
    }
    if (!IS(d, MTL4LibraryFunctionDescriptor)) {
        if (error) *error = m4c_error([NSString stringWithFormat:@"%@ functions are not supported", NSStringFromClass(d.class)]);
        return nil;
    }
    MTL4LibraryFunctionDescriptor *l = (MTL4LibraryFunctionDescriptor *)d;
    MTLFunctionDescriptor *f = [MTLFunctionDescriptor functionDescriptor];
    f.name = l.name;
    f.specializedName = special.specializedName;
    f.constantValues = special.constantValues;
    return [l.library newFunctionWithDescriptor:f error:error];
}

static char kBinaryName;

API_AVAILABLE(macos(26.0))
@interface NVGMTL4BinaryFunction : NSObject <MTL4BinaryFunction>
@property (nonatomic, copy) NSString *name;
@property (nonatomic) MTLFunctionType functionType;
@property (nonatomic, strong) id<MTLFunction> function;
@end
@implementation NVGMTL4BinaryFunction
@end

NSArray<id<MTLFunction>> *NVGMTL4BinaryUnderlying(NSArray *binaryFunctions)
{
    NSMutableArray<id<MTLFunction>> *fs = [NSMutableArray new];
    if (@available(macOS 26.0, *))
        for (id b in binaryFunctions)
            if ([b isKindOfClass:[NVGMTL4BinaryFunction class]]) [fs addObject:((NVGMTL4BinaryFunction *)b).function];
    return fs;
}
NSString *NVGMTL4BinaryName(id<MTLFunction> function) { return function ? objc_getAssociatedObject(function, &kBinaryName) : nil; }

/* the pipeline's linked functions with the binary ones after them */
static MTLLinkedFunctions *m4_with_binaries(MTLLinkedFunctions *linked, NSArray *binaries)
{
    if (!binaries.count) return linked;
    MTLLinkedFunctions *l = linked ? [linked copy] : [MTLLinkedFunctions linkedFunctions];
    l.binaryFunctions = NVGMTL4BinaryUnderlying(binaries);
    return l;
}

/* NO: a linked function could not be made (error set). nil *out: none asked for */
static BOOL m4_linked(MTL4StaticLinkingDescriptor *d, MTLLinkedFunctions **out, NSError **error)
{
    *out = nil;
    if (!d.functionDescriptors.count) return YES;
    NSMutableArray<id<MTLFunction>> *fs = [NSMutableArray new];
    for (MTL4FunctionDescriptor *fd in d.functionDescriptors) {
        id<MTLFunction> f = m4_function(fd, error);
        if (!f) return NO;
        [fs addObject:f];
    }
    *out = [MTLLinkedFunctions linkedFunctions];
    (*out).functions = fs;
    return YES;
}

static void m4_attachments(MTL4RenderPipelineColorAttachmentDescriptorArray *src, MTLRenderPipelineColorAttachmentDescriptorArray *dst)
{
    for (NSUInteger i = 0; i < 8; i++) {
        MTL4RenderPipelineColorAttachmentDescriptor *s = src[i];
        MTLRenderPipelineColorAttachmentDescriptor *d = dst[i];
        d.pixelFormat = s.pixelFormat;
        d.blendingEnabled = s.blendingState == MTL4BlendStateEnabled;
        d.sourceRGBBlendFactor = s.sourceRGBBlendFactor;
        d.destinationRGBBlendFactor = s.destinationRGBBlendFactor;
        d.rgbBlendOperation = s.rgbBlendOperation;
        d.sourceAlphaBlendFactor = s.sourceAlphaBlendFactor;
        d.destinationAlphaBlendFactor = s.destinationAlphaBlendFactor;
        d.alphaBlendOperation = s.alphaBlendOperation;
        d.writeMask = s.writeMask;
    }
}

/* ---- compiler task ---------------------------------------------------------------------------------------------------- */
@interface NVGMTL4CompilerTask : NSObject <MTL4CompilerTask>
@property (nonatomic, strong) id<MTL4Compiler> compiler;
@property (atomic) MTL4CompilerTaskStatus status;
@property (nonatomic, strong) dispatch_group_t group;
@end
API_AVAILABLE(macos(26.0))
static id<MTLRenderPipelineState> m4_map_state(id<MTLRenderPipelineState> p, MTL4LogicalToPhysicalColorAttachmentMappingState s)
{
    ((NVGMTLRenderPipelineState *)p).nvgIdentityColorMap = s != MTL4LogicalToPhysicalColorAttachmentMappingStateInherited;
    return p;
}

@implementation NVGMTL4CompilerTask
- (void)waitUntilCompleted { dispatch_group_wait(_group, DISPATCH_TIME_FOREVER); }
@end

/* ---- compiler --------------------------------------------------------------------------------------------------------- */
@interface NVGMTL4Compiler : NSObject <MTL4Compiler>
@property (nonatomic, strong) id<MTLDevice> device;
@property (nonatomic, copy) NSString *label;
@property (nonatomic, strong) id<MTL4PipelineDataSetSerializer> pipelineDataSetSerializer;
@end

@implementation NVGMTL4Compiler
- (id<MTL4CompilerTask>)task:(void (^)(void))work
{
    NVGMTL4CompilerTask *t = [NVGMTL4CompilerTask new];
    t.compiler = self;
    t.group = dispatch_group_create();
    t.status = MTL4CompilerTaskStatusScheduled;
    dispatch_group_async(t.group, dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        t.status = MTL4CompilerTaskStatusCompiling;
        work();
        t.status = MTL4CompilerTaskStatusFinished;
    });
    return t;
}

- (id<MTLLibrary>)newLibraryWithDescriptor:(MTL4LibraryDescriptor *)d error:(NSError **)error
{
    id<MTLLibrary> l = [_device newLibraryWithSource:d.source options:d.options error:error];
    if (d.name) l.label = d.name;
    return l;
}
- (id<MTLDynamicLibrary>)newDynamicLibrary:(id<MTLLibrary>)library error:(NSError **)error { return [_device newDynamicLibrary:library error:error]; }
- (id<MTLDynamicLibrary>)newDynamicLibraryWithURL:(NSURL *)url error:(NSError **)error { return [_device newDynamicLibraryWithURL:url error:error]; }

- (id<MTLComputePipelineState>)newComputePipelineStateWithDescriptor:(MTL4ComputePipelineDescriptor *)d
                                                 compilerTaskOptions:(MTL4CompilerTaskOptions *)o error:(NSError **)error
{
    (void)o;
    return [self compute:d binaries:nil error:error];
}
- (id<MTLComputePipelineState>)compute:(MTL4ComputePipelineDescriptor *)d binaries:(NSArray *)binaries error:(NSError **)error
{
    id<MTLFunction> f = m4_function(d.computeFunctionDescriptor, error);
    if (!f) return nil;
    MTLComputePipelineDescriptor *p = [MTLComputePipelineDescriptor new];
    if (d.label) p.label = d.label;
    p.computeFunction = f;
    p.threadGroupSizeIsMultipleOfThreadExecutionWidth = d.threadGroupSizeIsMultipleOfThreadExecutionWidth;
    if (d.maxTotalThreadsPerThreadgroup) p.maxTotalThreadsPerThreadgroup = d.maxTotalThreadsPerThreadgroup;
    p.requiredThreadsPerThreadgroup = d.requiredThreadsPerThreadgroup;
    p.supportIndirectCommandBuffers = d.supportIndirectCommandBuffers == MTL4IndirectCommandBufferSupportStateEnabled;
    MTLLinkedFunctions *linked = nil;
    if (!m4_linked(d.staticLinkingDescriptor, &linked, error)) return nil;
    linked = m4_with_binaries(linked, binaries);
    if (linked) p.linkedFunctions = linked;
    return [_device newComputePipelineStateWithDescriptor:p options:MTLPipelineOptionNone reflection:NULL error:error];
}
- (id<MTLComputePipelineState>)newComputePipelineStateWithDescriptor:(MTL4ComputePipelineDescriptor *)d
                                            dynamicLinkingDescriptor:(MTL4PipelineStageDynamicLinkingDescriptor *)link
                                                 compilerTaskOptions:(MTL4CompilerTaskOptions *)o error:(NSError **)error
{
    (void)o;
    return [self compute:d binaries:link.binaryLinkedFunctions error:error];
}

- (id<MTLRenderPipelineState>)newRenderPipelineStateWithDescriptor:(MTL4PipelineDescriptor *)desc
                                               compilerTaskOptions:(MTL4CompilerTaskOptions *)o error:(NSError **)error
{
    (void)o;
    return [self render:desc binaries:nil error:error];
}
/* link: the binary functions of each stage (nil: none) */
- (id<MTLRenderPipelineState>)render:(MTL4PipelineDescriptor *)desc binaries:(MTL4RenderPipelineDynamicLinkingDescriptor *)link
                               error:(NSError **)error
{
    NSError *e = nil;
    MTLLinkedFunctions *fragmentLinked = nil, *vertexLinked = nil, *objectLinked = nil, *meshLinked = nil, *tileLinked = nil;
    NSArray *vb = link.vertexLinkingDescriptor.binaryLinkedFunctions, *fb = link.fragmentLinkingDescriptor.binaryLinkedFunctions;
    if (IS(desc, MTL4RenderPipelineDescriptor)) {
        MTL4RenderPipelineDescriptor *d = (MTL4RenderPipelineDescriptor *)desc;
        MTLRenderPipelineDescriptor *p = [MTLRenderPipelineDescriptor new];
        if (d.label) p.label = d.label;
        p.vertexFunction = m4_function(d.vertexFunctionDescriptor, &e);
        p.fragmentFunction = m4_function(d.fragmentFunctionDescriptor, &e);
        if (e || !m4_linked(d.vertexStaticLinkingDescriptor, &vertexLinked, &e) ||
            !m4_linked(d.fragmentStaticLinkingDescriptor, &fragmentLinked, &e)) { if (error) *error = e; return nil; }
        vertexLinked = m4_with_binaries(vertexLinked, vb);
        fragmentLinked = m4_with_binaries(fragmentLinked, fb);
        if (vertexLinked) p.vertexLinkedFunctions = vertexLinked;
        if (fragmentLinked) p.fragmentLinkedFunctions = fragmentLinked;
        p.vertexDescriptor = d.vertexDescriptor;
        p.rasterSampleCount = d.rasterSampleCount;
        p.alphaToCoverageEnabled = d.alphaToCoverageState == MTL4AlphaToCoverageStateEnabled;
        p.alphaToOneEnabled = d.alphaToOneState == MTL4AlphaToOneStateEnabled;
        p.rasterizationEnabled = d.rasterizationEnabled;
        p.maxVertexAmplificationCount = d.maxVertexAmplificationCount;
        p.inputPrimitiveTopology = d.inputPrimitiveTopology;
        p.supportIndirectCommandBuffers = d.supportIndirectCommandBuffers == MTL4IndirectCommandBufferSupportStateEnabled;
        m4_attachments(d.colorAttachments, p.colorAttachments);
        return m4_map_state([_device newRenderPipelineStateWithDescriptor:p error:error], d.colorAttachmentMappingState);
    }
    if (IS(desc, MTL4MeshRenderPipelineDescriptor)) {
        MTL4MeshRenderPipelineDescriptor *d = (MTL4MeshRenderPipelineDescriptor *)desc;
        MTLMeshRenderPipelineDescriptor *p = [MTLMeshRenderPipelineDescriptor new];
        if (d.label) p.label = d.label;
        p.objectFunction = m4_function(d.objectFunctionDescriptor, &e);
        p.meshFunction = m4_function(d.meshFunctionDescriptor, &e);
        p.fragmentFunction = m4_function(d.fragmentFunctionDescriptor, &e);
        if (e || !m4_linked(d.objectStaticLinkingDescriptor, &objectLinked, &e) ||
            !m4_linked(d.meshStaticLinkingDescriptor, &meshLinked, &e) ||
            !m4_linked(d.fragmentStaticLinkingDescriptor, &fragmentLinked, &e)) { if (error) *error = e; return nil; }
        objectLinked = m4_with_binaries(objectLinked, link.objectLinkingDescriptor.binaryLinkedFunctions);
        meshLinked = m4_with_binaries(meshLinked, link.meshLinkingDescriptor.binaryLinkedFunctions);
        fragmentLinked = m4_with_binaries(fragmentLinked, fb);
        if (objectLinked) p.objectLinkedFunctions = objectLinked;
        if (meshLinked) p.meshLinkedFunctions = meshLinked;
        if (fragmentLinked) p.fragmentLinkedFunctions = fragmentLinked;
        p.maxTotalThreadsPerObjectThreadgroup = d.maxTotalThreadsPerObjectThreadgroup;
        p.maxTotalThreadsPerMeshThreadgroup = d.maxTotalThreadsPerMeshThreadgroup;
        p.objectThreadgroupSizeIsMultipleOfThreadExecutionWidth = d.objectThreadgroupSizeIsMultipleOfThreadExecutionWidth;
        p.meshThreadgroupSizeIsMultipleOfThreadExecutionWidth = d.meshThreadgroupSizeIsMultipleOfThreadExecutionWidth;
        p.payloadMemoryLength = d.payloadMemoryLength;
        p.maxTotalThreadgroupsPerMeshGrid = d.maxTotalThreadgroupsPerMeshGrid;
        p.rasterSampleCount = d.rasterSampleCount;
        p.alphaToCoverageEnabled = d.alphaToCoverageState == MTL4AlphaToCoverageStateEnabled;
        p.alphaToOneEnabled = d.alphaToOneState == MTL4AlphaToOneStateEnabled;
        p.rasterizationEnabled = d.rasterizationEnabled;
        p.maxVertexAmplificationCount = d.maxVertexAmplificationCount;
        p.supportIndirectCommandBuffers = d.supportIndirectCommandBuffers == MTL4IndirectCommandBufferSupportStateEnabled;
        m4_attachments(d.colorAttachments, p.colorAttachments);
        return m4_map_state([_device newRenderPipelineStateWithMeshDescriptor:p options:MTLPipelineOptionNone reflection:NULL error:error], d.colorAttachmentMappingState);
    }
    if (IS(desc, MTL4TileRenderPipelineDescriptor)) {
        MTL4TileRenderPipelineDescriptor *d = (MTL4TileRenderPipelineDescriptor *)desc;
        MTLTileRenderPipelineDescriptor *p = [MTLTileRenderPipelineDescriptor new];
        if (d.label) p.label = d.label;
        p.tileFunction = m4_function(d.tileFunctionDescriptor, error);
        if (!p.tileFunction) return nil;
        if (!m4_linked(d.staticLinkingDescriptor, &tileLinked, &e)) { if (error) *error = e; return nil; }
        tileLinked = m4_with_binaries(tileLinked, link.tileLinkingDescriptor.binaryLinkedFunctions);
        if (tileLinked) p.linkedFunctions = tileLinked;
        p.rasterSampleCount = d.rasterSampleCount;
        for (NSUInteger i = 0; i < 8; i++) p.colorAttachments[i].pixelFormat = d.colorAttachments[i].pixelFormat;
        p.threadgroupSizeMatchesTileSize = d.threadgroupSizeMatchesTileSize;
        p.maxTotalThreadsPerThreadgroup = d.maxTotalThreadsPerThreadgroup;
        return m4_map_state([_device newRenderPipelineStateWithTileDescriptor:p options:MTLPipelineOptionNone reflection:NULL error:error],
                            MTL4LogicalToPhysicalColorAttachmentMappingStateIdentity);   /* (the descriptor has no state) */
    }
    if (error) *error = m4c_error([NSString stringWithFormat:@"%@ is not a supported pipeline descriptor", NSStringFromClass(desc.class)]);
    return nil;
}
- (id<MTLRenderPipelineState>)newRenderPipelineStateWithDescriptor:(MTL4PipelineDescriptor *)d
                                          dynamicLinkingDescriptor:(MTL4RenderPipelineDynamicLinkingDescriptor *)link
                                               compilerTaskOptions:(MTL4CompilerTaskOptions *)o error:(NSError **)error
{
    (void)o;
    return [self render:d binaries:link error:error];
}
/* specialization reuses compiled code; a full build from the specialized descriptor gives the same pipeline */
- (id<MTLRenderPipelineState>)newRenderPipelineStateBySpecializationWithDescriptor:(MTL4PipelineDescriptor *)d
                                                                          pipeline:(id<MTLRenderPipelineState>)pipeline
                                                                             error:(NSError **)error
{
    (void)pipeline;
    return [self newRenderPipelineStateWithDescriptor:d compilerTaskOptions:nil error:error];
}
- (id<MTL4BinaryFunction>)newBinaryFunctionWithDescriptor:(MTL4BinaryFunctionDescriptor *)d
                                      compilerTaskOptions:(MTL4CompilerTaskOptions *)o error:(NSError **)error
{
    (void)o;
    id<MTLFunction> f = m4_function(d.functionDescriptor, error);
    if (!f) return nil;
    NVGMTL4BinaryFunction *b = [NVGMTL4BinaryFunction new];
    b.name = d.name ?: f.name;
    b.functionType = f.functionType;
    b.function = f;
    objc_setAssociatedObject(f, &kBinaryName, b.name, OBJC_ASSOCIATION_COPY_NONATOMIC);
    return b;
}
- (id<MTL4MachineLearningPipelineState>)newMachineLearningPipelineStateWithDescriptor:(MTL4MachineLearningPipelineDescriptor *)d
                                                                               error:(NSError **)error
{
    return NVGMTL4MLPipelineMake(self.device, d, error);
}

/* ---- the same, with completion handlers ------------------------------------------------------------------------------- */
#define ASYNC(TYPE, CALL) [self task:^{ NSError *e = nil; TYPE r = CALL; h(r, e); }]
- (id<MTL4CompilerTask>)newLibraryWithDescriptor:(MTL4LibraryDescriptor *)d completionHandler:(MTLNewLibraryCompletionHandler)h
{ return ASYNC(id<MTLLibrary>, [self newLibraryWithDescriptor:d error:&e]); }
- (id<MTL4CompilerTask>)newDynamicLibrary:(id<MTLLibrary>)l completionHandler:(MTLNewDynamicLibraryCompletionHandler)h
{ return ASYNC(id<MTLDynamicLibrary>, [self newDynamicLibrary:l error:&e]); }
- (id<MTL4CompilerTask>)newDynamicLibraryWithURL:(NSURL *)u completionHandler:(MTLNewDynamicLibraryCompletionHandler)h
{ return ASYNC(id<MTLDynamicLibrary>, [self newDynamicLibraryWithURL:u error:&e]); }
- (id<MTL4CompilerTask>)newComputePipelineStateWithDescriptor:(MTL4ComputePipelineDescriptor *)d compilerTaskOptions:(MTL4CompilerTaskOptions *)o
                                            completionHandler:(MTLNewComputePipelineStateCompletionHandler)h
{ return ASYNC(id<MTLComputePipelineState>, [self newComputePipelineStateWithDescriptor:d compilerTaskOptions:o error:&e]); }
- (id<MTL4CompilerTask>)newComputePipelineStateWithDescriptor:(MTL4ComputePipelineDescriptor *)d
                                     dynamicLinkingDescriptor:(MTL4PipelineStageDynamicLinkingDescriptor *)l
                                          compilerTaskOptions:(MTL4CompilerTaskOptions *)o
                                            completionHandler:(MTLNewComputePipelineStateCompletionHandler)h
{ return ASYNC(id<MTLComputePipelineState>, [self newComputePipelineStateWithDescriptor:d dynamicLinkingDescriptor:l compilerTaskOptions:o error:&e]); }
- (id<MTL4CompilerTask>)newRenderPipelineStateWithDescriptor:(MTL4PipelineDescriptor *)d compilerTaskOptions:(MTL4CompilerTaskOptions *)o
                                           completionHandler:(MTLNewRenderPipelineStateCompletionHandler)h
{ return ASYNC(id<MTLRenderPipelineState>, [self newRenderPipelineStateWithDescriptor:d compilerTaskOptions:o error:&e]); }
- (id<MTL4CompilerTask>)newRenderPipelineStateWithDescriptor:(MTL4PipelineDescriptor *)d
                                    dynamicLinkingDescriptor:(MTL4RenderPipelineDynamicLinkingDescriptor *)l
                                         compilerTaskOptions:(MTL4CompilerTaskOptions *)o
                                           completionHandler:(MTLNewRenderPipelineStateCompletionHandler)h
{ return ASYNC(id<MTLRenderPipelineState>, [self newRenderPipelineStateWithDescriptor:d dynamicLinkingDescriptor:l compilerTaskOptions:o error:&e]); }
- (id<MTL4CompilerTask>)newRenderPipelineStateBySpecializationWithDescriptor:(MTL4PipelineDescriptor *)d pipeline:(id<MTLRenderPipelineState>)p
                                                           completionHandler:(MTLNewRenderPipelineStateCompletionHandler)h
{ return ASYNC(id<MTLRenderPipelineState>, [self newRenderPipelineStateBySpecializationWithDescriptor:d pipeline:p error:&e]); }
- (id<MTL4CompilerTask>)newBinaryFunctionWithDescriptor:(MTL4BinaryFunctionDescriptor *)d compilerTaskOptions:(MTL4CompilerTaskOptions *)o
                                      completionHandler:(MTL4NewBinaryFunctionCompletionHandler)h
{ return ASYNC(id<MTL4BinaryFunction>, [self newBinaryFunctionWithDescriptor:d compilerTaskOptions:o error:&e]); }
- (id<MTL4CompilerTask>)newMachineLearningPipelineStateWithDescriptor:(MTL4MachineLearningPipelineDescriptor *)d
                                                    completionHandler:(MTL4NewMachineLearningPipelineStateCompletionHandler)h
{ return ASYNC(id<MTL4MachineLearningPipelineState>, [self newMachineLearningPipelineStateWithDescriptor:d error:&e]); }
@end

/* ---- pipeline data sets and archives ----------------------------------------------------------------------------------
 * Every pipeline is already kept on disk by the process's pipeline cache (NVGMTLPipelineCache.m), so an archive holds
 * no code: its file says it is NVGMetal's, and its lookups build the pipeline from the descriptor, which the cache makes
 * quick. An archive of Apple's GPUs is refused, and the app compiles as it does without one. Pipeline scripts (the input
 * of Apple's offline compiler) are not made. */
static NSString *const kArchiveKey = @"NVGMetalArchive";

@interface NVGMTL4Serializer : NSObject <MTL4PipelineDataSetSerializer>
@end
@implementation NVGMTL4Serializer
- (BOOL)serializeAsArchiveAndFlushToURL:(NSURL *)url error:(NSError **)error
{
    NSData *d = [NSPropertyListSerialization dataWithPropertyList:@{ kArchiveKey : @1 } format:NSPropertyListBinaryFormat_v1_0
                                                          options:0 error:error];
    return d && [d writeToURL:url options:NSDataWritingAtomic error:error];
}
- (NSData *)serializeAsPipelinesScriptWithError:(NSError **)error
{
    if (error) *error = m4c_error(@"pipeline scripts are not produced (the pipelines are cached without them)");
    return nil;
}
@end

@interface NVGMTL4Archive : NSObject <MTL4Archive>
@property (atomic, copy) NSString *label;
@property (nonatomic, strong) NVGMTL4Compiler *compiler;
@end
@implementation NVGMTL4Archive
- (id<MTLComputePipelineState>)newComputePipelineStateWithDescriptor:(MTL4ComputePipelineDescriptor *)d error:(NSError **)error
{ return [_compiler newComputePipelineStateWithDescriptor:d compilerTaskOptions:nil error:error]; }
- (id<MTLComputePipelineState>)newComputePipelineStateWithDescriptor:(MTL4ComputePipelineDescriptor *)d
                                            dynamicLinkingDescriptor:(MTL4PipelineStageDynamicLinkingDescriptor *)l error:(NSError **)error
{ return [_compiler newComputePipelineStateWithDescriptor:d dynamicLinkingDescriptor:l compilerTaskOptions:nil error:error]; }
- (id<MTLRenderPipelineState>)newRenderPipelineStateWithDescriptor:(MTL4PipelineDescriptor *)d error:(NSError **)error
{ return [_compiler newRenderPipelineStateWithDescriptor:d compilerTaskOptions:nil error:error]; }
- (id<MTLRenderPipelineState>)newRenderPipelineStateWithDescriptor:(MTL4PipelineDescriptor *)d
                                          dynamicLinkingDescriptor:(MTL4RenderPipelineDynamicLinkingDescriptor *)l error:(NSError **)error
{ return [_compiler newRenderPipelineStateWithDescriptor:d dynamicLinkingDescriptor:l compilerTaskOptions:nil error:error]; }
- (id<MTL4BinaryFunction>)newBinaryFunctionWithDescriptor:(MTL4BinaryFunctionDescriptor *)d error:(NSError **)error
{ return [_compiler newBinaryFunctionWithDescriptor:d compilerTaskOptions:nil error:error]; }
@end

@implementation NVGMTLDevice (Metal4Compiler)
- (id<MTL4PipelineDataSetSerializer>)newPipelineDataSetSerializerWithDescriptor:(MTL4PipelineDataSetSerializerDescriptor *)d
    API_AVAILABLE(macos(26.0))
{
    (void)d;
    return NVGMTLMetal4Enabled() ? [NVGMTL4Serializer new] : nil;
}
- (id<MTL4Archive>)newArchiveWithURL:(NSURL *)url error:(NSError **)error API_AVAILABLE(macos(26.0))
{
    NSData *data = [NSData dataWithContentsOfURL:url options:NSDataReadingMappedIfSafe error:NULL];
    id plist = data ? [NSPropertyListSerialization propertyListWithData:data options:0 format:NULL error:NULL] : nil;
    if (!NVGMTLMetal4Enabled() || ![plist isKindOfClass:[NSDictionary class]] || !plist[kArchiveKey]) {
        if (error) *error = m4c_error([NSString stringWithFormat:@"%@ is not an archive of this device", url.lastPathComponent]);
        return nil;
    }
    NVGMTL4Archive *a = [NVGMTL4Archive new];
    a.compiler = [NVGMTL4Compiler new];
    a.compiler.device = self;
    if (error) *error = nil;
    return a;
}
- (id<MTL4Compiler>)newCompilerWithDescriptor:(MTL4CompilerDescriptor *)d error:(NSError **)error API_AVAILABLE(macos(26.0))
{
    if (!NVGMTLMetal4Enabled()) { if (error) *error = m4c_error(@"off"); return nil; }
    NVGMTL4Compiler *c = [NVGMTL4Compiler new];
    c.device = self;
    c.label = d.label;
    c.pipelineDataSetSerializer = d.pipelineDataSetSerializer;
    if (error) *error = nil;
    return c;
}
@end
