/* SPDX-License-Identifier: GPL-3.0-only */
/* NVGMetal frontal: Apple's OpenGL renderer on this device (NVGMTLGL.m) */
#import <Metal/Metal.h>
@class NVGMTLDevice;

/* YES for a function of Apple's GL renderer (GL IR, bitcodeType 1) */
BOOL NVGMTLGLIsAppleFunction(id f);
/* d itself when it has no GL function; else a copy whose GL functions are lowered to this device's (nil + error when
 * one cannot be) */
MTLRenderPipelineDescriptor *NVGMTLGLRewriteDescriptor(NVGMTLDevice *device, MTLRenderPipelineDescriptor *d, NSError **error);
/* YES when a function of the (rewritten) descriptor carries the GL plugin's return data */
BOOL NVGMTLGLHasReturnData(MTLRenderPipelineDescriptor *d);
/* the return data goes on the pipeline's reflection, where the renderer reads it */
void NVGMTLGLTagReflection(id reflection, MTLRenderPipelineDescriptor *d);
NSData *NVGMTLGLVertexReturnData(id reflection);
NSData *NVGMTLGLFragmentReturnData(id reflection);
