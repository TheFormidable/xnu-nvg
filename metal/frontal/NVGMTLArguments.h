/* SPDX-License-Identifier: GPL-3.0-only */
/* NVGMetal frontal, package "argumentos": what the other files call (NVGMTLArguments.m). Owner: the package.
 *
 * The integrator's files (NVGMTLCommands.m, NVGMTLResources.m, NVGMTLDevice.m) and the render package call these
 * instead of answering on their own: useResource/useResources/useHeap of every encoder, newArgumentEncoderWithBufferIndex:
 * of NVGMTLFunction and the reflection out-parameter of the pipeline constructors. */
#ifndef NVGMTL_ARGUMENTS_H
#define NVGMTL_ARGUMENTS_H
#import "NVGMTLInternal.h"

/* The resources that the hazard tracker knows answer their rid (textures, heaps: the textures package; buffers here
 * and in NVGMTLResources.m). A heap whose resources are tracked one by one also lists them. Called through
 * respondsToSelector:, so a class adopts it without a build dependency on this header. */
@protocol NVGMTLTracked <NSObject>
- (uint64_t)nvgRid;                                   /* 0: an untracked resource (Metal's MTLHazardTrackingModeUntracked) */
@optional
- (void)nvgForEachRid:(void (^)(uint64_t rid))block;  /* a heap: every resource placed in it */
@end

/* useResource:usage: / useResource:usage:stages: of any encoder: the resource becomes a use of every barrier point of
 * the encoder until it ends (stages: NVG_STAGE_* bits, NVG_STAGE_COMPUTE_SHADER for compute; NVGMTLArgsRenderStages
 * for render). A resource NVGMetal does not know ends the command buffer in error with the reason. */
void NVGMTLArgsUseResource(NVGMTLCommandBuffer *cb, id<MTLResource> resource, MTLResourceUsage usage, uint64_t stages);
void NVGMTLArgsUseHeap(NVGMTLCommandBuffer *cb, id<MTLHeap> heap, uint64_t stages);
uint64_t NVGMTLArgsRenderStages(MTLRenderStages stages);

/* -[NVGMTLFunction newArgumentEncoderWithBufferIndex:]: the encoder of the function's argument buffer [[buffer(index)]],
 * laid out from air2nvvm's reflection; nil (logged with the reason) when the function has none there. */
id<MTLArgumentEncoder> NVGMTLArgsFunctionEncoder(NVGMTLFunction *function, NSUInteger index);

/* The reflection of a kernel (MTLPipelineOptionBindingInfo / ArgumentInfo): its bindings from air2nvvm's reflection;
 * nil with *error when it cannot be read. The pipeline constructors store it in their reflection out-parameter. */
MTLComputePipelineReflection *NVGMTLArgsComputeReflection(NVGMTLFunction *function, NSError **error);
/* The bindings of one function, for the render package's MTLRenderPipelineReflection (vertexBindings, ...). */
NSArray<id<MTLBinding>> *NVGMTLArgsBindings(NVGMTLFunction *function, NSError **error);
/* The same arguments as MTLArgument (deprecated, still read by older engines: vertexArguments, fragmentArguments), with
 * bufferStructType for buffers whose struct air2nvvm lists. */
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
NSArray<MTLArgument *> *NVGMTLArgsArguments(NVGMTLFunction *function, NSError **error);
#pragma clang diagnostic pop
/* newBufferWithBytesNoCopy's import alone (no copy-once fallback): newTextureWithBytesNoCopy needs the caller's pages. */
@interface NVGMTLDevice (NoCopyImport)
- (id<MTLBuffer>)nvgImportBytesNoCopy:(void *)p length:(NSUInteger)length options:(MTLResourceOptions)options
                          deallocator:(void (^)(void *, NSUInteger))deallocator;
@end
#endif

