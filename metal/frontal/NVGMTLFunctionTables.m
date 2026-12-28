/* SPDX-License-Identifier: GPL-3.0-only */
/* NVGMetal frontal: visible function tables and function handles (M5, audit 15-dic).
 *
 * NVIDIA's compiler takes one function with no function pointers, so a table is a buffer of 64-bit ids: a function's
 * id is 1 + its position among the functions the pipeline links for table calls (MTLLinkedFunctions' functions, then
 * binaryFunctions; NVGMTLLinkFunction gives them to air2nvvm_link in that order, which numbers them as !air.visible),
 * and air2nvvm turns each call through a table into a switch over those ids with a direct call per case. A handle is
 * that id; an entry with no handle (0, or one of another pipeline) gives the zero value of the call's type, as an
 * undefined entry may in Metal. The table binds as its buffer (setVisibleFunctionTable:atBufferIndex:, argument
 * buffers: its address). */
#import "NVGMTLInternal.h"
#import "NVGMTLRender.h"
#import <objc/runtime.h>
#import "NVGMTLMetal4.h"

@interface NVGMTLFunctionHandle : NSObject <MTLFunctionHandle>
- (instancetype)initWithFunction:(id<MTLFunction>)f ident:(uint64_t)ident;
@property (nonatomic, readonly) uint64_t ident;
@end
@implementation NVGMTLFunctionHandle {
    id<MTLFunction> _f;
}
- (instancetype)initWithFunction:(id<MTLFunction>)f ident:(uint64_t)ident
{
    if (!(self = [super init])) return nil;
    _f = f; _ident = ident;
    return self;
}
- (MTLFunctionType)functionType { return _f.functionType; }
- (NSString *)name { return _f.name; }
- (id<MTLDevice>)device { return _f.device; }
- (MTLResourceID)gpuResourceID
{
    MTLResourceID r; r._impl = _ident;
    if (NVGMTLMetal4Enabled()) NVGMTL4NoteID(NVGMTL4KindOther, self, r._impl);
    return r;
}
@end

@implementation NVGMTLVisibleFunctionTable {
    id<MTLBuffer> _buffer;
    NSUInteger _count;
}
- (instancetype)initWithDevice:(id<MTLDevice>)device count:(NSUInteger)count
{
    if (!(self = [super init])) return nil;
    _count = count;
    _buffer = [device newBufferWithLength:(count ? count : 1) * 8 options:MTLResourceStorageModeShared];
    if (!_buffer) return nil;
    memset(_buffer.contents, 0, _buffer.length);
    return self;
}
- (id<MTLBuffer>)buffer { return _buffer; }
- (void)setFunction:(id<MTLFunctionHandle>)h atIndex:(NSUInteger)i
{
    if (i >= _count) { NVGMTLLog("visible function table: index %lu past its %lu entries", (unsigned long)i, (unsigned long)_count); return; }
    ((uint64_t *)_buffer.contents)[i] = [(id)h isKindOfClass:[NVGMTLFunctionHandle class]] ? ((NVGMTLFunctionHandle *)h).ident : 0;
}
- (void)setFunctions:(const id<MTLFunctionHandle> __unsafe_unretained *)h withRange:(NSRange)r
{
    for (NSUInteger k = 0; k < r.length; k++) [self setFunction:h ? h[k] : nil atIndex:r.location + k];
}
- (MTLResourceID)gpuResourceID
{
    MTLResourceID r; r._impl = _buffer.gpuAddress;
    if (NVGMTLMetal4Enabled()) NVGMTL4NoteID(NVGMTL4KindOther, self, r._impl);
    return r;
}
- (id<MTLDevice>)device { return _buffer.device; }
- (NSString *)label { return _buffer.label; }
- (void)setLabel:(NSString *)l { _buffer.label = l; }
/* the rest of MTLResource (storage mode, allocated size, purgeability, heap) is its buffer's */
- (id)forwardingTargetForSelector:(SEL)s { return [_buffer respondsToSelector:s] ? _buffer : nil; }
- (BOOL)respondsToSelector:(SEL)s { return [super respondsToSelector:s] || [_buffer respondsToSelector:s]; }
@end

/* ==== the functions a pipeline's tables can name (set by the pipeline makers: NVGMTLSetTableFunctions) ============== */
static char kTableKey[6], kDescKey;   /* 0 compute, 1 vertex, 2 fragment, 3 object, 4 mesh, 5 tile */
void NVGMTLSetTableFunctions(id pipeline, int stage, MTLLinkedFunctions *l)
{
    NSArray *a = [(l.functions ?: @[]) arrayByAddingObjectsFromArray:l.binaryFunctions ?: @[]];
    objc_setAssociatedObject(pipeline, &kTableKey[stage], a, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
}
void NVGMTLSetPipelineDescriptor(id pipeline, id desc, MTLPipelineOption options)
{
    objc_setAssociatedObject(pipeline, &kDescKey, @[ [desc copy], @(options) ], OBJC_ASSOCIATION_RETAIN_NONATOMIC);
}
id NVGMTLPipelineDescriptor(id pipeline)
{
    return pipeline ? [objc_getAssociatedObject(pipeline, &kDescKey) firstObject] : nil;
}
/* by the name a binary function was given, or the function's own */
static id<MTLFunctionHandle> handle_named(id pipeline, int stage, NSString *name, const char *what)
{
    NSArray<id<MTLFunction>> *a = objc_getAssociatedObject(pipeline, &kTableKey[stage]);
    for (NSUInteger k = 0; k < a.count; k++)
        if ([NVGMTL4BinaryName(a[k]) isEqualToString:name] || [a[k].name isEqualToString:name])
            return [[NVGMTLFunctionHandle alloc] initWithFunction:a[k] ident:k + 1];
    NVGMTLLog("%s: %s is not one of the pipeline's linked functions (%lu)", what, name.UTF8String, (unsigned long)a.count);
    return nil;
}
static id<MTLFunctionHandle> handle_for(id pipeline, int stage, id<MTLFunction> f, const char *what)
{
    NSArray *a = objc_getAssociatedObject(pipeline, &kTableKey[stage]);
    for (NSUInteger k = 0; k < a.count; k++)
        if (a[k] == (id)f || ([a[k] name] && [[a[k] name] isEqualToString:f.name]))
            return [[NVGMTLFunctionHandle alloc] initWithFunction:f ident:k + 1];
    NVGMTLLog("%s: %s is not one of the pipeline's linked functions (%lu)", what, f.name.UTF8String, (unsigned long)a.count);
    return nil;
}

@implementation NVGMTLComputePipelineState (FunctionTables)
- (id<MTLFunctionHandle>)functionHandleWithFunction:(id<MTLFunction>)f { return handle_for(self, 0, f, "functionHandleWithFunction"); }
- (id<MTLFunctionHandle>)functionHandleWithName:(NSString *)name { return handle_named(self, 0, name, "functionHandleWithName"); }
- (id<MTLFunctionHandle>)functionHandleWithBinaryFunction:(id<MTL4BinaryFunction>)b API_AVAILABLE(macos(26.0))
{
    return handle_named(self, 0, b.name, "functionHandleWithBinaryFunction");
}
- (id<MTLComputePipelineState>)newComputePipelineStateWithBinaryFunctions:(NSArray<id<MTL4BinaryFunction>> *)fns error:(NSError **)error
    API_AVAILABLE(macos(26.0))
{
    return [self newComputePipelineStateWithAdditionalBinaryFunctions:NVGMTL4BinaryUnderlying(fns) error:error];
}
- (id<MTLVisibleFunctionTable>)newVisibleFunctionTableWithDescriptor:(MTLVisibleFunctionTableDescriptor *)d
{
    return [[NVGMTLVisibleFunctionTable alloc] initWithDevice:self.device count:d.functionCount];
}
/* the same pipeline with more binary functions: made again from its descriptor, the new ones after the old (their ids
 * stay) */
- (id<MTLComputePipelineState>)newComputePipelineStateWithAdditionalBinaryFunctions:(NSArray<id<MTLFunction>> *)fns error:(NSError **)error
{
    NSArray *dd = objc_getAssociatedObject(self, &kDescKey);
    MTLComputePipelineDescriptor *d = [dd.firstObject copy];
    if (!d) { if (error) *error = NVGMTLError(MTLLibraryErrorUnsupported, @"newComputePipelineStateWithAdditionalBinaryFunctions: the pipeline was not made from a descriptor"); return nil; }
    MTLLinkedFunctions *l = d.linkedFunctions ? [d.linkedFunctions copy] : [MTLLinkedFunctions linkedFunctions];
    l.binaryFunctions = [(l.binaryFunctions ?: @[]) arrayByAddingObjectsFromArray:fns ?: @[]];
    d.linkedFunctions = l;
    return [self.device newComputePipelineStateWithDescriptor:d options:(MTLPipelineOption)[dd[1] unsignedIntegerValue] reflection:NULL error:error];
}
@end

/* the same pipeline with more binary functions (made again from its descriptor, the new ones after the old: their ids
 * stay); a stage its kind of pipeline has not got takes none */
static MTLLinkedFunctions *added(MTLLinkedFunctions *l, NSArray *fns)
{
    MTLLinkedFunctions *n = l ? [l copy] : [MTLLinkedFunctions linkedFunctions];
    n.binaryFunctions = [(n.binaryFunctions ?: @[]) arrayByAddingObjectsFromArray:fns ?: @[]];
    return n;
}
static id<MTLRenderPipelineState> with_additions(NVGMTLRenderPipelineState *pipeline, NSArray *v, NSArray *f, NSArray *t,
                                                 NSArray *o, NSArray *m, NSError **error)
{
    NSArray *dd = objc_getAssociatedObject(pipeline, &kDescKey);
    id d = [dd.firstObject copy];
    const MTLPipelineOption options = (MTLPipelineOption)[dd.lastObject unsignedIntegerValue];
    if ([d isKindOfClass:[MTLRenderPipelineDescriptor class]] && !t.count && !o.count && !m.count) {
        MTLRenderPipelineDescriptor *r = d;
        r.vertexLinkedFunctions = added(r.vertexLinkedFunctions, v);
        r.fragmentLinkedFunctions = added(r.fragmentLinkedFunctions, f);
        return [pipeline.device newRenderPipelineStateWithDescriptor:r options:options reflection:NULL error:error];
    }
    if ([d isKindOfClass:[MTLMeshRenderPipelineDescriptor class]] && !v.count && !t.count) {
        MTLMeshRenderPipelineDescriptor *r = d;
        r.objectLinkedFunctions = added(r.objectLinkedFunctions, o);
        r.meshLinkedFunctions = added(r.meshLinkedFunctions, m);
        r.fragmentLinkedFunctions = added(r.fragmentLinkedFunctions, f);
        return [pipeline.device newRenderPipelineStateWithMeshDescriptor:r options:options reflection:NULL error:error];
    }
    if ([d isKindOfClass:[MTLTileRenderPipelineDescriptor class]] && !v.count && !f.count && !o.count && !m.count) {
        MTLTileRenderPipelineDescriptor *r = d;
        r.linkedFunctions = added(r.linkedFunctions, t);
        return [pipeline.device newRenderPipelineStateWithTileDescriptor:r options:options reflection:NULL error:error];
    }
    if (error) *error = NVGMTLError(MTLLibraryErrorUnsupported, @"binary functions for a stage the pipeline has not got, or a pipeline not made from a descriptor");
    return nil;
}

@implementation NVGMTLRenderPipelineState (FunctionTables)
static int stage_of(MTLRenderStages s) { return s & MTLRenderStageFragment ? 2 : s & MTLRenderStageObject ? 3 : s & MTLRenderStageMesh ? 4 : s & MTLRenderStageTile ? 5 : 1; }
- (id<MTLFunctionHandle>)functionHandleWithFunction:(id<MTLFunction>)f stage:(MTLRenderStages)s
{
    return handle_for(self, stage_of(s), f, "functionHandleWithFunction:stage:");
}
- (id<MTLFunctionHandle>)functionHandleWithName:(NSString *)name stage:(MTLRenderStages)s
{
    return handle_named(self, stage_of(s), name, "functionHandleWithName:stage:");
}
- (id<MTLFunctionHandle>)functionHandleWithBinaryFunction:(id<MTL4BinaryFunction>)b stage:(MTLRenderStages)s API_AVAILABLE(macos(26.0))
{
    return handle_named(self, stage_of(s), b.name, "functionHandleWithBinaryFunction:stage:");
}
- (id<MTLRenderPipelineState>)newRenderPipelineStateWithBinaryFunctions:(MTL4RenderPipelineBinaryFunctionsDescriptor *)b
                                                                 error:(NSError **)error API_AVAILABLE(macos(26.0))
{
    return with_additions(self, NVGMTL4BinaryUnderlying(b.vertexAdditionalBinaryFunctions),
                          NVGMTL4BinaryUnderlying(b.fragmentAdditionalBinaryFunctions),
                          NVGMTL4BinaryUnderlying(b.tileAdditionalBinaryFunctions),
                          NVGMTL4BinaryUnderlying(b.objectAdditionalBinaryFunctions),
                          NVGMTL4BinaryUnderlying(b.meshAdditionalBinaryFunctions), error);
}
- (id<MTLVisibleFunctionTable>)newVisibleFunctionTableWithDescriptor:(MTLVisibleFunctionTableDescriptor *)d stage:(MTLRenderStages)s
{
    (void)s;
    return [[NVGMTLVisibleFunctionTable alloc] initWithDevice:self.device count:d.functionCount];
}
- (id<MTLRenderPipelineState>)newRenderPipelineStateWithAdditionalBinaryFunctions:(MTLRenderPipelineFunctionsDescriptor *)fd error:(NSError **)error
{
    return with_additions(self, fd.vertexAdditionalBinaryFunctions, fd.fragmentAdditionalBinaryFunctions,
                          fd.tileAdditionalBinaryFunctions, nil, nil, error);
}
@end

/* ==== binding a table: its buffer ===================================================================================== */
static id<MTLBuffer> table_buffer(id<MTLVisibleFunctionTable> t)
{
    return [(id)t isKindOfClass:[NVGMTLVisibleFunctionTable class]] ? ((NVGMTLVisibleFunctionTable *)t).buffer : nil;
}
@implementation NVGMTLComputeCommandEncoder (FunctionTables)
- (void)setVisibleFunctionTable:(id<MTLVisibleFunctionTable>)t atBufferIndex:(NSUInteger)i { [self setBuffer:table_buffer(t) offset:0 atIndex:i]; }
- (void)setVisibleFunctionTables:(const id<MTLVisibleFunctionTable> __unsafe_unretained *)t withBufferRange:(NSRange)r
{
    for (NSUInteger k = 0; k < r.length; k++) [self setVisibleFunctionTable:t ? t[k] : nil atBufferIndex:r.location + k];
}
@end
@implementation NVGMTLRenderCommandEncoder (FunctionTables)
- (void)setVertexVisibleFunctionTable:(id<MTLVisibleFunctionTable>)t atBufferIndex:(NSUInteger)i { [self setVertexBuffer:table_buffer(t) offset:0 atIndex:i]; }
- (void)setFragmentVisibleFunctionTable:(id<MTLVisibleFunctionTable>)t atBufferIndex:(NSUInteger)i { [self setFragmentBuffer:table_buffer(t) offset:0 atIndex:i]; }
/* the protocol has no such setters for the object and mesh stages: Metal 4's argument tables bind through these */
- (void)setObjectVisibleFunctionTable:(id<MTLVisibleFunctionTable>)t atBufferIndex:(NSUInteger)i { [self setObjectBuffer:table_buffer(t) offset:0 atIndex:i]; }
- (void)setMeshVisibleFunctionTable:(id<MTLVisibleFunctionTable>)t atBufferIndex:(NSUInteger)i { [self setMeshBuffer:table_buffer(t) offset:0 atIndex:i]; }
- (void)setVertexVisibleFunctionTables:(const id<MTLVisibleFunctionTable> __unsafe_unretained *)t withBufferRange:(NSRange)r
{
    for (NSUInteger k = 0; k < r.length; k++) [self setVertexVisibleFunctionTable:t ? t[k] : nil atBufferIndex:r.location + k];
}
- (void)setFragmentVisibleFunctionTables:(const id<MTLVisibleFunctionTable> __unsafe_unretained *)t withBufferRange:(NSRange)r
{
    for (NSUInteger k = 0; k < r.length; k++) [self setFragmentVisibleFunctionTable:t ? t[k] : nil atBufferIndex:r.location + k];
}
@end
