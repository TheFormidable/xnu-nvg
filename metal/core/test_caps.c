/* SPDX-License-Identifier: GPL-3.0-only */
/* Package P6 (capabilities): nothing NVGMetal announces is invented.
 *   1. The table as shipped: a claim answers YES only when the table says ON with an evidence run. Today none is ON,
 *      so every family, Tier 2, read-write textures, MSAA 2/4/8 and BC answer NO on a device that has everything.
 *   2. Every claim forced ON: each still needs the driver (a device missing one feature loses that answer and every
 *      claim that needs it), Apple families, Metal 4 and Metal 3 (no mesh shaders in nvg_device) stay NO, ASTC stays NO.
 *   3. Random tables and devices: YES implies ON (or probed), YES implies every needed claim YES, ASTC and Apple never.
 *   4. Probes: only pending claims, unknown and OFF ids refused.
 *   5. maxBufferLength is the least of the driver's numbers, 0 when one is missing.
 *   6. On a real Vulkan device (lavapipe, when installed): the caps nvg_device filled give the same NO answers, the
 *      announced maxBufferLength is a buffer the driver accepts, under the validation layer. */
#include "nvg_caps.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int checks, failures;
#define CHECK(c, ...) do { checks++; if (!(c)) { failures++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static const int64_t families[] = { 1001, 1002, 1003, 1004, 1005, 1006, 1007, 1008, 1009, 1010, 2001, 2002, 3001, 3002, 3003,
                                    4001, 4002, 5001, 5002, 0, -1, 9999 };
#define NFAM (sizeof families / sizeof families[0])

/* a device with every feature nvg_caps looks at */
static struct nvg_device_caps full_caps(void)
{
    struct nvg_device_caps c;
    memset(&c, 0, sizeof c);
    c.props.apiVersion = VK_API_VERSION_1_3;
    VkPhysicalDeviceLimits *l = &c.props.limits;
    const VkSampleCountFlags all = VK_SAMPLE_COUNT_1_BIT | VK_SAMPLE_COUNT_2_BIT | VK_SAMPLE_COUNT_4_BIT | VK_SAMPLE_COUNT_8_BIT;
    l->framebufferColorSampleCounts = l->framebufferDepthSampleCounts = l->framebufferStencilSampleCounts = all;
    l->sampledImageColorSampleCounts = l->sampledImageDepthSampleCounts = all;
    c.texture_bc = c.fragment_stores = c.vertex_stores = c.storage_read_without_format = c.storage_write_without_format = 1;
    c.draw_indirect_first_instance = 1;
    c.uab_sampled_images = c.uab_storage_images = c.uab_samplers = c.uab_resources = 1u << 20;
    c.max_buffer_size = 1ull << 40; c.max_allocation_size = 1ull << 36;
    c.private_heap_bytes = 8ull << 30; c.shared_heap_bytes = 1610612733ull;
    return c;
}

static void all_on(struct nvg_claims *k)
{
    for (int i = 0; i < NVG_CLAIM_COUNT; i++) k->state[i] = nvg_claim_row(i)->absent ? NVG_CLAIM_OFF : NVG_CLAIM_ON;
}

static void table_as_shipped(void)
{
    struct nvg_device_caps c = full_caps();
    struct nvg_claims k;
    nvg_claims_default(&k);
    for (int i = 0; i < NVG_CLAIM_COUNT; i++) {
        const struct nvg_claim_row *r = nvg_claim_row(i);
        char why[256];
        int yes = nvg_caps_claim(&c, &k, i, why, sizeof why);
        /* the generator's rows mirror check_caps.py: ON only with evidence, absent only OFF */
        CHECK(r->state != NVG_CLAIM_ON || r->evidence[0], "%s is ON without an evidence run", r->id);
        CHECK(!r->absent || r->state == NVG_CLAIM_OFF, "%s is absent but not OFF", r->id);
        CHECK(!yes || r->state == NVG_CLAIM_ON, "%s answered YES while the table says %d", r->id, r->state);
        CHECK(yes || why[0], "%s: NO without a reason", r->id);
    }
    /* ON in the shipped table, each with the GPU run that proved it (fails here the day another claim is validated:
     * update this list with that run). ICB: nvgm14-35, nvgmetal_icb 39/39 on the RTX 5050. RW_TEXTURE_TIER1/2:
     * nvgm14-44, nvgmetal_caps rw1 24/24 and rw2 78/78 on the RTX 5050. */
    CHECK(nvg_caps_claim(&c, &k, NVG_CLAIM_ICB, NULL, 0), "ICB (phase 1, CPU encoding) validated in nvgm14-35");
    CHECK(nvg_caps_claim(&c, &k, NVG_CLAIM_RW_TEXTURE_TIER1, NULL, 0) && nvg_caps_claim(&c, &k, NVG_CLAIM_RW_TEXTURE_TIER2, NULL, 0),
          "read-write textures tier 1 and 2 validated in nvgm14-44");
    /* FAMILY_COMMON1/2/3, FAMILY_MAC2, BC (ec4d5f4) and SAMPLES_4 (f6cdf5f): MetalTest tests-probe and raster_msaa in K1 0645 */
    static const int on_k1_0645[] = { NVG_CLAIM_FAMILY_COMMON1, NVG_CLAIM_FAMILY_COMMON2, NVG_CLAIM_FAMILY_COMMON3, NVG_CLAIM_FAMILY_MAC2,
                                      NVG_CLAIM_BC, NVG_CLAIM_SAMPLES_4 };
    for (unsigned j = 0; j < sizeof on_k1_0645 / sizeof *on_k1_0645; j++)
        CHECK(nvg_caps_claim(&c, &k, on_k1_0645[j], NULL, 0), "%s validated in K1 0645", nvg_claim_row(on_k1_0645[j])->id);
    /* BARYCENTRICS: vissum ronda 12 (15-dic), nvgmetal_render barycentrics 0/4096 on the RTX 5050 */
    {
        struct nvg_device_caps bc = c;
        bc.barycentrics = 1;
        CHECK(nvg_caps_claim(&bc, &k, NVG_CLAIM_BARYCENTRICS, NULL, 0), "BARYCENTRICS validated in vissum ronda 12");
        bc.barycentrics = 0;
        CHECK(!nvg_caps_claim(&bc, &k, NVG_CLAIM_BARYCENTRICS, NULL, 0), "BARYCENTRICS follows the driver's extension");
    }
    /* FUNCTION_POINTERS: vissum rondas 17 y 18 (15-dic), nvgmetal_compute vft 0/300 */
    CHECK(nvg_caps_claim(&c, &k, NVG_CLAIM_FUNCTION_POINTERS, NULL, 0), "FUNCTION_POINTERS validated in vissum rondas 17-18");
    /* RASTER_ORDER_GROUPS: nvgmetal_render rog 0/4096 and rogbuf 0/4096 (20-dic, k1-results/rogbuf2-20261220) */
    {
        struct nvg_device_caps rc = c;
        rc.fs_interlock = 1; rc.fragment_stores = 1;
        CHECK(nvg_caps_claim(&rc, &k, NVG_CLAIM_RASTER_ORDER_GROUPS, NULL, 0), "RASTER_ORDER_GROUPS validated by rog/rogbuf");
        rc.fs_interlock = 0;
        CHECK(!nvg_caps_claim(&rc, &k, NVG_CLAIM_RASTER_ORDER_GROUPS, NULL, 0), "RASTER_ORDER_GROUPS follows the driver's interlock");
    }
    /* FUNCTION_POINTERS_RENDER: vftrender 0/8192 (19-dic, k1-results/vftrender-20261219-1749) */
    CHECK(nvg_caps_claim(&c, &k, NVG_CLAIM_FUNCTION_POINTERS_RENDER, NULL, 0), "FUNCTION_POINTERS_RENDER validated by vftrender");
    /* final42 (19-dic, k1-results/final42-20261219-001303): msaa-2 / msaa-8 PASS, amplification 0/8192, sample-positions 0/320
     * and dylib 0/256 on the RTX 5050; each still follows its driver gate */
    static const int on_final42[] = { NVG_CLAIM_SAMPLES_2, NVG_CLAIM_SAMPLES_8, NVG_CLAIM_VERTEX_AMPLIFICATION,
                                      NVG_CLAIM_SAMPLE_POSITIONS, NVG_CLAIM_DYNAMIC_LIBRARIES,
                                      /* m37 (19-dic, k1-results/m37-20261219-154831): MetalTest argument_buffer_texture_sampler and mesh_shader */
                                      NVG_CLAIM_ARGBUF_TIER2, NVG_CLAIM_FAMILY_METAL3 };
    for (unsigned j = 0; j < sizeof on_final42 / sizeof *on_final42; j++)
        CHECK(nvg_claim_row(on_final42[j])->state == NVG_CLAIM_ON, "%s validated in final42", nvg_claim_row(on_final42[j])->id);
    /* M36 (22-dic, k1-results/m36-gate-20261222): nvgmetal_rt 58/58; follows its driver gate */
    CHECK(nvg_claim_row(NVG_CLAIM_RAYTRACING)->state == NVG_CLAIM_ON, "RAYTRACING validated by nvgmetal_rt");
    for (int i = 0; i < NVG_CLAIM_COUNT; i++) {
        int listed = i == NVG_CLAIM_ICB || i == NVG_CLAIM_RW_TEXTURE_TIER1 || i == NVG_CLAIM_RW_TEXTURE_TIER2 || i == NVG_CLAIM_BARYCENTRICS ||
                     i == NVG_CLAIM_FUNCTION_POINTERS || i == NVG_CLAIM_FUNCTION_POINTERS_RENDER || i == NVG_CLAIM_RASTER_ORDER_GROUPS || i == NVG_CLAIM_ICB_GPU ||
                     i == NVG_CLAIM_RAYTRACING;
        for (unsigned j = 0; j < sizeof on_k1_0645 / sizeof *on_k1_0645; j++) listed |= i == on_k1_0645[j];
        for (unsigned j = 0; j < sizeof on_final42 / sizeof *on_final42; j++) listed |= i == on_final42[j];
        CHECK(listed || nvg_claim_row(i)->state != NVG_CLAIM_ON, "%s is ON: add its run here", nvg_claim_row(i)->id);
    }
    CHECK(nvg_caps_read_write_texture_tier(&c, &k) == 2, "readWriteTextureSupport Tier2 (nvgm14-44)");
    CHECK(nvg_caps_supports_feature_set(&c, &k, 10002), "macOS_ReadWriteTextureTier2 follows the tier 2 claim");
    /* tier 2 still follows the driver gate: without storage read/write without format it is None */
    {
        struct nvg_device_caps nf = c;
        nf.storage_read_without_format = 0;
        CHECK(nvg_caps_read_write_texture_tier(&nf, &k) == 0 && !nvg_caps_supports_feature_set(&nf, &k, 10002),
              "read-write tier without the driver features");
    }
    /* the families those claims make (Apple1-9 and Metal3 stay NO) */
    CHECK(nvg_caps_supports_family(&c, &k, NVG_MTL_FAMILY_COMMON3) && nvg_caps_supports_family(&c, &k, NVG_MTL_FAMILY_MAC2),
          "Common3 and Mac2 (K1 0645)");
    CHECK(!nvg_caps_supports_family(&c, &k, NVG_MTL_FAMILY_METAL3), "Metal3 before object functions");
    /* the macOS feature sets follow Mac2 (K1 0645); none answers YES without it */
    {
        struct nvg_claims k0 = k;
        k0.state[NVG_CLAIM_FAMILY_MAC2] = NVG_CLAIM_PENDING;
        for (int64_t f = 10000; f <= 10005; f++)
            if (f != 10002) CHECK(!nvg_caps_supports_feature_set(&c, &k0, f), "feature set %lld without Mac2", (long long)f);
    }
    CHECK(nvg_caps_argument_buffers_tier(&c, &k) == ((c.uab_sampled_images && c.uab_storage_images && c.uab_samplers) ? 1 : 0),
          "argument buffers Tier 2 follows the update-after-bind gate (m37)");
    CHECK(nvg_caps_supports_sample_count(&c, &k, 1), "sample count 1");
    for (uint64_t n = 0; n <= 64; n++)
        if (n != 1 && n != 2 && n != 4 && n != 8)
            CHECK(!nvg_caps_supports_sample_count(&c, &k, n), "sample count %llu announced", (unsigned long long)n);
    CHECK(nvg_caps_supports_bc(&c, &k), "BC (K1 0645)");
    CHECK(!nvg_caps_supports_astc(&c, &k), "ASTC");
    char why[256];
    CHECK(nvg_caps_claim(&c, &k, NVG_CLAIM_FAMILY_METAL3, why, sizeof why) == (c.mesh_layout && c.task_stage), "Metal3 follows the mesh and task stages: %s", why);
    /* GPU encoding of ICBs (phase 2): icbgpu and nvgmetal_icb gpu-range on the RTX 5050 (20-dic, k1-results/icbrange-20261220) */
    CHECK(nvg_caps_claim(&c, &k, NVG_CLAIM_ICB_GPU, NULL, 0), "ICB_GPU validated by icbgpu");
}

static void forced_on(void)
{
    struct nvg_device_caps c = full_caps();
    struct nvg_claims k;
    all_on(&k);
    char why[256];
    CHECK(nvg_caps_supports_family(&c, &k, NVG_MTL_FAMILY_COMMON1) && nvg_caps_supports_family(&c, &k, NVG_MTL_FAMILY_COMMON2),
          "Common1 and Common2 with every claim on");
    CHECK(nvg_caps_supports_family(&c, &k, NVG_MTL_FAMILY_COMMON3) && nvg_caps_supports_family(&c, &k, NVG_MTL_FAMILY_MAC2) &&
          nvg_caps_supports_family(&c, &k, NVG_MTL_FAMILY_MAC1), "Common3 and Mac2 with every claim on");
    /* Common3 needs the CPU-encoded ICBs only (as the reference driver): GPU encoding is its own claim */
    k.state[NVG_CLAIM_ICB_GPU] = NVG_CLAIM_PENDING;
    CHECK(nvg_caps_claim(&c, &k, NVG_CLAIM_ICB, NULL, 0) && nvg_caps_supports_family(&c, &k, NVG_MTL_FAMILY_COMMON3) &&
          nvg_caps_supports_family(&c, &k, NVG_MTL_FAMILY_MAC2), "CPU-encoded ICBs are Common3 and Mac2");
    k.state[NVG_CLAIM_ICB] = NVG_CLAIM_PENDING;
    CHECK(!nvg_caps_claim(&c, &k, NVG_CLAIM_FAMILY_MAC2, why, sizeof why) && strstr(why, "ICB"), "Mac2 reason: %s", why);
    all_on(&k);
    CHECK(!nvg_caps_supports_family(&c, &k, NVG_MTL_FAMILY_METAL3) &&
          !nvg_caps_claim(&c, &k, NVG_CLAIM_FAMILY_METAL3, why, sizeof why) && strstr(why, "VK_EXT_mesh_shader"), "Metal3: %s", why);
    for (int64_t f = 1001; f <= 1010; f++) CHECK(!nvg_caps_supports_family(&c, &k, f), "Apple family %lld", (long long)f);
    CHECK(!nvg_caps_supports_family(&c, &k, NVG_MTL_FAMILY_METAL4), "Metal4");
    /* the deprecated feature sets follow the families and tiers they became */
    for (int64_t f = 10000; f <= 10005; f++) CHECK(nvg_caps_supports_feature_set(&c, &k, f), "macOS feature set %lld with claims on", (long long)f);
    for (int64_t f = 0; f <= 16; f++) CHECK(!nvg_caps_supports_feature_set(&c, &k, f), "iOS feature set %lld", (long long)f);
    for (int64_t f = 30000; f <= 30004; f++) CHECK(!nvg_caps_supports_feature_set(&c, &k, f), "tvOS feature set %lld", (long long)f);
    CHECK(!nvg_caps_supports_feature_set(&c, &k, 10006), "unknown feature set");
    CHECK(nvg_caps_argument_buffers_tier(&c, &k) == 1 && nvg_caps_read_write_texture_tier(&c, &k) == 2, "tiers with claims on");
    CHECK(nvg_caps_supports_sample_count(&c, &k, 2) && nvg_caps_supports_sample_count(&c, &k, 4) &&
          nvg_caps_supports_sample_count(&c, &k, 8) && !nvg_caps_supports_sample_count(&c, &k, 16) &&
          !nvg_caps_supports_sample_count(&c, &k, 3), "sample counts with claims on");
    CHECK(nvg_caps_supports_bc(&c, &k), "BC with the claim on");
    /* ASTC cannot be turned on: absent in the row, refused by the driver gate even if a table said ON */
    k.state[NVG_CLAIM_ASTC] = NVG_CLAIM_ON;
    CHECK(!nvg_caps_claim(&c, &k, NVG_CLAIM_ASTC, why, sizeof why) && strstr(why, "absent"), "ASTC forced: %s", why);
    CHECK(!nvg_caps_supports_astc(&c, &k), "ASTC forced");

    /* the driver gates, one feature at a time; what needs the claim falls with it */
    struct nvg_device_caps d;
    d = c; d.texture_bc = 0;
    CHECK(!nvg_caps_supports_bc(&d, &k) && !nvg_caps_supports_family(&d, &k, NVG_MTL_FAMILY_MAC2) &&
          nvg_caps_supports_family(&d, &k, NVG_MTL_FAMILY_COMMON3), "no BC: no BC and no Mac2, Common3 stays");
    d = c; d.draw_indirect_first_instance = 0;
    CHECK(nvg_caps_supports_family(&d, &k, NVG_MTL_FAMILY_COMMON1) && !nvg_caps_supports_family(&d, &k, NVG_MTL_FAMILY_COMMON2) &&
          !nvg_caps_supports_family(&d, &k, NVG_MTL_FAMILY_COMMON3) && !nvg_caps_supports_family(&d, &k, NVG_MTL_FAMILY_MAC2),
          "no drawIndirectFirstInstance: Common2 and above fall");
    d = c; d.props.apiVersion = VK_API_VERSION_1_2;
    for (unsigned i = 0; i < NFAM; i++) CHECK(!nvg_caps_supports_family(&d, &k, families[i]), "Vulkan 1.2 device: family %lld", (long long)families[i]);
    d = c; d.fragment_stores = 0;
    CHECK(nvg_caps_read_write_texture_tier(&d, &k) == 0, "no fragment stores: no read-write textures");
    d = c; d.storage_read_without_format = 0;
    CHECK(nvg_caps_read_write_texture_tier(&d, &k) == 0, "no storage read without format: no read-write textures");
    d = c; d.uab_samplers = 0;
    CHECK(nvg_caps_argument_buffers_tier(&d, &k) == 0, "no update-after-bind limits: Tier 1");
    d = c; d.props.limits.framebufferDepthSampleCounts &= ~(VkSampleCountFlags)VK_SAMPLE_COUNT_8_BIT;
    CHECK(nvg_caps_supports_sample_count(&d, &k, 4) && !nvg_caps_supports_sample_count(&d, &k, 8), "8x depth missing: 8 falls only");
    d = c; d.props.limits.sampledImageColorSampleCounts = VK_SAMPLE_COUNT_1_BIT;
    CHECK(nvg_caps_supports_sample_count(&d, &k, 1) && !nvg_caps_supports_sample_count(&d, &k, 2), "no sampled MSAA");
    d = c; d.props.limits.framebufferColorSampleCounts = 0;
    CHECK(!nvg_caps_supports_sample_count(&d, &k, 1), "a device without 1x color reports no sample count");
    /* a claim's needs: Tier 2 read-write without Tier 1 */
    k.state[NVG_CLAIM_RW_TEXTURE_TIER1] = NVG_CLAIM_PENDING;
    CHECK(nvg_caps_read_write_texture_tier(&c, &k) == 0, "Tier 2 needs Tier 1");
    all_on(&k); k.state[NVG_CLAIM_FAMILY_COMMON1] = NVG_CLAIM_PENDING;
    CHECK(!nvg_caps_supports_family(&c, &k, NVG_MTL_FAMILY_COMMON2), "Common2 needs Common1");
    all_on(&k); k.state[NVG_CLAIM_ICB] = NVG_CLAIM_PENDING;
    CHECK(!nvg_caps_claim(&c, &k, NVG_CLAIM_ICB_GPU, why, sizeof why) && strstr(why, "ICB:"), "ICB_GPU needs ICB: %s", why);
}

static uint64_t rng = 0x9e3779b97f4a7c15ull;
static uint32_t rnd(void) { rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; return (uint32_t)rng; }

static void random_tables(void)
{
    for (int it = 0; it < 20000; it++) {
        struct nvg_device_caps c = full_caps();
        uint32_t m = rnd();
        if (m & 1) c.texture_bc = 0;
        if (m & 2) c.fragment_stores = 0;
        if (m & 4) c.storage_read_without_format = 0;
        if (m & 8) c.storage_write_without_format = 0;
        if (m & 16) c.draw_indirect_first_instance = 0;
        if (m & 32) c.uab_samplers = 0;
        if (m & 64) c.props.apiVersion = VK_API_VERSION_1_2;
        c.props.limits.framebufferColorSampleCounts &= rnd() | 1;
        c.props.limits.framebufferDepthSampleCounts &= rnd() | 1;
        c.props.limits.sampledImageColorSampleCounts &= rnd() | 1;
        struct nvg_claims k;
        for (int i = 0; i < NVG_CLAIM_COUNT; i++) k.state[i] = (int)(rnd() % 4);
        for (int i = 0; i < NVG_CLAIM_COUNT; i++) {
            int yes = nvg_caps_claim(&c, &k, i, NULL, 0);
            if (!yes) continue;
            const struct nvg_claim_row *r = nvg_claim_row(i);
            CHECK(k.state[i] == NVG_CLAIM_ON || k.state[i] == NVG_CLAIM_PROBE, "%s YES in state %d", r->id, k.state[i]);
            CHECK(!r->absent, "%s absent but YES", r->id);
            for (int j = 0; j < 4 && r->needs[j] >= 0; j++)
                CHECK(nvg_caps_claim(&c, &k, r->needs[j], NULL, 0), "%s YES without %s", r->id, nvg_claim_row(r->needs[j])->id);
        }
        CHECK(!nvg_caps_supports_astc(&c, &k) && !nvg_caps_claim(&c, &k, NVG_CLAIM_ASTC, NULL, 0), "ASTC in a random table");
        for (int64_t f = 1001; f <= 1010; f++) CHECK(!nvg_caps_supports_family(&c, &k, f), "Apple family in a random table");
        CHECK(!nvg_caps_supports_family(&c, &k, NVG_MTL_FAMILY_METAL3), "Metal3 in a random table");
        if (nvg_caps_supports_bc(&c, &k)) CHECK(c.texture_bc, "BC without textureCompressionBC");
        if (nvg_caps_read_write_texture_tier(&c, &k)) CHECK(c.fragment_stores && c.storage_read_without_format && c.storage_write_without_format, "rw");
        if (nvg_caps_supports_family(&c, &k, NVG_MTL_FAMILY_COMMON1)) CHECK(c.props.apiVersion >= VK_API_VERSION_1_3, "Common1 on 1.2");
        for (uint64_t n = 2; n <= 8; n *= 2)
            if (nvg_caps_supports_sample_count(&c, &k, n))
                CHECK((c.props.limits.framebufferColorSampleCounts & c.props.limits.framebufferDepthSampleCounts &
                       c.props.limits.sampledImageColorSampleCounts & n) != 0, "sample count %llu beyond the driver", (unsigned long long)n);
    }
}

static void probes(void)
{
    struct nvg_device_caps c = full_caps();
    struct nvg_claims k;
    nvg_claims_default(&k);
    char log[1024];
    /* Common1 and Common2 are ON since K1 0645: the probe here makes them pending again to test the mechanism */
    k.state[NVG_CLAIM_FAMILY_COMMON1] = k.state[NVG_CLAIM_FAMILY_COMMON2] = NVG_CLAIM_PENDING;
    int n = nvg_claims_probe(&k, "FAMILY_COMMON1, ASTC,BOGUS,,FAMILY_COMMON1", log, sizeof log);
    CHECK(n == 1, "probed %d", n);
    CHECK(strstr(log, "ASTC refused") && strstr(log, "BOGUS refused") && strstr(log, "NOT validated") && strstr(log, "already probed"), "log: %s", log);
    CHECK(nvg_caps_supports_family(&c, &k, NVG_MTL_FAMILY_COMMON1) && !nvg_caps_supports_family(&c, &k, NVG_MTL_FAMILY_COMMON2),
          "a probe answers only its claim");
    CHECK(k.state[NVG_CLAIM_ASTC] == NVG_CLAIM_OFF, "ASTC not probed");
    struct nvg_device_caps d = c; d.props.apiVersion = VK_API_VERSION_1_2;
    CHECK(!nvg_caps_supports_family(&d, &k, NVG_MTL_FAMILY_COMMON1), "a probe does not skip the driver gate");
    CHECK(nvg_claims_probe(&k, NULL, log, sizeof log) == 0 && nvg_claims_probe(&k, "", log, sizeof log) == 0, "empty probes");
    char rep[4096];
    nvg_caps_report(&c, &k, rep, sizeof rep);
    CHECK(strstr(rep, "FAMILY_COMMON1    YES (probe, not validated)") && strstr(rep, "ASTC              NO"), "report:\n%s", rep);
}

static void buffer_length(void)
{
    struct nvg_device_caps c = full_caps();
    CHECK(nvg_caps_max_buffer_length(&c) == 1610612733ull, "least is the Shared heap: %llu", (unsigned long long)nvg_caps_max_buffer_length(&c));
    c.max_buffer_size = 1ull << 30;
    CHECK(nvg_caps_max_buffer_length(&c) == 1ull << 30, "maxBufferSize");
    c.max_allocation_size = 0;
    CHECK(nvg_caps_max_buffer_length(&c) == 0, "a missing driver number announces nothing");
}

#ifdef NVG_TEST_VULKAN
static void real_device(void)
{
    char why[256];
    struct nvg_device_info info = { vkGetInstanceProcAddr, 0, 0, "test_caps", NULL, 0 };
    struct nvg_device *d = nvg_device_create(&info, why, sizeof why);
    if (!d) { printf("test_caps: no Vulkan 1.3 device here (%s): real device checks skipped\n", why); return; }
    const struct nvg_device_caps *c = nvg_device_caps(d);
    struct nvg_claims k;
    nvg_claims_default(&k);
    char rep[4096];
    nvg_caps_report(c, &k, rep, sizeof rep);
    printf("test_caps on %s:\n%s", c->props.deviceName, rep);
    CHECK(nvg_caps_supports_family(c, &k, NVG_MTL_FAMILY_METAL3) == (c->mesh_layout && c->task_stage), "Metal3 on a real device follows its stages");
    CHECK(nvg_caps_supports_bc(c, &k) == (c->texture_bc != 0), "real device: BC follows textureCompressionBC");
    CHECK(nvg_caps_argument_buffers_tier(c, &k) == ((c->uab_sampled_images && c->uab_storage_images && c->uab_samplers) ? 1 : 0) &&
          !nvg_caps_supports_astc(c, &k), "real device: argument buffers follow their gate, ASTC stays NO");
    /* read-write textures are ON in the table (nvgm14-44): the answer is the driver's gate */
    int rw_gate = c->fragment_stores && c->storage_read_without_format && c->storage_write_without_format;
    CHECK(nvg_caps_read_write_texture_tier(c, &k) == (rw_gate ? 2 : 0), "real device: readWriteTextureSupport %d with driver gate %d",
          nvg_caps_read_write_texture_tier(c, &k), rw_gate);
    uint64_t m = nvg_caps_max_buffer_length(c);
    CHECK(m && m <= c->max_buffer_size && m <= c->max_allocation_size && m <= c->private_heap_bytes && m <= c->shared_heap_bytes,
          "maxBufferLength %llu", (unsigned long long)m);
    /* the announced length is a buffer the driver accepts (vkCreateBuffer under the validation layer) */
    uint64_t size = 0, align = 0;
    CHECK(nvg_buffer_requirements(d, m, &size, &align) == 0 && size >= m, "a buffer of maxBufferLength: size %llu", (unsigned long long)size);
    nvg_device_destroy(d);
}
#endif

int main(void)
{
    table_as_shipped();
    forced_on();
    random_tables();
    probes();
    buffer_length();
#ifdef NVG_TEST_VULKAN
    real_device();
#endif
    printf("test_caps: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
