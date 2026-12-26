/* SPDX-License-Identifier: GPL-3.0-only
 *
 * NVGMetal's pipeline cache (package 7): what nvg_shader made for one stage (the NVuc NVIDIA's compiler gave, and the
 * reflection the pipeline needs), filed under a key that hashes everything the result depends on, so a stage that was
 * compiled once is not translated (air2nvvm) nor compiled (NVIDIA's compiler) again. Two uses:
 *
 *   app cache   per app and per identity, one file per stage in a directory (the user's cache directory, which for a
 *               sandboxed app is its own container): every pipeline an app makes fills it, and the next launch reads
 *               it back. This is what shortens a game's load (Asphalt 8+ never asks for it).
 *   archive     in memory, for MTLBinaryArchive: add* fills it, serializeToURL writes it to one file, a descriptor's
 *               url reads it back; pipelines whose descriptor names it look there first.
 *
 * Nothing in an entry is code NVGMetal did not compile: an entry is only ever the output of nvg_shader for the same
 * inputs, and it is only used where the key and the identity match exactly.
 *
 * Identity (32 bytes, nvg_shader_cache_identity): what makes a stored result valid at all. The NVGMetal binary (its
 * build id: air2nvvm, nvg_shader and the state keys are linked into it), air2nvvm's GLVC templates, the device
 * templates, the compute layout's measured words, the device's layout flags (tessellation layout, texel buffers), and the GPU and driver (vendor, device, driverVersion,
 * pipelineCacheUUID: NVIDIA's compiler comes with the driver). Anything else: other identity, so nothing matches.
 *
 * Key (32 bytes, made by nvg_shader): the stage, the function's AIR bytes, every air2nvvm option of that compile
 * (entry, local size, constants, threadgroup lengths, links, output mask, heap index, optimization level) and the
 * pipeline-state keys of the GLVC. SHA-256, so two inputs that differ do not share a key in practice; and the stored
 * entry carries its key, checked on every read.
 *
 * Files: <dir>/<key in hex>.nvgsc = record | identity[32] | SHA-256 of both. A damaged or foreign file is a miss (and
 * removed). Written to a temporary name and renamed, so processes of one app share the directory safely.
 * Archive file: "NVGMBA01" | identity[32] | u32 n | n x (u32 len, record) | SHA-256 of everything before.
 * Record: "NVSC" | u32 1 | key[32] | u32 sizeof(info) | info | u32 reads_table | u32 links_len | links | u32 nvuc_len
 *         | nvuc (little-endian integers). */
#ifndef NVG_SHADER_CACHE_H
#define NVG_SHADER_CACHE_H
#include <stddef.h>
#include <stdint.h>
#include "air2nvvm_api.h"

/* ---- SHA-256 (FIPS 180-4) ----------------------------------------------------------------------------------------- */
struct nvg_sha256 { uint32_t h[8]; uint64_t n; uint8_t buf[64]; size_t used; };
void nvg_sha256_init(struct nvg_sha256 *s);
void nvg_sha256_update(struct nvg_sha256 *s, const void *p, size_t n);
void nvg_sha256_final(struct nvg_sha256 *s, uint8_t out[32]);
/* a length-prefixed field, so "ab"+"c" and "a"+"bc" hash apart */
void nvg_sha256_field(struct nvg_sha256 *s, const void *p, size_t n);
void nvg_sha256_u32(struct nvg_sha256 *s, uint32_t v);
/* a directory's regular files, recursively, in name order: each one's relative path and contents. A path that does
 * not exist hashes as absent (so adding the compute layout later changes the identity). -1 on a read error. */
int nvg_sha256_tree(struct nvg_sha256 *s, const char *dir);

struct nvg_sc_id { uint8_t b[32]; };

/* The identity: build_id (the NVGMetal image's LC_UUID, or any bytes that change with every build), the three resource
 * directories (each may be NULL: hashed as absent), and the GPU and driver. -1 when a directory cannot be read. */
int nvg_shader_cache_identity(const void *build_id, size_t build_id_len, const char *templates, const char *dp_templates,
                              const char *compute_layout, uint32_t layout_flags, uint32_t vendor, uint32_t device,
                              uint32_t driver_version, const uint8_t pipeline_cache_uuid[16], struct nvg_sc_id *out);

/* ---- entries ------------------------------------------------------------------------------------------------------ */
struct nvg_sc_entry {                /* a stage: its NVuc and reflection; a function's reflection alone: nvuc_len 0 */
    struct air2nvvm_info info;
    uint32_t use;                 /* nvg_shader_stage.use (NVG_SHADER_USE_TABLE: reads_table) */
    char *links;                  /* NUL-terminated, or NULL */
    uint8_t *nvuc; size_t nvuc_len;
};
void nvg_sc_entry_free(struct nvg_sc_entry *e);

struct nvg_shader_cache;

enum { NVG_SC_OK = 0, NVG_SC_MISS = 1, NVG_SC_NO_MEMORY = 2, NVG_SC_IO = 3, NVG_SC_BAD = 4 /* damaged or not ours */,
       NVG_SC_STALE = 5 /* an archive of another identity */, NVG_SC_FULL = 6 };

/* An app cache in dir (created if missing; NULL: an archive, in memory). max_bytes: the directory stops growing past
 * it (0: 1 GiB). NULL on no memory or when dir cannot be created. */
struct nvg_shader_cache *nvg_shader_cache_create(const struct nvg_sc_id *identity, const char *dir, uint64_t max_bytes);
void nvg_shader_cache_destroy(struct nvg_shader_cache *c);
/* the app cache's directory for an identity under base (base/<identity in hex>), made if missing; the directories of
 * other identities there (names of 64 hex digits) lose their .nvgsc and .tmp files and are removed when empty. 0 or -1. */
int nvg_shader_cache_app_dir(const char *base, const struct nvg_sc_id *identity, char *out, size_t out_len);
const struct nvg_sc_id *nvg_shader_cache_id(const struct nvg_shader_cache *c);

/* NVG_SC_OK with *out filled (the caller frees it), NVG_SC_MISS, or an error. Thread-safe. */
int nvg_shader_cache_get(struct nvg_shader_cache *c, const uint8_t key[32], struct nvg_sc_entry *out);
/* stores a copy (replacing an entry of the same key). Thread-safe. */
int nvg_shader_cache_put(struct nvg_shader_cache *c, const uint8_t key[32], const struct nvg_sc_entry *e);

/* archives only: serialized size (writes when cap is enough), and loading one file's bytes into an empty archive.
 * Load: NVG_SC_OK; NVG_SC_STALE when the file is sound but of another identity (nothing loaded: every lookup misses);
 * NVG_SC_BAD when it is not an archive or is damaged. */
size_t nvg_shader_cache_serialize(struct nvg_shader_cache *c, uint8_t *out, size_t cap);
int nvg_shader_cache_load(struct nvg_shader_cache *c, const uint8_t *p, size_t n);

struct nvg_sc_stats { unsigned long hits, misses, stores, bad, failed_stores; unsigned long entries; uint64_t bytes; };
void nvg_shader_cache_stats(struct nvg_shader_cache *c, struct nvg_sc_stats *out);

/* ---- what nvg_shader looks in (nvg_shader.c) ------------------------------------------------------------------------ */
struct nvg_shader;
/* the app cache every stage of this compiler reads and fills (NULL: none). Not owned. */
void nvg_shader_set_cache(struct nvg_shader *s, struct nvg_shader_cache *c);

/* A pipeline's archives, for the stages compiled on this thread while it is pushed (the pipeline's creation; a variant
 * made later, at a dispatch or a draw, uses the app cache only). archives: looked in first, in order; record: an archive
 * every stage compiled or found is added to (MTLBinaryArchive add*), inherited from the scope below when NULL;
 * fail_on_miss: a stage none of the archives holds fails with NVG_SHADER_ARCHIVE_MISS
 * (MTLPipelineOptionFailOnBinaryArchiveMiss). Scopes nest; pop in reverse order. */
struct nvg_shader_scope {
    struct nvg_shader_cache *const *archives; unsigned n_archives;
    struct nvg_shader_cache *record;
    int fail_on_miss;
    const struct nvg_shader_scope *prev;   /* set by push */
};
void nvg_shader_scope_push(struct nvg_shader_scope *sc);
void nvg_shader_scope_pop(struct nvg_shader_scope *sc);
#endif
