/* SPDX-License-Identifier: GPL-3.0-only */
/* NVGMetal frontal, ray tracing package (NVGMTLRayTracing.m): what the other files of the frontal need of it. */
#ifndef NVGMTL_RAYTRACING_H
#define NVGMTL_RAYTRACING_H
#import "NVGMTLInternal.h"
#include "nvg_rt.h"
#include "nvg_exec.h"

@interface NVGMTLAccelerationStructure : NSObject <MTLAccelerationStructure>
- (instancetype)initWithDevice:(NVGMTLDevice *)device as:(struct nvg_as *)as;
- (struct nvg_as *)core;
- (uint64_t)nvgRid;
- (void)setNvgPlace:(id<MTLBuffer>)place;   /* made by a heap: the buffer that charges it */
@end

@interface NVGMTLAccelerationStructureCommandEncoder : NSObject <MTLAccelerationStructureCommandEncoder>
- (instancetype)initWithCommandBuffer:(NVGMTLCommandBuffer *)cb;
- (struct nvg_cmd *)core;
- (NVGMTLCommandBuffer *)nvgCommandBuffer;
@end

/* the core structure of an MTLAccelerationStructure, NULL for any other object */
struct nvg_as *NVGMTLAccelerationStructureCore(id as);
#endif
