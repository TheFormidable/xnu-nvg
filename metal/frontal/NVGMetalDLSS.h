/* SPDX-License-Identifier: GPL-3.0-only */
/* NVGMetal's own entry to DLSS Frame Generation and Ray Reconstruction, for test tools. macOS has no MetalFX API for
 * either before macOS 26 (MTLFXFrameInterpolator, MTLFXTemporalDenoisedScaler), so no application asks NVGMetal for
 * them; a tool asks the device directly: [device respondsToSelector:@selector(nvg_maxGeneratedFrames)]. The property
 * names are MetalFX's. Super Resolution and DLAA are reached through MetalFX's MTLFXTemporalScaler as always. */
#ifndef NVG_METAL_DLSS_H
#define NVG_METAL_DLSS_H
#import <Metal/Metal.h>
#include <simd/simd.h>

/* One encode generates frame number multiFrameIndex (1..multiFrameCount) between the previous colour and this one. */
@protocol NVGFrameInterpolator <NSObject>
@property (nonatomic, retain) id<MTLTexture> colorTexture, prevColorTexture, depthTexture, motionTexture, outputTexture, uiTexture;
@property (nonatomic) float motionVectorScaleX, motionVectorScaleY, jitterOffsetX, jitterOffsetY, nearPlane, farPlane,
    fieldOfView /* degrees */, aspectRatio;
@property (nonatomic) BOOL depthReversed, shouldResetHistory;
@property (nonatomic) NSUInteger multiFrameCount, multiFrameIndex;
- (void)encodeToCommandBuffer:(id<MTLCommandBuffer>)commandBuffer;
@end

/* Linear depth unless hardwareDepth; roughness in its own texture (red); normals in world space. */
@protocol NVGDenoisedScaler <NSObject>
@property (nonatomic, retain) id<MTLTexture> colorTexture, depthTexture, motionTexture, outputTexture, normalTexture,
    diffuseAlbedoTexture, specularAlbedoTexture, roughnessTexture, specularHitDistanceTexture;
@property (nonatomic) float motionVectorScaleX, motionVectorScaleY, jitterOffsetX, jitterOffsetY, preExposure;
@property (nonatomic) BOOL shouldResetHistory, hardwareDepth;
@property (nonatomic) simd_float4x4 worldToViewMatrix, viewToClipMatrix;
- (void)encodeToCommandBuffer:(id<MTLCommandBuffer>)commandBuffer;
@end

@protocol NVGMetalDLSSDevice <MTLDevice>
/* 0: DLSS Frame Generation is not available; else generated frames per pair at most (1 = 2x). */
- (NSUInteger)nvg_maxGeneratedFrames;
/* nil when DLSS cannot serve them (the reason is in NVGMetal's log). outputTextureUsage: ShaderRead | ShaderWrite. */
- (id<NVGFrameInterpolator>)nvg_newFrameInterpolatorWithWidth:(NSUInteger)width height:(NSUInteger)height
                                                   inputWidth:(NSUInteger)inputWidth inputHeight:(NSUInteger)inputHeight;
- (id<NVGDenoisedScaler>)nvg_newDenoisedScalerWithInputWidth:(NSUInteger)inputWidth inputHeight:(NSUInteger)inputHeight
                                                outputWidth:(NSUInteger)outputWidth outputHeight:(NSUInteger)outputHeight;
@end
#endif
