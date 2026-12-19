/* SPDX-License-Identifier: Apache-2.0 */
/* nvg-core execution model, first slice: resource ids, hazard tracking and the device allocator (nvg_exec.h). */
#include "nvg_exec.h"
#include <stdlib.h>
#include <string.h>

/* ==== resource ids ================================================================================================ */
enum { RID_FREE = 0, RID_LIVE = 1, RID_PARKED = 2 };
struct nvg_rid_table {
    uint32_t n, nfree, live, parked;
    void **obj;
    uint32_t *epoch;
    uint8_t *state;
    uint64_t *until;
    uint32_t *freelist;          /* stack of free slots */
    uint32_t *parklist;          /* the parked slots (parked entries), so retiring costs what is parked, not the table */
};

struct nvg_rid_table *nvg_rid_table_create(uint32_t max_slots)
{
    struct nvg_rid_table *t = calloc(1, sizeof *t);
    if (!t || !max_slots) { free(t); return NULL; }
    t->n = max_slots;
    t->obj = calloc(max_slots, sizeof *t->obj);
    t->epoch = calloc(max_slots, sizeof *t->epoch);
    t->state = calloc(max_slots, 1);
    t->until = calloc(max_slots, sizeof *t->until);
    t->freelist = calloc(max_slots, sizeof *t->freelist);
    t->parklist = calloc(max_slots, sizeof *t->parklist);
    if (!t->obj || !t->epoch || !t->state || !t->until || !t->freelist || !t->parklist) { nvg_rid_table_destroy(t); return NULL; }
    for (uint32_t i = 0; i < max_slots; i++) {
        t->freelist[i] = max_slots - 1 - i;   /* slot 0 first */
        t->epoch[i] = 1;                      /* ids are >= 2^32 + 1: never 0 or the hazard table's tombstone */
    }
    t->nfree = max_slots;
    return t;
}

void nvg_rid_table_destroy(struct nvg_rid_table *t)
{
    if (!t) return;
    free(t->obj); free(t->epoch); free(t->state); free(t->until); free(t->freelist); free(t->parklist); free(t);
}

static int rid_slot(const struct nvg_rid_table *t, nvg_rid id, uint32_t *slot)
{
    uint32_t s = (uint32_t)id;
    if (!s || s > t->n) return -1;
    s--;
    if (t->state[s] != RID_LIVE || t->epoch[s] != (uint32_t)(id >> 32)) return -1;
    *slot = s;
    return 0;
}

nvg_rid nvg_rid_alloc(struct nvg_rid_table *t, void *object)
{
    if (!t->nfree) return 0;
    uint32_t s = t->freelist[--t->nfree];
    t->state[s] = RID_LIVE;
    t->obj[s] = object;
    t->live++;
    return ((uint64_t)t->epoch[s] << 32) | (uint64_t)(s + 1);
}

void *nvg_rid_lookup(const struct nvg_rid_table *t, nvg_rid id)
{
    uint32_t s;
    return rid_slot(t, id, &s) ? NULL : t->obj[s];
}

int nvg_rid_free(struct nvg_rid_table *t, nvg_rid id, uint64_t until)
{
    uint32_t s;
    if (rid_slot(t, id, &s)) return -1;
    t->state[s] = RID_PARKED;
    t->obj[s] = NULL;
    t->until[s] = until;
    t->live--;
    t->parklist[t->parked++] = s;
    return 0;
}

uint32_t nvg_rid_retire(struct nvg_rid_table *t, uint64_t completed)
{
    uint32_t released = 0, w = 0;
    for (uint32_t i = 0; i < t->parked; i++) {
        uint32_t s = t->parklist[i];
        if (t->until[s] > completed) { t->parklist[w++] = s; continue; }
        t->state[s] = RID_FREE;
        if (!++t->epoch[s]) t->epoch[s] = 1;   /* every old id of the slot is stale from now on; epoch 0 is never used */
        t->freelist[t->nfree++] = s;
        released++;
    }
    t->parked = w;
    return released;
}

uint32_t nvg_rid_live(const struct nvg_rid_table *t) { return t->live; }
uint32_t nvg_rid_parked(const struct nvg_rid_table *t) { return t->parked; }

/* ==== hazards ===================================================================================================== */
struct hz_sub {
    uint64_t w_stages, w_access;     /* last write (w_access 0 after a read-only layout transition) */
    uint64_t r_stages;               /* stages that read since that write */
    uint64_t vis_stages, vis_access; /* where the last write is already visible */
    uint32_t layout;
    uint8_t has_write;
    uint32_t pt_serial, pt_index;    /* dedup inside one barrier point */
    /* command-buffer (local) trackers only: the first use, resolved against the queue at submit time */
    uint8_t first;                   /* 0 untouched, 1 only reads in one layout so far, 2 closed */
    uint64_t first_stages, first_access;
    uint32_t first_layout;
};
struct hz_res {
    nvg_rid rid;                     /* 0: empty bucket, 1: tombstone */
    uint32_t mips, layers;           /* 0, 0 for a buffer */
    struct hz_sub *sub;              /* mips * layers entries (1 for a buffer) */
};
struct hz_pending {
    struct hz_res *res;              /* points into tab: valid only until tab grows (nvg_hz_point resolves it again by rid) */
    nvg_rid rid;
    uint32_t sub;
    uint64_t stages, access;
    uint32_t layout;
};
struct nvg_hz {
    struct hz_res *tab;
    size_t cap, used;                /* used counts tombstones too */
    uint32_t serial;
    struct hz_pending *pend;
    size_t pend_cap;
    nvg_hz_shape_fn shape;           /* non-NULL: a command buffer's local tracker */
    void *shape_ctx;
};

#define HZ_TOMB ((nvg_rid)1)

struct nvg_hz *nvg_hz_create(void)
{
    struct nvg_hz *h = calloc(1, sizeof *h);
    if (!h) return NULL;
    h->cap = 64;
    h->tab = calloc(h->cap, sizeof *h->tab);
    if (!h->tab) { free(h); return NULL; }
    return h;
}

struct nvg_hz *nvg_hz_create_local(nvg_hz_shape_fn shape, void *ctx)
{
    if (!shape) return NULL;
    struct nvg_hz *h = nvg_hz_create();
    if (h) { h->shape = shape; h->shape_ctx = ctx; }
    return h;
}

void nvg_hz_destroy(struct nvg_hz *h)
{
    if (!h) return;
    for (size_t i = 0; i < h->cap; i++)
        if (h->tab[i].rid > HZ_TOMB) free(h->tab[i].sub);
    free(h->tab); free(h->pend); free(h);
}

static size_t hz_hash(nvg_rid rid, size_t cap)
{
    uint64_t x = rid * 0x9e3779b97f4a7c15ull;
    return (size_t)(x >> 17) & (cap - 1);
}

static struct hz_res *hz_find(const struct nvg_hz *h, nvg_rid rid)
{
    if (rid <= HZ_TOMB) return NULL;
    for (size_t i = hz_hash(rid, h->cap), k = 0; k < h->cap; i = (i + 1) & (h->cap - 1), k++) {
        if (h->tab[i].rid == rid) return &h->tab[i];
        if (h->tab[i].rid == 0) return NULL;
    }
    return NULL;
}

static int hz_grow(struct nvg_hz *h)
{
    /* full of removed entries (resources created and released, C-079): rebuilt at the same size, so the table follows
     * what is alive and not every resource it ever saw; it doubles only when the live ones pass half of it */
    size_t live = 0;
    for (size_t i = 0; i < h->cap; i++) if (h->tab[i].rid > HZ_TOMB) live++;
    size_t ncap = (live + 1) * 2 > h->cap ? h->cap * 2 : h->cap;
    struct hz_res *n = calloc(ncap, sizeof *n);
    if (!n) return -1;
    for (size_t i = 0; i < h->cap; i++) {
        if (h->tab[i].rid <= HZ_TOMB) continue;
        size_t j = hz_hash(h->tab[i].rid, ncap);
        while (n[j].rid) j = (j + 1) & (ncap - 1);
        n[j] = h->tab[i];
    }
    free(h->tab);
    h->tab = n; h->cap = ncap;
    h->used = 0;
    for (size_t i = 0; i < ncap; i++) if (n[i].rid) h->used++;
    return 0;
}

static int hz_add(struct nvg_hz *h, nvg_rid rid, uint32_t mips, uint32_t layers, uint32_t layout)
{
    if (rid <= HZ_TOMB || hz_find(h, rid)) return -1;
    if ((h->used + 1) * 4 > h->cap * 3 && hz_grow(h)) return -1;
    size_t nsub = mips ? (size_t)mips * layers : 1;
    struct hz_sub *sub = calloc(nsub, sizeof *sub);
    if (!sub) return -1;
    for (size_t i = 0; i < nsub; i++) sub[i].layout = layout;
    size_t i = hz_hash(rid, h->cap);
    while (h->tab[i].rid > HZ_TOMB) i = (i + 1) & (h->cap - 1);
    if (!h->tab[i].rid) h->used++;
    h->tab[i].rid = rid; h->tab[i].mips = mips; h->tab[i].layers = layers; h->tab[i].sub = sub;
    return 0;
}

int nvg_hz_add_buffer(struct nvg_hz *h, nvg_rid rid) { return hz_add(h, rid, 0, 0, NVG_LAYOUT_UNDEFINED); }

int nvg_hz_add_image(struct nvg_hz *h, nvg_rid rid, uint32_t mips, uint32_t layers, uint32_t layout)
{
    if (!mips || !layers) return -1;
    return hz_add(h, rid, mips, layers, layout);
}

void nvg_hz_remove(struct nvg_hz *h, nvg_rid rid)
{
    struct hz_res *r = hz_find(h, rid);
    if (!r) return;
    free(r->sub);
    r->sub = NULL; r->rid = HZ_TOMB; r->mips = r->layers = 0;
}

size_t nvg_hz_capacity(const struct nvg_hz *h) { return h->cap; }

int nvg_hz_shape(const struct nvg_hz *h, nvg_rid rid, uint32_t *mips, uint32_t *layers)
{
    const struct hz_res *r = hz_find(h, rid);
    if (!r) return -1;
    *mips = r->mips; *layers = r->layers;
    return 0;
}

int nvg_hz_written(const struct nvg_hz *h, nvg_rid rid)
{
    const struct hz_res *r = hz_find(h, rid);
    if (!r) return -1;
    size_t n = r->mips ? (size_t)r->mips * r->layers : 1;
    for (size_t i = 0; i < n; i++)
        if (r->sub[i].has_write || (r->sub[i].first_access & NVG_ACCESS_WRITE_MASK)) return 1;
    return 0;
}
uint64_t nvg_hz_access(const struct nvg_hz *h, nvg_rid rid)
{
    const struct hz_res *r = hz_find(h, rid);
    if (!r) return 0;
    uint64_t a = 0;
    size_t n = r->mips ? (size_t)r->mips * r->layers : 1;
    for (size_t i = 0; i < n; i++) a |= r->sub[i].w_access | r->sub[i].vis_access | r->sub[i].first_access;
    return a;
}
uint32_t nvg_hz_layout(const struct nvg_hz *h, nvg_rid rid, uint32_t mip, uint32_t layer)
{
    const struct hz_res *r = hz_find(h, rid);
    if (!r || !r->mips || mip >= r->mips || layer >= r->layers) return UINT32_MAX;
    return r->sub[(size_t)mip * r->layers + layer].layout;
}

/* The barrier one subresource needs before a use, and its state afterwards. */
struct hz_step {
    uint64_t src_stages, src_access, dst_stages, dst_access;
    int image_barrier;               /* layout change */
    uint32_t old_layout;
    struct hz_sub next;
};

static void hz_eval(const struct hz_res *r, const struct hz_sub *s, const struct hz_pending *p, struct hz_step *o)
{
    uint64_t wr = p->access & NVG_ACCESS_WRITE_MASK;
    memset(o, 0, sizeof *o);
    o->next = *s;
    if (r->mips && s->layout != p->layout) {
        /* layout transition: it is itself a write, ordered after every earlier write and read of the subresource */
        o->image_barrier = 1;
        o->old_layout = s->layout;
        o->src_stages = s->w_stages | s->r_stages;
        o->src_access = s->has_write ? s->w_access : 0;
        o->dst_stages = p->stages;
        o->dst_access = p->access;
        o->next.layout = p->layout;
        o->next.has_write = 1;
        o->next.w_stages = p->stages;
        o->next.w_access = wr;       /* the transition's own writes are already visible to the dst scope */
        o->next.r_stages = wr ? 0 : p->stages;
        o->next.vis_stages = p->stages;
        o->next.vis_access = p->access;
        return;
    }
    if (wr) {
        if (s->has_write || s->r_stages) {   /* WAW (memory) and WAR (execution) */
            o->src_stages = s->w_stages | s->r_stages;
            o->src_access = s->has_write ? s->w_access : 0;
            o->dst_stages = p->stages;
            o->dst_access = p->access;
        }
        o->next.has_write = 1;
        o->next.w_stages = p->stages;
        o->next.w_access = wr;
        o->next.r_stages = 0;
        o->next.vis_stages = p->stages;
        o->next.vis_access = p->access;
        return;
    }
    /* read after write: only where the write is not visible yet */
    if (s->has_write && ((p->stages & ~s->vis_stages) || (p->access & ~s->vis_access))) {
        o->src_stages = s->w_stages;
        o->src_access = s->w_access;
        o->dst_stages = p->stages;
        o->dst_access = p->access;
        o->next.vis_stages |= p->stages;
        o->next.vis_access |= p->access;
    }
    o->next.r_stages |= p->stages;
}

/* A local tracker defers what happened before the command buffer: the first reads (in one layout) or the first write
 * of a subresource need no barrier here; they are recorded and resolved against the queue at submit time. */
static void hz_step_local(const struct hz_res *r, const struct hz_sub *s, const struct hz_pending *p, struct hz_step *o)
{
    uint64_t wr = p->access & NVG_ACCESS_WRITE_MASK;
    if (s->first == 2 || (s->first == 1 && (wr || (r->mips && s->layout != p->layout)))) {
        hz_eval(r, s, p, o);
        o->next.first = 2;
        return;
    }
    memset(o, 0, sizeof *o);
    o->next = *s;
    if (s->first == 0) {
        o->next.first_stages = p->stages;
        o->next.first_access = p->access;
        o->next.first_layout = p->layout;
        o->next.layout = p->layout;
    } else {
        o->next.first_stages |= p->stages;
        o->next.first_access |= p->access;
    }
    if (wr) {
        o->next.first = 2;
        o->next.has_write = 1;
        o->next.w_stages = p->stages;
        o->next.w_access = wr;
        o->next.r_stages = 0;
        o->next.vis_stages = p->stages;
        o->next.vis_access = p->access;
    } else {
        o->next.first = 1;
        o->next.r_stages |= p->stages;
    }
}

static void hz_step(const struct nvg_hz *h, const struct hz_res *r, const struct hz_sub *s, const struct hz_pending *p,
                    struct hz_step *o)
{
    if (h->shape) hz_step_local(r, s, p, o); else hz_eval(r, s, p, o);
}

static int hz_same(const struct nvg_hz_image_barrier *a, const struct nvg_hz_image_barrier *b)
{
    return a->rid == b->rid && a->src_stages == b->src_stages && a->src_access == b->src_access &&
           a->dst_stages == b->dst_stages && a->dst_access == b->dst_access &&
           a->old_layout == b->old_layout && a->new_layout == b->new_layout;
}

/* Coalesces with the previous barrier: the next layer of the same mip. */
static void hz_add_image_barrier(struct nvg_hz_barriers *out, const struct nvg_hz_image_barrier *b)
{
    struct nvg_hz_image_barrier *prev = out->image_needed && out->image_needed <= out->image_cap
                                        ? &out->image[out->image_needed - 1] : NULL;
    if (prev && hz_same(prev, b) && prev->mip_count == 1 && prev->base_mip == b->base_mip &&
        prev->base_layer + prev->layer_count == b->base_layer) {
        prev->layer_count++;
        return;
    }
    if (out->image_needed < out->image_cap) out->image[out->image_needed] = *b;
    out->image_needed++;
}

/* Merges whole mip runs: [mip m, layers a..b] followed by [mip m+1, layers a..b]. */
static size_t hz_merge_mips(struct nvg_hz_image_barrier *ib, size_t n)
{
    size_t k = 0;
    for (size_t i = 0; i < n; i++) {
        struct nvg_hz_image_barrier *b = &ib[i];
        if (k) {
            struct nvg_hz_image_barrier *a = &ib[k - 1];
            if (hz_same(a, b) && a->base_layer == b->base_layer && a->layer_count == b->layer_count &&
                a->base_mip + a->mip_count == b->base_mip) { a->mip_count++; continue; }
        }
        ib[k++] = *b;
    }
    return k;
}

static int hz_shares_general(uint32_t a, uint32_t b)
{
    const uint32_t other = a == NVG_LAYOUT_SHADER_READ_ONLY ? b : b == NVG_LAYOUT_SHADER_READ_ONLY ? a : 0;
    return other == NVG_LAYOUT_COLOR_ATTACHMENT || other == NVG_LAYOUT_DEPTH_STENCIL || other == NVG_LAYOUT_GENERAL ||
           a == NVG_LAYOUT_GENERAL || b == NVG_LAYOUT_GENERAL;
}

int nvg_hz_point(struct nvg_hz *h, const struct nvg_hz_use *uses, size_t n, struct nvg_hz_barriers *out)
{
    size_t np = 0;
    out->src_stages = out->src_access = out->dst_stages = out->dst_access = 0;
    out->image_count = out->image_needed = 0;
    if (++h->serial == 0) {          /* wrapped: clear every mark so no stale serial matches */
        for (size_t i = 0; i < h->cap; i++)
            if (h->tab[i].rid > HZ_TOMB) {
                size_t ns = h->tab[i].mips ? (size_t)h->tab[i].mips * h->tab[i].layers : 1;
                for (size_t k = 0; k < ns; k++) h->tab[i].sub[k].pt_serial = 0;
            }
        h->serial = 1;
    }
    /* 1. gather and merge the subresources this point touches */
    for (size_t u = 0; u < n; u++) {
        const struct nvg_hz_use *us = &uses[u];
        struct hz_res *r = hz_find(h, us->rid);
        if (!r && h->shape) {        /* first use in this command buffer: learn the shape from the queue's tracker */
            uint32_t mips = 0, layers = 0;
            if (h->shape(h->shape_ctx, us->rid, &mips, &layers)) return -1;
            if (hz_add(h, us->rid, mips, mips ? layers : 0, NVG_LAYOUT_UNDEFINED)) return -1;
            r = hz_find(h, us->rid);
        }
        if (!r) return -1;
        uint32_t m0 = 0, mc = 1, l0 = 0, lc = 1;
        if (r->mips) {
            m0 = us->base_mip; mc = us->mip_count; l0 = us->base_layer; lc = us->layer_count;
            if (!mc || !lc || m0 >= r->mips || mc > r->mips - m0 || l0 >= r->layers || lc > r->layers - l0) return -1;
            if (us->layout == NVG_LAYOUT_UNDEFINED) return -1;
        }
        for (uint32_t m = m0; m < m0 + mc; m++)
            for (uint32_t l = l0; l < l0 + lc; l++) {
                uint32_t si = r->mips ? m * r->layers + l : 0;
                struct hz_sub *s = &r->sub[si];
                if (s->pt_serial == h->serial) {
                    struct hz_pending *p = &h->pend[s->pt_index];
                    if (r->mips && p->layout != us->layout) {
                        /* K1 24H241 18:03: 15 of WindowServer's command buffers failed here, a texture sampled while it
                         * is (a mip of it) the attachment or storage. Metal runs that; GENERAL serves both, and the 620
                         * driver on NVIDIA gives layouts no meaning in memory. Any other pair stays an error. */
                        if (!hz_shares_general(p->layout, us->layout)) return -1;
                        p->layout = NVG_LAYOUT_GENERAL;
                    }
                    p->stages |= us->stages;
                    p->access |= us->access;
                    continue;
                }
                if (np == h->pend_cap) {
                    size_t nc = h->pend_cap ? h->pend_cap * 2 : 64;
                    struct hz_pending *q = realloc(h->pend, nc * sizeof *q);
                    if (!q) return -1;
                    h->pend = q; h->pend_cap = nc;
                }
                s->pt_serial = h->serial;
                s->pt_index = (uint32_t)np;
                h->pend[np++] = (struct hz_pending){ r, r->rid, si, us->stages, us->access, us->layout };
            }
    }
    /* a first use above may have grown the table (hz_add), which moves every row: the pointers gathered before it
     * dangle (K1 24H241 13:18 and 13:21: WindowServer aborted in malloc, then read a null row in hz_step, on opening
     * Launchpad). Find each row again. */
    for (size_t i = 0; i < np; i++)
        if (!(h->pend[i].res = hz_find(h, h->pend[i].rid))) return -1;
    /* 2. evaluate (nothing is committed yet) */
    for (size_t i = 0; i < np; i++) {
        struct hz_pending *p = &h->pend[i];
        struct hz_step st;
        hz_step(h, p->res, &p->res->sub[p->sub], p, &st);
        if (st.image_barrier) {
            struct nvg_hz_image_barrier b = { p->res->rid, p->sub / p->res->layers, 1, p->sub % p->res->layers, 1,
                                              st.src_stages, st.src_access, st.dst_stages, st.dst_access,
                                              st.old_layout, p->layout };
            hz_add_image_barrier(out, &b);
        } else if (st.src_stages || st.src_access) {
            out->src_stages |= st.src_stages;
            out->src_access |= st.src_access;
            out->dst_stages |= st.dst_stages;
            out->dst_access |= st.dst_access;
        }
    }
    if (out->image_needed > out->image_cap) return 1;
    size_t k = hz_merge_mips(out->image, out->image_needed);
    out->image_count = out->image_needed = k;
    /* 3. commit */
    for (size_t i = 0; i < np; i++) {
        struct hz_pending *p = &h->pend[i];
        struct hz_step st;
        hz_step(h, p->res, &p->res->sub[p->sub], p, &st);
        uint32_t ser = p->res->sub[p->sub].pt_serial, idx = p->res->sub[p->sub].pt_index;
        p->res->sub[p->sub] = st.next;
        p->res->sub[p->sub].pt_serial = ser;
        p->res->sub[p->sub].pt_index = idx;
    }
    return 0;
}

/* Submit time: the queue's tracker meets a command buffer's first uses. */
static int hz_resolve_pass(struct nvg_hz *q, const struct nvg_hz *cb, struct nvg_hz_barriers *out, int commit)
{
    for (size_t i = 0; i < cb->cap; i++) {
        const struct hz_res *lr = &cb->tab[i];
        if (lr->rid <= HZ_TOMB) continue;
        struct hz_res *qr = hz_find(q, lr->rid);
        if (!qr || qr->mips != lr->mips || qr->layers != lr->layers) return -1;
        size_t ns = lr->mips ? (size_t)lr->mips * lr->layers : 1;
        for (size_t k = 0; k < ns; k++) {
            const struct hz_sub *ls = &lr->sub[k];
            if (!ls->first) continue;
            struct hz_pending p = { qr, qr->rid, (uint32_t)k, ls->first_stages, ls->first_access, ls->first_layout };
            struct hz_step st;
            hz_eval(qr, &qr->sub[k], &p, &st);
            if (!commit) {
                if (st.image_barrier) {
                    struct nvg_hz_image_barrier b = { qr->rid, (uint32_t)k / (qr->mips ? qr->layers : 1), 1,
                                                      (uint32_t)k % (qr->mips ? qr->layers : 1), 1,
                                                      st.src_stages, st.src_access, st.dst_stages, st.dst_access,
                                                      st.old_layout, p.layout };
                    hz_add_image_barrier(out, &b);
                } else if (st.src_stages || st.src_access) {
                    out->src_stages |= st.src_stages; out->src_access |= st.src_access;
                    out->dst_stages |= st.dst_stages; out->dst_access |= st.dst_access;
                }
                continue;
            }
            struct hz_sub *qs = &qr->sub[k];
            uint32_t ser = qs->pt_serial, idx = qs->pt_index;
            if (ls->has_write || ls->first == 2) {
                *qs = *ls;               /* the command buffer's last write (or transition) is the queue's now */
            } else {
                *qs = st.next;           /* only reads: the queue's write stays, readers and visibility grow */
                qs->r_stages |= ls->r_stages;
                qs->vis_stages |= ls->first_stages;
                qs->vis_access |= ls->first_access;
            }
            qs->first = 0; qs->first_stages = qs->first_access = 0; qs->first_layout = 0;
            qs->pt_serial = ser; qs->pt_index = idx;
        }
    }
    return 0;
}

int nvg_hz_resolve(struct nvg_hz *queue, const struct nvg_hz *cb, struct nvg_hz_barriers *out)
{
    if (queue->shape || !cb->shape) return -1;
    out->src_stages = out->src_access = out->dst_stages = out->dst_access = 0;
    out->image_count = out->image_needed = 0;
    if (hz_resolve_pass(queue, cb, out, 0)) return -1;
    if (out->image_needed > out->image_cap) return 1;
    out->image_count = out->image_needed = hz_merge_mips(out->image, out->image_needed);
    return hz_resolve_pass(queue, cb, out, 1);
}

/* ==== allocator =================================================================================================== */
#define BUDDY_LEVELS 18u                          /* NVG_ALLOC_BLOCK / NVG_ALLOC_MIN = 2^18 */
#define BUDDY_NODES ((1u << (BUDDY_LEVELS + 1)) - 1u)
#define NO_BLOCK UINT32_MAX

struct alloc_block {
    uint64_t handle;
    uint64_t size;                                /* NVG_ALLOC_BLOCK >> shift (nvg_alloc_set_first_block) */
    uint64_t since;                               /* empty: when nvg_alloc_age first saw it so (0 = not yet) */
    uint32_t type;
    uint32_t count;                               /* live allocations */
    uint8_t *tree;                                /* per node: 1 + order of the largest free block below, 0 = none */
};
struct nvg_allocator {
    nvg_block_alloc_fn alloc;
    nvg_block_free_fn release;
    void *ctx;
    struct alloc_block *blocks;
    uint32_t nblocks, cap;
    uint32_t pool_max, pooled;                    /* empty blocks kept for reuse: the most, and how many now */
    uint64_t pooled_bytes;
    uint8_t first_shift, shift[32];               /* growing blocks: the next block of type t is NVG_ALLOC_BLOCK >> shift[t] */
    struct { uint64_t handle, size, since; uint32_t type; } kept[NVG_ALLOC_KEEP_DEDICATED];   /* oldest first */
    uint32_t nkept;
    uint64_t kept_bytes;
    struct nvg_alloc_stats st;
};

_Static_assert((NVG_ALLOC_MIN << BUDDY_LEVELS) == NVG_ALLOC_BLOCK, "buddy levels");

struct nvg_allocator *nvg_allocator_create(nvg_block_alloc_fn alloc, nvg_block_free_fn release, void *ctx)
{
    if (!alloc || !release) return NULL;
    struct nvg_allocator *a = calloc(1, sizeof *a);
    if (!a) return NULL;
    a->alloc = alloc; a->release = release; a->ctx = ctx;
    return a;
}

uint64_t nvg_allocator_destroy(struct nvg_allocator *a)
{
    if (!a) return 0;
    uint64_t leaks = a->st.allocations;
    for (uint32_t i = 0; i < a->nkept; i++) a->release(a->ctx, a->kept[i].type, a->kept[i].handle);
    for (uint32_t i = 0; i < a->nblocks; i++)
        if (a->blocks[i].tree) { a->release(a->ctx, a->blocks[i].type, a->blocks[i].handle); free(a->blocks[i].tree); }
    free(a->blocks);
    free(a);
    return leaks;
}

static uint32_t node_depth(uint32_t node)
{
    uint32_t d = 0;
    for (uint32_t x = node + 1; x > 1; x >>= 1) d++;
    return d;
}

static void tree_init(uint8_t *t)
{
    for (uint32_t node = 0; node < BUDDY_NODES; node++) t[node] = (uint8_t)(BUDDY_LEVELS - node_depth(node) + 1);
}

static void tree_fix_up(uint8_t *t, uint32_t node)
{
    while (node) {
        node = (node - 1) / 2;
        uint8_t full = (uint8_t)(BUDDY_LEVELS - node_depth(node) + 1);
        uint8_t l = t[2 * node + 1], r = t[2 * node + 2];
        t[node] = (l == full - 1 && r == full - 1) ? full : (l > r ? l : r);
    }
}

/* Finds and takes a free node of `order` (block size NVG_ALLOC_MIN << order). */
static int tree_take(uint8_t *t, uint32_t order, uint32_t *out_node, uint64_t *out_offset)
{
    if (t[0] < order + 1) return -1;
    uint32_t node = 0, depth = 0;
    while (BUDDY_LEVELS - depth > order) {
        uint32_t l = 2 * node + 1;
        node = t[l] >= order + 1 ? l : l + 1;
        depth++;
    }
    t[node] = 0;
    tree_fix_up(t, node);
    uint32_t first = (1u << depth) - 1u;
    *out_node = node;
    *out_offset = (uint64_t)(node - first) * (NVG_ALLOC_BLOCK >> depth);
    return 0;
}

static void tree_give(uint8_t *t, uint32_t node)
{
    t[node] = (uint8_t)(BUDDY_LEVELS - node_depth(node) + 1);
    tree_fix_up(t, node);
}

/* A block of NVG_ALLOC_BLOCK >> shift bytes: the whole tree, with every node at depth `shift` but the first taken for
 * good, so only [0, NVG_ALLOC_BLOCK >> shift) is ever handed out. Those nodes are not allocations: count leaves them out. */
static void tree_limit(uint8_t *t, uint32_t shift)
{
    const uint32_t first = (1u << shift) - 1u;
    for (uint32_t k = 1; k < (1u << shift); k++) { t[first + k] = 0; tree_fix_up(t, first + k); }
}

int nvg_alloc(struct nvg_allocator *a, uint32_t memory_type, uint64_t size, uint64_t align, struct nvg_allocation *out)
{
    if (!size || !align || (align & (align - 1))) return -1;
    memset(out, 0, sizeof *out);
    out->memory_type = memory_type;
    out->size = size;
    if (size > NVG_ALLOC_DEDICATED_MAX || align > NVG_ALLOC_DEDICATED_MAX) {
        const uint64_t mib = 1ull << 20;
        const uint64_t want = size > UINT64_MAX - mib ? size : (size + mib - 1) & ~(mib - 1);
        int best = -1;
        for (uint32_t i = 0; i < a->nkept; i++)   /* the smallest kept one that fits with at most a quarter to spare */
            if (a->kept[i].type == memory_type && a->kept[i].size >= want && a->kept[i].size - want <= want / 4 &&
                (best < 0 || a->kept[i].size < a->kept[best].size)) best = (int)i;
        if (best >= 0) {
            out->memory = a->kept[best].handle; out->dsize = a->kept[best].size;   /* (its since goes with the entry) */
            a->kept_bytes -= out->dsize;
            memmove(&a->kept[best], &a->kept[best + 1], (a->nkept - (uint32_t)best - 1) * sizeof a->kept[0]);
            a->nkept--;
        } else {
            int rc = a->alloc(a->ctx, memory_type, want, &out->memory);
            if (rc && nvg_alloc_trim(a)) rc = a->alloc(a->ctx, memory_type, want, &out->memory);   /* the pool never makes it fail */
            if (rc) return rc;
            out->dsize = want;
        }
        out->dedicated = 1;
        out->block = NO_BLOCK;
        a->st.dedicated++; a->st.dedicated_bytes += size; a->st.allocations++; a->st.used_bytes += size;
        return 0;
    }
    uint64_t need = size > align ? size : align;
    uint32_t order = 0;
    while ((NVG_ALLOC_MIN << order) < need) order++;
    for (uint32_t i = 0; i < a->nblocks; i++) {
        struct alloc_block *b = &a->blocks[i];
        if (!b->tree || b->type != memory_type) continue;
        if (!tree_take(b->tree, order, &out->node, &out->offset)) {
            if (b->count++ == 0) { a->pooled--; a->pooled_bytes -= b->size; }   /* an empty block kept for reuse is in use again */
            out->memory = b->handle; out->block = i;
            a->st.allocations++; a->st.used_bytes += NVG_ALLOC_MIN << order;
            return 0;
        }
    }
    uint32_t slot = a->nblocks;
    for (uint32_t i = 0; i < a->nblocks; i++) if (!a->blocks[i].tree) { slot = i; break; }
    if (slot == a->cap) {
        uint32_t nc = a->cap ? a->cap * 2 : 8;
        struct alloc_block *nb = realloc(a->blocks, nc * sizeof *nb);
        if (!nb) return -1;
        memset(nb + a->cap, 0, (nc - a->cap) * sizeof *nb);
        a->blocks = nb; a->cap = nc;
    }
    uint8_t *tree = malloc(BUDDY_NODES);
    if (!tree) return -1;
    uint64_t handle;
    uint32_t shift = memory_type < 32 ? a->shift[memory_type] : 0;
    while (shift && (NVG_ALLOC_MIN << order) > (NVG_ALLOC_BLOCK >> shift)) shift--;   /* the request fits the block */
    const uint64_t bsize = NVG_ALLOC_BLOCK >> shift;
    int rc = a->alloc(a->ctx, memory_type, bsize, &handle);
    if (rc && nvg_alloc_trim(a)) rc = a->alloc(a->ctx, memory_type, bsize, &handle);
    if (rc) { free(tree); return rc; }
    if (memory_type < 32 && a->shift[memory_type]) a->shift[memory_type] = (uint8_t)(shift ? shift - 1 : 0);   /* the next one is twice this */
    tree_init(tree);
    if (shift) tree_limit(tree, shift);
    struct alloc_block *b = &a->blocks[slot];
    b->handle = handle; b->size = bsize; b->since = 0; b->type = memory_type; b->count = 1; b->tree = tree;
    if (slot == a->nblocks) a->nblocks++;
    tree_take(tree, order, &out->node, &out->offset);
    out->memory = handle; out->block = slot;
    a->st.blocks++; a->st.block_bytes += bsize;
    a->st.allocations++; a->st.used_bytes += NVG_ALLOC_MIN << order;
    return 0;
}

static void kept_drop(struct nvg_allocator *a, uint32_t i);

void nvg_free(struct nvg_allocator *a, const struct nvg_allocation *al)
{
    if (al->dedicated) {
        const uint64_t cap = (uint64_t)a->pool_max * NVG_ALLOC_BLOCK, sz = al->dsize ? al->dsize : al->size;
        if (sz <= cap) {
            while (a->nkept && (a->nkept == NVG_ALLOC_KEEP_DEDICATED || a->kept_bytes + sz > cap)) kept_drop(a, 0);   /* oldest out */
            a->kept[a->nkept].handle = al->memory; a->kept[a->nkept].size = sz; a->kept[a->nkept].type = al->memory_type;
            a->kept[a->nkept].since = 0;
            a->nkept++; a->kept_bytes += sz;
        } else {
            a->release(a->ctx, al->memory_type, al->memory);
        }
        a->st.dedicated--; a->st.dedicated_bytes -= al->size; a->st.allocations--; a->st.used_bytes -= al->size;
        return;
    }
    if (al->block >= a->nblocks || !a->blocks[al->block].tree) return;
    struct alloc_block *b = &a->blocks[al->block];
    uint32_t order = BUDDY_LEVELS - node_depth(al->node);
    tree_give(b->tree, al->node);
    a->st.allocations--; a->st.used_bytes -= NVG_ALLOC_MIN << order;
    if (--b->count == 0) {
        if (a->pooled < a->pool_max) { a->pooled++; a->pooled_bytes += b->size; b->since = 0; return; }   /* kept empty for the next allocation */
        a->release(a->ctx, b->type, b->handle);
        free(b->tree);
        b->tree = NULL;
        a->st.blocks--; a->st.block_bytes -= b->size;
    }
}

/* gives back kept dedicated memory i */
static void kept_drop(struct nvg_allocator *a, uint32_t i)
{
    a->release(a->ctx, a->kept[i].type, a->kept[i].handle);
    a->kept_bytes -= a->kept[i].size;
    memmove(&a->kept[i], &a->kept[i + 1], (a->nkept - i - 1) * sizeof a->kept[0]);
    a->nkept--;
}

/* gives back empty kept blocks until at most `keep` remain; returns how many were released */
static uint32_t pool_shrink(struct nvg_allocator *a, uint32_t keep)
{
    uint32_t n = 0;
    for (uint32_t i = 0; i < a->nblocks && a->pooled > keep; i++) {
        struct alloc_block *b = &a->blocks[i];
        if (!b->tree || b->count) continue;
        a->release(a->ctx, b->type, b->handle);
        free(b->tree);
        b->tree = NULL;
        a->st.blocks--; a->st.block_bytes -= b->size;
        a->pooled--; a->pooled_bytes -= b->size; n++;
    }
    return n;
}
uint32_t nvg_alloc_trim(struct nvg_allocator *a)
{
    const uint32_t n = a->nkept;
    while (a->nkept) kept_drop(a, 0);
    return n + pool_shrink(a, 0);
}
void nvg_alloc_set_pool(struct nvg_allocator *a, uint32_t max_blocks)
{
    a->pool_max = max_blocks;
    const uint64_t cap = (uint64_t)max_blocks * NVG_ALLOC_BLOCK;
    while (a->nkept && a->kept_bytes > cap) kept_drop(a, 0);
    pool_shrink(a, max_blocks);
}

void nvg_alloc_set_first_block(struct nvg_allocator *a, uint64_t bytes)
{
    uint8_t sh = 0;
    if (bytes && bytes < NVG_ALLOC_BLOCK) {
        if (bytes < NVG_ALLOC_DEDICATED_MAX) bytes = NVG_ALLOC_DEDICATED_MAX;
        while ((NVG_ALLOC_BLOCK >> (sh + 1)) >= bytes) sh++;
    }
    a->first_shift = sh;
    memset(a->shift, sh, sizeof a->shift);
}
uint64_t nvg_alloc_age(struct nvg_allocator *a, uint64_t now_ms, uint64_t idle_ms)
{
    uint64_t bytes = 0;
    if (!now_ms) now_ms = 1;   /* 0 is "not yet seen" */
    for (uint32_t i = 0; i < a->nkept;) {
        if (!a->kept[i].since) a->kept[i].since = now_ms;
        if (now_ms - a->kept[i].since >= idle_ms) { bytes += a->kept[i].size; kept_drop(a, i); }
        else i++;
    }
    for (uint32_t i = 0; i < a->nblocks && a->pooled; i++) {
        struct alloc_block *b = &a->blocks[i];
        if (!b->tree || b->count) continue;
        if (!b->since) b->since = now_ms;
        if (now_ms - b->since < idle_ms) continue;
        a->release(a->ctx, b->type, b->handle);
        free(b->tree);
        b->tree = NULL;
        a->st.blocks--; a->st.block_bytes -= b->size;
        a->pooled--; a->pooled_bytes -= b->size; bytes += b->size;
    }
    return bytes;
}

struct nvg_alloc_stats nvg_alloc_stats(const struct nvg_allocator *a)
{
    struct nvg_alloc_stats s = a->st;
    s.pooled = a->pooled; s.pooled_bytes = a->pooled_bytes;
    s.kept_dedicated = a->nkept; s.kept_dedicated_bytes = a->kept_bytes;
    return s;
}
