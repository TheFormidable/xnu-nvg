/* SPDX-License-Identifier: GPL-3.0-only
 * Persistent cache of S3 donated keys: see nvg_s3_keycache.h. */
#define _POSIX_C_SOURCE 200809L
#define _DARWIN_C_SOURCE 1   /* st_mtimespec */
#include "nvg_s3_keycache.h"
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <time.h>
#include <string.h>
#include <unistd.h>

/* ---- hashing: two FNV-1a 64 lanes with different offset bases, each finished with a splitmix64 mix ---- */
struct h128 { uint64_t a, b; };
static void h_init(struct h128 *h) { h->a = 0xcbf29ce484222325ull; h->b = 0x84222325cbf29ce4ull; }
static void h_bytes(struct h128 *h, const void *p, size_t n) {
    const uint8_t *s = p;
    for (size_t i = 0; i < n; i++) {
        h->a = (h->a ^ s[i]) * 0x100000001b3ull;
        h->b = (h->b ^ s[i]) * 0x100000001b3ull;
        h->b ^= h->b >> 29;
    }
}
static void h_u32(struct h128 *h, uint32_t v) {
    uint8_t b[4] = { (uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24) };
    h_bytes(h, b, 4);
}
static uint64_t mix(uint64_t z) {
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull; z = (z ^ (z >> 27)) * 0x94d049bb133111ebull; return z ^ (z >> 31);
}
static void h_out(const struct h128 *h, struct nvg_s3_id *out) {
    uint64_t a = mix(h->a), b = mix(h->b ^ h->a);
    for (int i = 0; i < 8; i++) { out->b[i] = (uint8_t)(a >> (8 * i)); out->b[8 + i] = (uint8_t)(b >> (8 * i)); }
}

static int by_binding(const void *x, const void *y) {
    const VkDescriptorSetLayoutBinding *a = *(const VkDescriptorSetLayoutBinding *const *)x;
    const VkDescriptorSetLayoutBinding *b = *(const VkDescriptorSetLayoutBinding *const *)y;
    return a->binding < b->binding ? -1 : a->binding > b->binding;
}

void nvg_s3_layout_id(uint32_t set_count, const VkDescriptorSetLayoutCreateInfo *const *sets, uint32_t range_count,
                      const VkPushConstantRange *ranges, struct nvg_s3_id *out) {
    struct h128 h; h_init(&h);
    h_bytes(&h, "layout1", 7);
    h_u32(&h, set_count);
    for (uint32_t s = 0; s < set_count; s++) {
        const VkDescriptorSetLayoutCreateInfo *ci = sets ? sets[s] : NULL;
        if (!ci) { h_u32(&h, 0xffffffffu); continue; }
        h_u32(&h, ci->flags); h_u32(&h, ci->bindingCount);
        const VkDescriptorSetLayoutBindingFlagsCreateInfo *bf = NULL;
        for (const VkBaseInStructure *p = ci->pNext; p; p = p->pNext) {
            if (p->sType == VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO)
                bf = (const VkDescriptorSetLayoutBindingFlagsCreateInfo *)p;
            else h_u32(&h, (uint32_t)p->sType);
        }
        /* sort pointers so the flags array (indexed like pBindings) stays paired with its binding */
        const VkDescriptorSetLayoutBinding *one[64], **ord = ci->bindingCount <= 64 ? one : malloc(ci->bindingCount * sizeof *ord);
        if (!ord) { h_u32(&h, 0xdeadu); continue; }   /* out of memory: an id that matches nothing cached */
        for (uint32_t i = 0; i < ci->bindingCount; i++) ord[i] = &ci->pBindings[i];
        qsort(ord, ci->bindingCount, sizeof *ord, by_binding);
        for (uint32_t i = 0; i < ci->bindingCount; i++) {
            const VkDescriptorSetLayoutBinding *b = ord[i];
            h_u32(&h, b->binding); h_u32(&h, (uint32_t)b->descriptorType); h_u32(&h, b->descriptorCount);
            h_u32(&h, b->stageFlags); h_u32(&h, b->pImmutableSamplers ? 1u : 0u);
            uint32_t j = (uint32_t)(b - ci->pBindings);
            h_u32(&h, bf && j < bf->bindingCount && bf->pBindingFlags ? bf->pBindingFlags[j] : 0u);
        }
        if (ord != one) free(ord);
    }
    h_u32(&h, range_count);
    for (uint32_t i = 0; i < range_count; i++) { h_u32(&h, ranges[i].stageFlags); h_u32(&h, ranges[i].offset); h_u32(&h, ranges[i].size); }
    h_out(&h, out);
}

void nvg_s3_binary_id(const struct nvg_s3_id *base, unsigned n, const uint8_t *const *blobs, const size_t *sizes,
                      struct nvg_s3_id *out) {
    struct h128 h; h_init(&h);
    h_bytes(&h, "NVG S3 binary id 1", 18);
    if (base) h_bytes(&h, base->b, sizeof base->b);
    for (unsigned i = 0; i < n; i++) { h_u32(&h, (uint32_t)sizes[i]); h_u32(&h, (uint32_t)((uint64_t)sizes[i] >> 32)); h_bytes(&h, blobs[i], sizes[i]); }
    h_out(&h, out);
}

void nvg_s3_twin_id(const struct nvg_s3_twin_spec *t, struct nvg_s3_id *out) {
    unsigned n = t->n_inputs > NVG_S3_TWIN_MAX_INPUTS ? NVG_S3_TWIN_MAX_INPUTS : t->n_inputs;
    struct nvg_s3_twin_input in[NVG_S3_TWIN_MAX_INPUTS];
    for (unsigned i = 0; i < n; i++) in[i] = t->in[i];
    for (unsigned i = 1; i < n; i++)   /* insertion sort by location: at most 32 */
        for (unsigned j = i; j > 0 && in[j - 1].location > in[j].location; j--) {
            struct nvg_s3_twin_input x = in[j]; in[j] = in[j - 1]; in[j - 1] = x;
        }
    struct h128 h; h_init(&h);
    h_bytes(&h, "twin1", 5);
    h_u32(&h, n);
    for (unsigned i = 0; i < n; i++) {
        uint8_t f[6] = { in[i].location, in[i].size, in[i].read, in[i].type, in[i].interp, in[i].aux };
        h_bytes(&h, f, 6);
    }
    uint8_t g[4] = { t->frag_coord, t->point_coord, t->out_type, t->out_size };
    h_bytes(&h, g, 4); h_u32(&h, t->builtins);
    if (t->n_extra) {   /* one output only keeps the ids of before the extra outputs */
        h_bytes(&h, "outs", 4); h_bytes(&h, &t->n_extra, 1);
        h_bytes(&h, t->extra_type, 7); h_bytes(&h, t->extra_size, 7);
    }
    h_out(&h, out);
}

/* ---- the cache ---- */
void nvg_s3_kc_init(struct nvg_s3_kc *kc, const struct nvg_s3_device_id *dev) {
    memset(kc, 0, sizeof *kc);
    if (dev) kc->dev = *dev;
}

void nvg_s3_kc_free(struct nvg_s3_kc *kc) { free(kc->e); free(kc->idx); kc->e = NULL; kc->idx = NULL; kc->n = kc->cap = kc->idx_cap = 0; }

/* the ids are hashes already */
static size_t slot_of(int kind, const struct nvg_s3_id *layout, const struct nvg_s3_id *twin) {
    uint32_t a, b;
    memcpy(&a, layout->b, 4); memcpy(&b, twin->b, 4);
    return (size_t)((a * 31u) ^ b ^ (uint32_t)kind) * 2654435761u;
}

static void idx_add(struct nvg_s3_kc *kc, size_t i) {
    size_t m = kc->idx_cap - 1, s = slot_of(kc->e[i].kind, &kc->e[i].layout, &kc->e[i].twin) & m;
    while (kc->idx[s]) s = (s + 1) & m;
    kc->idx[s] = (uint32_t)i + 1;
}

static void idx_fill(struct nvg_s3_kc *kc) {
    if (!kc->idx_cap) return;
    memset(kc->idx, 0, kc->idx_cap * sizeof *kc->idx);
    for (size_t i = 0; i < kc->n; i++) idx_add(kc, i);
}

struct nvg_s3_kc_entry *nvg_s3_kc_find(struct nvg_s3_kc *kc, int kind, const struct nvg_s3_id *layout,
                                       const struct nvg_s3_id *twin) {
    if (!kc->idx_cap) return NULL;
    size_t m = kc->idx_cap - 1;
    for (size_t s = slot_of(kind, layout, twin) & m; kc->idx[s]; s = (s + 1) & m) {
        struct nvg_s3_kc_entry *e = &kc->e[kc->idx[s] - 1];
        if (e->kind == kind && !memcmp(&e->layout, layout, sizeof *layout) && !memcmp(&e->twin, twin, sizeof *twin)) return e;
    }
    return NULL;
}

int nvg_s3_kc_put(struct nvg_s3_kc *kc, const struct nvg_s3_kc_entry *e) {
    struct nvg_s3_kc_entry *have = nvg_s3_kc_find(kc, e->kind, &e->layout, &e->twin);
    if (have) { *have = *e; return NVG_S3_KC_OK; }
    if (kc->n == kc->cap) {
        size_t cap = kc->cap ? kc->cap * 2 : 16;
        uint32_t *ni = malloc(cap * 2 * sizeof *ni);
        if (!ni) return NVG_S3_KC_NO_MEMORY;
        struct nvg_s3_kc_entry *ne = realloc(kc->e, cap * sizeof *ne);
        if (!ne) { free(ni); return NVG_S3_KC_NO_MEMORY; }
        kc->e = ne; kc->cap = cap;
        free(kc->idx); kc->idx = ni; kc->idx_cap = cap * 2;
        idx_fill(kc);
    }
    kc->e[kc->n] = *e;
    idx_add(kc, kc->n++);
    return NVG_S3_KC_OK;
}

int nvg_s3_kc_drop(struct nvg_s3_kc *kc, int kind, const struct nvg_s3_id *layout, const struct nvg_s3_id *twin) {
    struct nvg_s3_kc_entry *e = nvg_s3_kc_find(kc, kind, layout, twin);
    if (!e) return 0;
    *e = kc->e[--kc->n];
    idx_fill(kc);
    return 1;
}

static const uint8_t magic[8] = { 'N', 'V', 'G', 'S', '3', 'K', 'C', 0 };
#define HDR (8 + 4 + 12 + 16 + 4 + NVG_S3_KEYS_GLOBAL_MAX + 4)
#define KEYS(v) ((v) == 1 ? 2u : 3u)   /* keys per entry: version 1 two, version 2 three */
#define ENT(v) (4 + 16 + 16 + KEYS(v) * NVG_S3_KEY_SIZE)

static void w32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
static uint32_t r32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static uint64_t fnv(const uint8_t *p, size_t n) {
    uint64_t h = 0xcbf29ce484222325ull;
    for (size_t i = 0; i < n; i++) h = (h ^ p[i]) * 0x100000001b3ull;
    return h;
}

static void put_dev(uint8_t *p, const struct nvg_s3_device_id *d) {
    w32(p, d->vendor); w32(p + 4, d->device); w32(p + 8, d->driver); memcpy(p + 12, d->uuid, 16);
    w32(p + 28, d->global_size); memcpy(p + 32, d->global, NVG_S3_KEYS_GLOBAL_MAX);
}

size_t nvg_s3_kc_serialize(const struct nvg_s3_kc *kc, uint8_t *out, size_t cap) {
    size_t need = HDR + kc->n * ENT(2) + 8;
    if (!out || cap < need) return need;
    memset(out, 0, need);
    memcpy(out, magic, 8); w32(out + 8, 2);
    struct nvg_s3_device_id d = kc->dev;
    if (d.global_size > NVG_S3_KEYS_GLOBAL_MAX) d.global_size = NVG_S3_KEYS_GLOBAL_MAX;
    memset(d.global + d.global_size, 0, NVG_S3_KEYS_GLOBAL_MAX - d.global_size);
    put_dev(out + 12, &d);
    w32(out + HDR - 4, (uint32_t)kc->n);
    for (size_t i = 0; i < kc->n; i++) {
        uint8_t *p = out + HDR + i * ENT(2);
        p[0] = kc->e[i].kind;
        memcpy(p + 4, kc->e[i].layout.b, 16); memcpy(p + 20, kc->e[i].twin.b, 16);
        memcpy(p + 36, kc->e[i].key, 3 * NVG_S3_KEY_SIZE);
    }
    uint64_t h = fnv(out, need - 8);
    w32(out + need - 8, (uint32_t)h); w32(out + need - 4, (uint32_t)(h >> 32));
    return need;
}

static int slot_ok(const uint8_t *key, uint32_t slot) { return r32(key + 16) == slot; }

int nvg_s3_kc_merge(struct nvg_s3_kc *kc, const uint8_t *p, size_t n) {
    if (n < HDR + 8 || memcmp(p, magic, 8) || (r32(p + 8) != 1 && r32(p + 8) != 2)) return NVG_S3_KC_BAD_FILE;
    uint32_t v = r32(p + 8), cnt = r32(p + HDR - 4);
    size_t ent = ENT(v);
    if (cnt > (n - HDR - 8) / ent || n != HDR + (size_t)cnt * ent + 8) return NVG_S3_KC_BAD_FILE;
    uint64_t h = (uint64_t)r32(p + n - 8) | (uint64_t)r32(p + n - 4) << 32;
    if (h != fnv(p, n - 8)) return NVG_S3_KC_BAD_FILE;
    uint8_t want[HDR - 16];
    struct nvg_s3_device_id d = kc->dev;
    if (d.global_size > NVG_S3_KEYS_GLOBAL_MAX) d.global_size = NVG_S3_KEYS_GLOBAL_MAX;
    memset(d.global + d.global_size, 0, NVG_S3_KEYS_GLOBAL_MAX - d.global_size);
    memset(want, 0, sizeof want); put_dev(want, &d);
    if (memcmp(p + 12, want, sizeof want)) return NVG_S3_KC_STALE;
    /* check every entry before taking any, so a bad file adds nothing */
    for (uint32_t i = 0; i < cnt; i++) {
        const uint8_t *e = p + HDR + (size_t)i * ent;
        if (e[1] || e[2] || e[3]) return NVG_S3_KC_BAD_FILE;
        if (e[0] == NVG_S3_KC_COMPUTE) { if (!slot_ok(e + 36, nvg_s3_key_slot(NVG_S3_STAGE_COMPUTE))) return NVG_S3_KC_BAD_FILE; }
        else if (e[0] == NVG_S3_KC_GRAPHICS || e[0] == NVG_S3_KC_MESH) {
            if (!slot_ok(e + 36, nvg_s3_key_slot(e[0] == NVG_S3_KC_MESH ? NVG_S3_STAGE_MESH : NVG_S3_STAGE_VERTEX)) ||
                !slot_ok(e + 36 + NVG_S3_KEY_SIZE, nvg_s3_key_slot(NVG_S3_STAGE_FRAGMENT))) return NVG_S3_KC_BAD_FILE;
        } else if (e[0] == NVG_S3_KC_TASK && v >= 2) {
            if (!slot_ok(e + 36, nvg_s3_key_slot(NVG_S3_STAGE_TASK)) || !slot_ok(e + 36 + NVG_S3_KEY_SIZE, nvg_s3_key_slot(NVG_S3_STAGE_MESH)) ||
                !slot_ok(e + 36 + 2 * NVG_S3_KEY_SIZE, nvg_s3_key_slot(NVG_S3_STAGE_FRAGMENT))) return NVG_S3_KC_BAD_FILE;
        } else return NVG_S3_KC_BAD_FILE;
    }
    for (uint32_t i = 0; i < cnt; i++) {
        const uint8_t *q = p + HDR + (size_t)i * ent;
        struct nvg_s3_kc_entry e; memset(&e, 0, sizeof e);
        e.kind = q[0]; memcpy(e.layout.b, q + 4, 16); memcpy(e.twin.b, q + 20, 16); memcpy(e.key, q + 36, KEYS(v) * NVG_S3_KEY_SIZE);
        if (nvg_s3_kc_find(kc, e.kind, &e.layout, &e.twin)) continue;
        if (nvg_s3_kc_put(kc, &e)) return NVG_S3_KC_NO_MEMORY;
    }
    return NVG_S3_KC_OK;
}

int nvg_s3_kc_load(struct nvg_s3_kc *kc, const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return NVG_S3_KC_NO_FILE;
    uint8_t *buf = NULL; size_t n = 0, cap = 0; int st = NVG_S3_KC_OK;
    for (;;) {
        if (n == cap) {
            if (cap >= ((size_t)64 << 20)) { st = NVG_S3_KC_BAD_FILE; break; }
            uint8_t *nb = realloc(buf, cap = cap ? cap * 2 : 4096);
            if (!nb) { st = NVG_S3_KC_NO_MEMORY; break; }
            buf = nb;
        }
        size_t r = fread(buf + n, 1, cap - n, f);
        n += r;
        if (r == 0) { if (ferror(f)) st = NVG_S3_KC_IO; break; }
    }
    fclose(f);
    if (st == NVG_S3_KC_OK) st = nvg_s3_kc_merge(kc, buf, n);
    free(buf);
    return st;
}

/* The file as this context last wrote it: while it is still that file, kc already holds all of it, and reading it back
 * for every new pipeline (the cost grew with the square of their number) is skipped. */
static int file_id(const char *path, uint64_t id[4]) {
    struct stat st;
    if (stat(path, &st)) return -1;
#ifdef __APPLE__
    const struct timespec t = st.st_mtimespec;
#else
    const struct timespec t = st.st_mtim;
#endif
    id[0] = (uint64_t)st.st_ino, id[1] = (uint64_t)st.st_size, id[2] = (uint64_t)t.tv_sec, id[3] = (uint64_t)t.tv_nsec;
    return 0;
}

static int kc_write(struct nvg_s3_kc *kc, const char *path);

static void trim(struct nvg_s3_kc *kc) {
    if (kc->n <= NVG_S3_KC_MAX) return;   /* the oldest are first */
    memmove(kc->e, kc->e + (kc->n - NVG_S3_KC_MAX), NVG_S3_KC_MAX * sizeof *kc->e);
    kc->n = NVG_S3_KC_MAX;
    idx_fill(kc);
}

int nvg_s3_kc_save(struct nvg_s3_kc *kc, const char *path) {
    uint64_t id[4];
    if (kc->written[0] && !file_id(path, id) && !memcmp(id, kc->written, sizeof id)) {
        trim(kc);
        return kc_write(kc, path);
    }
    struct nvg_s3_kc all;
    nvg_s3_kc_init(&all, &kc->dev);
    int st = nvg_s3_kc_load(&all, path);   /* another process's entries; a stale or bad file is simply replaced */
    if (st == NVG_S3_KC_NO_MEMORY || st == NVG_S3_KC_IO) { nvg_s3_kc_free(&all); return st; }
    for (size_t i = 0; i < kc->n; i++)
        if (nvg_s3_kc_put(&all, &kc->e[i])) { nvg_s3_kc_free(&all); return NVG_S3_KC_NO_MEMORY; }
    trim(&all);
    nvg_s3_kc_free(kc);
    *kc = all;
    return kc_write(kc, path);
}

static int kc_write(struct nvg_s3_kc *kc, const char *path) {
    int st;
    memset(kc->written, 0, sizeof kc->written);
    size_t n = nvg_s3_kc_serialize(kc, NULL, 0);
    uint8_t *buf = malloc(n);
    if (!buf) return NVG_S3_KC_NO_MEMORY;
    nvg_s3_kc_serialize(kc, buf, n);
    size_t pl = strlen(path);
    char *tmp = malloc(pl + 32);
    if (!tmp) { free(buf); return NVG_S3_KC_NO_MEMORY; }
    snprintf(tmp, pl + 32, "%s.tmp.%ld", path, (long)getpid());
    FILE *f = fopen(tmp, "wb");
    st = NVG_S3_KC_IO;
    if (f) {
        int ok = fwrite(buf, 1, n, f) == n;
        ok &= fflush(f) == 0;   /* no fsync: a cache with a checksum, and this runs inside pipeline creation */
        ok &= fclose(f) == 0;
        uint64_t id[4];
        const int have = ok && !file_id(tmp, id);   /* before the rename: ours, not a later writer's */
        if (ok && rename(tmp, path) == 0) {
            st = NVG_S3_KC_OK;
            if (have) memcpy(kc->written, id, sizeof id);
        }
        else remove(tmp);
    }
    free(tmp); free(buf);
    return st;
}
