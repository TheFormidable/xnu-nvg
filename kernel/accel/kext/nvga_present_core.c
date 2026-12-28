/* SPDX-License-Identifier: GPL-3.0-only
 *
 * NVGAccelerator A5: the display side of the nvga core's backend. See nvga_present_core.h and
 * 2508c38b:docs/historico/diseno/NVGA-A5-pantalla.md. Plain C, host-tested (host/test_nvga_present.c).
 */
#include "nvga_present_core.h"

static void zero(void *p, unsigned long n)
{
    volatile unsigned char *b = (volatile unsigned char *) p;
    while (n--) *b++ = 0;
}

/* ---- formats ---- */

static uint32_t bit(uint64_t mask, uint32_t f) { return f < 64 && ((mask >> f) & 1u); }

static uint32_t rgb10a2_fourcc;   /* P8: root's word (nvga_pres_set_rgb10a2); read without a lock: one aligned word */

uint32_t nvga_pres_format(uint32_t fourcc, uint64_t formats, uint32_t *nvkms_format, uint32_t *bpp)
{
    /* Opaque variant first: the primary layer is not composited over anything, alpha is ignored either way, and
     * the X formats are what NVGFramebuffer's own scan-out uses (X8R8G8B8). */
    static const struct { uint32_t fourcc, opaque, alpha, bpp; } map[] = {
        { NVGA_FOURCC_BGRA, NVGA_NVKMS_X8R8G8B8, NVGA_NVKMS_A8R8G8B8, 4 },           /* bytes B G R A = 0xAARRGGBB */
        { NVGA_FOURCC_RGBA, NVGA_NVKMS_X8B8G8R8, NVGA_NVKMS_A8B8G8R8, 4 },           /* bytes R G B A = 0xAABBGGRR */
        { NVGA_FOURCC_RGHA, NVGA_NVKMS_RF16GF16BF16XF16, NVGA_NVKMS_RF16GF16BF16AF16, 8 },
    };
    const uint32_t r10 = __atomic_load_n(&rgb10a2_fourcc, __ATOMIC_RELAXED);
    if (r10 && fourcc == r10) {
        uint32_t f = bit(formats, NVGA_NVKMS_X2B10G10R10) ? NVGA_NVKMS_X2B10G10R10
                   : bit(formats, NVGA_NVKMS_A2B10G10R10) ? NVGA_NVKMS_A2B10G10R10 : 0xffffffffu;
        if (f == 0xffffffffu) return NVGA_ST_UNSUPPORTED;
        if (nvkms_format) *nvkms_format = f;
        if (bpp) *bpp = 4;
        return NVGA_ST_OK;
    }
    for (unsigned i = 0; i < sizeof map / sizeof map[0]; i++) {
        if (map[i].fourcc != fourcc) continue;
        uint32_t f = bit(formats, map[i].opaque) ? map[i].opaque : bit(formats, map[i].alpha) ? map[i].alpha : 0xffffffffu;
        if (f == 0xffffffffu) return NVGA_ST_UNSUPPORTED;
        if (nvkms_format) *nvkms_format = f;
        if (bpp) *bpp = map[i].bpp;
        return NVGA_ST_OK;
    }
    return NVGA_ST_UNSUPPORTED;   /* 'l10r' among them: NVKMS 620.70.06 has no 10-bit format with red in the high bits */
}

uint32_t nvga_pres_set_rgb10a2(uint32_t fourcc)
{
    if (fourcc == NVGA_FOURCC_BGRA || fourcc == NVGA_FOURCC_RGBA || fourcc == NVGA_FOURCC_RGHA || fourcc == NVGA_FOURCC_L10R)
        return NVGA_ST_INVALID;
    __atomic_store_n(&rgb10a2_fourcc, fourcc, __ATOMIC_RELAXED);
    return NVGA_ST_OK;
}

uint32_t nvga_pres_rgb10a2(void) { return __atomic_load_n(&rgb10a2_fourcc, __ATOMIC_RELAXED); }

uint32_t nvga_pres_fourccs(uint64_t formats, uint32_t *out, uint32_t n)
{
    const uint32_t all[4] = { NVGA_FOURCC_BGRA, NVGA_FOURCC_RGBA, NVGA_FOURCC_RGHA, nvga_pres_rgb10a2() };
    uint32_t k = 0;
    for (unsigned i = 0; i < 4 && k < n; i++)
        if (all[i] && !nvga_pres_format(all[i], formats, 0, 0)) out[k++] = all[i];
    return k;
}

int nvga_pres_scanout_plane(const struct nvga_plane_desc *d, const struct nvga_pres_head *hd, uint32_t *nvkms_format)
{
    uint32_t f = 0, bpp = 0;
    if (!d || !hd || d->layout != NVGA_LAYOUT_PITCH) return 0;
    if (d->vram_pitch && d->vram_pitch != d->bytes_per_row) return 0;   /* 0.6.43: video memory of other rows */
    if (!d->width || d->width != hd->width || d->height != hd->height) return 0;
    if (nvga_pres_format(d->format, hd->formats, &f, &bpp)) return 0;
    if ((uint64_t) d->bytes_per_row < (uint64_t) d->width * bpp) return 0;
    if (hd->pitch_align && d->bytes_per_row % hd->pitch_align) return 0;
    if ((uint64_t) d->bytes_per_row * d->height > d->bytes) return 0;
    if (nvkms_format) *nvkms_format = f;
    return 1;
}

/* ---- tables ---- */

static struct nvga_pres_scan *scan_of(struct nvga_pres *p, uint32_t rm_memory)
{
    for (unsigned i = 0; i < NVGA_PRES_SCANS; i++)
        if (rm_memory && p->scans[i].state == NVGA_PRES_LIVE && p->scans[i].rm_memory == rm_memory) return &p->scans[i];
    return 0;
}

int nvga_pres_is_scanout(const struct nvga_pres *p, uint32_t rm_memory)
{
    for (unsigned i = 0; i < NVGA_PRES_SCANS; i++)
        if (rm_memory && p->scans[i].state == NVGA_PRES_LIVE && p->scans[i].rm_memory == rm_memory && p->scans[i].kmem)
            return 1;
    return 0;
}

static struct nvga_pres_sem *sem_of(struct nvga_pres *p, uint32_t sem_ref)
{
    for (unsigned i = 0; i < NVGA_PRES_SEMS; i++)
        if (sem_ref && p->sems[i].state != NVGA_PRES_SEM_FREE && p->sems[i].sem_ref == sem_ref) return &p->sems[i];
    return 0;
}

static void sem_note(struct nvga_pres *p, uint32_t sem_ref, uint32_t index)
{
    struct nvga_pres_sem *e = sem_of(p, sem_ref);
    if (e && e->index == index && e->state != NVGA_PRES_SEM_FAILED) { e->refs++; return; }   /* the same timeline again: its import stays */
    for (unsigned i = 0; !e && i < NVGA_PRES_SEMS; i++)
        if (p->sems[i].state == NVGA_PRES_SEM_FREE) e = &p->sems[i];
    if (!e) return;   /* full: this reference cannot be waited on in hardware; flips wait for ready instead */
    const uint32_t refs = e->state == NVGA_PRES_SEM_FREE ? 1 : e->refs + 1;   /* a reused entry keeps its holders */
    if (e->state == NVGA_PRES_SEM_READY && e->ss && p->ops.sem_free) p->ops.sem_free(p->ops.ctx, e->ss);
    e->state = NVGA_PRES_SEM_KNOWN; e->sem_ref = sem_ref; e->index = index; e->ss = 0; e->refs = refs;
}

/* ---- the backend entries (ctx = struct nvga_pres *) ---- */

static uint32_t pres_vram_alloc_plane(void *ctx, const struct nvga_plane_desc *d, uint64_t bytes, uint32_t layout,
                                      uint32_t *rm_memory, uint64_t *granted)
{
    struct nvga_pres *p = (struct nvga_pres *) ctx;
    struct nvga_pres_head hd;
    zero(&hd, sizeof hd);
    struct nvga_pres_scan *s = 0;
    if (p->enabled && p->ops.head_info && !p->ops.head_info(p->ops.ctx, &hd) && nvga_pres_scanout_plane(d, &hd, 0)) {
        for (unsigned i = 0; !s && i < NVGA_PRES_SCANS; i++)
            if (p->scans[i].state == NVGA_PRES_FREE) s = &p->scans[i];
        if (!s) {   /* its flips will be refused (flip-not-scanout): said at 1, 2, 4, ... and every 1024th */
            const uint64_t n = ++p->stats.scan_table_full;
            if (p->rm.log && (!(n & (n - 1)) || !(n & 1023)))
                p->rm.log(p->rm.ctx, "A5: scan-out table full, plane of the mode's size gets ordinary video memory", 0, 0, bytes, n);
        }
    }
    if (s) {
        void *km = p->ops.kalloc(p->ops.ctx, bytes);
        uint32_t hc = 0, hm = 0, h = 0;
        if (km && !p->ops.memory_rm(p->ops.ctx, km, &hc, &hm) && hc && hm && !p->ops.adopt(p->ops.ctx, hc, hm, bytes, &h) && h) {
            s->state = NVGA_PRES_LIVE; s->rm_memory = h; s->kmem = km; s->bytes = bytes;
            *rm_memory = h; *granted = bytes;
            p->stats.scan_allocs++;
            return NVGA_ST_OK;
        }
        /* nothing duplicated (adopt failed or never ran): NVKMS's allocation is the only one, free it */
        if (km) p->ops.kfree(p->ops.ctx, km);
        p->stats.scan_alloc_failed++;
        if (p->rm.log) p->rm.log(p->rm.ctx, "A5: scan-out allocation failed, plane gets ordinary video memory", 0, 0, bytes, hc);
    }
    p->stats.plain_allocs++;
    return p->rm.vram_alloc(p->rm.ctx, bytes, layout, rm_memory, granted);
}

static void forget_or_wait(struct nvga_pres *p, struct nvga_pres_scan *s)
{
    if (!s->kmem) { zero(s, sizeof *s); return; }   /* the device went away with it */
    if (p->ops.forget(p->ops.ctx, s->kmem)) {       /* on screen or pending: retried from the work loop */
        /* only on entering FORGETTING: nvga_pres_reap runs on every pass of the work loop, and a kick from each retry
         * spun it without end while NVGFramebuffer kept the plane (15th K1); the backend asks again after a done */
        if (s->state != NVGA_PRES_FORGETTING) {
            p->stats.forget_busy++;
            s->state = NVGA_PRES_FORGETTING;
            if (p->ops.kick) p->ops.kick(p->ops.ctx);
        }
        return;
    }
    p->ops.kfree(p->ops.ctx, s->kmem);
    zero(s, sizeof *s);
}

static void pres_vram_free(void *ctx, uint32_t rm_memory)
{
    struct nvga_pres *p = (struct nvga_pres *) ctx;
    struct nvga_pres_scan *s = scan_of(p, rm_memory);
    /* 1. NVGA's duplicate (and its rm table entry); 2. nvgfb_forget; 3. KAPI freeMemory. A grant a process still
     * holds keeps its own duplicate: that is the RM's reference counting, not this layer's. */
    p->rm.vram_free(p->rm.ctx, rm_memory);
    p->stats.frees++;
    if (!s) return;
    s->rm_memory = 0;
    forget_or_wait(p, s);
}

uint32_t nvga_pres_reap(struct nvga_pres *p)
{
    uint32_t left = 0;
    for (unsigned i = 0; i < NVGA_PRES_SCANS; i++) {
        struct nvga_pres_scan *s = &p->scans[i];
        if (s->state != NVGA_PRES_FORGETTING) continue;
        p->stats.forget_retried++;
        forget_or_wait(p, s);
        if (s->state == NVGA_PRES_FORGETTING) left++;
    }
    return left;
}

static uint32_t pres_flip_common(struct nvga_pres *p, uint32_t head, uint32_t rm_memory,
                                 const struct nvga_plane_desc *d, void *ss, uint64_t index, uint64_t value)
{
    struct nvga_pres_scan *s = scan_of(p, rm_memory);
    struct nvga_pres_head hd;
    uint32_t f = 0;
    zero(&hd, sizeof hd);
    p->stats.last_head = head;
    if (!p->enabled || !s || !s->kmem) { p->stats.flip_not_scanout++; return NVGA_ST_UNSUPPORTED; }
    if (p->ops.head_info(p->ops.ctx, &hd) || hd.head != head || !nvga_pres_scanout_plane(d, &hd, &f)) {
        p->stats.flip_wrong_size++;   /* mode changed since the allocation, another head, or a dark head */
        return NVGA_ST_UNSUPPORTED;
    }
    int st = p->ops.flip(p->ops.ctx, head, s->kmem, d->width, d->height, d->bytes_per_row, f, ss, index, value);
    p->stats.last_flip_status = (uint32_t) st;
    if (st) { p->stats.flip_refused++; return NVGA_ST_RM; }
    if (ss) p->stats.flip_waits++; else p->stats.flips++;
    return NVGA_ST_OK;
}

static uint32_t pres_flip(void *ctx, uint32_t head, uint32_t rm_memory, const struct nvga_plane_desc *d)
{
    return pres_flip_common((struct nvga_pres *) ctx, head, rm_memory, d, 0, 0, 0);
}

static uint32_t pres_flip_wait(void *ctx, uint32_t head, uint32_t rm_memory, const struct nvga_plane_desc *d,
                               uint32_t sem_ref, uint64_t value)
{
    struct nvga_pres *p = (struct nvga_pres *) ctx;
    struct nvga_pres_sem *e = sem_of(p, sem_ref);
    if (!e || e->state != NVGA_PRES_SEM_READY) {
        /* not imported into NVKMS yet: ask for it, and this frame waits for ready (the core's fallback) */
        if (e && e->state == NVGA_PRES_SEM_KNOWN) { e->state = NVGA_PRES_SEM_WANTED; if (p->ops.kick) p->ops.kick(p->ops.ctx); }
        p->stats.flip_wait_not_ready++;
        return NVGA_ST_BUSY;
    }
    return pres_flip_common(p, head, rm_memory, d, e->ss, e->index, value);
}

static uint32_t pres_sem_ref(void *ctx, uint32_t client, uint32_t object, uint32_t index, uint32_t *sem_ref)
{
    struct nvga_pres *p = (struct nvga_pres *) ctx;
    uint32_t st = p->rm.sem_ref(p->rm.ctx, client, object, index, sem_ref);
    if (!st) sem_note(p, *sem_ref, index);
    return st;
}

static uint32_t pres_sem_ref_fd(void *ctx, int32_t fd, uint32_t index, uint32_t *sem_ref)
{
    struct nvga_pres *p = (struct nvga_pres *) ctx;
    uint32_t st = p->rm.sem_ref_fd(p->rm.ctx, fd, index, sem_ref);
    if (!st) sem_note(p, *sem_ref, index);
    return st;
}

static void pres_sem_unref(void *ctx, uint32_t sem_ref)
{
    struct nvga_pres *p = (struct nvga_pres *) ctx;
    struct nvga_pres_sem *e = sem_of(p, sem_ref);
    if (e && e->refs > 1) e->refs--;   /* another holder of the same reference keeps the import */
    else if (e) {
        if (e->state == NVGA_PRES_SEM_IMPORTING) {
            e->state = NVGA_PRES_SEM_FAILED; e->sem_ref = 0;   /* nvga_pres_imported frees what arrives */
        } else {
            if (e->state == NVGA_PRES_SEM_READY && e->ss && p->ops.sem_free) p->ops.sem_free(p->ops.ctx, e->ss);
            zero(e, sizeof *e);
        }
    }
    /* NVKMS's import is gone before NVGA's own reference, which it duplicated from */
    p->rm.sem_unref(p->rm.ctx, sem_ref);
}

void nvga_pres_release_all(struct nvga_pres *p)
{
    for (unsigned i = 0; i < NVGA_PRES_SEMS; i++) {
        struct nvga_pres_sem *e = &p->sems[i];
        if (e->state == NVGA_PRES_SEM_READY && e->ss && p->ops.sem_free) p->ops.sem_free(p->ops.ctx, e->ss);
        zero(e, sizeof *e);
    }
}

uint32_t nvga_pres_imports_to_do(struct nvga_pres *p, uint32_t *sem_refs, uint32_t *indexes, uint32_t n)
{
    uint32_t k = 0;
    if (!p->enabled) return 0;
    for (unsigned i = 0; i < NVGA_PRES_SEMS && k < n; i++)
        if (p->sems[i].state == NVGA_PRES_SEM_WANTED) {
            p->sems[i].state = NVGA_PRES_SEM_IMPORTING;
            sem_refs[k] = p->sems[i].sem_ref; indexes[k] = p->sems[i].index; k++;
        }
    return k;
}

void nvga_pres_imported(struct nvga_pres *p, uint32_t sem_ref, void *ss)
{
    struct nvga_pres_sem *e = 0;
    for (unsigned i = 0; i < NVGA_PRES_SEMS && !e; i++)
        if (p->sems[i].state == NVGA_PRES_SEM_IMPORTING && p->sems[i].sem_ref == sem_ref) e = &p->sems[i];
    if (!e) {
        /* the reference went (sem_unref) or the device was invalidated while importing: nothing may keep ss */
        for (unsigned i = 0; i < NVGA_PRES_SEMS; i++)
            if (p->sems[i].state == NVGA_PRES_SEM_FAILED && !p->sems[i].sem_ref) { zero(&p->sems[i], sizeof p->sems[i]); break; }
        if (ss && p->enabled && p->ops.sem_free) p->ops.sem_free(p->ops.ctx, ss);
        return;
    }
    if (!ss) { e->state = NVGA_PRES_SEM_FAILED; p->stats.sem_import_failed++; return; }
    e->state = NVGA_PRES_SEM_READY; e->ss = ss;
    p->stats.sem_imports++;
}

int nvga_pres_done(struct nvga_pres *p, uint32_t head, int status)
{
    (void) head;
    if (status >= 0) { p->stats.done_ok++; return 1; }
    p->stats.done_abandoned++;
    return 0;
}

void nvga_pres_invalidate(struct nvga_pres *p)
{
    p->enabled = 0;
    p->stats.invalidated++;
    for (unsigned i = 0; i < NVGA_PRES_SCANS; i++) {
        struct nvga_pres_scan *s = &p->scans[i];
        if (s->state == NVGA_PRES_FORGETTING) zero(s, sizeof *s);   /* freeDevice takes NVKMS's side with it     */
        else if (s->state == NVGA_PRES_LIVE) s->kmem = 0;           /* NVGA's duplicate keeps the plane's memory */
    }
    for (unsigned i = 0; i < NVGA_PRES_SEMS; i++) {
        struct nvga_pres_sem *e = &p->sems[i];
        if (e->state == NVGA_PRES_SEM_IMPORTING) { e->state = NVGA_PRES_SEM_FAILED; e->sem_ref = 0; continue; }
        if (e->state == NVGA_PRES_SEM_FREE) continue;
        e->ss = 0;                                                  /* freed with the device                     */
        e->state = NVGA_PRES_SEM_KNOWN;                             /* imported again on a new device            */
    }
}

/* The core passes be->ctx to every entry: the ones this layer does not change go to the RM with the RM's ctx. */
#define RM(p) ((struct nvga_pres *) (p))
static uint32_t fw_vram_alloc(void *c, uint64_t b, uint32_t l, uint32_t *m, uint64_t *g) { return RM(c)->rm.vram_alloc(RM(c)->rm.ctx, b, l, m, g); }
static uint32_t fw_share(void *c, uint32_t m, uint32_t cl, int g) { return RM(c)->rm.share(RM(c)->rm.ctx, m, cl, g); }
static int fw_client_of_task(void *c, uint32_t cl, uint64_t t) { return RM(c)->rm.client_of_task(RM(c)->rm.ctx, cl, t); }
static int fw_fd_of_task(void *c, int32_t fd, uint64_t t) { return RM(c)->rm.fd_of_task(RM(c)->rm.ctx, fd, t); }
static uint32_t fw_export_fd(void *c, uint32_t m, int32_t fd) { return RM(c)->rm.export_fd(RM(c)->rm.ctx, m, fd); }
static uint32_t fw_copy(void *c, uint32_t m, uint64_t s, uint64_t b, int on) { return RM(c)->rm.copy(RM(c)->rm.ctx, m, s, b, on); }
static uint32_t fw_sem_read(void *c, uint32_t r, uint64_t *v) { return RM(c)->rm.sem_read(RM(c)->rm.ctx, r, v); }
static uint64_t fw_now(void *c) { return RM(c)->rm.now_ns ? RM(c)->rm.now_ns(RM(c)->rm.ctx) : 0; }
static void fw_log(void *c, const char *w, uint32_t s, uint32_t pl, uint64_t a, uint64_t b)
{ if (RM(c)->rm.log) RM(c)->rm.log(RM(c)->rm.ctx, w, s, pl, a, b); }
static uint32_t fw_sem_arm(void *c, uint32_t r, uint64_t v) { return RM(c)->rm.sem_arm(RM(c)->rm.ctx, r, v); }
static void fw_sem_disarm(void *c, uint32_t r, uint64_t v) { RM(c)->rm.sem_disarm(RM(c)->rm.ctx, r, v); }
static uint32_t fw_copy_rows(void *c, uint32_t m, uint64_t s, uint32_t sp, uint32_t vp, uint32_t rb, uint32_t rows, int on)
{ return RM(c)->rm.copy_rows(RM(c)->rm.ctx, m, s, sp, vp, rb, rows, on); }

/* Every entry of struct nvga_backend that takes ctx must be forwarded below (or replaced by this layer): be->ctx is
 * this layer's from here on. A new entry changes the size and stops the build here until it is. */
_Static_assert(sizeof(struct nvga_backend) == sizeof(void *) * 21,
               "struct nvga_backend changed: forward its new entries in nvga_pres_attach");

void nvga_pres_attach(struct nvga_pres *p, const struct nvga_pres_ops *ops, struct nvga_backend *be)
{
    p->ops = *ops;
    p->rm = *be;
    be->ctx = p;
    be->vram_alloc = fw_vram_alloc;
    be->share = fw_share;
    be->client_of_task = fw_client_of_task;
    be->fd_of_task = fw_fd_of_task;
    be->export_fd = fw_export_fd;
    be->copy = fw_copy;
    be->sem_read = fw_sem_read;
    be->now_ns = p->rm.now_ns ? fw_now : 0;
    be->log = p->rm.log ? fw_log : 0;
    be->sem_arm = p->rm.sem_arm ? fw_sem_arm : 0;
    be->sem_disarm = p->rm.sem_disarm ? fw_sem_disarm : 0;
    be->copy_rows = p->rm.copy_rows ? fw_copy_rows : 0;   /* 0.6.43 */
    be->vram_alloc_plane = pres_vram_alloc_plane;
    be->vram_free = pres_vram_free;
    be->flip = pres_flip;
    be->flip_wait = pres_flip_wait;
    be->sem_ref = pres_sem_ref;
    be->sem_ref_fd = p->rm.sem_ref_fd ? pres_sem_ref_fd : 0;
    be->sem_unref = pres_sem_unref;
    /* be->client (the RM client grants name as their source) is the RM's and stays */
}

int nvga_pres_waits_woken(const struct nvga *g)
{
    for (uint32_t h = 0; h < NVGA_MAX_HEADS; h++) {
        const struct nvga_tx *t = &g->heads[h].q[0];
        if (t->state != NVGA_TX_WAITING) continue;
        const struct nvga_plane *p = 0;
        for (uint32_t i = 0; i < g->nplanes && !p; i++)
            if (g->planes[i].surface && g->planes[i].surface == t->surface && g->planes[i].plane == t->plane)
                p = &g->planes[i];
        if (!p) return 0;
        unsigned n = 0;
        for (unsigned k = 0; k < NVGA_MAX_HOLDS; k++) {
            const struct nvga_hold *x = &p->holds[k];
            if (!x->id) continue;
            if (!x->armed || !x->waiting) return 0;
            n++;
        }
        if (!n) return 0;
    }
    return 1;
}

int nvga_pres_set_armed(struct nvga_pres_arming *s, int on, int32_t pid, const char *by)
{
    const uint32_t want = on ? 1u : 0u;
    if (s->armed == want) return 0;
    s->armed = want;
    s->pid = pid;
    unsigned i = 0;
    for (; by && by[i] && i + 1 < sizeof s->by; i++) s->by[i] = by[i];
    s->by[i] = 0;
    if (want) s->arms++; else s->disarms++;
    return 1;
}
