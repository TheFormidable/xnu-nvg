/* SPDX-License-Identifier: GPL-3.0-only */
/* NVGMetal, Metal 4 (docs/METAL4.md): what the frontal's files share. The bundle also loads on macOS 15, where the
 * MTL4 classes do not exist: never name one as a class (use NSClassFromString); protocols and types are fine. */
#ifndef NVGMTL_METAL4_H
#define NVGMTL_METAL4_H
#import "NVGMetal.h"

/* NVG_METAL4=1 on macOS 26 or later. Off by default until it passes on the GPU. */
BOOL NVGMTLMetal4Enabled(void);

/* Metal 4 binds by GPU address and resource ID; the Metal 3 encoders want objects. An object enters these tables when
 * the app asks for its address or ID (it cannot form one before), and is held weakly. */
typedef NS_ENUM(int, NVGMTL4Kind) { NVGMTL4KindTexture, NVGMTL4KindSampler, NVGMTL4KindOther, NVGMTL4KindCount };
void NVGMTL4NoteBuffer(id<MTLBuffer> buffer, uint64_t address, uint64_t length);
void NVGMTL4NoteID(NVGMTL4Kind kind, id object, uint64_t resourceID);
id<MTLBuffer> NVGMTL4Buffer(uint64_t address, NSUInteger *offset);   /* nil: no live buffer holds the address */
id NVGMTL4Object(NVGMTL4Kind kind, uint64_t resourceID);

/* Metal 4's acceleration structure descriptors name buffers by address: the same descriptor in Metal 3's classes, or d
 * itself when it is not one of Metal 4's. nil, with *why, when it cannot be had */
MTLAccelerationStructureDescriptor *NVGMTL4ASDescriptor(id<MTLDevice> device, MTLAccelerationStructureDescriptor *d, NSString **why);

/* Metal 4's binary functions are linked like any other (the Metal 3 path compiles nothing ahead): the MTLFunction
 * behind one, and the name it was given (nil: none) */
NSArray<id<MTLFunction>> *NVGMTL4BinaryUnderlying(NSArray *binaryFunctions);
NSString *NVGMTL4BinaryName(id<MTLFunction> function);

/* the Metal 3 command buffer a Metal 4 one records into (no Metal 4 encoder may be open); nil: not one of ours */
id<MTLCommandBuffer> NVGMTL4InnerCommandBuffer(id commandBuffer);

#define NVGMTL4_BUFFERS 31
#define NVGMTL4_TEXTURES 128
#define NVGMTL4_SAMPLERS 16

API_AVAILABLE(macos(26.0))
@interface NVGMTL4ArgumentTable : NSObject <MTL4ArgumentTable>
{
@public
    uint64_t _buffer[NVGMTL4_BUFFERS];       /* GPU address, or a resource ID when _isID */
    BOOL _isID[NVGMTL4_BUFFERS];
    NSUInteger _stride[NVGMTL4_BUFFERS];     /* 0: none given */
    uint64_t _texture[NVGMTL4_TEXTURES], _sampler[NVGMTL4_SAMPLERS];
    NSUInteger _buffers, _textures, _samplers;
    uint64_t _version;                       /* bumped by every change */
}
- (instancetype)initWithDescriptor:(MTL4ArgumentTableDescriptor *)descriptor device:(id<MTLDevice>)device;
@end

/* marks the command buffer as failed (NVGMTLMetal4Commands.m) */
void NVGMTL4Fail(id<MTL4CommandBuffer> commandBuffer, NSString *what) API_AVAILABLE(macos(26.0));

/* machine learning (NVGMTLMetal4ML.m). Open: nil with no error when the URL is not a .mtlpackage */
id<MTLLibrary> NVGMTL4MLLibraryOpen(id<MTLDevice> device, NSURL *url, NSError **error);
id<MTL4MachineLearningPipelineState> NVGMTL4MLPipelineMake(id<MTLDevice> device, MTL4MachineLearningPipelineDescriptor *d,
                                                           NSError **error) API_AVAILABLE(macos(26.0));
id<MTL4MachineLearningCommandEncoder> NVGMTL4MLEncoderMake(id<MTL4CommandBuffer> commandBuffer) API_AVAILABLE(macos(26.0));

/* what m4_apply binds of a tensor (NVGMTLTensor.m) */
@protocol NVGMTL4TensorBinding
- (id<MTLBuffer>)nvgDescriptorBuffer;
- (id<MTLBuffer>)nvgDataBuffer;
@end
#endif
