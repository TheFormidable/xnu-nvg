/* SPDX-License-Identifier: Apache-2.0 */
/* NVGMetal frontal, package P6 "capacidades": what the MTLDevice announces about families, tiers, sample counts,
 * compressed formats and buffer length. Every answer is nvg_caps (metal/core/nvg_caps.h): the claim table
 * metal/caps/nvgmetal-caps.json (ON only after a GPU run with NVGMetal on the RTX) AND the driver gate on
 * nvg_device_caps. These selectors live only here; metal/caps/check_frontal_caps.py fails the build's host test if
 * another file answers them or a capability selector anywhere answers YES without nvg_caps or a reviewed reason.
 *
 * A validation run that needs a pending claim answered (MetalTest gates tests by family) names it in
 * NVGMETAL_PROBE_CLAIMS for its own process; the device's log says so. OFF claims (ASTC...) are never probed. */
#import "NVGMTLInternal.h"
#include <stdlib.h>
#include <string.h>
#include "nvg_caps.h"

/* the process's claims: the table's, plus the probes of a validation run (read once) */
static const struct nvg_claims *claims(void)
{
    static struct nvg_claims k;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        nvg_claims_default(&k);
        const char *p = getenv("NVGMETAL_PROBE_CLAIMS");
        if (p && *p) {
            char log[2048];
            nvg_claims_probe(&k, p, log, sizeof log);
            char *sp = NULL;
            for (char *line = strtok_r(log, "\n", &sp); line; line = strtok_r(NULL, "\n", &sp)) NVGMTLLog("caps: %s", line);
        }
    });
    return &k;
}

void NVGMTLCapsLog(NVGMTLDevice *device)
{
    char rep[4096];
    nvg_caps_report(nvg_device_caps(device.core), claims(), rep, sizeof rep);
    char *sp = NULL;
    for (char *line = strtok_r(rep, "\n", &sp); line; line = strtok_r(NULL, "\n", &sp)) NVGMTLLog("caps: %s", line);
}

@implementation NVGMTLDevice (Caps)
- (BOOL)supportsFamily:(MTLGPUFamily)family { return nvg_caps_supports_family(nvg_device_caps(self.core), claims(), (int64_t)family); }
- (MTLArgumentBuffersTier)argumentBuffersSupport
{
    return nvg_caps_argument_buffers_tier(nvg_device_caps(self.core), claims()) ? MTLArgumentBuffersTier2 : MTLArgumentBuffersTier1;
}
- (MTLReadWriteTextureTier)readWriteTextureSupport
{
    switch (nvg_caps_read_write_texture_tier(nvg_device_caps(self.core), claims())) {
    case 2: return MTLReadWriteTextureTier2;
    case 1: return MTLReadWriteTextureTier1;
    default: return MTLReadWriteTextureTierNone;
    }
}
- (BOOL)supportsTextureSampleCount:(NSUInteger)n { return nvg_caps_supports_sample_count(nvg_device_caps(self.core), claims(), n); }
- (BOOL)supportsBCTextureCompression { return nvg_caps_supports_bc(nvg_device_caps(self.core), claims()); }
- (NSUInteger)maxBufferLength { return (NSUInteger)nvg_caps_max_buffer_length(nvg_device_caps(self.core)); }
@end
