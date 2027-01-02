/* SPDX-License-Identifier: GPL-3.0-only */
/* NVGMetal D1: the journal of an app's stage recipes (nvg_shader_recipes.h). */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "nvg_shader_recipes.h"
#include "nvg_shader_cache.h"
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/* File: magic, then the struct sizes this build records, then records: 'B' (an AIR: u32 length, SHA-256, bytes) and
 * 'R' (a recipe: u32 length, then its fields). All integers little-endian as the machine writes them (one machine). */
static const char MAGIC[8] = { 'N', 'V', 'G', 'R', 'C', 'P', '1', 0 };
struct hdr { char magic[8]; uint32_t rs_size, reads_size; };

struct nvg_recipes {
    pthread_mutex_t mu;
    char *path;
    int fd;
    uint64_t bytes;
    uint8_t (*keys)[32]; size_t nkeys, capkeys;   /* recipes in the journal */
    uint8_t (*airs)[32]; size_t nairs, capairs;   /* AIRs in the journal */
};

static int grow(void **p, size_t *cap, size_t need, size_t size)
{
    if (need <= *cap) return 0;
    size_t n = *cap ? *cap * 2 : 16;
    while (n < need) n *= 2;
    void *q = realloc(*p, n * size);
    if (!q) return -1;
    *p = q; *cap = n;
    return 0;
}
static int has(uint8_t (*v)[32], size_t n, const uint8_t k[32])
{
    for (size_t i = 0; i < n; i++) if (!memcmp(v[i], k, 32)) return 1;
    return 0;
}
static uint8_t *slurp(const char *path, size_t *n)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    uint8_t *b = NULL;
    if (!fseek(f, 0, SEEK_END)) {
        long l = ftell(f);
        if (l > 0 && !fseek(f, 0, SEEK_SET) && (b = malloc((size_t)l)) && fread(b, 1, (size_t)l, f) != (size_t)l) { free(b); b = NULL; }
        *n = l > 0 ? (size_t)l : 0;
    }
    fclose(f);
    return b;
}

/* ---- the recipe's bytes ------------------------------------------------------------------------------------------- */
struct buf { uint8_t *p; size_t n, cap; int bad; };
static void put(struct buf *b, const void *p, size_t n)
{
    if (b->bad || grow((void **)&b->p, &b->cap, b->n + n, 1)) { b->bad = 1; return; }
    memcpy(b->p + b->n, p, n); b->n += n;
}
static void put_u32(struct buf *b, uint32_t v) { put(b, &v, 4); }
static void put_str(struct buf *b, const char *s)
{
    if (!s) { put_u32(b, UINT32_MAX); return; }
    const uint32_t n = (uint32_t)strlen(s);
    put_u32(b, n); put(b, s, n);
}
static void air_sha(const void *air, size_t n, uint8_t out[32])
{
    struct nvg_sha256 h;
    nvg_sha256_init(&h); nvg_sha256_update(&h, air, n); nvg_sha256_final(&h, out);
}
/* the recipe's fields (also its identity: their SHA-256) */
static int recipe_bytes(struct buf *b, int stage, const struct nvg_shader_fn *fn, const struct nvg_render_state *rs,
                        const struct nvg_fragment_reads *reads, const char *link, const uint8_t air[32])
{
    put_u32(b, (uint32_t)stage);
    put(b, fn->local, sizeof fn->local);
    put_u32(b, rs ? (uint32_t)sizeof *rs : 0); if (rs) put(b, rs, sizeof *rs);
    put_u32(b, reads ? (uint32_t)sizeof *reads : 0); if (reads) put(b, reads, sizeof *reads);
    put_str(b, fn->entry);
    put_str(b, link);
    put_u32(b, (uint32_t)(fn->argc > 0 ? fn->argc : 0));
    for (int i = 0; i < fn->argc; i++) put_str(b, fn->argv[i]);
    put(b, air, 32);
    return b->bad ? -1 : 0;
}

/* ---- reading a journal -------------------------------------------------------------------------------------------- */
struct rec { const uint8_t *p; size_t n; };
struct parsed {
    uint8_t *file; size_t len;
    struct { uint8_t sha[32]; const uint8_t *p; size_t n; } *airs; size_t nairs, capairs;
    struct rec *recs; size_t nrecs, caprecs;
    int same_build;
};
static void parsed_free(struct parsed *x) { free(x->file); free(x->airs); free(x->recs); }
static int parse(const char *path, struct parsed *x)
{
    memset(x, 0, sizeof *x);
    if (!(x->file = slurp(path, &x->len))) return -1;
    struct hdr h;
    if (x->len < sizeof h) return -1;
    memcpy(&h, x->file, sizeof h);
    if (memcmp(h.magic, MAGIC, sizeof MAGIC)) return -1;
    x->same_build = h.rs_size == sizeof(struct nvg_render_state) && h.reads_size == sizeof(struct nvg_fragment_reads);
    size_t o = sizeof h;
    while (o + 5 <= x->len) {
        const uint8_t tag = x->file[o];
        uint32_t n;
        memcpy(&n, x->file + o + 1, 4);
        if (n > x->len - o - 5) break;                         /* a record cut short (a crash mid-write): the end */
        const uint8_t *p = x->file + o + 5;
        if (tag == 'B' && n >= 32) {
            if (grow((void **)&x->airs, &x->capairs, x->nairs + 1, sizeof *x->airs)) return -1;
            memcpy(x->airs[x->nairs].sha, p, 32); x->airs[x->nairs].p = p + 32; x->airs[x->nairs].n = n - 32;
            x->nairs++;
        } else if (tag == 'R' && n >= 32) {
            if (grow((void **)&x->recs, &x->caprecs, x->nrecs + 1, sizeof *x->recs)) return -1;
            x->recs[x->nrecs++] = (struct rec){ p, n };
        } else break;
        o += 5 + n;
    }
    return 0;
}

/* ---- the journal -------------------------------------------------------------------------------------------------- */
struct nvg_recipes *nvg_recipes_open(const char *path)
{
    struct nvg_recipes *r = calloc(1, sizeof *r);
    if (!r || !(r->path = strdup(path))) { free(r); return NULL; }
    r->fd = -1;
    pthread_mutex_init(&r->mu, NULL);
    struct parsed x;
    int fresh = parse(path, &x) || !x.same_build;
    if (!fresh) {
        for (size_t i = 0; i < x.nrecs; i++)
            if (!grow((void **)&r->keys, &r->capkeys, r->nkeys + 1, 32)) memcpy(r->keys[r->nkeys++], x.recs[i].p, 32);
        for (size_t i = 0; i < x.nairs; i++)
            if (!grow((void **)&r->airs, &r->capairs, r->nairs + 1, 32)) memcpy(r->airs[r->nairs++], x.airs[i].sha, 32);
        r->bytes = x.len;
    }
    parsed_free(&x);
    r->fd = open(path, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC | (fresh ? O_TRUNC : 0), 0600);
    if (r->fd < 0) { nvg_recipes_close(r); return NULL; }
    if (fresh) {
        struct hdr h;
        memcpy(h.magic, MAGIC, sizeof MAGIC);
        h.rs_size = sizeof(struct nvg_render_state); h.reads_size = sizeof(struct nvg_fragment_reads);
        if (write(r->fd, &h, sizeof h) != (ssize_t)sizeof h) { nvg_recipes_close(r); return NULL; }
        r->bytes = sizeof h;
    }
    return r;
}

void nvg_recipes_close(struct nvg_recipes *r)
{
    if (!r) return;
    if (r->fd >= 0) close(r->fd);
    pthread_mutex_destroy(&r->mu);
    free(r->keys); free(r->airs); free(r->path); free(r);
}

unsigned nvg_recipes_count(struct nvg_recipes *r)
{
    pthread_mutex_lock(&r->mu);
    unsigned n = (unsigned)r->nkeys;
    pthread_mutex_unlock(&r->mu);
    return n;
}

/* one record in one write (O_APPEND): a reader never sees half of one, a crash leaves at most a cut tail */
static int append(struct nvg_recipes *r, char tag, const uint8_t *head, size_t hn, const void *body, size_t bn)
{
    const uint64_t n = 5 + hn + bn;
    if (r->bytes + n > NVG_RECIPES_MAX_BYTES || hn + bn > UINT32_MAX) return -1;
    uint8_t *b = malloc(n);
    if (!b) return -1;
    const uint32_t len = (uint32_t)(hn + bn);
    b[0] = (uint8_t)tag; memcpy(b + 1, &len, 4); memcpy(b + 5, head, hn); if (bn) memcpy(b + 5 + hn, body, bn);
    const ssize_t w = write(r->fd, b, n);
    free(b);
    if (w != (ssize_t)n) return -1;
    r->bytes += n;
    return 0;
}

void nvg_recipes_note(void *ctx, int stage, const struct nvg_shader_fn *fn, const struct nvg_render_state *rs,
                      const struct nvg_fragment_reads *reads, const char *link)
{
    struct nvg_recipes *r = ctx;
    if (!r || !fn || !fn->air || !fn->air_len) return;
    uint8_t air[32], key[32];
    air_sha(fn->air, fn->air_len, air);
    struct buf b = { 0 };
    if (recipe_bytes(&b, stage, fn, rs, reads, link, air)) { free(b.p); return; }
    struct nvg_sha256 h;
    nvg_sha256_init(&h); nvg_sha256_update(&h, b.p, b.n); nvg_sha256_final(&h, key);
    pthread_mutex_lock(&r->mu);
    if (!has(r->keys, r->nkeys, key)) {
        int ok = 1;
        if (!has(r->airs, r->nairs, air)) {
            ok = !append(r, 'B', air, 32, fn->air, fn->air_len) && !grow((void **)&r->airs, &r->capairs, r->nairs + 1, 32);
            if (ok) memcpy(r->airs[r->nairs++], air, 32);
        }
        if (ok && !append(r, 'R', key, 32, b.p, b.n) && !grow((void **)&r->keys, &r->capkeys, r->nkeys + 1, 32))
            memcpy(r->keys[r->nkeys++], key, 32);
    }
    pthread_mutex_unlock(&r->mu);
    free(b.p);
}

/* ---- warming -------------------------------------------------------------------------------------------------------- */
struct rd { const uint8_t *p; size_t n, o; int bad; };
static const void *take(struct rd *d, size_t n)
{
    if (d->bad || n > d->n - d->o) { d->bad = 1; return NULL; }
    const void *p = d->p + d->o; d->o += n;
    return p;
}
static uint32_t take_u32(struct rd *d) { const void *p = take(d, 4); uint32_t v = 0; if (p) memcpy(&v, p, 4); return v; }
static char *take_str(struct rd *d)
{
    const uint32_t n = take_u32(d);
    if (d->bad || n == UINT32_MAX) return NULL;
    const char *p = take(d, n);
    char *s = p ? malloc((size_t)n + 1) : NULL;
    if (!s) { d->bad = 1; return NULL; }
    memcpy(s, p, n); s[n] = 0;
    return s;
}

int nvg_recipes_warm(const char *path, struct nvg_shader *s, void (*lock)(void), void (*unlock)(void), int (*stop)(void *),
                     void *ctx, struct nvg_recipes_warm_stats *st)
{
    return nvg_recipes_replay(path, s, lock, unlock, stop, ctx, st, NULL, NULL);
}

int nvg_recipes_replay(const char *path, struct nvg_shader *s, void (*lock)(void), void (*unlock)(void), int (*stop)(void *),
                       void *ctx, struct nvg_recipes_warm_stats *st, nvg_recipes_report_fn report, void *rctx)
{
    memset(st, 0, sizeof *st);
    struct parsed x;
    if (parse(path, &x)) { parsed_free(&x); return -1; }
    st->recipes = (unsigned)x.nrecs;
    if (!x.same_build) { st->skipped = st->recipes; parsed_free(&x); return 0; }
    for (size_t i = 0; i < x.nrecs; i++) {
        if (stop && stop(ctx)) { st->stopped = 1; break; }
        struct rd d = { x.recs[i].p, x.recs[i].n, 32, 0 };
        struct nvg_render_state rs; struct nvg_fragment_reads reads;
        struct nvg_shader_fn fn;
        memset(&fn, 0, sizeof fn);
        const int stage = (int)take_u32(&d);
        const void *lp = take(&d, sizeof fn.local);
        if (lp) memcpy(fn.local, lp, sizeof fn.local);
        const uint32_t rsn = take_u32(&d);
        const void *rsp = rsn == sizeof rs ? take(&d, rsn) : (rsn ? (d.bad = 1, NULL) : NULL);
        if (rsp) memcpy(&rs, rsp, sizeof rs);
        const uint32_t rdn = take_u32(&d);
        const void *rdp = rdn == sizeof reads ? take(&d, rdn) : (rdn ? (d.bad = 1, NULL) : NULL);
        if (rdp) memcpy(&reads, rdp, sizeof reads);
        char *entry = take_str(&d), *link = take_str(&d);
        const uint32_t argc = take_u32(&d);
        char **argv = !d.bad && argc <= 64 ? calloc(argc ? argc : 1, sizeof *argv) : NULL;
        if (!argv) d.bad = 1;
        for (uint32_t k = 0; !d.bad && k < argc; k++) argv[k] = take_str(&d);
        const uint8_t *sha = take(&d, 32);
        size_t a = 0;
        while (sha && a < x.nairs && memcmp(x.airs[a].sha, sha, 32)) a++;
        if (d.bad || !sha || a == x.nairs) st->skipped++;
        else {
            fn.air = x.airs[a].p; fn.air_len = x.airs[a].n; fn.entry = entry;
            fn.argc = (int)argc; fn.argv = (const char *const *)argv;
            struct nvg_shader_stage out;
            if (lock) lock();
            const int r = nvg_shader_stage_nvuc(s, &fn, stage, rsp ? &rs : NULL, rdp ? &reads : NULL, link, &out);
            if (unlock) unlock();
            if (r == NVG_SHADER_OK) st->done++; else st->failed++;
            if (report) report(rctx, entry, stage, r, out.error);
            nvg_shader_stage_free(&out);
        }
        for (uint32_t k = 0; argv && k < argc; k++) free(argv[k]);
        free(argv); free(entry); free(link);
    }
    parsed_free(&x);
    return 0;
}
