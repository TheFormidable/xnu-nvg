/* SPDX-License-Identifier: GPL-3.0-only */
/* NVGMetal's pipeline cache: app cache (files) and archives (memory) of nvg_shader's stage results (nvg_shader_cache.h). */
#if !defined(_POSIX_C_SOURCE) && !defined(__APPLE__)
#define _POSIX_C_SOURCE 200809L
#endif
#include "nvg_shader_cache.h"
#include <dirent.h>
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/* ==== SHA-256 ======================================================================================================= */
static const uint32_t K[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01,
    0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc,
    0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147,
    0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08,
    0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208,
    0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2 };

static uint32_t ror(uint32_t x, unsigned n) { return (x >> n) | (x << (32 - n)); }

static void block(struct nvg_sha256 *s, const uint8_t *p)
{
    uint32_t w[64];
    for (unsigned i = 0; i < 16; i++) w[i] = (uint32_t)p[4 * i] << 24 | (uint32_t)p[4 * i + 1] << 16 | (uint32_t)p[4 * i + 2] << 8 | p[4 * i + 3];
    for (unsigned i = 16; i < 64; i++) {
        uint32_t s0 = ror(w[i - 15], 7) ^ ror(w[i - 15], 18) ^ (w[i - 15] >> 3), s1 = ror(w[i - 2], 17) ^ ror(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    uint32_t a = s->h[0], b = s->h[1], c = s->h[2], d = s->h[3], e = s->h[4], f = s->h[5], g = s->h[6], h = s->h[7];
    for (unsigned i = 0; i < 64; i++) {
        uint32_t t1 = h + (ror(e, 6) ^ ror(e, 11) ^ ror(e, 25)) + ((e & f) ^ (~e & g)) + K[i] + w[i];
        uint32_t t2 = (ror(a, 2) ^ ror(a, 13) ^ ror(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
        h = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
    }
    s->h[0] += a; s->h[1] += b; s->h[2] += c; s->h[3] += d; s->h[4] += e; s->h[5] += f; s->h[6] += g; s->h[7] += h;
}

void nvg_sha256_init(struct nvg_sha256 *s)
{
    static const uint32_t h0[8] = { 0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19 };
    memcpy(s->h, h0, sizeof h0);
    s->n = 0; s->used = 0;
}

void nvg_sha256_update(struct nvg_sha256 *s, const void *pv, size_t n)
{
    const uint8_t *p = pv;
    s->n += n;
    if (s->used) {
        size_t k = 64 - s->used < n ? 64 - s->used : n;
        memcpy(s->buf + s->used, p, k); s->used += k; p += k; n -= k;
        if (s->used < 64) return;
        block(s, s->buf); s->used = 0;
    }
    for (; n >= 64; p += 64, n -= 64) block(s, p);
    if (n) { memcpy(s->buf, p, n); s->used = n; }
}

void nvg_sha256_final(struct nvg_sha256 *s, uint8_t out[32])
{
    uint64_t bits = s->n * 8;
    uint8_t pad = 0x80, z = 0, len[8];
    nvg_sha256_update(s, &pad, 1);
    while (s->used != 56) nvg_sha256_update(s, &z, 1);
    for (unsigned i = 0; i < 8; i++) len[i] = (uint8_t)(bits >> (56 - 8 * i));
    nvg_sha256_update(s, len, 8);
    for (unsigned i = 0; i < 8; i++) {
        out[4 * i] = (uint8_t)(s->h[i] >> 24); out[4 * i + 1] = (uint8_t)(s->h[i] >> 16);
        out[4 * i + 2] = (uint8_t)(s->h[i] >> 8); out[4 * i + 3] = (uint8_t)s->h[i];
    }
}

void nvg_sha256_u32(struct nvg_sha256 *s, uint32_t v)
{
    uint8_t b[4] = { (uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24) };
    nvg_sha256_update(s, b, 4);
}

void nvg_sha256_field(struct nvg_sha256 *s, const void *p, size_t n)
{
    uint64_t l = n;
    nvg_sha256_u32(s, (uint32_t)l); nvg_sha256_u32(s, (uint32_t)(l >> 32));
    if (n) nvg_sha256_update(s, p, n);
}

static uint8_t *slurp(const char *path, size_t *len)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    uint8_t *b = NULL;
    size_t cap = 0, n = 0;
    for (;;) {
        if (n == cap) {
            size_t nc = cap ? cap * 2 : 65536;
            uint8_t *q = realloc(b, nc);
            if (!q) { free(b); fclose(f); return NULL; }
            b = q; cap = nc;
        }
        size_t r = fread(b + n, 1, cap - n, f);
        n += r;
        if (r == 0) break;
    }
    int err = ferror(f);
    fclose(f);
    if (err) { free(b); return NULL; }
    *len = n;
    return b ? b : malloc(1);
}

static int cmp_str(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

static int tree(struct nvg_sha256 *s, const char *dir, const char *rel)
{
    DIR *d = opendir(dir);
    if (!d) return -1;
    char **names = NULL;
    size_t n = 0, cap = 0;
    int bad = 0;
    for (struct dirent *e; (e = readdir(d));) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        if (n == cap) {
            char **q = realloc(names, (cap = cap ? cap * 2 : 32) * sizeof *q);
            if (!q) { bad = 1; break; }
            names = q;
        }
        if (!(names[n] = strdup(e->d_name))) { bad = 1; break; }
        n++;
    }
    closedir(d);
    if (!bad && n) qsort(names, n, sizeof *names, cmp_str);
    for (size_t i = 0; i < n && !bad; i++) {
        char p[4096], r[4096];
        if ((size_t)snprintf(p, sizeof p, "%s/%s", dir, names[i]) >= sizeof p ||
            (size_t)snprintf(r, sizeof r, "%s%s%s", rel, *rel ? "/" : "", names[i]) >= sizeof r) { bad = 1; break; }
        struct stat st;
        if (stat(p, &st)) { bad = 1; break; }
        if (S_ISDIR(st.st_mode)) { bad = tree(s, p, r) != 0; continue; }
        if (!S_ISREG(st.st_mode)) continue;
        size_t len = 0;
        uint8_t *b = slurp(p, &len);
        if (!b) { bad = 1; break; }
        nvg_sha256_field(s, "file", 4); nvg_sha256_field(s, r, strlen(r)); nvg_sha256_field(s, b, len);
        free(b);
    }
    for (size_t i = 0; i < n; i++) free(names[i]);
    free(names);
    return bad ? -1 : 0;
}

int nvg_sha256_tree(struct nvg_sha256 *s, const char *dir)
{
    struct stat st;
    if (!dir || stat(dir, &st)) {
        if (dir && errno != ENOENT) return -1;
        nvg_sha256_field(s, "absent", 6);
        return 0;
    }
    if (S_ISREG(st.st_mode)) {   /* a single file: its contents */
        size_t len = 0;
        uint8_t *b = slurp(dir, &len);
        if (!b) return -1;
        nvg_sha256_field(s, "file", 4); nvg_sha256_field(s, b, len);
        free(b);
        return 0;
    }
    nvg_sha256_field(s, "tree", 4);
    return tree(s, dir, "");
}

int nvg_shader_cache_identity(const void *build_id, size_t build_id_len, const char *templates, const char *dp_templates,
                              const char *compute_layout, uint32_t layout_flags, uint32_t vendor, uint32_t device,
                              uint32_t driver_version, const uint8_t pipeline_cache_uuid[16], struct nvg_sc_id *out)
{
    struct nvg_sha256 s;
    nvg_sha256_init(&s);
    nvg_sha256_field(&s, "NVGMetal pipeline cache identity 4", 34);
    nvg_sha256_field(&s, build_id, build_id ? build_id_len : 0);
    if (nvg_sha256_tree(&s, templates) || nvg_sha256_tree(&s, dp_templates) || nvg_sha256_tree(&s, compute_layout)) return -1;
    /* the device's pipeline layouts (nvg_device_caps: tess_layout, texel_buffers) pick the rules directories (<dir>-tess) and the
     * descriptor kinds the compiled words name: a cache made under one set of them is not valid under another (K1 12-12: entries made with
     * NVG_TESSELLATION=1 kept failing storage-texture tests without it) */
    nvg_sha256_u32(&s, layout_flags);
    nvg_sha256_u32(&s, vendor); nvg_sha256_u32(&s, device); nvg_sha256_u32(&s, driver_version);
    nvg_sha256_field(&s, pipeline_cache_uuid, 16);
    nvg_sha256_u32(&s, (uint32_t)sizeof(struct air2nvvm_info));
    nvg_sha256_final(&s, out->b);
    return 0;
}

/* ==== records ======================================================================================================= */
void nvg_sc_entry_free(struct nvg_sc_entry *e)
{
    free(e->links); free(e->nvuc);
    memset(e, 0, sizeof *e);
}

static int entry_copy(struct nvg_sc_entry *d, const struct nvg_sc_entry *s)
{
    memset(d, 0, sizeof *d);
    d->info = s->info; d->use = s->use;
    if (s->links && !(d->links = strdup(s->links))) return -1;
    if (!(d->nvuc = malloc(s->nvuc_len ? s->nvuc_len : 1))) { free(d->links); d->links = NULL; return -1; }
    if (s->nvuc_len) memcpy(d->nvuc, s->nvuc, s->nvuc_len);
    d->nvuc_len = s->nvuc_len;
    return 0;
}

static void put32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
static uint32_t get32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

static size_t record_size(const struct nvg_sc_entry *e)
{
    return 8 + 32 + 4 + sizeof e->info + 4 + 4 + (e->links ? strlen(e->links) : 0) + 4 + e->nvuc_len;
}

static void record_write(uint8_t *p, const uint8_t key[32], const struct nvg_sc_entry *e)
{
    size_t ll = e->links ? strlen(e->links) : 0;
    memcpy(p, "NVSC", 4); put32(p + 4, 1); p += 8;
    memcpy(p, key, 32); p += 32;
    put32(p, (uint32_t)sizeof e->info); p += 4;
    struct air2nvvm_info info;
    memset(&info, 0, sizeof info);   /* no stray padding bytes in a file */
    info = e->info;
    memcpy(p, &info, sizeof info); p += sizeof info;
    put32(p, e->use); p += 4;
    put32(p, (uint32_t)ll); p += 4;
    if (ll) memcpy(p, e->links, ll);
    p += ll;
    put32(p, (uint32_t)e->nvuc_len); p += 4;
    if (e->nvuc_len) memcpy(p, e->nvuc, e->nvuc_len);
}

/* parses one record of exactly n bytes; key_out: its key */
static int record_read(const uint8_t *p, size_t n, uint8_t key_out[32], struct nvg_sc_entry *e)
{
    memset(e, 0, sizeof *e);
    size_t at = 0;
#define NEED(k) do { if (n - at < (size_t)(k)) return NVG_SC_BAD; } while (0)
    NEED(8 + 32 + 4);
    if (memcmp(p, "NVSC", 4) || get32(p + 4) != 1) return NVG_SC_BAD;
    memcpy(key_out, p + 8, 32); at = 40;
    if (get32(p + at) != sizeof e->info) return NVG_SC_BAD;
    at += 4;
    NEED(sizeof e->info + 8);
    memcpy(&e->info, p + at, sizeof e->info); at += sizeof e->info;
    e->use = get32(p + at); at += 4;
    uint32_t ll = get32(p + at); at += 4;
    NEED((size_t)ll + 4);
    if (ll) {
        if (memchr(p + at, 0, ll)) return NVG_SC_BAD;
        if (!(e->links = malloc((size_t)ll + 1))) return NVG_SC_NO_MEMORY;
        memcpy(e->links, p + at, ll); e->links[ll] = 0;
    }
    at += ll;
    uint32_t nl = get32(p + at); at += 4;
    if (n - at != nl) { nvg_sc_entry_free(e); return NVG_SC_BAD; }
    if (!(e->nvuc = malloc(nl ? nl : 1))) { nvg_sc_entry_free(e); return NVG_SC_NO_MEMORY; }
    memcpy(e->nvuc, p + at, nl); e->nvuc_len = nl;
#undef NEED
    return NVG_SC_OK;
}

/* ==== the cache ===================================================================================================== */
struct slot { uint8_t key[32]; struct nvg_sc_entry e; };

struct nvg_shader_cache {
    struct nvg_sc_id id;
    char *dir;                    /* app cache; NULL for an archive */
    uint64_t max_bytes, bytes;
    pthread_mutex_t mu;
    struct slot *slots; size_t n, cap;   /* archive: entries in insertion order */
    size_t *index; size_t index_cap;     /* archive: open addressing over slots (SIZE_MAX empty) */
    struct nvg_sc_stats st;
    unsigned tmp_seq;
};

static size_t key_hash(const uint8_t key[32]) { size_t h; memcpy(&h, key, sizeof h); return h; }

static int reindex(struct nvg_shader_cache *c, size_t cap)
{
    size_t *ix = malloc(cap * sizeof *ix);
    if (!ix) return -1;
    for (size_t i = 0; i < cap; i++) ix[i] = SIZE_MAX;
    for (size_t i = 0; i < c->n; i++) {
        size_t h = key_hash(c->slots[i].key) & (cap - 1);
        while (ix[h] != SIZE_MAX) h = (h + 1) & (cap - 1);
        ix[h] = i;
    }
    free(c->index); c->index = ix; c->index_cap = cap;
    return 0;
}

static struct slot *find(struct nvg_shader_cache *c, const uint8_t key[32])
{
    if (!c->index_cap) return NULL;
    for (size_t h = key_hash(key) & (c->index_cap - 1); c->index[h] != SIZE_MAX; h = (h + 1) & (c->index_cap - 1))
        if (!memcmp(c->slots[c->index[h]].key, key, 32)) return &c->slots[c->index[h]];
    return NULL;
}

/* takes e over */
static int mem_put(struct nvg_shader_cache *c, const uint8_t key[32], struct nvg_sc_entry *e)
{
    struct slot *s = find(c, key);
    if (s) { c->bytes -= record_size(&s->e); nvg_sc_entry_free(&s->e); s->e = *e; c->bytes += record_size(e); return NVG_SC_OK; }
    if (c->n == c->cap) {
        size_t nc = c->cap ? c->cap * 2 : 64;
        struct slot *q = realloc(c->slots, nc * sizeof *q);
        if (!q) return NVG_SC_NO_MEMORY;
        c->slots = q; c->cap = nc;
    }
    if ((c->n + 1) * 2 > c->index_cap && reindex(c, c->index_cap ? c->index_cap * 2 : 128)) return NVG_SC_NO_MEMORY;
    memcpy(c->slots[c->n].key, key, 32); c->slots[c->n].e = *e;
    size_t h = key_hash(key) & (c->index_cap - 1);
    while (c->index[h] != SIZE_MAX) h = (h + 1) & (c->index_cap - 1);
    c->index[h] = c->n++;
    c->bytes += record_size(e);
    return NVG_SC_OK;
}

static int mkdirs(const char *path)
{
    char p[4096];
    if ((size_t)snprintf(p, sizeof p, "%s", path) >= sizeof p) return -1;
    for (char *q = p + 1; *q; q++) {
        if (*q != '/') continue;
        *q = 0;
        if (mkdir(p, 0700) && errno != EEXIST) return -1;
        *q = '/';
    }
    return mkdir(p, 0700) && errno != EEXIST ? -1 : 0;
}

static int ends_with(const char *s, const char *t) { size_t a = strlen(s), b = strlen(t); return a >= b && !strcmp(s + a - b, t); }

static uint64_t dir_bytes(const char *dir)
{
    DIR *d = opendir(dir);
    uint64_t n = 0;
    if (!d) return 0;
    for (struct dirent *e; (e = readdir(d));) {
        if (!ends_with(e->d_name, ".nvgsc")) continue;
        char p[4096]; struct stat st;
        if ((size_t)snprintf(p, sizeof p, "%s/%s", dir, e->d_name) < sizeof p && !stat(p, &st)) n += (uint64_t)st.st_size;
    }
    closedir(d);
    return n;
}

struct nvg_shader_cache *nvg_shader_cache_create(const struct nvg_sc_id *identity, const char *dir, uint64_t max_bytes)
{
    struct nvg_shader_cache *c = calloc(1, sizeof *c);
    if (!c) return NULL;
    c->id = *identity;
    c->max_bytes = max_bytes ? max_bytes : (uint64_t)1 << 30;
    pthread_mutex_init(&c->mu, NULL);
    if (dir) {
        if (mkdirs(dir) || !(c->dir = strdup(dir))) { nvg_shader_cache_destroy(c); return NULL; }
        c->bytes = dir_bytes(dir);
    }
    return c;
}

void nvg_shader_cache_destroy(struct nvg_shader_cache *c)
{
    if (!c) return;
    for (size_t i = 0; i < c->n; i++) nvg_sc_entry_free(&c->slots[i].e);
    free(c->slots); free(c->index); free(c->dir);
    pthread_mutex_destroy(&c->mu);
    free(c);
}

const struct nvg_sc_id *nvg_shader_cache_id(const struct nvg_shader_cache *c) { return &c->id; }

static void hex(const uint8_t *b, size_t n, char *out)
{
    static const char d[] = "0123456789abcdef";
    for (size_t i = 0; i < n; i++) { out[2 * i] = d[b[i] >> 4]; out[2 * i + 1] = d[b[i] & 15]; }
    out[2 * n] = 0;
}

static int is_id_name(const char *s)
{
    if (strlen(s) != 64) return 0;
    for (; *s; s++) if (!((*s >= '0' && *s <= '9') || (*s >= 'a' && *s <= 'f'))) return 0;
    return 1;
}

int nvg_shader_cache_app_dir(const char *base, const struct nvg_sc_id *identity, char *out, size_t out_len)
{
    char h[65];
    hex(identity->b, 32, h);
    if ((size_t)snprintf(out, out_len, "%s/%s", base, h) >= out_len || mkdirs(out)) return -1;
    /* other identities' directories: an older NVGMetal, other templates or another driver; their entries can never
     * match again. Only our own files go, and the directory only if that leaves it empty. */
    DIR *d = opendir(base);
    if (!d) return 0;
    for (struct dirent *e; (e = readdir(d));) {
        if (!is_id_name(e->d_name) || !strcmp(e->d_name, h)) continue;
        char sub[4096];
        if ((size_t)snprintf(sub, sizeof sub, "%s/%s", base, e->d_name) >= sizeof sub) continue;
        DIR *s = opendir(sub);
        if (!s) continue;
        for (struct dirent *f; (f = readdir(s));) {
            if (!ends_with(f->d_name, ".nvgsc") && !ends_with(f->d_name, ".tmp")) continue;
            char p[4096];
            if ((size_t)snprintf(p, sizeof p, "%s/%s", sub, f->d_name) < sizeof p) unlink(p);
        }
        closedir(s);
        rmdir(sub);
    }
    closedir(d);
    return 0;
}

static void entry_path(const struct nvg_shader_cache *c, const uint8_t key[32], char *p, size_t n)
{
    char h[65];
    hex(key, 32, h);
    snprintf(p, n, "%s/%s.nvgsc", c->dir, h);
}

static int file_get(struct nvg_shader_cache *c, const uint8_t key[32], struct nvg_sc_entry *out)
{
    char path[4096];
    entry_path(c, key, path, sizeof path);
    size_t n = 0;
    uint8_t *b = slurp(path, &n);
    if (!b) return errno == ENOENT ? NVG_SC_MISS : NVG_SC_IO;
    int r = NVG_SC_BAD;
    if (n > 64) {
        uint8_t sum[32], k[32];
        struct nvg_sha256 s;
        nvg_sha256_init(&s); nvg_sha256_update(&s, b, n - 32); nvg_sha256_final(&s, sum);
        if (!memcmp(sum, b + n - 32, 32) && !memcmp(b + n - 64, c->id.b, 32)) {
            r = record_read(b, n - 64, k, out);
            if (r == NVG_SC_OK && memcmp(k, key, 32)) { nvg_sc_entry_free(out); r = NVG_SC_BAD; }
        }
    }
    free(b);
    if (r == NVG_SC_BAD) { unlink(path); c->st.bad++; return NVG_SC_MISS; }   /* damaged or foreign: a miss, made again */
    return r;
}

static int file_put(struct nvg_shader_cache *c, const uint8_t key[32], const struct nvg_sc_entry *e)
{
    size_t rn = record_size(e), n = rn + 64;
    if (c->bytes + n > c->max_bytes) return NVG_SC_FULL;
    uint8_t *b = malloc(n);
    if (!b) return NVG_SC_NO_MEMORY;
    record_write(b, key, e);
    memcpy(b + rn, c->id.b, 32);
    struct nvg_sha256 s;
    nvg_sha256_init(&s); nvg_sha256_update(&s, b, rn + 32); nvg_sha256_final(&s, b + rn + 32);
    char path[4096], tmp[4200];
    entry_path(c, key, path, sizeof path);
    snprintf(tmp, sizeof tmp, "%s.%ld.%u.tmp", path, (long)getpid(), c->tmp_seq++);
    FILE *f = fopen(tmp, "wb");
    int ok = f && fwrite(b, 1, n, f) == n;
    if (f && fclose(f)) ok = 0;
    free(b);
    if (!ok || rename(tmp, path)) { unlink(tmp); return NVG_SC_IO; }
    c->bytes += n;
    return NVG_SC_OK;
}

int nvg_shader_cache_get(struct nvg_shader_cache *c, const uint8_t key[32], struct nvg_sc_entry *out)
{
    memset(out, 0, sizeof *out);
    pthread_mutex_lock(&c->mu);
    int r;
    if (c->dir) r = file_get(c, key, out);
    else {
        struct slot *s = find(c, key);
        r = !s ? NVG_SC_MISS : entry_copy(out, &s->e) ? NVG_SC_NO_MEMORY : NVG_SC_OK;
    }
    if (r == NVG_SC_OK) c->st.hits++; else if (r == NVG_SC_MISS) c->st.misses++;
    pthread_mutex_unlock(&c->mu);
    return r;
}

int nvg_shader_cache_put(struct nvg_shader_cache *c, const uint8_t key[32], const struct nvg_sc_entry *e)
{
    if ((e->nvuc_len && !e->nvuc) || e->nvuc_len > UINT32_MAX || (e->links && strlen(e->links) > UINT32_MAX)) return NVG_SC_BAD;
    pthread_mutex_lock(&c->mu);
    int r;
    if (c->dir) r = file_put(c, key, e);
    else {
        struct nvg_sc_entry cp;
        r = entry_copy(&cp, e) ? NVG_SC_NO_MEMORY : mem_put(c, key, &cp);
        if (r) nvg_sc_entry_free(&cp);
    }
    if (r == NVG_SC_OK) c->st.stores++; else c->st.failed_stores++;
    pthread_mutex_unlock(&c->mu);
    return r;
}

size_t nvg_shader_cache_serialize(struct nvg_shader_cache *c, uint8_t *out, size_t cap)
{
    pthread_mutex_lock(&c->mu);
    size_t n = 8 + 32 + 4 + 32;
    for (size_t i = 0; i < c->n; i++) n += 4 + record_size(&c->slots[i].e);
    if (!c->dir && out && cap >= n && c->n <= UINT32_MAX) {
        uint8_t *p = out;
        memcpy(p, "NVGMBA01", 8); memcpy(p + 8, c->id.b, 32); put32(p + 40, (uint32_t)c->n); p += 44;
        for (size_t i = 0; i < c->n; i++) {
            size_t rn = record_size(&c->slots[i].e);
            put32(p, (uint32_t)rn); record_write(p + 4, c->slots[i].key, &c->slots[i].e); p += 4 + rn;
        }
        struct nvg_sha256 s;
        nvg_sha256_init(&s); nvg_sha256_update(&s, out, n - 32); nvg_sha256_final(&s, p);
    }
    pthread_mutex_unlock(&c->mu);
    return c->dir ? 0 : n;
}

int nvg_shader_cache_load(struct nvg_shader_cache *c, const uint8_t *p, size_t n)
{
    if (c->dir) return NVG_SC_BAD;
    if (n < 76 || memcmp(p, "NVGMBA01", 8)) return NVG_SC_BAD;
    uint8_t sum[32];
    struct nvg_sha256 s;
    nvg_sha256_init(&s); nvg_sha256_update(&s, p, n - 32); nvg_sha256_final(&s, sum);
    if (memcmp(sum, p + n - 32, 32)) return NVG_SC_BAD;
    if (memcmp(p + 8, c->id.b, 32)) return NVG_SC_STALE;
    uint32_t cnt = get32(p + 40);
    size_t at = 44, end = n - 32;
    pthread_mutex_lock(&c->mu);
    int r = NVG_SC_OK;
    for (uint32_t i = 0; i < cnt && r == NVG_SC_OK; i++) {
        if (end - at < 4) { r = NVG_SC_BAD; break; }
        uint32_t rn = get32(p + at); at += 4;
        if (end - at < rn) { r = NVG_SC_BAD; break; }
        uint8_t key[32];
        struct nvg_sc_entry e;
        if ((r = record_read(p + at, rn, key, &e)) == NVG_SC_OK && (r = mem_put(c, key, &e))) nvg_sc_entry_free(&e);
        at += rn;
    }
    if (r == NVG_SC_OK && at != end) r = NVG_SC_BAD;
    if (r) {   /* all or nothing */
        for (size_t i = 0; i < c->n; i++) nvg_sc_entry_free(&c->slots[i].e);
        c->n = 0; c->bytes = 0;
        if (c->index) for (size_t i = 0; i < c->index_cap; i++) c->index[i] = SIZE_MAX;
    }
    pthread_mutex_unlock(&c->mu);
    return r;
}

void nvg_shader_cache_stats(struct nvg_shader_cache *c, struct nvg_sc_stats *out)
{
    pthread_mutex_lock(&c->mu);
    *out = c->st;
    out->entries = c->dir ? 0 : c->n;
    out->bytes = c->bytes;
    pthread_mutex_unlock(&c->mu);
}
