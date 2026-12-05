/* SPDX-License-Identifier: Apache-2.0 */
/* NVGMetal frontal, package "presentación": IOSurface-backed textures, drawables and presentDrawable (with NVGAccelerator's surfaces and holds).
 * This file belongs to that package (NVGMTLInternal.h). What is here now is what M3 answered before the package began:
 * refusals that fail visibly and capability answers that promise nothing. */
#import "NVGMTLInternal.h"

@implementation NVGMTLCommandBuffer (Present)
- (void)presentDrawable:(id<MTLDrawable>)d { (void)d; [self failEncoding:NVGMTLError(MTLCommandBufferErrorNotPermitted, @"presentation is not supported yet (F3)")]; }
@end
