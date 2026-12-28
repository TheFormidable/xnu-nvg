/* SPDX-License-Identifier: GPL-3.0-only */
/* NVGMetal frontal, internal: the classes the packages extend with categories in their own files.
 *   NVGMTLTextures.m   textures, samplers, heaps, texture blits, compute setTexture/setSamplerState
 *   NVGMTLRender.m     render pipelines, depth-stencil state, render passes and the render encoder
 *   NVGMTLSync.m       fences, events and shared events, GPU timestamps and counters
 *   NVGMTLPresent.m    IOSurface textures, drawables and presentDrawable
 *   NVGMTLArguments.m  argument buffers, indirect command buffers and indirect work, no-copy buffers, reflection
 *   NVGMTLCaps.m       capability answers (families, tiers, sample counts, BC, maxBufferLength) through nvg_caps
 *   NVGMTLWindowServer.m  P10 (F4): what WindowServer asks of the device, logged once per request
 *   NVGMTLIndirect.m   indirect command buffers: ICB, commands, executeCommandsInBuffer, blit reset/copy/optimize (package argumentos)
 *   NVGMTLPipelineCache.m  the app's pipeline cache, binary archives, creation with completion handlers, refusals of
 *                      linked code (package 7)
 *   NVGMTLParallelRender.m  the parallel render encoder: sub-encoders recorded on the app's threads, replayed into one
 *                      render encoder (package Angry Birds)
 *   NVGMTLMetal4*.m    Metal 4 over the Metal 3 objects (NVG_METAL4=0 turns it off; docs/METAL4.md)
 *   NVGMTLMetalFX.m    MetalFX temporal scalers served by DLSS on NVGMetal's devices (metal/docs/13, D-MFX1)
 * Each file belongs to its package; this header, NVGMetal.h, NVGMTLDevice.m, NVGMTLCommands.m and NVGMTLResources.m
 * belong to the integrator: a package that needs something here asks for it. A category never redefines a method of
 * another file (Objective-C would pick one of them silently). */
#ifndef NVGMTL_INTERNAL_H
#define NVGMTL_INTERNAL_H
#import "NVGMetal.h"

/* package P6 (NVGMTLCaps.m): logs what the device announces and why, one line per claim */
/* Logs `what` (and the first detail seen with it) once per process. */
void NVGMTLLogOnce(const char *what, NSString *detail);
void NVGMTLCapsLog(NVGMTLDevice *device);

/* ==== command buffers and encoders (NVGMTLCommands.m) ================================================================ */
@interface NVGMTLCommandBuffer : NSObject <MTLCommandBuffer>
- (instancetype)initWithQueue:(NVGMTLCommandQueue *)queue device:(NVGMTLDevice *)device cq:(struct nvg_cq *)cq retained:(BOOL)retained;
- (struct nvg_cmd *)cmd;
- (void)keep:(id)object;
- (BOOL)beginEncoder:(id)encoder;
- (void)endEncoder:(id)encoder;
/* the command buffer ends in MTLCommandBufferStatusError with this error at commit (the first one is kept) */
- (void)failEncoding:(NSError *)error;
- (void)abandonEncoding:(NSError *)error;   /* failEncoding, and nothing after it is recorded (it would run unbound) */
/* insertDebugSignpost: of the open encoder (its MTLCommandBufferEncoderInfo.debugSignposts, when the descriptor's
 * errorOptions ask for the encoders' execution status) */
- (void)nvgSignpost:(NSString *)signpost;
- (NVGMTLDevice *)nvgDevice;
/* the queue's command buffer: status, waits and handlers; valid for the object's life, also after commit */
- (struct nvg_cb *)queueCB;
/* NVG_HANG_TRACE=1 (NVGMTLHangTrace): an encoder or pipeline of this command buffer, for the hang report */
- (void)nvgTrace:(NSString *)what;
@end
/* the resource state encoder: no sparse texture can be made, so its mapping calls have nothing to map and are taken (logged
 * once); its fences and signposts are a blit encoder's (NVGMTLProtocolGaps.m). nil as an encoder that cannot begin */
id<MTLResourceStateCommandEncoder> NVGMTLNewResourceStateEncoder(NVGMTLCommandBuffer *cb);

BOOL NVGMTLHangTrace(void);
/* NVG_PASS_DUMP=<dir> (NVGMTLDiagDump.m): every render and compute pass of one frame, on request (<dir>/request), to files.
 * Begin when an encoder opens, Bind for each attachment (YES) and texture it binds, Name for its pipelines, End when it ends */
BOOL NVGMTLPassDumpArmed(void);
void NVGMTLPassDumpBegin(id encoder);
void NVGMTLPassDumpBind(id encoder, id<MTLTexture> texture, BOOL attachment);
void NVGMTLPassDumpName(id encoder, NSString *name);
void NVGMTLShaderDumpLibrary(NSData *container, NSString *source);   /* NVG_SHADER_DUMP=<dir> (NVGMTLResources.m) */
void NVGMTLPassDumpUse(id cb, id resource, NSUInteger usage, BOOL heap);   /* useResource/useHeap while recording */
BOOL NVGMTLPassDumpRecording(id encoder);   /* this encoder is being recorded */
NSString *NVGMTLPassDumpFunction(id<MTLFunction> f);   /* name#hash of its AIR; NVG_PASS_DUMP_AIR=1 keeps the AIR */
void NVGMTLPassDumpEnd(NVGMTLCommandBuffer *cb, id encoder, const char *kind);
/* the buffers a recorded pass binds (stage 'v' 'f' 'o' 'm' or 'k' for a kernel): set*Buffer, set*BufferOffset (the buffer
 * last set at that index) and set*Bytes; the pass line lists them with a hash of their first 2 KiB at the pass's end and
 * at its completion, and the addresses of known buffers they hold (argument buffers) */
void NVGMTLPassDumpBuffer(id encoder, char stage, NSUInteger index, id<MTLBuffer> b, NSUInteger offset);
void NVGMTLPassDumpOffset(id encoder, char stage, NSUInteger index, NSUInteger offset);
void NVGMTLPassDumpBytes(id encoder, char stage, NSUInteger index, const void *bytes, NSUInteger len);
/* while a frame is recorded, the CPU time (mach_absolute_time) a buffer's contents or didModifyRange was last called;
 * 0 otherwise. NVGMTLBuffer keeps it as nvgTouched. */
uint64_t NVGMTLPassDumpNow(void);
void NVGMTLPassDumpPresent(void);
void NVGMTLDrawableDumpAfter(NVGMTLCommandBuffer *cb, id texture);   /* tools/pixeles: inert without nvgmetal-dump-request */
/* one traced command of a command buffer (blit, draw, event), formatted only when the trace is on */
/* up to 16 little-endian 64-bit words of p (n bytes), hex, for a traced argument buffer or bytes */
NSString *NVGMTLTraceWords(const void *p, NSUInteger n);
#define NVGMTL_TRACE(cb, ...) do { if (NVGMTLHangTrace()) [(cb) nvgTrace:[NSString stringWithFormat:__VA_ARGS__]]; } while (0)
/* package Sync (NVGMTLSync.m): the core fence of an MTLFence (NULL for one that is not NVGMetal's) */
struct nvg_fence;
struct nvg_fence *NVGMTLFenceCore(id<MTLFence> fence);
/* package Sync (NVGMTLSync.m): the descriptor's error options (errorOptions, logs) */
@interface NVGMTLCommandBuffer (Sync)
- (void)nvgSetErrorOptions:(MTLCommandBufferErrorOption)options;
@end
/* package Sync: after the commit hooks, moves the command buffer's shared-event signals after its CPU-route copies out */
void NVGMTLBridgeCommit(NVGMTLCommandBuffer *cb, struct nvg_cmd *c);
/* MTLResidencySet (NVGMTLResidency.m): a new set, and the pins of the committed allocations of sets for command buffer c */
id<MTLResidencySet> NVGMTLNewResidencySet(id<MTLDevice> device, MTLResidencySetDescriptor *d, NSError **error);

@interface NVGMTLComputeCommandEncoder : NSObject <MTLComputeCommandEncoder>
- (instancetype)initWithCommandBuffer:(NVGMTLCommandBuffer *)cb dispatchType:(MTLDispatchType)type;
- (struct nvg_cmd *)core;
- (NVGMTLCommandBuffer *)nvgCommandBuffer;
@end
/* a tile function as a compute kernel for tiles of w x h (air2nvvm --tile; NVGMTLResources.m) */
@class NVGMTLComputePipelineState, NVGMTLFunction, NVGMTLDevice;
NVGMTLComputePipelineState *NVGMTLMakeTileKernel(NVGMTLDevice *device, NVGMTLFunction *function, NSUInteger w, NSUInteger h, uint32_t samples,
                                                NSError **error);
/* a compute pipeline whose stage-in has layouts of dynamic stride (NVGMTLDevice.m): the variant for the encoder's strides
 * (31, by buffer index), built once per set; the pipeline itself when it has none; nil with *error when it cannot be built */
@class NVGMTLComputePipelineState, NVGMTLFunction;
void NVGMTLStageInKeep(id pipeline, NVGMTLFunction *f, NSString *label, NSUInteger maxThreads, NSString *tmpl, BOOL icb);
BOOL NVGMTLStageInIsDynamic(id pipeline);
NVGMTLComputePipelineState *NVGMTLStageInVariant(NVGMTLComputePipelineState *p, const uint32_t *strides, NSError **error);
@interface NVGMTLComputeCommandEncoder (StageIn)
- (BOOL)nvgPrepareDispatch;   /* the stage-in variant of the bound pipeline for the strides set; NO: the command buffer failed */
@end

@interface NVGMTLBlitCommandEncoder : NSObject <MTLBlitCommandEncoder>
- (instancetype)initWithCommandBuffer:(NVGMTLCommandBuffer *)cb;
- (struct nvg_cmd *)core;
- (NVGMTLCommandBuffer *)nvgCommandBuffer;
@end
/* ==== P10, WindowServer (NVGMTLWindowServer.m) ======================================================================== */
/* YES in WindowServer running as a system account (uid < 500), the compositor NVGAccelerator also recognises */
BOOL NVGMTLIsCompositor(void);
/* NVGMTLVideo.m: offer NVGVideo's decoder to this process's VideoToolbox, when the accelerator publishes NVGVideoDecode */
void NVGMTLVideoStart(mach_port_t accelerator);
/* a function the compositor asked a library for, with its function constants (air2nvvm --fc text, nil for none): logged
 * once per name and values, only in the compositor */
void NVGMTLNoteFunction(NSString *name, NSString *fc, BOOL found);
/* NVGMTLMetalFX.m: routes MetalFX's temporal scaler factory through NVGMetal once per process (device has NGX) */
void NVGMTLMetalFXInstall(NVGMTLDevice *device);
/* nvg_frontal.c: why the device has no NGX ("started" when it has) */
const char *nvg_frontal_ngx_why(void);
#endif
