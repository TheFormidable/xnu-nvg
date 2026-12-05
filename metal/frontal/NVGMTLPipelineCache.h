/* SPDX-License-Identifier: Apache-2.0 */
/* NVGMetal frontal, package 7 "caché de pipelines" (NVGMTLPipelineCache.m): the app's pipeline cache, MTLBinaryArchive,
 * pipeline creation with completion handlers, and the refusals of what links code across libraries (dynamic libraries,
 * linked and binary functions, stitched libraries). The cache itself is C: metal/shader/nvg_shader_cache.h. */
#ifndef NVGMTL_PIPELINE_CACHE_H
#define NVGMTL_PIPELINE_CACHE_H
#import "NVGMTLInternal.h"
#include "nvg_shader_cache.h"

/* The device's app cache: per app (bundle identifier, else the process name) under the user's cache directory, for the
 * identity of this NVGMetal binary, its resources (templates, dp_templates, compute_layout; each may be nil) and the
 * device's GPU and driver. NULL when it cannot be made (the reason is logged): pipelines are then compiled every time,
 * nothing else changes. *identity is set whenever the identity could be computed (archives need it). */
struct nvg_shader_cache *NVGMTLAppCacheOpen(struct nvg_device *core, NSString *templates, NSString *dp_templates,
                                            NSString *compute_layout, struct nvg_sc_id *identity, BOOL *has_identity);

/* The pipeline's binary archives for the stages compiled on this thread between Begin and End (nvg_shader_scope).
 * NO with *error when an archive is not one of this device's. Always pair a YES with End. */
typedef struct {
    struct nvg_shader_scope sc;
    struct nvg_shader_cache **arr;
} NVGMTLArchiveScope;
BOOL NVGMTLArchiveScopeBegin(NVGMTLArchiveScope *s, id<MTLDevice> device, NSArray<id<MTLBinaryArchive>> *archives,
                             MTLPipelineOption options, NSError **error);
void NVGMTLArchiveScopeEnd(NVGMTLArchiveScope *s);

/* Pipeline creation with a completion handler: the work runs on NVGMetal's compile queue (serial: the compiler is one
 * per process, NVGMTLCompileLock), the handler on a global queue, so a handler that waits for another creation does
 * not wait for itself. */
void NVGMTLCompileAsync(dispatch_block_t work);
void NVGMTLDeliver(dispatch_block_t handler);

/* nil, or why the descriptor asks for code linked from elsewhere, which NVGMetal does not offer (no function pointers,
 * no dynamic libraries: supportsFunctionPointers and supportsDynamicLibraries answer NO) */
NSString *NVGMTLComputeLinkingRefusal(MTLComputePipelineDescriptor *d);
NSString *NVGMTLRenderLinkingRefusal(MTLRenderPipelineDescriptor *d);
NSString *NVGMTLCompileOptionsRefusal(MTLCompileOptions *o);

@interface NVGMTLBinaryArchive : NSObject <MTLBinaryArchive>
- (struct nvg_shader_cache *)core;
@end
#endif
