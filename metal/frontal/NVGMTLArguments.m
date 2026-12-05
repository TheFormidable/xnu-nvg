/* SPDX-License-Identifier: Apache-2.0 */
/* NVGMetal frontal, package "argumentos": argument buffers, indirect command buffers and indirect work, no-copy buffers, function and pipeline reflection.
 * This file belongs to that package (NVGMTLInternal.h). What is here now is what M3 answered before the package began:
 * refusals that fail visibly and capability answers that promise nothing. */
#import "NVGMTLInternal.h"

@implementation NVGMTLDevice (Arguments)
/* argumentBuffersSupport: package P6, NVGMTLCaps.m (Tier 2 once the claim ARGBUF_TIER2 has its GPU run) */
- (BOOL)supportsDynamicLibraries { return NO; }
- (BOOL)supportsRenderDynamicLibraries { return NO; }
- (BOOL)supportsFunctionPointers { return NO; }
- (BOOL)supportsFunctionPointersFromRender { return NO; }
- (BOOL)supportsRaytracing { return NO; }
- (BOOL)supportsRaytracingFromRender { return NO; }
- (BOOL)supportsPrimitiveMotionBlur { return NO; }
- (id)targetDeviceArchitecture { return nil; }   /* binary archives are not offered */
- (id<MTLBuffer>)newBufferWithBytesNoCopy:(void *)p length:(NSUInteger)length options:(MTLResourceOptions)options
                              deallocator:(void (^)(void *, NSUInteger))deallocator
{
    (void)p; (void)options; (void)deallocator;
    NVGMTLLog("newBufferWithBytesNoCopy (%lu bytes) is not supported yet (needs host memory import)", (unsigned long)length);
    return nil;
}
@end

@implementation NVGMTLComputeCommandEncoder (Arguments)
- (void)dispatchThreadgroupsWithIndirectBuffer:(id<MTLBuffer>)b indirectBufferOffset:(NSUInteger)o threadsPerThreadgroup:(MTLSize)tg
{
    (void)b; (void)o; (void)tg;
    NVGMTLLog("indirect dispatch is not supported yet");
}
@end
