/* SPDX-License-Identifier: GPL-3.0-only */
/* NVGMetal frontal: the required methods of Metal's MTLDeviceSPI that neither NVGMTLDevice nor Metal's base classes
 * (MTLIOAccelDevice, _MTLDevice) answer. NVGMTLDevice conforms to MTLDeviceSPI because MTLAddDevice asserts it (19th
 * K1, NVGMTLDevice.m +load); code that trusts the conformance may call any of its required methods, and a missing one
 * is an "unrecognized selector" crash. Census of the gap: archived on the Mac; the former local lab path is unavailable
 * (static, macOS 25G342): 10 required methods missing, none of them called on the device by WindowServer, SkyLight,
 * QuartzCore, AppKit, CoreImage, MetalKit or CoreGraphics.
 *
 * Every answer here is honest or a refusal: what NVGMetal cannot do returns nil (or 0) with its reason logged once per
 * process, never an object that pretends. supportsSampleCount: is a capability and lives in NVGMTLCaps.m (P6). */
#import "NVGMTLInternal.h"
#import <objc/runtime.h>

#define LOG_ONCE(...)                                         \
    do {                                                      \
        static dispatch_once_t once_;                         \
        dispatch_once(&once_, ^{ NVGMTLLog(__VA_ARGS__); });  \
    } while (0)

static char nvg_assertions_key;

@implementation NVGMTLDevice (SPI)

/* MTLFPConfig of each precision. No bit is announced: what float behaviour NVGMetal's shaders get (denormals, inf/nan,
 * rounding, fma) is the AIR -> NVVM -> NVIDIA compiler's, and none of it has been validated on the RTX against Metal's
 * precision rules. 0 says nothing is guaranteed; a bit turns on only with a GPU run, like a claim of
 * metal/caps/nvgmetal-caps.json. Nothing in the WindowServer path reads these (spi_gap.txt). */
- (unsigned long long)singleFPConfig { LOG_ONCE("singleFPConfig: 0, no float behaviour validated on the GPU yet"); return 0; }
- (unsigned long long)halfFPConfig { LOG_ONCE("halfFPConfig: 0, no float behaviour validated on the GPU yet"); return 0; }
- (unsigned long long)doubleFPConfig { LOG_ONCE("doubleFPConfig: 0, no float behaviour validated on the GPU yet"); return 0; }

/* Metal's API assertions (a debug switch): NVGMetal keeps the value it is given and checks the same either way; its
 * validations are never turned off. Default NO, as on a device without Metal's debug layer. */
- (BOOL)metalAssertionsEnabled { return [objc_getAssociatedObject(self, &nvg_assertions_key) boolValue]; }
- (void)setMetalAssertionsEnabled:(BOOL)on
{
    objc_setAssociatedObject(self, &nvg_assertions_key, on ? @YES : nil, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
}

/* the older spelling of the ICB constructor: the same buffer as the public one (NVGMTLIndirect.m) */
- (id<MTLIndirectCommandBuffer>)newIndirectCommandBufferWithDescriptor:(MTLIndirectCommandBufferDescriptor *)d
                                                              maxCount:(NSUInteger)n options:(MTLResourceOptions)o
{
    return [self newIndirectCommandBufferWithDescriptor:d maxCommandCount:n options:o];
}

/* encoders that write an ICB from a buffer the GPU fills: GPU encoding is phase 2 of the ICB package (claim ICB_GPU,
 * VK_EXT_device_generated_commands), not done */
- (id)newIndirectComputeCommandEncoderWithBuffer:(id<MTLBuffer>)buffer
{
    (void)buffer;
    LOG_ONCE("newIndirectComputeCommandEncoderWithBuffer: refused, ICBs encoded by the GPU are not supported (claim ICB_GPU pending)");
    return nil;
}
- (id)newIndirectRenderCommandEncoderWithBuffer:(id<MTLBuffer>)buffer
{
    (void)buffer;
    LOG_ONCE("newIndirectRenderCommandEncoderWithBuffer: refused, ICBs encoded by the GPU are not supported (claim ICB_GPU pending)");
    return nil;
}

/* function tables: supportsFunctionPointers and supportsRaytracing are NO (NVGMTLArguments.m). The intersection table
 * is overridden too: MTLIOAccelDevice's inherited version calls newVisibleFunctionTableWithDescriptor:. */
- (id<MTLVisibleFunctionTable>)newVisibleFunctionTableWithDescriptor:(MTLVisibleFunctionTableDescriptor *)d
{
    (void)d;
    LOG_ONCE("newVisibleFunctionTableWithDescriptor: refused, function pointers are not supported (supportsFunctionPointers NO)");
    return nil;
}
- (id<MTLIntersectionFunctionTable>)newIntersectionFunctionTableWithDescriptor:(MTLIntersectionFunctionTableDescriptor *)d
{
    (void)d;
    LOG_ONCE("newIntersectionFunctionTableWithDescriptor: refused, ray tracing is not supported (supportsRaytracing NO)");
    return nil;
}

@end
