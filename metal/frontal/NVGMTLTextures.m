/* SPDX-License-Identifier: Apache-2.0 */
/* NVGMetal frontal, package "texturas": textures, samplers, heaps, texture blits and the compute encoder's textures and samplers.
 * This file belongs to that package (NVGMTLInternal.h). What is here now is what M3 answered before the package began:
 * refusals that fail visibly and capability answers that promise nothing. */
#import "NVGMTLInternal.h"

@implementation NVGMTLDevice (Textures)
- (MTLReadWriteTextureTier)readWriteTextureSupport { return MTLReadWriteTextureTierNone; }   /* textures: F2 */
- (BOOL)supportsBCTextureCompression { return NO; }
- (BOOL)supports32BitFloatFiltering { return NO; }
- (BOOL)supports32BitMSAA { return NO; }
- (BOOL)supportsQueryTextureLOD { return NO; }
- (BOOL)isDepth24Stencil8PixelFormatSupported { return NO; }
- (BOOL)supportsTextureSampleCount:(NSUInteger)n { return n == 1; }
- (NSUInteger)maxTextureLayers { return nvg_device_caps(self.core)->props.limits.maxImageArrayLayers; }
@end

@implementation NVGMTLComputeCommandEncoder (Textures)
- (void)setTexture:(id<MTLTexture>)texture atIndex:(NSUInteger)index
{
    (void)texture;
    NVGMTLLog("compute textures are not supported yet (index %lu)", (unsigned long)index);
}
- (void)setSamplerState:(id<MTLSamplerState>)sampler atIndex:(NSUInteger)index
{
    (void)sampler;
    NVGMTLLog("samplers are not supported yet (index %lu)", (unsigned long)index);
}
@end

@implementation NVGMTLBuffer (Textures)
- (id<MTLTexture>)newTextureWithDescriptor:(MTLTextureDescriptor *)d offset:(NSUInteger)o bytesPerRow:(NSUInteger)bpr
{
    (void)d; (void)o; (void)bpr;
    NVGMTLLog("buffer textures are not supported yet (F2)");
    return nil;
}
@end
