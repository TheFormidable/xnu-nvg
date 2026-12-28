/* SPDX-License-Identifier: GPL-3.0-only */
/* NVGMetal frontal (M3: compute): the Objective-C side of NVGMetal. Metal loads it from /Library/GPUBundles/NVGMetal.bundle
 * for the accelerator whose MetalPluginName names it (NVGAccelerator) and creates NVGMTLDevice with
 * -initWithAcceleratorPort:. Design: 2508c38b:docs/historico/diseno/01-contrato-metal.md and spec/spi-census.md.
 *
 * Structure (spi-census.md §1): only the device inherits from Apple's private MTLIOAccelDevice; every other object is
 * an NSObject that conforms to the public protocol. The work is done in C by nvg-core (metal/core: nvg_device,
 * nvg_queue, nvg_exec, nvg_metallib) and the shader compiler (metal/shader/nvg_shader: AIR -> NVVM -> S3); these classes
 * hold the Metal objects' state and translate Metal's calls.
 *
 * Rules kept here: nothing is emulated (a call NVGMetal cannot honour fails visibly: nil with an NSError, or the command
 * buffer ends in MTLCommandBufferStatusError with the reason); every selector Metal sends that no class implements is
 * logged once (NVGMTLLog), never answered with a guess. */
#ifndef NVGMETAL_H
#define NVGMETAL_H
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include "nvg_device.h"
#include "nvg_metallib.h"

void NVGMTLLog(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
NSError *NVGMTLError(NSInteger code, NSString *fmt, ...) NS_FORMAT_FUNCTION(2, 3);

/* Apple's private base of the device (MetalTest's census: the only private class NVGMetal subclasses) */
@interface MTLIOAccelDevice : NSObject
- (instancetype)initWithAcceleratorPort:(mach_port_t)port;
@end

@class NVGMTLDevice;

/* one per device: the compiler and the S3 pipeline context, shared by every pipeline (nvg_frontal.h) */
struct nvg_shader;
struct nvg_ngx;
struct nvg_s3_ctx;
struct nvg_sc_id;

/* Serializes every use of the device's nvg_shader and nvg_s3_ctx (compute and render pipeline creation). */
void NVGMTLCompileLock(void);
void NVGMTLCompileExclusive(void);   /* the device recovery: no pipeline is being made (NVGMTLCompileUnlock ends it) */
void NVGMTLCompileUnlock(void);
int NVGMTLCompileParallel(void);     /* NVG_COMPILE_PARALLEL=1: pipelines on several threads at once */

@interface NVGMTLDevice : MTLIOAccelDevice <MTLDevice>
/* the core device, opened on first use (lazy device, NVGMTLDevice.m): never NULL once the device was made, except when
 * a lazy open fails (logged) */
@property (nonatomic, readonly) struct nvg_device *core;
/* the capabilities the device was made with: answered without opening it */
@property (nonatomic, readonly) const struct nvg_device_caps *nvgCaps;
/* YES once the Vulkan device is open (a lazy device opens with the first work) */
@property (nonatomic, readonly) BOOL coreOpen;
@property (nonatomic, readonly) struct nvg_shader *shaderCompiler;
@property (nonatomic, readonly) struct nvg_s3_ctx *s3;
@property (nonatomic, readonly) BOOL computeLayoutMeasured;   /* nvg_frontal.compute_layout */
@property (nonatomic, readonly) BOOL graphicsLayoutMeasured;  /* nvg_frontal.graphics_layout */
@property (nonatomic, readonly) void *runtime;                /* nvg_frontal.runtime (nvg_runtime, NGI accessors) */
@property (nonatomic, readonly) BOOL nvgOffersDLSS;            /* the device has NGX's extensions; starts nothing */
@property (nonatomic, readonly) struct nvg_ngx *ngx;          /* NGX, started by the first read (nvg_frontal_ngx), or NULL */
/* B5 (on by default, NVG_RECOVER=0 turns it off): a device a GPU fault ended is rebuilt in place before the next command buffer (nvg_frontal_recover);
 * nothing when it is not lost or the rebuild is not possible yet (logged once per reason) */
- (void)nvgRecoverIfLost;
/* the pipeline cache's identity (this build, its resources, the GPU and driver: nvg_shader_cache.h), NULL when it
 * could not be computed (then no app cache and no binary archives) */
@property (nonatomic, readonly) const struct nvg_sc_id *pipelineCacheIdentity;
/* Apple's own library object for the same container (Metal's base class parses it; nothing runs on a GPU): its
 * reflection answers what NVGMetal's own objects do not implement (NVGMTLResources.m, "Apple's reflection") */
- (id)appleLibraryWithData:(NSData *)data;
/* M12 phase 2: nvg_icb_gather, compiled on first use and handed to the core (NO: none, executions refused with why);
 * the render pipelines made with supportIndirectCommandBuffers, an execution's candidates (NVGMTLIndirect.m) */
- (BOOL)nvgICBGatherReady;
- (BOOL)nvgICBGatherComputeReady;   /* nvg_icb_gather_compute made (M12 phase 2, compute) */
- (void)nvgAddICBPipeline:(id)pipeline;
- (NSArray *)nvgICBPipelines;
@end

@interface NVGMTLBuffer : NSObject <MTLBuffer>
- (instancetype)initWithDevice:(NVGMTLDevice *)device buffer:(struct nvg_buffer *)b options:(MTLResourceOptions)options;
@property (nonatomic, readonly) struct nvg_buffer *core;
@property (nonatomic, readonly) uint64_t nvgTouched;   /* NVG_PASS_DUMP: last contents/didModifyRange while recording */
@end

@class NVGMTLLibrary;
@interface NVGMTLFunction : NSObject <MTLFunction>
@property (nonatomic, readonly) NVGMTLLibrary *nvgLibrary;   /* the library it came from (nil: none) */
@property (nonatomic, readonly) NSData *air;           /* the function's wrapped AIR module (inside the library's data) */
@property (nonatomic, readonly) NSString *fcArgument;  /* air2nvvm --fc for its constant values, or nil */
- (id)appleTwin;   /* Apple's function of the same container, for Apple's stitcher (nil: none) */
@property (nonatomic, copy) MTLFunctionConstantValues *fcValues;   /* the constant values it was made with (its Apple twin's) */
@property (nonatomic, copy) NSString *specializedName;   /* its descriptor's (MTLFunctionDescriptor): its Apple twin's name, the one a stitched DAG names */
- (NVGMTLFunction *)copyWithAir:(NSData *)air;   /* the same function over other AIR (its linked module) */
@end
/* MTLLinkedFunctions' functions and privateFunctions, and every function of the dynamic libraries it imports from
 * (preloaded: the descriptor's preloadedLibraries; plus those its library was compiled against), linked into f's AIR
 * (air2nvvm_link): f itself when there are none, nil with *error when they cannot be linked (NVGMTLPipelineCache.m) */
NVGMTLFunction *NVGMTLLinkFunction(NVGMTLFunction *f, MTLLinkedFunctions *l, NSArray *preloaded, NSError **error);

@interface NVGMTLLibrary : NSObject <MTLLibrary>
- (instancetype)initWithDevice:(NVGMTLDevice *)device data:(NSData *)data error:(NSError **)error;
@property (nonatomic, strong) id appleLibrary;   /* set by newLibraryWithSource:, else made when first asked */
@property (nonatomic, readonly) NSData *data;     /* the container */
@property (nonatomic, copy) NSString *nvgInstallName;   /* a dynamic library's (the compile options', or its URL) */
@property (nonatomic, copy) NSArray *dynamicLibraries;  /* NVGMTLDynamicLibrary: those it was compiled against */
- (NSArray<NSData *> *)allFunctionAIR;            /* the AIR module of every function in it, any kind */
/* C-028: what reflection made from a function's AIR as the library holds it (key: kind and name), made once per
 * library and handed to every function object made from it since (NSNull for nothing) */
- (id)nvgReflection:(NSString *)key make:(id (^)(void))make;
@end

/* MTLDynamicLibrary: a library of type Dynamic. Its functions are linked statically into each pipeline that imports
 * from it (NVGMTLLinkFunction), so it is the library itself and its install name (NVGMTLArguments.m) */
@interface NVGMTLDynamicLibrary : NSObject <MTLDynamicLibrary>
- (instancetype)initWithDevice:(id<MTLDevice>)device library:(NVGMTLLibrary *)library;
@property (nonatomic, readonly) NVGMTLLibrary *library;
@end

/* M5 (NVGMTLFunctionTables.m): a visible function table is a buffer of 64-bit function ids */
@interface NVGMTLVisibleFunctionTable : NSObject <MTLVisibleFunctionTable>
- (instancetype)initWithDevice:(id<MTLDevice>)device count:(NSUInteger)count;
@property (nonatomic, readonly) id<MTLBuffer> buffer;
@end
/* the functions a pipeline's tables name, by stage (0 compute, 1 vertex, 2 fragment): l's functions then binaryFunctions */
void NVGMTLSetTableFunctions(id pipeline, int stage, MTLLinkedFunctions *l);
/* the descriptor a pipeline was made from (newComputePipelineStateWithAdditionalBinaryFunctions: and the render one) */
void NVGMTLSetPipelineDescriptor(id pipeline, id desc, MTLPipelineOption options);
/* the descriptor it was made from (a copy), nil when none was kept */
id NVGMTLPipelineDescriptor(id pipeline);

@interface NVGMTLComputePipelineState : NSObject <MTLComputePipelineState>
@property (nonatomic, readonly) struct nvg_kernel *kernel;
@property (nonatomic, readwrite) BOOL supportIndirectCommandBuffers;   /* the descriptor's (NVGMTLIndirect.m) */
- (NSString *)nvgTraceName;   /* label and function, for NVG_HANG_TRACE */
@end
NVGMTLComputePipelineState *NVGMTLMakeComputePipeline(NVGMTLDevice *device, NVGMTLFunction *function, NSString *label,
                                                      NSUInteger maxThreads, NSError **error);
/* the same with a kernel's [[stage_in]]: air2nvvm --stage-in from the descriptor's stageInputDescriptor (NVGMTLDevice.m) */
NVGMTLComputePipelineState *NVGMTLMakeComputePipelineStageIn(NVGMTLDevice *device, NVGMTLFunction *function, NSString *label,
                                                             NSUInteger maxThreads, NSString *stageIn, NSError **error);
struct nvg_kernel *NVGMTLBuiltinKernelCreate(NVGMTLDevice *device, const void *air, size_t air_len, const char *entry, void **ctx);
void NVGMTLBuiltinKernelDestroy(NVGMTLDevice *device, struct nvg_kernel *k, void *ctx);

/* Every resource is tracked, so a fence inside one queue has nothing left to order (NVGMTLCommands.m) */
@interface NVGMTLFence : NSObject <MTLFence>
- (instancetype)initWithDevice:(id<MTLDevice>)device;
@end

@interface NVGMTLCommandQueue : NSObject <MTLCommandQueue>
- (instancetype)initWithDevice:(NVGMTLDevice *)device maxCommandBufferCount:(NSUInteger)n;
- (dispatch_queue_t)nvgCompletionQueue;   /* MTLCommandQueueSPI completionQueue, or nil */
- (NSArray *)nvgResidencySets;            /* addResidencySet(s), for each command buffer's commit */
@end

#endif
