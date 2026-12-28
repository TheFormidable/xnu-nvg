/* SPDX-License-Identifier: GPL-3.0-only */
/* NVGMetal frontal, package P6 "capacidades": what the MTLDevice announces about families, tiers, sample counts,
 * compressed formats and buffer length. Every answer is nvg_caps (metal/core/nvg_caps.h): the claim table
 * metal/caps/nvgmetal-caps.json (ON only after a GPU run with NVGMetal on the RTX) AND the driver gate on
 * nvg_device_caps. These selectors live only here; metal/caps/check_frontal_caps.py fails the build's host test if
 * another file answers them or a capability selector anywhere answers YES without nvg_caps or a reviewed reason.
 *
 * A validation run that needs a pending claim answered (MetalTest gates tests by family) names it in
 * NVGMETAL_PROBE_CLAIMS for its own process, or, for WindowServer in a K1 validation boot, in the bundle's
 * Resources/probe-claims.txt (one id per line; only a validation install puts it there). The device's log says so,
 * per process. OFF claims (ASTC...) are never probed; the driver gate still applies. */
#import "NVGMTLInternal.h"
#import "NVGMTLMetal4.h"
#include <stdlib.h>
#include <string.h>
#include "nvg_caps.h"
#include "nvg_texture_fmt.h"
#include "nvg_device.h"

/* the process's claims: the table's, plus the probes of a validation run (read once) */
static const struct nvg_claims *claims(void)
{
    static struct nvg_claims k;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        nvg_claims_default(&k);
        /* the process's environment, or (for processes nobody launches by hand, WindowServer in a K1 validation boot)
         * Resources/probe-claims.txt, which only a validation install puts in the bundle */
        NSString *f = [[NSBundle bundleForClass:[NVGMTLDevice class]] pathForResource:@"probe-claims" ofType:@"txt"];
        NSString *fromFile = f ? [NSString stringWithContentsOfFile:f encoding:NSUTF8StringEncoding error:NULL] : nil;
        const char *lists[2] = { getenv("NVGMETAL_PROBE_CLAIMS"),
                                 [[fromFile stringByReplacingOccurrencesOfString:@"\n" withString:@","] UTF8String] };
        for (int i = 0; i < 2; i++) {
            if (!lists[i] || !*lists[i]) continue;
            char log[2048];
            nvg_claims_probe(&k, lists[i], log, sizeof log);
            char *sp = NULL;
            for (char *line = strtok_r(log, "\n", &sp); line; line = strtok_r(NULL, "\n", &sp))
                NVGMTLLog("caps: %s (%s)", line, i ? "Resources/probe-claims.txt" : "NVGMETAL_PROBE_CLAIMS");
        }
    });
    return &k;
}

/* D8: what the compositor asks. In WindowServer (NVGMTLIsCompositor) each capability question is logged once per
 * argument with the answer given, so the K1 boot that runs WindowServer on NVGMetal shows which answers it read:
 *   log show --last boot --predicate 'process == "WindowServer" AND eventMessage CONTAINS "NVGMetal: ws caps"' */
static long long ws(const char *sel, long long arg, long long answer)
{
    if (!NVGMTLIsCompositor()) return answer;
    static NSMutableSet<NSString *> *seen;
    static dispatch_once_t once;
    dispatch_once(&once, ^{ seen = [NSMutableSet new]; });
    NSString *key = [NSString stringWithFormat:@"%s(%lld)", sel, arg];
    BOOL first = NO;
    @synchronized (seen) { if (seen.count < 1024 && ![seen containsObject:key]) { [seen addObject:key]; first = YES; } }
    if (first) NVGMTLLog("ws caps %s = %lld", key.UTF8String, answer);
    return answer;
}

void NVGMTLCapsLog(NVGMTLDevice *device)
{
    char rep[4096];
    nvg_caps_report(device.nvgCaps, claims(), rep, sizeof rep);
    char *sp = NULL;
    for (char *line = strtok_r(rep, "\n", &sp); line; line = strtok_r(NULL, "\n", &sp)) NVGMTLLog("caps: %s", line);
}

@implementation NVGMTLDevice (Caps)
- (BOOL)supportsFamily:(MTLGPUFamily)family
{
    /* Metal 4 (docs/METAL4.md) is this frontal's layer over what Metal 3 needs: both, and it not switched off */
    if ((long long)family == NVG_MTL_FAMILY_METAL4)
        return (BOOL)ws("supportsFamily", (long long)family,
                        NVGMTLMetal4Enabled() && nvg_caps_supports_family(self.nvgCaps, claims(), NVG_MTL_FAMILY_METAL3));
    return (BOOL)ws("supportsFamily", (long long)family, nvg_caps_supports_family(self.nvgCaps, claims(), (int64_t)family));
}
/* setSamplePositions:count: beyond the standard positions, on VK_EXT_sample_locations (M9) */
- (BOOL)areProgrammableSamplePositionsSupported
{
    return (BOOL)ws("areProgrammableSamplePositionsSupported", 0, nvg_caps_claim(self.nvgCaps, claims(), NVG_CLAIM_SAMPLE_POSITIONS, NULL, 0));
}
/* [[raster_order_group(n)]] on NVIDIA's pixel-ordered fragment shader interlock (AIR S6, M42) */
- (BOOL)areRasterOrderGroupsSupported
{
    return (BOOL)ws("areRasterOrderGroupsSupported", 0, nvg_caps_claim(self.nvgCaps, claims(), NVG_CLAIM_RASTER_ORDER_GROUPS, NULL, 0));
}
/* [[barycentric_coord]] (centre, perspective or not) on VK_KHR_fragment_shader_barycentric (AIR S7) */
- (BOOL)supportsShaderBarycentricCoordinates
{
    return (BOOL)ws("supportsShaderBarycentricCoordinates", 0, nvg_caps_claim(self.nvgCaps, claims(), NVG_CLAIM_BARYCENTRICS, NULL, 0));
}
/* SEL-003: the older public spelling of the same question, the same claim */
- (BOOL)areBarycentricCoordsSupported
{
    return (BOOL)ws("areBarycentricCoordsSupported", 0, nvg_caps_claim(self.nvgCaps, claims(), NVG_CLAIM_BARYCENTRICS, NULL, 0));
}
/* M6: a dynamic library's functions are linked statically into each pipeline that imports from it (NVGMTLLinkFunction) */
- (BOOL)supportsDynamicLibraries
{
    return (BOOL)ws("supportsDynamicLibraries", 0, nvg_caps_claim(self.nvgCaps, claims(), NVG_CLAIM_DYNAMIC_LIBRARIES, NULL, 0));
}
/* M36: the claim and a device made with ray tracing (answered from the init-time caps: the query opens no lazy device) */
- (BOOL)supportsRaytracing
{
    return (BOOL)ws("supportsRaytracing", 0, nvg_caps_claim(self.nvgCaps, claims(), NVG_CLAIM_RAYTRACING, NULL, 0));
}
- (BOOL)supportsRaytracingFromRender
{
    return (BOOL)ws("supportsRaytracingFromRender", 0, nvg_caps_claim(self.nvgCaps, claims(), NVG_CLAIM_RAYTRACING, NULL, 0));
}
/* M5: calls through visible function tables (a switch over the pipeline's linked functions, air2nvvm) */
- (BOOL)supportsFunctionPointers
{
    return (BOOL)ws("supportsFunctionPointers", 0, nvg_caps_claim(self.nvgCaps, claims(), NVG_CLAIM_FUNCTION_POINTERS, NULL, 0));
}
- (BOOL)supportsFunctionPointersFromRender
{
    return (BOOL)ws("supportsFunctionPointersFromRender", 0, nvg_caps_claim(self.nvgCaps, claims(), NVG_CLAIM_FUNCTION_POINTERS_RENDER, NULL, 0));
}
/* M10: vertex amplification as multiview, up to the device's maxMultiviewViewCount */
- (BOOL)supportsVertexAmplificationCount:(NSUInteger)n
{
    const struct nvg_device_caps *cp = self.nvgCaps;
    return (BOOL)ws("supportsVertexAmplificationCount", (long long)n,
                    n == 1 || (n <= cp->multiview && nvg_caps_claim(cp, claims(), NVG_CLAIM_VERTEX_AMPLIFICATION, NULL, 0)));
}
- (BOOL)supportsRenderDynamicLibraries
{
    return (BOOL)ws("supportsRenderDynamicLibraries", 0, nvg_caps_claim(self.nvgCaps, claims(), NVG_CLAIM_DYNAMIC_LIBRARIES, NULL, 0));
}
- (MTLArgumentBuffersTier)argumentBuffersSupport
{
    int t2 = nvg_caps_argument_buffers_tier(self.nvgCaps, claims());
    return (MTLArgumentBuffersTier)ws("argumentBuffersSupport", 0, t2 ? MTLArgumentBuffersTier2 : MTLArgumentBuffersTier1);
}
- (MTLReadWriteTextureTier)readWriteTextureSupport
{
    MTLReadWriteTextureTier t;
    switch (nvg_caps_read_write_texture_tier(self.nvgCaps, claims())) {
    case 2: t = MTLReadWriteTextureTier2; break;
    case 1: t = MTLReadWriteTextureTier1; break;
    default: t = MTLReadWriteTextureTierNone; break;
    }
    return (MTLReadWriteTextureTier)ws("readWriteTextureSupport", 0, t);
}
- (BOOL)supportsTextureSampleCount:(NSUInteger)n
{
    return (BOOL)ws("supportsTextureSampleCount", (long long)n, nvg_caps_supports_sample_count(self.nvgCaps, claims(), n));
}
/* MTLDeviceSPI (required since the device conforms to it, m3 8b8f74a): the same answer as supportsTextureSampleCount: */
- (BOOL)supportsSampleCount:(NSUInteger)n
{
    return (BOOL)ws("supportsSampleCount", (long long)n, nvg_caps_supports_sample_count(self.nvgCaps, claims(), n));
}
- (BOOL)supportsBCTextureCompression { return (BOOL)ws("supportsBCTextureCompression", 0, nvg_caps_supports_bc(self.nvgCaps, claims())); }
- (NSUInteger)maxBufferLength { return (NSUInteger)ws("maxBufferLength", 0, (long long)nvg_caps_max_buffer_length(self.nvgCaps)); }
/* package Angry Birds: what Unity asks besides the families. MTLFeatureSet is deprecated but still asked: answered as
 * the family or tier each macOS set became (nvg_caps_supports_feature_set), never more. */
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"   /* MTLFeatureSet: deprecated since macOS 13, still asked */
- (BOOL)supportsFeatureSet:(MTLFeatureSet)fs
{
    return (BOOL)ws("supportsFeatureSet", (long long)fs, nvg_caps_supports_feature_set(self.nvgCaps, claims(), (int64_t)fs));
}
#pragma clang diagnostic pop
/* no variable rate shading in nvg_render: no rasterization rate map is made (NVGMTLRender.m) */
- (BOOL)supportsRasterizationRateMapWithLayerCount:(NSUInteger)n { (void)n; return NO; }
/* sparse textures of Metal 3 (heaps of type sparse): none, so the queries without a page size answer no tile. The
 * queries with one serve Metal 4's placement sparse resources, whose 64 KiB pages the driver binds (nvg_psparse.h);
 * it has no 16 or 256 KiB pages. */
- (NSUInteger)sparseTileSizeInBytes { return 0; }
- (NSUInteger)sparseTileSizeInBytesForSparsePageSize:(MTLSparsePageSize)ps
{
    struct nvg_device *core = self.core;
    if (@available(macOS 13.0, *))
        if (ps == MTLSparsePageSize64 && core && nvg_device_caps(core)->sparse) return NVG_PSPARSE_TILE;
    return 0;
}
- (MTLSize)sparseTileSizeWithTextureType:(MTLTextureType)t pixelFormat:(MTLPixelFormat)f sampleCount:(NSUInteger)n
{
    (void)t; (void)f; (void)n;
    return MTLSizeMake(0, 0, 0);
}
- (MTLSize)sparseTileSizeWithTextureType:(MTLTextureType)t pixelFormat:(MTLPixelFormat)f sampleCount:(NSUInteger)n sparsePageSize:(MTLSparsePageSize)ps
{
    struct nvg_texfmt fmt;
    if (![self sparseTileSizeInBytesForSparsePageSize:ps] || n > 1 || t == MTLTextureType1D || t == MTLTextureType1DArray ||
        nvg_texfmt_get((uint32_t)f, &fmt) || (fmt.flags & (NVG_TEXFMT_DEPTH | NVG_TEXFMT_STENCIL | NVG_TEXFMT_Y422)))
        return MTLSizeMake(0, 0, 0);
    /* the driver's standard block shapes of a 64 KiB tile, by bytes per block */
    const unsigned b = fmt.bytes_per_block;
    const unsigned i = b == 1 ? 0 : b == 2 ? 1 : b == 4 ? 2 : b == 8 ? 3 : b == 16 ? 4 : 5;
    if (i > 4) return MTLSizeMake(0, 0, 0);
    static const unsigned flat[5][2] = { { 256, 256 }, { 256, 128 }, { 128, 128 }, { 128, 64 }, { 64, 64 } };
    static const unsigned cubic[5][3] = { { 64, 32, 32 }, { 32, 32, 32 }, { 32, 32, 16 }, { 32, 16, 16 }, { 16, 16, 16 } };
    if (t == MTLTextureType3D) return MTLSizeMake(cubic[i][0] * fmt.block_w, cubic[i][1] * fmt.block_h, cubic[i][2]);
    return MTLSizeMake(flat[i][0] * fmt.block_w, flat[i][1] * fmt.block_h, 1);
}
@end
