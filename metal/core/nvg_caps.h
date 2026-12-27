/* SPDX-License-Identifier: GPL-3.0-only */
/* nvg_caps: what NVGMetal's MTLDevice announces (package P6). Every answer comes from two places and needs both:
 *   - the claim table metal/caps/nvgmetal-caps.json (nvg_caps_claims.h, written by gen_claims.py): a claim is ON only
 *     after its test passed with NVGMetal on the RTX and the table names that run; PENDING and OFF answer NO;
 *   - the driver gate here, on nvg_device_caps: what the VkDevice that NVGMetal created really has.
 * A claim also needs the claims it lists in 'needs' (Mac2 needs Common3 and BC, Common3 needs indirect command buffers
 * encoded by the CPU and by the GPU: ICB and ICB_GPU). Apple GPU families are never
 * claimed, ASTC is absent from the GPU and answers NO whatever the table says, Metal3 answers NO while nvg_device does
 * not enable VK_EXT_mesh_shader. Limits (maxBufferLength) are not claims: they are the driver's numbers.
 *
 * A validation run may need a pending claim answered to run its test at all (MetalTest gates tests by family). The
 * frontal then reads NVGMETAL_PROBE_CLAIMS (comma-separated ids, nvg_claims_probe) for that process only and logs it;
 * OFF claims are never probed and the driver gate still applies. Nothing else turns a claim on. */
#ifndef NVG_CAPS_H
#define NVG_CAPS_H
#include <stddef.h>
#include <stdint.h>
#include "nvg_caps_claims.h"
#include "nvg_device.h"

#define NVG_CLAIM_PROBE 3   /* a pending claim a validation run named: answered like ON in that process only */

struct nvg_claims {
    int state[NVG_CLAIM_COUNT];   /* enum nvg_claim_state, or NVG_CLAIM_PROBE */
};
/* The table's states, as gen_claims.py wrote them. */
void nvg_claims_default(struct nvg_claims *k);
/* Marks the pending claims named in list (ids of nvg_caps_claims.h, comma-separated, NULL or "" for none) as probed.
 * Unknown ids and claims that are not pending are refused. Returns the number probed; log receives one line per id. */
int nvg_claims_probe(struct nvg_claims *k, const char *list, char *log, size_t log_len);
/* The row of a claim (id, Metal name, test, evidence) or NULL. */
const struct nvg_claim_row *nvg_claim_row(int id);

/* 1 when the claim is announced: its state is ON (or probed), every claim it needs passes, and the driver gate passes.
 * Otherwise 0 and why says the first reason. */
int nvg_caps_claim(const struct nvg_device_caps *c, const struct nvg_claims *k, int id, char *why, size_t why_len);

/* MTLGPUFamily values (Metal's enum; this file does not include Metal) */
enum {
    NVG_MTL_FAMILY_APPLE1 = 1001, NVG_MTL_FAMILY_MAC1 = 2001, NVG_MTL_FAMILY_MAC2 = 2002,
    NVG_MTL_FAMILY_COMMON1 = 3001, NVG_MTL_FAMILY_COMMON2 = 3002, NVG_MTL_FAMILY_COMMON3 = 3003,
    NVG_MTL_FAMILY_MAC_CATALYST1 = 4001, NVG_MTL_FAMILY_MAC_CATALYST2 = 4002,
    NVG_MTL_FAMILY_METAL3 = 5001, NVG_MTL_FAMILY_METAL4 = 5002
};
/* supportsFamily: Common1-3, Mac2 (also answered for Mac1 and MacCatalyst1/2, which a Mac2 device reports), Metal3;
 * any other family (Apple*, Metal4, unknown) is NO. */
int nvg_caps_supports_family(const struct nvg_device_caps *c, const struct nvg_claims *k, int64_t family);
/* supportsFeatureSet: (MTLFeatureSet, deprecated but still asked, e.g. by Unity): the macOS feature sets as the families
 * they became: macOS_GPUFamily1_v1-v4 (10000, 10001, 10003, 10004) and macOS_GPUFamily2_v1 (10005) = Mac2's claim,
 * macOS_ReadWriteTextureTier2 (10002) = readWriteTextureSupport Tier2; iOS and tvOS sets and unknown values NO. */
int nvg_caps_supports_feature_set(const struct nvg_device_caps *c, const struct nvg_claims *k, int64_t feature_set);
/* argumentBuffersSupport: MTLArgumentBuffersTier1 (0) or Tier2 (1). Tier 1 is Metal's floor. */
int nvg_caps_argument_buffers_tier(const struct nvg_device_caps *c, const struct nvg_claims *k);
/* readWriteTextureSupport: MTLReadWriteTextureTierNone (0), Tier1 (1) or Tier2 (2). */
int nvg_caps_read_write_texture_tier(const struct nvg_device_caps *c, const struct nvg_claims *k);
/* supportsTextureSampleCount: 1 always (when the driver has it), 2/4/8 by claim and the driver's sample counts for
 * color, depth and stencil attachments and sampled color and depth images; anything else NO. */
int nvg_caps_supports_sample_count(const struct nvg_device_caps *c, const struct nvg_claims *k, uint64_t n);
int nvg_caps_supports_bc(const struct nvg_device_caps *c, const struct nvg_claims *k);
int nvg_caps_supports_astc(const struct nvg_device_caps *c, const struct nvg_claims *k);   /* 0: no ASTC decoder */
/* maxBufferLength: the largest buffer nvg_buffer_create can make in every storage mode: the least of the driver's
 * maxBufferSize, maxMemoryAllocationSize and the heaps of the Private and Shared buffer types (0 when unknown). */
uint64_t nvg_caps_max_buffer_length(const struct nvg_device_caps *c);
/* One line per claim ("FAMILY_MAC2 NO: pending ...") and the limits, for the device's log and the tests. */
void nvg_caps_report(const struct nvg_device_caps *c, const struct nvg_claims *k, char *out, size_t out_len);

#endif
