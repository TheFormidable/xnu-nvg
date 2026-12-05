/* SPDX-License-Identifier: Apache-2.0 */
/* NVGMetal frontal, package "render": render pipelines, depth-stencil state, render passes and the render encoder.
 * This file belongs to that package (NVGMTLInternal.h). What is here now is what M3 answered before the package began:
 * refusals that fail visibly and capability answers that promise nothing. */
#import "NVGMTLInternal.h"

@implementation NVGMTLDevice (Render)
- (BOOL)supportsPullModelInterpolation { return NO; }
- (BOOL)supportsShaderBarycentricCoordinates { return NO; }
- (BOOL)areProgrammableSamplePositionsSupported { return NO; }
- (BOOL)areRasterOrderGroupsSupported { return NO; }
- (BOOL)supportsVertexAmplificationCount:(NSUInteger)n { return n == 1; }
@end

@implementation NVGMTLCommandBuffer (Render)
- (id<MTLRenderCommandEncoder>)renderCommandEncoderWithDescriptor:(MTLRenderPassDescriptor *)d
{
    (void)d;
    [self failEncoding:NVGMTLError(MTLCommandBufferErrorNotPermitted, @"render encoders are not supported yet (F2)")];
    return nil;
}
@end
