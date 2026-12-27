/* SPDX-License-Identifier: GPL-3.0-only
 *
 * NVGAccelerator core (phase A0). See nvga_core.h and 2508c38b:docs/historico/diseno/NVGA-0-contrato-y-diseno.md.
 *
 * Rules this file keeps (NVGA-0 §5):
 *  - video memory is the home copy of a plane as soon as one process holds a grant: every CPU write is paged back
 *    on before the lock is released, so a process that already duplicated the memory never reads a stale plane;
 *  - nothing is paged off, evicted or flipped while a write hold is outstanding;
 *  - deadlines are diagnostic only: an outstanding hold is never evidence of GPU completion;
 *  - every refusal has its own status; nothing degrades silently.
 */
#include "nvga_core.h"
#include <string.h>

#define PLANE_INDEX(p) ((p) & 0xffffu)

static uint64_t now(struct nvga *g) { return g->be->now_ns ? g->be->now_ns(g->be->ctx) : 0; }
#define NVGA_UNWRITTEN_WAIT_NS (50ull * 1000 * 1000)   /* 0.6.36: 3 frames at 60 Hz */

static void lg(struct nvga *g, const char *w, const struct nvga_plane *p, uint64_t a, uint64_t b)
{
    if (g->be->log) g->be->log(g->be->ctx, w, p ? p->surface : 0, p ? p->plane : 0, a, b);
}

void nvga_init(struct nvga *g, const struct nvga_backend *be, struct nvga_plane *table, uint32_t n, uint64_t budget)
{
    memset(g, 0, sizeof *g);
    memset(table, 0, sizeof *table * n);
    g->be = be; g->planes = table; g->nplanes = n; g->vram_budget = budget;
    g->pitch_rows = be && be->copy_rows ? 1u : 0u;
    for (uint32_t h = 0; h < NVGA_MAX_HEADS; h++) g->heads[h].stats.head = h;
}

void nvga_set_pitch_rows(struct nvga *g, int on) { g->pitch_rows = on && g->be && g->be->copy_rows ? 1u : 0u; }

/* 0.6.43 (IOSurface rows of 64 bytes): rows the driver's linear image cannot have (IOSurface's 64-byte alignment
 * against the driver's 128) get video memory of the driver's rows; the copies convert them. The allocation (vram_min)
 * has room for them: rows rounded to NVGA_DRV_PITCH_ALIGN, height to NVGA_DRV_ROWS_ALIGN. */
uint32_t nvga_vram_pitch_for(const struct nvga *g, const struct nvga_plane_desc *d)
{
    if (!g->pitch_rows || !d || d->layout != NVGA_LAYOUT_PITCH || !d->height || !(d->bytes_per_row % NVGA_DRV_PITCH_ALIGN) ||
        (uint64_t) d->bytes_per_row * d->height > d->bytes)
        return 0;
    const uint64_t vp = ((uint64_t) d->bytes_per_row + NVGA_DRV_PITCH_ALIGN - 1) & ~(uint64_t) (NVGA_DRV_PITCH_ALIGN - 1);
    if (vp > UINT32_MAX || (vp * d->height) / vp != d->height) return 0;
    return (uint32_t) vp;
}

/* 0.6.43: a page-on (to_vram 1) or page-off of the whole plane, converting the rows when its video memory has the
 * driver's rows (desc.vram_pitch) */
static uint32_t plane_copy(struct nvga *g, struct nvga_plane *p, int to_vram)
{
    const struct nvga_plane_desc *d = &p->desc;
    if (d->vram_pitch && d->vram_pitch != d->bytes_per_row && g->be->copy_rows)
        return g->be->copy_rows(g->be->ctx, p->rm_memory, p->sys_cookie, d->bytes_per_row, d->vram_pitch, d->bytes_per_row,
                                d->height, to_vram);
    return g->be->copy(g->be->ctx, p->rm_memory, p->sys_cookie, d->bytes, to_vram);
}

static struct nvga_plane *find(struct nvga *g, uint32_t surface, uint32_t plane)
{
    if (!surface) return NULL;
    for (uint32_t i = 0; i < g->nplanes; i++)
        if (g->planes[i].surface == surface && g->planes[i].plane == PLANE_INDEX(plane)) return &g->planes[i];
    return NULL;
}

uint32_t nvga_plane_add(struct nvga *g, uint32_t surface, uint32_t plane, uint64_t task,
                        const struct nvga_plane_desc *d, uint64_t sys_cookie)
{
    if (!surface || !d || !d->bytes || plane != PLANE_INDEX(plane)) return NVGA_ST_INVALID;
    if (find(g, surface, plane)) return NVGA_ST_INVALID;
    for (uint32_t i = 0; i < g->nplanes; i++) {
        struct nvga_plane *p = &g->planes[i];
        if (p->surface) continue;
        memset(p, 0, sizeof *p);
        p->surface = surface; p->plane = plane; p->owner_task = task; p->desc = *d; p->sys_cookie = sys_cookie;
        /* 0.6.43: video memory of the driver's rows for rows it cannot have (nvga_vram_pitch_for) */
        if ((p->desc.vram_pitch = nvga_vram_pitch_for(g, d)) != 0) {
            const uint64_t need = (uint64_t) p->desc.vram_pitch * d->height;
            if (p->desc.vram_min < need) p->desc.vram_min = (need + 0xffffull) & ~0xffffull;
            g->pitched_planes++;
        }
        p->valid = NVGA_VALID_SYS;   /* the IOSurface's own pages hold its first content */
        return NVGA_ST_OK;
    }
    return NVGA_ST_LIMIT;
}

/* A5: the transaction a flip_wait flip lent h's semaphore reference to (queued or on screen), or NULL. */
static struct nvga_tx *tx_with_sem(struct nvga *g, uint32_t sem_ref)
{
    for (unsigned hd = 0; hd < NVGA_MAX_HEADS; hd++) {
        struct nvga_head *x = &g->heads[hd];
        for (unsigned k = 0; k < NVGA_PRESENT_Q; k++)
            if (x->q[k].state && x->q[k].sem_ref == sem_ref && !x->q[k].sem_owner) return &x->q[k];
        if (x->on_screen.state && x->on_screen.sem_ref == sem_ref && !x->on_screen.sem_owner) return &x->on_screen;
    }
    return NULL;
}

/* A4: the hold's backend waiter goes back before anything else happens to its sem_ref. */
static void hold_disarm(struct nvga *g, struct nvga_hold *h)
{
    if (h->waiting && g->be->sem_disarm) g->be->sem_disarm(g->be->ctx, h->sem_ref, h->value);
    h->waiting = 0;
}

/* A4: an armed hold asks the backend for a wake-up at its value; if the backend cannot, the hold is only polled. */
static void hold_wait_on(struct nvga *g, struct nvga_hold *h)
{
    if (g->be->sem_arm && g->be->sem_arm(g->be->ctx, h->sem_ref, h->value) == 0) {
        h->waiting = 1; g->stats.holds_armed_callback++;
    } else {
        g->stats.holds_polled++;
    }
}

/* The waiter goes first, also when sem_ref is lent to a flip: the flip's end may drop sem_ref later, but the waiter
 * is the hold's (it wakes the present worker for this hold's value), so it never outlives the hold. */
static int is_compositor(const struct nvga *g, uint64_t task)
{
    for (unsigned k = 0; task && k < NVGA_MAX_COMPOSITORS; k++)
        if (g->compositors[k] == task) return 1;
    return 0;
}

uint32_t nvga_compositor(struct nvga *g, uint64_t task, int on)
{
    unsigned k;
    if (!task) return NVGA_ST_INVALID;
    for (k = 0; k < NVGA_MAX_COMPOSITORS; k++)
        if (g->compositors[k] == task) { if (!on) g->compositors[k] = 0; return NVGA_ST_OK; }
    if (!on) return NVGA_ST_OK;
    for (k = 0; k < NVGA_MAX_COMPOSITORS; k++)
        if (!g->compositors[k]) { g->compositors[k] = task; return NVGA_ST_OK; }
    return NVGA_ST_LIMIT;
}

/* F4: the plane's writer is the first task that asks to write it (a hold). A grant or an export is not a write:
 * WindowServer may take an app's surface to the GPU to read it before the app's first draw (Terminal, 22-dic: every
 * later write of the app was refused and the window kept its old content). As the reference, which marks a surface
 * on a WindowServer command buffer that renders it. */
static void first_writer(struct nvga *g, struct nvga_plane *p, uint64_t task)
{
    if (p->first_writer) return;
    p->first_writer = task;
    p->compositor_owned = (uint32_t) is_compositor(g, task);
}

static void hold_free(struct nvga *g, struct nvga_hold *h)
{
    struct nvga_tx *t;
    hold_disarm(g, h);
    if (h->armed && h->lent && (t = tx_with_sem(g, h->sem_ref)) != NULL) t->sem_owner = 1;   /* the flip drops it */
    else if (h->armed && g->be->sem_unref) g->be->sem_unref(g->be->ctx, h->sem_ref);
    memset(h, 0, sizeof *h);
}

/* A5: a transaction that flipped with flip_wait is done with the semaphore: drop the reference if the hold that
 * lent it is gone, else give it back to that hold. */
static void tx_sem_release(struct nvga *g, struct nvga_tx *t)
{
    if (!t->sem_ref) return;
    if (t->sem_owner) {
        if (g->be->sem_unref) g->be->sem_unref(g->be->ctx, t->sem_ref);
    } else {
        for (uint32_t i = 0; i < g->nplanes; i++)
            for (unsigned k = 0; k < NVGA_MAX_HOLDS; k++) {
                struct nvga_hold *h = &g->planes[i].holds[k];
                if (h->id && h->lent && h->sem_ref == t->sem_ref) h->lent = 0;
            }
    }
    t->sem_ref = 0; t->sem_owner = 0;
}

static void vram_release(struct nvga *g, struct nvga_plane *p)
{
    if (!p->rm_memory) return;
    g->be->vram_free(g->be->ctx, p->rm_memory);
    g->vram_used -= p->vram_bytes;
    p->rm_memory = 0; p->vram_bytes = 0; p->block = 0;
    p->valid &= ~(uint32_t) NVGA_VALID_VRAM;
}

static void present_forget(struct nvga *g, const struct nvga_plane *p);

void nvga_plane_remove(struct nvga *g, uint32_t surface, uint32_t plane)
{
    struct nvga_plane *p = find(g, surface, plane);
    if (!p) return;
    if (p->po_inflight) { p->po_remove = 1; return; }   /* A1: the copy still reads its memory; end removes it */
    if (p->scanout) { lg(g, "remove: plane still queued for scan-out, dropped from the queue", p, p->scanout, 0); present_forget(g, p); }
    for (unsigned k = 0; k < NVGA_MAX_GRANTS; k++)
        if (p->grants[k].task) { if (p->grants[k].client) g->be->share(g->be->ctx, p->rm_memory, p->grants[k].client, 0); memset(&p->grants[k], 0, sizeof p->grants[k]); }
    for (unsigned k = 0; k < NVGA_MAX_HOLDS; k++) if (p->holds[k].id) hold_free(g, &p->holds[k]);
    vram_release(g, p);
    memset(p, 0, sizeof *p);
}

static int plane_ready(struct nvga *g, struct nvga_plane *p);

static int pinned(const struct nvga_plane *p)
{
    if (p->cpu_locks || p->scanout || p->kernel_pins || p->po_inflight) return 1;
    for (unsigned k = 0; k < NVGA_MAX_GRANTS; k++) if (p->grants[k].task) return 1;
    for (unsigned k = 0; k < NVGA_MAX_HOLDS; k++) if (p->holds[k].id) return 1;
    return 0;
}

uint64_t nvga_evict(struct nvga *g, uint64_t want)
{
    uint64_t freed = 0;
    for (uint32_t i = 0; i < g->nplanes && freed < want; i++) {
        struct nvga_plane *p = &g->planes[i];
        if (!p->surface || !p->rm_memory || !plane_ready(g, p) || pinned(p)) continue;
        if (!(p->valid & NVGA_VALID_SYS)) {
            if (!(p->valid & NVGA_VALID_VRAM)) continue;
            if (plane_copy(g, p, 0)) { lg(g, "evict: page-off failed, kept", p, 0, 0); continue; }
            p->valid |= NVGA_VALID_SYS; g->stats.pageoff++;
        }
        freed += p->vram_bytes;
        vram_release(g, p);
        g->stats.evictions++;
    }
    return freed;
}

/* Video memory holding the newest content of the plane. */
static uint32_t ensure_vram(struct nvga *g, struct nvga_plane *p)
{
    // A residency request must not upload over an outstanding producer.
    if (p->cpu_write || (!(p->valid & NVGA_VALID_VRAM) && !plane_ready(g, p)))
        return NVGA_ST_BUSY;
    if (!p->rm_memory) {
        if (!(p->valid & NVGA_VALID_SYS)) return NVGA_ST_INVALID;
        if (p->desc.layout != NVGA_LAYOUT_PITCH) return NVGA_ST_UNSUPPORTED;
        const uint64_t want = p->desc.vram_min > p->desc.bytes ? p->desc.vram_min : p->desc.bytes;   /* 0.5.9 */
        if (want > g->vram_budget || g->vram_used > g->vram_budget)
            return NVGA_ST_NO_VRAM;
        if (want > g->vram_budget - g->vram_used)
            nvga_evict(g, want - (g->vram_budget - g->vram_used));
        if (want > g->vram_budget - g->vram_used) { lg(g, "budget: no video memory left for surfaces", p, g->vram_used, g->vram_budget); return NVGA_ST_NO_VRAM; }
        uint32_t h = 0; uint64_t got = 0;
        uint32_t st = g->be->vram_alloc_plane
                    ? g->be->vram_alloc_plane(g->be->ctx, &p->desc, want, p->desc.layout, &h, &got)
                    : g->be->vram_alloc(g->be->ctx, want, p->desc.layout, &h, &got);
        if (st && !h && nvga_evict(g, want)) {
            /* 0.6.45 (K1 17-dic, Angry Birds after Cmd+Tab: 77 binds refused NO_VRAM): the RM decides how much video
             * memory there is, as in the reference driver; when it refuses, planes NVGA can page off make room, once */
            g->stats.evict_retries++;
            st = g->be->vram_alloc_plane
               ? g->be->vram_alloc_plane(g->be->ctx, &p->desc, want, p->desc.layout, &h, &got)
               : g->be->vram_alloc(g->be->ctx, want, p->desc.layout, &h, &got);
        }
        if (st || !h || got < want || got > g->vram_budget - g->vram_used) {
            if (!st && h) g->be->vram_free(g->be->ctx, h);
            lg(g, "vram_alloc refused", p, p->desc.bytes, st);
            return NVGA_ST_NO_VRAM;
        }
        p->rm_memory = h; p->vram_bytes = got; g->vram_used += got;
        if (++g->next_block == 0) ++g->next_block;
        p->block = g->next_block;
        p->writes = 0; p->unwritten_flips = 0;
    }
    if (!(p->valid & NVGA_VALID_VRAM)) {
        if (!(p->valid & NVGA_VALID_SYS)) return NVGA_ST_INVALID;
        if (plane_copy(g, p, 1)) { lg(g, "page-on failed", p, 0, 0); return NVGA_ST_RM; }
        p->valid |= NVGA_VALID_VRAM; g->stats.pageon++;
        /* 0.6.34: an importer's GPU writes NVGA was not told of are overwritten here by the system copy; said at 1, 2,
         * 4, ... and every 256th, with the grants and the plane's flips (scanout) */
        unsigned ng = 0;
        for (unsigned k = 0; k < NVGA_MAX_GRANTS; k++) if (p->grants[k].task) ng++;
        if (ng) {
            const uint64_t n = ++g->diag_pageon_granted;
            if (!(n & (n - 1)) || !(n & 255)) lg(g, "diag: page-on over an imported plane (grants|scanout<<8, count)", p, ng | (uint64_t) p->scanout << 8, n);
        }
    }
    return NVGA_ST_OK;
}

/* The size a grant or an export asks for. Ranged: a range of the plane's bytes. Whole plane (0.5.9, 15th K1): the
 * importer's own layout may pad the rows and the height (the ICD's linear image, 7680 x 1152 for 1920x1080), so more
 * than the plane is accepted, up to twice what NVGA would allocate. Before the first allocation it sets the allocation;
 * after it, more than was allocated is LIMIT (the memory is shared already and cannot grow). Copies stay desc.bytes. */
static uint32_t request_size(struct nvga *g, struct nvga_plane *p, uint32_t plane, uint64_t size)
{
    const int ranged = (plane & NVGA_PLANE_RANGED) != 0;
    const uint64_t off = ranged ? size >> 32 : 0, len = ranged ? (size & 0xffffffffu) : size;
    if (!len || off + len < off) return NVGA_ST_INVALID;
    /* 0.6.43: a range of the plane's bytes means nothing in video memory of other rows */
    if (ranged && p->desc.vram_pitch) { lg(g, "size: a range of a plane whose video memory has the driver's rows", p, off, len); return NVGA_ST_UNSUPPORTED; }
    if (ranged || len <= p->desc.bytes) return off + len > p->desc.bytes ? NVGA_ST_INVALID : NVGA_ST_OK;
    const uint64_t want = p->desc.vram_min > p->desc.bytes ? p->desc.vram_min : p->desc.bytes;
    if (len > want && len - want > want) { lg(g, "size: more than twice the plane's video memory", p, len, want); return NVGA_ST_INVALID; }
    if (p->rm_memory) {
        if (len <= p->vram_bytes) return NVGA_ST_OK;
        lg(g, "size: more than the video memory already shared", p, len, p->vram_bytes);
        return NVGA_ST_LIMIT;
    }
    if (len > p->desc.vram_min) {
        if (len > UINT64_MAX - 0xffffull) return NVGA_ST_INVALID;
        p->desc.vram_min = (len + 0xffffull) & ~0xffffull;
    }
    return NVGA_ST_OK;
}

static struct nvga_grant *grant_of(struct nvga_plane *p, uint64_t task)
{
    for (unsigned k = 0; k < NVGA_MAX_GRANTS; k++) if (p->grants[k].task && p->grants[k].task == task) return &p->grants[k];
    return NULL;
}

void nvga_grant(struct nvga *g, uint64_t task, int holds_surface, struct nvga_surf_share *r)
{
    struct nvga_plane *p;
    r->source_client = r->source_memory = 0; r->block = 0;
    if (r->version != NVGA_SURF_SHARE_VERSION || !r->surface || !r->client || !r->size) { r->status = NVGA_ST_INVALID; goto out; }
    if (!holds_surface || !(p = find(g, r->surface, r->plane))) { r->status = NVGA_ST_NO_SURFACE; goto out; }
    /* PA4 (spindump 19-dic, WindowServer): the owner check walks every RM connection with interrupts off, 8 % of the
     * main thread at ~200 grants a second. A plane that already shares its memory with this client for this same task
     * proved that owner when the grant was made, and asking again shares nothing new (no share call below), so only a
     * client the plane has not granted to yet is checked. */
    int granted = 0;
    for (unsigned k = 0; k < NVGA_MAX_GRANTS; k++)
        if (p->grants[k].task == task && p->grants[k].client == r->client) { granted = 1; break; }
    if (!granted && !g->be->client_of_task(g->be->ctx, r->client, task)) { r->status = NVGA_ST_NOT_OWNER; goto out; }
    if (granted) g->stats.grant_owner_known++;
    if ((r->status = request_size(g, p, r->plane, r->size))) goto out;
    if ((r->status = ensure_vram(g, p))) goto out;
    {
        unsigned k, free_k = NVGA_MAX_GRANTS;
        for (k = 0; k < NVGA_MAX_GRANTS; k++) {
            if (p->grants[k].task && p->grants[k].client == r->client) break;
            if (!p->grants[k].task && free_k == NVGA_MAX_GRANTS) free_k = k;
        }
        if (k == NVGA_MAX_GRANTS) {
            if (free_k == NVGA_MAX_GRANTS) { r->status = NVGA_ST_LIMIT; goto out; }
            if (g->be->share(g->be->ctx, p->rm_memory, r->client, 1)) { r->status = NVGA_ST_RM; goto out; }
            p->grants[free_k].client = r->client; p->grants[free_k].task = task;
        }
    }
    r->source_client = g->be->client; r->source_memory = p->rm_memory;
    r->size = p->vram_bytes; r->block = p->block; r->status = NVGA_ST_OK;
    g->stats.grants++;
    return;
out:
    g->stats.grant_refused++;
}

void nvga_export(struct nvga *g, uint64_t task, int holds_surface, struct nvga_surf_export *r)
{
    struct nvga_plane *p;
    r->block = 0; r->pad = 0;
    if (!r->surface || r->fd < 0 || !r->size) { r->status = NVGA_ST_INVALID; goto out; }
    if (!holds_surface || !(p = find(g, r->surface, r->plane))) { r->status = NVGA_ST_NO_SURFACE; goto out; }
    if (!g->be->fd_of_task(g->be->ctx, r->fd, task)) { r->status = NVGA_ST_NOT_OWNER; goto out; }
    if ((r->status = request_size(g, p, r->plane, r->size))) goto out;
    if ((r->status = ensure_vram(g, p))) goto out;
    {
        unsigned k = 0;
        while (k < NVGA_MAX_GRANTS && p->grants[k].task) k++;
        if (k == NVGA_MAX_GRANTS) { r->status = NVGA_ST_LIMIT; goto out; }
        /* RM refuses a descriptor that is not empty or already holds an object: one export per descriptor. */
        if (g->be->export_fd(g->be->ctx, p->rm_memory, r->fd)) { r->status = NVGA_ST_RM; goto out; }
        p->grants[k] = (struct nvga_grant){ .client = 0, .fd = r->fd, .task = task };
    }
    r->size = p->vram_bytes; r->block = p->block; r->status = NVGA_ST_OK;
    g->stats.exports++;
    return;
out:
    g->stats.export_refused++;
}

void nvga_dirty(struct nvga *g, uint64_t task, int holds_surface, struct nvga_surf_share *r)
{
    struct nvga_plane *p;
    if (r->version != NVGA_SURF_SHARE_VERSION || !r->surface) { r->status = NVGA_ST_INVALID; return; }
    if (!holds_surface || !(p = find(g, r->surface, r->plane))) { r->status = NVGA_ST_NO_SURFACE; return; }
    if (!grant_of(p, task)) { r->status = NVGA_ST_NOT_OWNER; return; }
    if (!p->rm_memory || (r->block && r->block != p->block)) { r->status = NVGA_ST_MOVED; g->stats.moved++; return; }
    p->valid = NVGA_VALID_VRAM;   /* the GPU wrote it: the system-memory copy is stale */
    p->vram_why = 2;
    p->gen++;
    r->status = NVGA_ST_OK;
}

static struct nvga_hold *hold_find(struct nvga_plane *p, uint32_t id, uint64_t task)
{
    for (unsigned k = 0; k < NVGA_MAX_HOLDS; k++) if (id && p->holds[k].id == id && p->holds[k].task == task) return &p->holds[k];
    return NULL;
}

void nvga_hold(struct nvga *g, uint64_t task, uint32_t writer, struct nvga_hold_req *r)
{
    struct nvga_plane *p = find(g, r->surface, r->plane);
    struct nvga_hold *h;
    if (!p) { r->status = NVGA_ST_NO_SURFACE; return; }
    if (!grant_of(p, task)) { r->status = NVGA_ST_NOT_OWNER; return; }
    switch (r->op) {
    case NVGA_HOLD_OPEN:
        if (p->cpu_locks || p->kernel_pins) { r->status = NVGA_ST_BUSY; return; }
        // Serialize foreign producers in the same lock as hold allocation.
        // Same-task queue ordering is still the responsibility of the ICD.
        (void)plane_ready(g, p);
        for (unsigned k = 0; k < NVGA_MAX_HOLDS; k++)
            if (p->holds[k].id && p->holds[k].task != task) {
                r->status = NVGA_ST_BUSY; return;
            }
        first_writer(g, p, task);
        if (p->compositor_owned && !is_compositor(g, task)) {
            g->stats.holds_refused_compositor++; r->status = NVGA_ST_COMPOSITOR; return;
        }
        for (unsigned k = 0; k < NVGA_MAX_HOLDS; k++) {
            if (p->holds[k].id) continue;
            h = &p->holds[k];
            if (++g->next_hold == 0) ++g->next_hold;
            h->id = g->next_hold; h->writer = writer; h->task = task; h->t_open = now(g);
            p->writes++; p->gen++;
            r->hold = h->id; r->status = NVGA_ST_OK;
            return;
        }
        r->status = NVGA_ST_LIMIT; return;
    case NVGA_HOLD_ARM:
        if (!(h = hold_find(p, r->hold, task)) || h->armed) { r->status = NVGA_ST_INVALID; return; }
        if (!r->sem_client || !r->sem_object) { r->status = NVGA_ST_INVALID; return; }
        if (!g->be->client_of_task(g->be->ctx, r->sem_client, task)) { r->status = NVGA_ST_NOT_OWNER; return; }
        if (g->be->sem_ref(g->be->ctx, r->sem_client, r->sem_object, r->sem_index, &h->sem_ref)) { r->status = NVGA_ST_RM; return; }
        h->armed = 1; h->value = r->value; h->t_arm = now(g);
        hold_wait_on(g, h);
        r->status = NVGA_ST_OK; return;
    case NVGA_HOLD_ARM_FD: {
        if (!(h = hold_find(p, r->hold, task)) || h->armed) { r->status = NVGA_ST_INVALID; return; }
        const int32_t fd = (int32_t) r->sem_client;
        if (fd < 0 || r->sem_object) { r->status = NVGA_ST_INVALID; return; }
        if (!g->be->fd_of_task(g->be->ctx, fd, task)) { r->status = NVGA_ST_NOT_OWNER; return; }
        if (!g->be->sem_ref_fd) { r->status = NVGA_ST_UNSUPPORTED; return; }
        uint32_t st = g->be->sem_ref_fd(g->be->ctx, fd, r->sem_index, &h->sem_ref);
        if (st) { r->status = st == NVGA_ST_UNSUPPORTED ? NVGA_ST_UNSUPPORTED : NVGA_ST_RM; return; }
        h->armed = 1; h->value = r->value; h->t_arm = now(g);
        hold_wait_on(g, h);
        r->status = NVGA_ST_OK; return;
    }
    case NVGA_HOLD_CANCEL:
        if (!(h = hold_find(p, r->hold, task))) { r->status = NVGA_ST_INVALID; return; }
        if (h->armed) {
            uint64_t v = 0;
            if (g->be->sem_read(g->be->ctx, h->sem_ref, &v) || v < h->value) {
                r->status = NVGA_ST_BUSY; return;
            }
        }
        hold_free(g, h); p->gen++; r->status = NVGA_ST_OK; return;   /* the write is over (see plane_ready) */
    default:
        r->status = NVGA_ST_INVALID; return;
    }
}

static int plane_ready(struct nvga *g, struct nvga_plane *p)
{
    const uint64_t t = now(g);
    int left = 0;
    for (unsigned k = 0; k < NVGA_MAX_HOLDS; k++) {
        struct nvga_hold *h = &p->holds[k];
        if (!h->id) continue;
        if (h->armed) {
            uint64_t v = 0;
            /* the write is done: gen moves again, so a reader that saw it move at the open (and read the pages before the
             * GPU had written them) reads them again (K1 0648: flicker in every window) */
            if (!g->be->sem_read(g->be->ctx, h->sem_ref, &v) && v >= h->value) { hold_free(g, h); p->gen++; continue; }
            if (!h->expired && t - h->t_arm > NVGA_HOLD_ARMED_TIMEOUT_NS) {
                h->expired = 1;
                lg(g, "hold: GPU value outstanding after deadline; retained", p, h->value, v);
                g->stats.holds_timed_out++;
            }
        } else if (!h->expired && t - h->t_open > NVGA_HOLD_OPEN_TIMEOUT_NS) {
            h->expired = 1;
            lg(g, "hold: completion not reported after deadline; retained", p, h->writer, h->task);
            g->stats.holds_timed_out++;
        }
        left++;
    }
    return !left;
}

int nvga_ready(struct nvga *g, uint32_t surface, uint32_t plane)
{
    struct nvga_plane *p = find(g, surface, plane);
    return p ? plane_ready(g, p) && !p->cpu_write : 0;
}

void nvga_state(struct nvga *g, struct nvga_surf_state *s)
{
    struct nvga_plane *p = find(g, s->surface, s->plane);
    if (!p) {
        const uint32_t surface = s->surface, plane = s->plane;
        memset(s, 0, sizeof *s);
        s->surface = surface; s->plane = plane; s->status = NVGA_ST_NO_SURFACE; return;
    }
    s->ready = (uint32_t)(plane_ready(g, p) && !p->cpu_write);
    s->gen = p->gen; s->gen_valid = 1;
    s->pitch = nvga_vram_pitch(&p->desc); s->pitch_valid = 1;   /* ABI 1.6 */
    s->valid = p->valid; s->block = p->block; s->bytes = p->desc.bytes; s->scanout = p->scanout ? 1 : 0;
    s->grants = s->holds_open = s->holds_armed = 0;
    for (unsigned k = 0; k < NVGA_MAX_GRANTS; k++) if (p->grants[k].task) s->grants++;
    for (unsigned k = 0; k < NVGA_MAX_HOLDS; k++) if (p->holds[k].id) { if (p->holds[k].armed) s->holds_armed++; else s->holds_open++; }
    s->status = NVGA_ST_OK;
}

void nvga_task_gone(struct nvga *g, uint64_t task)
{
    nvga_compositor(g, task, 0);
    for (uint32_t i = 0; i < g->nplanes; i++) {
        struct nvga_plane *p = &g->planes[i];
        if (!p->surface) continue;
        for (unsigned k = 0; k < NVGA_MAX_HOLDS; k++)
            if (p->holds[k].id && p->holds[k].task == task) {
                /* Closing a task's user client does not prove its GPU work is idle.
                 * Keep the RM semaphore reference; a future poll may retire an armed hold.
                 * An unarmed orphan requires verified GPU recovery, not a timeout. */
                p->holds[k].task = 0;
                if (!p->holds[k].expired) {
                    p->holds[k].expired = 1;
                    g->stats.holds_timed_out++;
                }
                lg(g, "hold: task closed before completion; retained", p, p->holds[k].id, p->holds[k].armed);
            }
        for (unsigned k = 0; k < NVGA_MAX_GRANTS; k++)
            if (p->grants[k].task == task) {
                if (p->grants[k].client) g->be->share(g->be->ctx, p->rm_memory, p->grants[k].client, 0);
                memset(&p->grants[k], 0, sizeof p->grants[k]);
            }
    }
}

/* A page-off writes video memory over the IOSurface's pages: which small planes (WebKit's 512x512 tiles among them)
 * get one, and who had left video memory newest. Every one of a WebKit tile's sizes (the sampled log ran out before the
 * black squares appeared), the other small ones the first 256 and then every 256th. */
static int tile_size(const struct nvga_plane *p) { return p->desc.bytes == 1048576 || p->desc.bytes == 778240; }
static void diag_pageoff(struct nvga *g, struct nvga_plane *p)
{
    if (p->desc.bytes > (1u << 20)) return;
    const uint64_t n = ++g->diag_pageoff;
    if (tile_size(p) || n <= 256 || !(n & 255)) lg(g, "diag: page-off of a small plane (why 2 GPU / 3 blit, count)", p, p->vram_why, n);
}

/* CPU visibility requires completed GPU writes. A wait deadline is not a fence.
 * The historical force argument now records a refused forced read, never authorizes it. */
static uint32_t pageoff(struct nvga *g, struct nvga_plane *p, int force)
{
    if (!plane_ready(g, p)) {
        if (force) {
            g->stats.pageoff_forced++;
            lg(g, "page-off deadline: outstanding GPU write, refused", p, 0, 0);
        }
        return NVGA_ST_BUSY;
    }
    if (p->valid & NVGA_VALID_SYS) return NVGA_ST_OK;
    if (p->po_inflight) return NVGA_ST_BUSY;   /* A1: an unlocked copy of it is running */
    if (!p->rm_memory || !(p->valid & NVGA_VALID_VRAM)) {
        lg(g, "page-off: no copy is valid", p, p->valid, 0);
        return NVGA_ST_INVALID;
    }
    diag_pageoff(g, p);
    if (plane_copy(g, p, 0)) {
        lg(g, "page-off failed", p, 0, 0);
        return NVGA_ST_RM;
    }
    p->valid |= NVGA_VALID_SYS; g->stats.pageoff++;
    return NVGA_ST_OK;
}

uint32_t nvga_cpu_pageoff(struct nvga *g, uint32_t surface, uint32_t plane, int force)
{
    struct nvga_plane *p = find(g, surface, plane);
    return p ? pageoff(g, p, force) : NVGA_ST_NO_SURFACE;
}

uint32_t nvga_pageoff_begin(struct nvga *g, uint32_t surface, uint32_t plane, struct nvga_po_ticket *t, int *copy)
{
    struct nvga_plane *p = find(g, surface, plane);
    *copy = 0;
    if (!p || p->po_remove) return NVGA_ST_NO_SURFACE;
    if (p->po_inflight || !plane_ready(g, p) || p->cpu_write) return NVGA_ST_BUSY;
    if (p->valid & NVGA_VALID_SYS) return NVGA_ST_OK;
    if (!p->rm_memory || !(p->valid & NVGA_VALID_VRAM)) { lg(g, "page-off: no copy is valid", p, p->valid, 0); return NVGA_ST_INVALID; }
    t->surface = surface; t->plane = plane; t->rm_memory = p->rm_memory; t->block = p->block; t->gen = p->gen;
    t->sys_cookie = p->sys_cookie; t->desc = p->desc;
    p->po_inflight = 1;
    diag_pageoff(g, p);
    *copy = 1;
    return NVGA_ST_OK;
}

uint32_t nvga_pageoff_copy(const struct nvga_backend *be, const struct nvga_po_ticket *t)
{
    const struct nvga_plane_desc *d = &t->desc;
    if (d->vram_pitch && d->vram_pitch != d->bytes_per_row && be->copy_rows)
        return be->copy_rows(be->ctx, t->rm_memory, t->sys_cookie, d->bytes_per_row, d->vram_pitch, d->bytes_per_row,
                             d->height, 0);
    return be->copy(be->ctx, t->rm_memory, t->sys_cookie, d->bytes, 0);
}

uint32_t nvga_pageoff_end(struct nvga *g, const struct nvga_po_ticket *t, uint32_t copy_status)
{
    struct nvga_plane *p = find(g, t->surface, t->plane);
    if (!p || !p->po_inflight) return NVGA_ST_NO_SURFACE;
    p->po_inflight = 0;
    uint32_t st;
    if (p->po_remove) {
        nvga_plane_remove(g, t->surface, t->plane);
        return NVGA_ST_NO_SURFACE;
    }
    if (copy_status) { lg(g, "page-off (unlocked) failed", p, copy_status, 0); return NVGA_ST_RM; }
    if (p->rm_memory != t->rm_memory || p->block != t->block || p->gen != t->gen || !plane_ready(g, p)) {
        g->stats.po_unlocked_raced++;   /* a write came in while the copy ran: what system memory got may be torn */
        st = NVGA_ST_BUSY;
    } else {
        p->valid |= NVGA_VALID_SYS; g->stats.pageoff++; g->stats.po_unlocked++;
        st = NVGA_ST_OK;
    }
    return st;
}

int nvga_pageoff_inflight(struct nvga *g, uint32_t surface, uint32_t plane)
{
    struct nvga_plane *p = find(g, surface, plane);
    return p && p->po_inflight;
}

uint32_t nvga_plane_vram(struct nvga *g, uint32_t surface, uint32_t plane)
{
    struct nvga_plane *p = find(g, surface, plane);
    return p ? ensure_vram(g, p) : NVGA_ST_NO_SURFACE;
}

uint32_t nvga_kernel_access(struct nvga *g, uint32_t surface, uint32_t plane, int write, uint32_t *rm_memory,
                            struct nvga_plane_desc *desc)
{
    struct nvga_plane *p = find(g, surface, plane);
    if (!p) return NVGA_ST_NO_SURFACE;
    if (!plane_ready(g, p)) return NVGA_ST_BUSY;
    if (write ? p->cpu_locks != 0 : p->cpu_write != 0) return NVGA_ST_BUSY;
    uint32_t st = ensure_vram(g, p);
    if (st) return st;
    if (rm_memory) *rm_memory = p->rm_memory;
    if (desc) *desc = p->desc;
    return NVGA_ST_OK;
}

/* The caller owns the family lock. Pin across a second ensure_vram: allocation
 * can evict a previously resolved handle even without releasing that lock. */
uint32_t nvga_kernel_pin(struct nvga *g, uint32_t surface, uint32_t plane, uint32_t rm_memory)
{
    struct nvga_plane *p = find(g, surface, plane);
    if (!p || !rm_memory || p->rm_memory != rm_memory) return NVGA_ST_MOVED;
    if (p->kernel_pins == UINT32_MAX) return NVGA_ST_LIMIT;
    p->kernel_pins++;
    return NVGA_ST_OK;
}

void nvga_kernel_unpin(struct nvga *g, uint32_t surface, uint32_t plane, uint32_t rm_memory)
{
    struct nvga_plane *p = find(g, surface, plane);
    if (p && p->rm_memory == rm_memory && p->kernel_pins) p->kernel_pins--;
}

void nvga_kernel_wrote(struct nvga *g, uint32_t surface, uint32_t plane)
{
    struct nvga_plane *p = find(g, surface, plane);
    if (!p || !p->rm_memory) return;
    p->valid = NVGA_VALID_VRAM;   /* the kext's copy engine (or BAR1) wrote it: the system-memory copy is stale */
    p->vram_why = 3;
    p->seed_known = 0;   /* no IOSurface at hand: the next grant records the seed, uploading nothing */
    g->stats.kernel_writes++;
    p->writes++; p->gen++;
}

int nvga_cpu_wrote(struct nvga *g, uint32_t surface, uint32_t plane)
{
    struct nvga_plane *p = find(g, surface, plane);
    if (!p || !p->sys_cookie || !(p->valid & NVGA_VALID_VRAM)) return 0;
    /* a refusal here leaves video memory with the old content: say so for a tile (diagnostic, black squares 23-dic) */
    if ((!g->seed_order && !(p->valid & NVGA_VALID_SYS) && p->writes) || p->scanout || p->kernel_pins || p->po_inflight || !plane_ready(g, p)) {
        if (tile_size(p)) {   /* reinicio26: 7450 lines in 15 minutes; the powers of two, then one in 1024 */
            const uint64_t n = ++g->diag_cpu_refused;
            if (!(n & (n - 1)) || !(n & 1023)) lg(g, "diag: CPU write of a tile not uploaded again (valid|why<<8, count)", p, p->valid | (uint64_t) p->vram_why << 8, n);
        }
        return 0;
    }
    p->valid = NVGA_VALID_SYS;
    p->writes++; p->gen++;
    return 1;
}

void nvga_seed_note(struct nvga *g, uint32_t surface, uint32_t plane, uint32_t seed)
{
    struct nvga_plane *p = find(g, surface, plane);
    if (p) { p->seed = seed; p->seed_known = 1; }
}

int nvga_cpu_seed(struct nvga *g, uint32_t surface, uint32_t plane, uint32_t seed)
{
    struct nvga_plane *p = find(g, surface, plane);
    if (!p) return 0;
    const int moved = p->seed_known && p->seed != seed;
    p->seed = seed; p->seed_known = 1;   /* also when refused, as 0.6.38 did: a later GPU write is newer anyway */
    return moved && nvga_cpu_wrote(g, surface, plane);
}

uint32_t nvga_cpu_lock(struct nvga *g, uint32_t surface, uint32_t plane, int write)
{
    struct nvga_plane *p = find(g, surface, plane);
    if (!p) return NVGA_ST_NO_SURFACE;
    /* Writers are exclusive with every CPU reader. Readers may share only with readers;
     * unlock has no mode argument, so mixed read/write lock sets cannot be retired safely. */
    if (p->cpu_write || (write && p->cpu_locks)) return NVGA_ST_BUSY;
    if (!plane_ready(g, p)) return NVGA_ST_BUSY;
    uint32_t st = pageoff(g, p, 0);
    if (st) return st;
    p->cpu_locks++;
    if (write) { p->cpu_write++; p->writes++; p->gen++; }
    return NVGA_ST_OK;
}

uint32_t nvga_cpu_unlock(struct nvga *g, uint32_t surface, uint32_t plane)
{
    struct nvga_plane *p = find(g, surface, plane);
    if (!p || !p->cpu_locks) return NVGA_ST_INVALID;
    if (--p->cpu_locks || !p->cpu_write) return NVGA_ST_OK;
    p->cpu_write = 0;
    p->valid = NVGA_VALID_SYS;
    if (!p->rm_memory) return NVGA_ST_OK;   /* nothing in video memory: the next grant pages it on */
    /* Video memory stays the home copy while anyone may read it there (a grant, a flip). */
    if (plane_copy(g, p, 1)) { lg(g, "page-on after CPU write failed", p, 0, 0); return NVGA_ST_RM; }
    p->valid |= NVGA_VALID_VRAM; g->stats.pageon++;
    return NVGA_ST_OK;
}

/* ---- display pipe ---- */

static void tx_drop(struct nvga *g, struct nvga_tx *t)
{
    tx_sem_release(g, t);
    struct nvga_plane *p = find(g, t->surface, t->plane);
    if (p && p->scanout) p->scanout--;
    memset(t, 0, sizeof *t);
}

static void q_compact(struct nvga_head *h)
{
    unsigned w = 0;
    for (unsigned r = 0; r < NVGA_PRESENT_Q; r++) if (h->q[r].state) { if (w != r) h->q[w] = h->q[r]; w++; }
    for (; w < NVGA_PRESENT_Q; w++) memset(&h->q[w], 0, sizeof h->q[w]);
}

static void present_forget(struct nvga *g, const struct nvga_plane *p)
{
    for (unsigned hd = 0; hd < NVGA_MAX_HEADS; hd++) {
        struct nvga_head *h = &g->heads[hd];
        for (unsigned k = 0; k < NVGA_PRESENT_Q; k++)
            if (h->q[k].state && h->q[k].surface == p->surface && h->q[k].plane == p->plane) tx_drop(g, &h->q[k]);
        if (h->on_screen.state && h->on_screen.surface == p->surface && h->on_screen.plane == p->plane) tx_drop(g, &h->on_screen);
        q_compact(h);
    }
}

uint32_t nvga_present_submit(struct nvga *g, uint32_t head, uint32_t surface, uint32_t plane, int vsync)
{
    if (head >= NVGA_MAX_HEADS) return NVGA_ST_INVALID;
    struct nvga_head *h = &g->heads[head];
    struct nvga_plane *p = find(g, surface, plane);
    if (!p) return NVGA_ST_NO_SURFACE;
    uint32_t st = ensure_vram(g, p);
    if (st) return st;
    if (!vsync)   /* mailbox: a newer frame supersedes every one still waiting */
        for (unsigned k = 0; k < NVGA_PRESENT_Q; k++)
            if (h->q[k].state == NVGA_TX_WAITING) { tx_drop(g, &h->q[k]); h->stats.replaced++; }
    q_compact(h);
    unsigned k = 0;
    while (k < NVGA_PRESENT_Q && h->q[k].state) k++;
    if (k == NVGA_PRESENT_Q) return NVGA_ST_LIMIT;
    h->q[k] = (struct nvga_tx){ .state = NVGA_TX_WAITING, .surface = surface, .plane = PLANE_INDEX(plane),
                                .vsync = vsync ? 1u : 0u, .t_commit = now(g) };
    p->scanout++;
    h->stats.submitted++; h->stats.last_commit_ns = h->q[k].t_commit;
    nvga_present_tick(g, head);
    return NVGA_ST_OK;
}

/* 0.6.34 (full-screen black, K1 13-dic): what a head scans out, when the plane changes and every 64th flip.
 * a = rm_memory << 32 | block; b = valid | grants << 8 | holds << 16 | compositor_owned << 24 | waited << 25 |
 * cpu_locks << 32 | (owner_task != first_writer) << 40 | desc.layout << 48 */
static void diag_flip(struct nvga *g, uint32_t head, struct nvga_plane *p, int waited)
{
    /* 0.6.36: a plane on screen that nothing wrote since it got its video memory shows whatever was there before
     * (an old frame); said at 1, 2, 4, ... flips of such a plane: a = flips so far, b = valid | sys_cookie != 0 << 8 */
    if (!p->writes) {
        const uint32_t n = ++p->unwritten_flips;
        if (!(n & (n - 1)))
            lg(g, "diag: head scans a plane nothing wrote since it got its video memory (flips, valid)", p, n,
               (uint64_t) (p->valid & 0xff) | (uint64_t) (p->sys_cookie != 0) << 8);
    }
    /* 0.6.51: a swap chain flips between 2 or 3 planes, so "a new plane" is one not among the last 4 this head showed:
     * said once per plane, not at every flip (120 kernel log lines a second at 60 Hz, K1 18-dic) */
    const uint64_t key = (uint64_t) p->surface << 32 | (uint64_t) (p->plane + 1);
    int changed = 1;
    for (unsigned k = 0; k < 4; k++) if (g->diag_recent[head][k] == key) changed = 0;
    if (changed) g->diag_recent[head][g->diag_recent_next[head]++ & 3] = key;
    if (!changed && (g->heads[head].stats.flipped & 1023)) return;
    g->diag_surface[head] = p->surface; g->diag_plane[head] = p->plane;
    unsigned ng = 0, nh = 0;
    for (unsigned k = 0; k < NVGA_MAX_GRANTS; k++) if (p->grants[k].task) ng++;
    for (unsigned k = 0; k < NVGA_MAX_HOLDS; k++) if (p->holds[k].id) nh++;
    const uint64_t b = (uint64_t) (p->valid & 0xff) | (uint64_t) ng << 8 | (uint64_t) nh << 16 | (uint64_t) (p->compositor_owned & 1) << 24 |
                       (uint64_t) (waited & 1) << 25 | (uint64_t) (p->cpu_locks & 0xff) << 32 |
                       (uint64_t) (p->first_writer && p->owner_task != p->first_writer) << 40 | (uint64_t) (p->desc.layout & 0xff) << 48;
    lg(g, changed ? "diag: head scans a new plane (rm<<32|block, flags)" : "diag: head scans (rm<<32|block, flags)", p,
       (uint64_t) p->rm_memory << 32 | p->block, b);
}

/* The pipe's transaction, and WindowServer behind it, waits for every queued frame: one that never becomes ready would
 * stop the screen for good (26-dic). After NVGA_PRESENT_STALL_NS it is dropped, with the state that held it. */
static int present_stalled(struct nvga *g, uint32_t head, struct nvga_tx *t, struct nvga_plane *p)
{
    const uint64_t age = now(g) - t->t_commit;
    if (age < NVGA_PRESENT_STALL_NS) return 0;
    unsigned open = 0, armed = 0;
    for (unsigned k = 0; k < NVGA_MAX_HOLDS; k++) if (p->holds[k].id) { if (p->holds[k].armed) armed++; else open++; }
    lg(g, "present stall: frame never ready, dropped without scan-out (valid|cpu_write<<8|cpu_locks<<16, open|armed<<8 holds)", p,
       (uint64_t) (p->valid & 0xff) | (uint64_t) (p->cpu_write & 0xff) << 8 | (uint64_t) (p->cpu_locks & 0xffff) << 16,
       (uint64_t) open | (uint64_t) armed << 8);
    lg(g, "present: age in ms of the dropped frame, head", p, age / 1000000, head);
    g->stats.present_stalled++;
    tx_drop(g, t);
    q_compact(&g->heads[head]);
    return 1;
}

void nvga_present_tick(struct nvga *g, uint32_t head)
{
    if (head >= NVGA_MAX_HEADS) return;
    struct nvga_head *h = &g->heads[head];
    for (unsigned k = 0; k < NVGA_PRESENT_Q; k++) if (h->q[k].state == NVGA_TX_FLIPPED) {   /* one flip in flight */
        struct nvga_tx *f = &h->q[k];
        if (!f->stall_said && now(g) - f->t_flip >= NVGA_PRESENT_STALL_NS) {   /* kept: the display may be reading it */
            f->stall_said = 1;
            lg(g, "present stall: flip without vblank (ms, head)", find(g, f->surface, f->plane), (now(g) - f->t_flip) / 1000000, head);
        }
        return;
    }
    struct nvga_tx *t;
    struct nvga_plane *p;
    for (;;) {
        t = &h->q[0];
        if (t->state != NVGA_TX_WAITING) return;
        p = find(g, t->surface, t->plane);
        if (!p) { tx_drop(g, t); q_compact(h); return; }
        if (p->cpu_write || !(p->valid & NVGA_VALID_VRAM)) {
            if (present_stalled(g, head, t, p)) continue;
            return;
        }
        /* 0.6.36: video memory just given (or reused) that nothing wrote and that came from no system copy holds an
         * older frame: it waits for its first write, up to NVGA_UNWRITTEN_WAIT_NS, then goes on screen anyway */
        if (!p->writes && !(p->valid & NVGA_VALID_SYS) && now(g) - t->t_commit < NVGA_UNWRITTEN_WAIT_NS)
            return;
        if (plane_ready(g, p)) break;
        /* A5: one armed writer left and nothing else: flip now and let the display wait for its semaphore. */
        struct nvga_hold *only = NULL;
        unsigned n = 0;
        for (unsigned k = 0; k < NVGA_MAX_HOLDS; k++) if (p->holds[k].id) { n++; only = &p->holds[k]; }
        if (g->be->flip_wait && n == 1 && only->armed && !only->lent && !only->expired) {
            t->t_ready = now(g);
            if (!g->be->flip_wait(g->be->ctx, head, p->rm_memory, &p->desc, only->sem_ref, only->value)) {
                only->lent = 1; t->sem_ref = only->sem_ref; t->sem_owner = 0;
                t->state = NVGA_TX_FLIPPED; t->t_flip = now(g);
                h->stats.flipped++;
                diag_flip(g, head, p, 1);
                h->stats.last_ready_ns = t->t_ready; h->stats.last_flip_ns = t->t_flip;
                return;
            }   /* refused: waits for ready */
        }
        if (present_stalled(g, head, t, p)) continue;
        return;
    }
    t->t_ready = now(g);
    if (g->be->flip(g->be->ctx, head, p->rm_memory, &p->desc)) {
        lg(g, "flip refused by the display, transaction dropped", p, head, 0);
        tx_drop(g, t); q_compact(h); return;
    }
    t->state = NVGA_TX_FLIPPED; t->t_flip = now(g);
    h->stats.flipped++; h->stats.waited_ns += t->t_ready - t->t_commit;
    diag_flip(g, head, p, 0);
    h->stats.last_ready_ns = t->t_ready; h->stats.last_flip_ns = t->t_flip;
}

void nvga_present_vblank(struct nvga *g, uint32_t head)
{
    if (head >= NVGA_MAX_HEADS) return;
    struct nvga_head *h = &g->heads[head];
    if (h->q[0].state != NVGA_TX_FLIPPED) return;
    if (h->on_screen.state) tx_drop(g, &h->on_screen);
    tx_sem_release(g, &h->q[0]);   /* latched: the display's wait on the writer's semaphore is over */
    h->on_screen = h->q[0];
    memset(&h->q[0], 0, sizeof h->q[0]);
    q_compact(h);
    h->stats.completed++; h->stats.last_vblank_ns = now(g);
    nvga_present_tick(g, head);
}

void nvga_present_flip_failed(struct nvga *g, uint32_t head)
{
    if (head >= NVGA_MAX_HEADS) return;
    struct nvga_head *h = &g->heads[head];
    if (h->q[0].state != NVGA_TX_FLIPPED) return;
    struct nvga_plane *p = find(g, h->q[0].surface, h->q[0].plane);
    lg(g, "flip abandoned by the display, transaction dropped", p, head, 0);
    tx_drop(g, &h->q[0]);
    q_compact(h);
    nvga_present_tick(g, head);
}

uint32_t nvga_present_off(struct nvga *g, uint32_t head)
{
    if (head >= NVGA_MAX_HEADS) return NVGA_ST_INVALID;
    struct nvga_head *h = &g->heads[head];
    for (unsigned k = 0; k < NVGA_PRESENT_Q; k++) if (h->q[k].state == NVGA_TX_FLIPPED) return NVGA_ST_BUSY;
    for (unsigned k = 0; k < NVGA_PRESENT_Q; k++) if (h->q[k].state) { tx_drop(g, &h->q[k]); h->stats.replaced++; }
    q_compact(h);
    if (h->on_screen.state) tx_drop(g, &h->on_screen);
    return NVGA_ST_OK;
}
