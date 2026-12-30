/* SPDX-License-Identifier: GPL-3.0-only
 *
 * Persistent cache of S3 donated keys (Isaac, 2026-12-04 05:28Z: option A is S3's production architecture, with a
 * persistent cache per interface, layout, GPU and driver version, and no repeated donations for equivalent
 * interfaces). No Vulkan calls here: nvg_s3_pipeline donates, this files what it donated.
 *
 * A key is filed under (kind, layout id, twin id):
 *   layout id  a 128-bit hash of the pipeline layout's canonical description (set layouts with their bindings sorted,
 *              binding flags, push constant ranges): handles do not survive a process, and pb26 showed two equal
 *              layouts created apart costing two donations when compared by handle
 *   twin id    for graphics and mesh, a 128-bit hash of the fragment twin's canonical spec (inputs sorted by location), so two
 *              fragment shaders with the same live interface share one donation; zero for compute
 * and a file belongs to one device identity: vendor, device, driver version, pipelineCacheUUID and the driver's
 * global key. A file of another identity is stale and ignored (the keys are donated again).
 *
 * Hashes may collide; a collision only hands the driver a key it refuses (VK_PIPELINE_COMPILE_REQUIRED, pb19), which
 * nvg_s3_pipeline answers by donating again: the driver's check stays the only check, nothing is trusted blindly.
 *
 * File: "NVGS3KC\0" | u32 2 | u32 vendor | u32 device | u32 driver | uuid[16] | u32 gsize | global[32] | u32 n |
 *       n x (u8 kind, 3 zero, layout[16], twin[16], key[3][20]) | u64 FNV-1a of everything before (little endian).
 * Version 1 files (key[2] per entry, no task entries) still load. */
#ifndef NVG_S3_KEYCACHE_H
#define NVG_S3_KEYCACHE_H
#include "nvg_s3_keys.h"
#include "nvg_s3_twin.h"

struct nvg_s3_id { uint8_t b[16]; };

struct nvg_s3_device_id {
    uint32_t vendor, device, driver;
    uint8_t uuid[16];             /* VkPhysicalDeviceProperties.pipelineCacheUUID */
    uint32_t global_size;
    uint8_t global[NVG_S3_KEYS_GLOBAL_MAX];
};

enum nvg_s3_kc_kind { NVG_S3_KC_COMPUTE = 0, NVG_S3_KC_GRAPHICS = 1, NVG_S3_KC_MESH = 2, NVG_S3_KC_TASK = 3 };

struct nvg_s3_kc_entry {
    uint8_t kind;
    struct nvg_s3_id layout, twin;
    uint8_t key[3][NVG_S3_KEY_SIZE];   /* compute: [0]; graphics: [0] vertex, [1] fragment; mesh: [0] mesh, [1] fragment;
                                          task: [0] task, [1] mesh, [2] fragment (unused ones zero) */
};

struct nvg_s3_kc {
    struct nvg_s3_device_id dev;
    size_t n, cap;
    struct nvg_s3_kc_entry *e;
    uint32_t *idx;       /* open addressing over e: entry number + 1, 0 empty */
    size_t idx_cap;      /* a power of two, or 0 */
    uint64_t written[4]; /* inode, size and time of the file as this context last wrote it (0: never) */
};
/* a save keeps the newest entries: an older one is only donated again (one driver compile) */
#define NVG_S3_KC_MAX 4096u

enum nvg_s3_kc_status {
    NVG_S3_KC_OK = 0,
    NVG_S3_KC_NO_FILE = 1,    /* nothing at the path (a first run) */
    NVG_S3_KC_STALE = 2,      /* a file of another device identity (another GPU or driver) */
    NVG_S3_KC_BAD_FILE = 3,   /* not a key cache, short, a bad checksum, or a key whose slot is not its stage's */
    NVG_S3_KC_IO = 4,
    NVG_S3_KC_NO_MEMORY = 5,
};

/* The layout id of a pipeline layout from its create infos: set_count set layouts (a NULL entry for an unused set),
 * then the push constant ranges. Bindings are hashed sorted by binding number with type, count and stage flags;
 * immutable samplers only by their presence (their handles do not persist); a VkDescriptorSetLayoutBindingFlags
 * CreateInfo in a set's pNext by its flags; any other pNext structure by its sType. */
void nvg_s3_layout_id(uint32_t set_count, const VkDescriptorSetLayoutCreateInfo *const *sets, uint32_t range_count,
                      const VkPushConstantRange *ranges, struct nvg_s3_id *out);

/* The twin id of a fragment twin spec: inputs sorted by location, unused slots and padding ignored. */
void nvg_s3_twin_id(const struct nvg_s3_twin_spec *twin, struct nvg_s3_id *out);

/* The id of a pipeline's binaries (its blobs, NVuc and state, in stage order) on top of base (the twin id, or NULL):
 * the cache's twin field for every kind since nvgm-c3, so that distinct binaries never share donated keys. */
void nvg_s3_binary_id(const struct nvg_s3_id *base, unsigned n, const uint8_t *const *blobs, const size_t *sizes,
                      struct nvg_s3_id *out);

void nvg_s3_kc_init(struct nvg_s3_kc *kc, const struct nvg_s3_device_id *dev);
void nvg_s3_kc_free(struct nvg_s3_kc *kc);
struct nvg_s3_kc_entry *nvg_s3_kc_find(struct nvg_s3_kc *kc, int kind, const struct nvg_s3_id *layout,
                                       const struct nvg_s3_id *twin);
/* adds, or replaces the entry of the same (kind, layout, twin) */
int nvg_s3_kc_put(struct nvg_s3_kc *kc, const struct nvg_s3_kc_entry *e);
/* removes it if present; 1 if it was */
int nvg_s3_kc_drop(struct nvg_s3_kc *kc, int kind, const struct nvg_s3_id *layout, const struct nvg_s3_id *twin);

/* Serialized size; writes it when out has cap bytes or more. */
size_t nvg_s3_kc_serialize(const struct nvg_s3_kc *kc, uint8_t *out, size_t cap);
/* Adds the entries of a serialized cache of kc's device identity to kc (kc's own entries win). */
int nvg_s3_kc_merge(struct nvg_s3_kc *kc, const uint8_t *p, size_t n);
/* nvg_s3_kc_merge from a file */
int nvg_s3_kc_load(struct nvg_s3_kc *kc, const char *path);
/* Merges the file's current entries of the same identity (another process may have added some), then writes the
 * union to path.tmp.<pid> and renames it over path, so a reader never sees half a file. */
int nvg_s3_kc_save(struct nvg_s3_kc *kc, const char *path);

#endif
