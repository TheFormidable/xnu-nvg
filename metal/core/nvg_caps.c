/* SPDX-License-Identifier: GPL-3.0-only */
/* nvg_caps: NVGMetal's capability answers (nvg_caps.h). Claim state from the table AND driver gate on nvg_device_caps. */
#include "nvg_caps.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

/* nvg_rules.c (nvg_core.h, which cannot share a unit with nvg_device.h): every BC format has the measured driver
 * features a Metal BC texture needs (sampled, linear filter, transfer). */
int nvg_supports_bc(void);

static const struct nvg_claim_row rows[NVG_CLAIM_COUNT] = NVG_CLAIM_ROWS;

/* the table and the generator agree on what cannot be claimed */
_Static_assert(NVG_CLAIM_STATE_ASTC == NVG_CLAIM_OFF && NVG_CLAIM_ABSENT_ASTC, "ASTC is absent from the GPU: never claimed");

const struct nvg_claim_row *nvg_claim_row(int id) { return id >= 0 && id < NVG_CLAIM_COUNT ? &rows[id] : NULL; }

void nvg_claims_default(struct nvg_claims *k)
{
    for (int i = 0; i < NVG_CLAIM_COUNT; i++) k->state[i] = (int)rows[i].state;
}

static void say(char *buf, size_t len, const char *fmt, ...)
{
    if (!buf || !len) return;
    va_list a; va_start(a, fmt); vsnprintf(buf, len, fmt, a); va_end(a);
}

/* appends to a NUL-terminated buffer, truncating */
static void add(char *buf, size_t len, const char *fmt, ...)
{
    if (!buf || !len) return;
    const char *z = memchr(buf, 0, len);
    size_t n = z ? (size_t)(z - buf) : len;
    if (n + 1 >= len) return;
    va_list a; va_start(a, fmt); vsnprintf(buf + n, len - n, fmt, a); va_end(a);
}

int nvg_claims_probe(struct nvg_claims *k, const char *list, char *log, size_t log_len)
{
    if (log && log_len) log[0] = 0;
    int n = 0;
    for (const char *p = list; p && *p;) {
        while (*p == ',' || *p == ' ') p++;
        size_t l = strcspn(p, ", ");
        if (!l) break;
        int id = -1;
        for (int i = 0; i < NVG_CLAIM_COUNT; i++)
            if (strlen(rows[i].id) == l && !memcmp(rows[i].id, p, l)) id = i;
        if (id < 0) add(log, log_len, "probe %.*s refused: no such claim\n", (int)l, p);
        else if (k->state[id] == NVG_CLAIM_OFF) add(log, log_len, "probe %s refused: the claim is off (%s)\n", rows[id].id,
                                                    rows[id].absent ? "absent from the GPU" : "not offered");
        else if (k->state[id] != NVG_CLAIM_PENDING) add(log, log_len, "probe %s: already %s\n", rows[id].id,
                                                        k->state[id] == NVG_CLAIM_ON ? "on" : "probed");
        else {
            k->state[id] = NVG_CLAIM_PROBE; n++;
            add(log, log_len, "probe %s (%s): answered YES in this process for its test %s; NOT validated\n", rows[id].id,
                rows[id].metal, rows[id].test);
        }
        p += l;
    }
    return n;
}

/* sample-count bits every Metal render target and sampled texture of that count needs */
static VkSampleCountFlags sample_bits(const struct nvg_device_caps *c)
{
    const VkPhysicalDeviceLimits *l = &c->props.limits;
    return l->framebufferColorSampleCounts & l->framebufferDepthSampleCounts & l->framebufferStencilSampleCounts &
           l->sampledImageColorSampleCounts & l->sampledImageDepthSampleCounts;
}

/* the driver side of a claim: 1 or 0 with why */
static int driver_gate(const struct nvg_device_caps *c, int id, char *why, size_t why_len)
{
    switch (id) {
    case NVG_CLAIM_FAMILY_COMMON1:
        if (c->props.apiVersion < VK_API_VERSION_1_3) { say(why, why_len, "the device is not Vulkan 1.3"); return 0; }
        return 1;
    case NVG_CLAIM_FAMILY_COMMON2:
        if (!c->draw_indirect_first_instance) { say(why, why_len, "the device lacks drawIndirectFirstInstance"); return 0; }
        return 1;
    case NVG_CLAIM_FAMILY_COMMON3:
    case NVG_CLAIM_FAMILY_MAC2:
        return 1;   /* what they add over the claims they need is proved by their own test */
    case NVG_CLAIM_ICB:       /* encoded by the CPU, replayed through the normal paths */
    case NVG_CLAIM_ICB_GPU:   /* encoded by the GPU (phase 2): records + the gather kernels, no driver feature beyond Vulkan 1.3 */
        return 1;
    case NVG_CLAIM_FAMILY_METAL3:
        /* mesh, object functions, indirect mesh draws and mesh in ICBs pass on the GPU (M11/M40); the device must have made
         * both stages (mesh on by default in apps, NVG_MESH=0 turns it off). The claim stays pending until metaltest:mesh */
        if (!c->mesh_layout || !c->task_stage) {
            say(why, why_len, "Metal 3: the device was made without the mesh and task stages (NVG_MESH and VK_EXT_mesh_shader)");
            return 0;
        }
        return 1;
    case NVG_CLAIM_ARGBUF_TIER2:
        if (!c->uab_sampled_images || !c->uab_storage_images || !c->uab_samplers) {
            say(why, why_len, "the device has no update-after-bind limits for the heap of set 2"); return 0;
        }
        return 1;
    case NVG_CLAIM_RW_TEXTURE_TIER1:
    case NVG_CLAIM_RW_TEXTURE_TIER2:
        if (!c->fragment_stores) { say(why, why_len, "the device lacks fragmentStoresAndAtomics"); return 0; }
        if (!c->storage_read_without_format || !c->storage_write_without_format) {
            say(why, why_len, "the device lacks shaderStorageImageRead/WriteWithoutFormat"); return 0;
        }
        return 1;
    case NVG_CLAIM_SAMPLES_2:
    case NVG_CLAIM_SAMPLES_4:
    case NVG_CLAIM_SAMPLES_8: {
        VkSampleCountFlags b = id == NVG_CLAIM_SAMPLES_2 ? VK_SAMPLE_COUNT_2_BIT : id == NVG_CLAIM_SAMPLES_4 ? VK_SAMPLE_COUNT_4_BIT
                             : VK_SAMPLE_COUNT_8_BIT;
        if (!(sample_bits(c) & b)) { say(why, why_len, "the device's color/depth/stencil/sampled sample counts lack %u", (unsigned)b); return 0; }
        return 1;
    }
    case NVG_CLAIM_SAMPLE_POSITIONS:
        if (!c->sample_locations) { say(why, why_len, "the device did not take VK_EXT_sample_locations"); return 0; }
        return 1;
    case NVG_CLAIM_RASTER_ORDER_GROUPS:       /* AIR S6: NVIDIA's pixel-ordered interlock, coherent accesses inside it */
        if (!c->fs_interlock) { say(why, why_len, "the device did not take VK_EXT_fragment_shader_interlock (pixel ordered)"); return 0; }
        if (!c->fragment_stores) { say(why, why_len, "the device lacks fragmentStoresAndAtomics"); return 0; }
        return 1;
    case NVG_CLAIM_BARYCENTRICS:
        if (!c->barycentrics) { say(why, why_len, "the device did not take VK_KHR_fragment_shader_barycentric"); return 0; }
        return 1;
    case NVG_CLAIM_FUNCTION_POINTERS:          /* visible function tables: air2nvvm links them in (M5), no driver feature */
    case NVG_CLAIM_FUNCTION_POINTERS_RENDER:
    case NVG_CLAIM_DYNAMIC_LIBRARIES:          /* linked statically at pipeline creation (M6) */
        return 1;
    case NVG_CLAIM_RAYTRACING:   /* both 1 only when the device was made asking for them (NVG_DEV_RAY_TRACING) */
        if (!c->accel_struct || !c->ray_query) { say(why, why_len, "the device was made without ray tracing (acceleration structures and ray query)"); return 0; }
        return 1;
    case NVG_CLAIM_VERTEX_AMPLIFICATION:
        if (c->multiview < 2) { say(why, why_len, "the device has no multiview of 2 or more views"); return 0; }
        return 1;
    case NVG_CLAIM_ASTC:
        say(why, why_len, "the GPU has no ASTC decoder (textureCompressionASTC_LDR = 0); use BC1-BC7");
        return 0;
    case NVG_CLAIM_BC:
        if (!c->texture_bc) { say(why, why_len, "the device lacks textureCompressionBC"); return 0; }
        if (!nvg_supports_bc()) { say(why, why_len, "a BC format lacks the measured driver features"); return 0; }
        return 1;
    default:
        say(why, why_len, "unknown claim %d", id);
        return 0;
    }
}

static int claim(const struct nvg_device_caps *c, const struct nvg_claims *k, int id, int depth, char *why, size_t why_len)
{
    if (id < 0 || id >= NVG_CLAIM_COUNT || depth > NVG_CLAIM_COUNT) { say(why, why_len, "unknown claim %d", id); return 0; }
    const struct nvg_claim_row *r = &rows[id];
    if (r->absent) { say(why, why_len, "%s: absent from the GPU", r->id); return 0; }
    int st = k->state[id];
    if (st != NVG_CLAIM_ON && st != NVG_CLAIM_PROBE) {
        say(why, why_len, "%s: %s (test %s)", r->id, st == NVG_CLAIM_OFF ? "off" : "pending: not validated on the GPU", r->test);
        return 0;
    }
    for (int i = 0; i < 4 && r->needs[i] >= 0; i++)
        if (!claim(c, k, r->needs[i], depth + 1, why, why_len)) return 0;
    char d[160] = "";
    if (!driver_gate(c, id, d, sizeof d)) { say(why, why_len, "%s: %s", r->id, d); return 0; }
    return 1;
}

int nvg_caps_claim(const struct nvg_device_caps *c, const struct nvg_claims *k, int id, char *why, size_t why_len)
{
    if (why && why_len) why[0] = 0;
    return claim(c, k, id, 0, why, why_len);
}

int nvg_caps_supports_family(const struct nvg_device_caps *c, const struct nvg_claims *k, int64_t family)
{
    switch (family) {
    case NVG_MTL_FAMILY_COMMON1: return nvg_caps_claim(c, k, NVG_CLAIM_FAMILY_COMMON1, NULL, 0);
    case NVG_MTL_FAMILY_COMMON2: return nvg_caps_claim(c, k, NVG_CLAIM_FAMILY_COMMON2, NULL, 0);
    case NVG_MTL_FAMILY_COMMON3: return nvg_caps_claim(c, k, NVG_CLAIM_FAMILY_COMMON3, NULL, 0);
    case NVG_MTL_FAMILY_MAC1:
    case NVG_MTL_FAMILY_MAC2:
    case NVG_MTL_FAMILY_MAC_CATALYST1:
    case NVG_MTL_FAMILY_MAC_CATALYST2: return nvg_caps_claim(c, k, NVG_CLAIM_FAMILY_MAC2, NULL, 0);
    case NVG_MTL_FAMILY_METAL3: return nvg_caps_claim(c, k, NVG_CLAIM_FAMILY_METAL3, NULL, 0);
    default: return 0;   /* Apple1-10, Metal4, unknown: never claimed */
    }
}

int nvg_caps_supports_feature_set(const struct nvg_device_caps *c, const struct nvg_claims *k, int64_t fs)
{
    switch (fs) {
    case 10000: case 10001: case 10003: case 10004: return nvg_caps_supports_family(c, k, NVG_MTL_FAMILY_MAC1);
    case 10005: return nvg_caps_supports_family(c, k, NVG_MTL_FAMILY_MAC2);
    case 10002: return nvg_caps_read_write_texture_tier(c, k) == 2;
    default: return 0;   /* iOS (0-16), tvOS (30000-30004) and anything else */
    }
}

int nvg_caps_argument_buffers_tier(const struct nvg_device_caps *c, const struct nvg_claims *k)
{
    return nvg_caps_claim(c, k, NVG_CLAIM_ARGBUF_TIER2, NULL, 0) ? 1 : 0;
}

int nvg_caps_read_write_texture_tier(const struct nvg_device_caps *c, const struct nvg_claims *k)
{
    if (nvg_caps_claim(c, k, NVG_CLAIM_RW_TEXTURE_TIER2, NULL, 0)) return 2;
    return nvg_caps_claim(c, k, NVG_CLAIM_RW_TEXTURE_TIER1, NULL, 0) ? 1 : 0;
}

int nvg_caps_supports_sample_count(const struct nvg_device_caps *c, const struct nvg_claims *k, uint64_t n)
{
    switch (n) {
    case 1: return (sample_bits(c) & VK_SAMPLE_COUNT_1_BIT) != 0;
    case 2: return nvg_caps_claim(c, k, NVG_CLAIM_SAMPLES_2, NULL, 0);
    case 4: return nvg_caps_claim(c, k, NVG_CLAIM_SAMPLES_4, NULL, 0);
    case 8: return nvg_caps_claim(c, k, NVG_CLAIM_SAMPLES_8, NULL, 0);
    default: return 0;
    }
}

int nvg_caps_supports_bc(const struct nvg_device_caps *c, const struct nvg_claims *k) { return nvg_caps_claim(c, k, NVG_CLAIM_BC, NULL, 0); }

int nvg_caps_supports_astc(const struct nvg_device_caps *c, const struct nvg_claims *k)
{
    (void)c; (void)k;
    return 0;
}

uint64_t nvg_caps_max_buffer_length(const struct nvg_device_caps *c)
{
    const uint64_t v[4] = { c->max_buffer_size, c->max_allocation_size, c->private_heap_bytes, c->shared_heap_bytes };
    uint64_t m = 0;
    for (int i = 0; i < 4; i++) {
        if (!v[i]) return 0;   /* a number the driver did not give: nothing is announced */
        if (!m || v[i] < m) m = v[i];
    }
    return m;
}

void nvg_caps_report(const struct nvg_device_caps *c, const struct nvg_claims *k, char *out, size_t out_len)
{
    if (!out || !out_len) return;
    out[0] = 0;
    for (int i = 0; i < NVG_CLAIM_COUNT; i++) {
        char why[256];
        int yes = nvg_caps_claim(c, k, i, why, sizeof why);
        add(out, out_len, "%-17s %s%s%s\n", rows[i].id, yes ? "YES" : "NO", yes ? (k->state[i] == NVG_CLAIM_PROBE ? " (probe, not validated)" : "")
                                                                         : ": ", yes ? "" : why);
    }
    add(out, out_len, "maxBufferLength   %llu (maxBufferSize %llu, maxMemoryAllocationSize %llu, Private heap %llu, Shared heap %llu)\n",
        (unsigned long long)nvg_caps_max_buffer_length(c), (unsigned long long)c->max_buffer_size,
        (unsigned long long)c->max_allocation_size, (unsigned long long)c->private_heap_bytes, (unsigned long long)c->shared_heap_bytes);
}
