/* nvg_present_retenciones.inc: trozo de nvg_present.c, que lo incluye; no se compila solo. */
/* ---- holds ---------------------------------------------------------------------------------------------------------- */
struct held { uint32_t surface, plane, hold; };
struct hold_rec {
    struct present_dev *pd;
    size_t n;
    struct held h[];
};

/* NVGA keeps an unreleased hold until the work is verified dead: remembered for the rebuild (lost_holds_cancel) */
static void lost_hold_keep(struct present_dev *pd, const struct held *h)
{
    pthread_mutex_lock(&pd->mu);
    if (pd->nlost == pd->caplost) {
        const size_t cap = pd->caplost ? pd->caplost * 2 : 16;
        struct nvg_lost_hold *l = realloc(pd->lost, cap * sizeof *l);
        if (l) pd->lost = l, pd->caplost = cap;
    }
    if (pd->nlost < pd->caplost) pd->lost[pd->nlost++] = (struct nvg_lost_hold){ h->surface, h->plane, h->hold };
    pthread_mutex_unlock(&pd->mu);
}

/* after the lost VkDevice is destroyed nothing of it can write any more: its holds are cancelled, or their planes would
 * never be ready again */
static void lost_holds_cancel(struct present_dev *pd)
{
    pthread_mutex_lock(&pd->mu);
    struct nvg_lost_hold *l = pd->lost;
    const size_t n = pd->nlost;
    pd->lost = NULL; pd->nlost = pd->caplost = 0;
    pthread_mutex_unlock(&pd->mu);
    uint64_t released = 0;
    for (size_t i = 0; i < n; i++) {
        struct nvga_hold_req q = { .op = NVGA_HOLD_CANCEL, .surface = l[i].surface, .plane = l[i].plane, .hold = l[i].hold,
                                   .status = UINT32_MAX };
        if (!pd->k.hold(pd->k.ctx, &q) && q.status == NVGA_ST_OK) released++;
    }
    pthread_mutex_lock(&pd->mu);
    pd->st.holds_released += released;
    pthread_mutex_unlock(&pd->mu);
    free(l);
}

static void release_holds(void *ctx, struct nvg_cb *cb)
{
    const int uncertain = nvg_cb_status(cb) == NVG_CB_ERROR && nvg_cb_submit_attempted(cb);
    struct hold_rec *rec = ctx;
    struct present_dev *pd = rec->pd;
    uint64_t released = 0, refused = 0; uint32_t last = 0;
    for (size_t i = 0; i < rec->n; i++) {
        if (!rec->h[i].hold) continue;
        struct nvga_hold_req q = { .op = NVGA_HOLD_CANCEL, .surface = rec->h[i].surface, .plane = rec->h[i].plane,
                                   .hold = rec->h[i].hold, .status = UINT32_MAX };
        const int e = uncertain ? -1 : pd->k.hold(pd->k.ctx, &q);
        pthread_mutex_lock(&pd->mu);
        uint32_t *own = own_slot(pd, q.surface, q.plane, 0);
        if (own && *own) (*own)--;   /* released or not, NVGA no longer counts it as this device's write in flight */
        pthread_mutex_unlock(&pd->mu);
        if (!e && q.status == NVGA_ST_OK) { released++; continue; }
        refused++; last = e ? 0 : q.status;
        lost_hold_keep(pd, &rec->h[i]);
        say_once(pd, LOG_RELEASE, "IOSurface %u plane %u: hold %u remains unresolved (errno %d, status 0x%x); "
                 "verified completion or recovery required", q.surface, q.plane, q.hold, e, q.status);
    }
    pthread_mutex_lock(&pd->mu);
    pd->st.holds_released += released; pd->st.release_refused += refused; if (last) pd->st.last_status = last;
    pthread_mutex_unlock(&pd->mu);
    free(rec);
    pd_unref(pd);
}

/* every IOSurface plane the command buffer wrote (its own tracker says), once per (surface, plane) with its block */
static int collect(struct present_dev *pd, struct nvg_hz *local, struct nvg_present_record **recs, size_t *nrecs, struct held **out,
                   uint32_t **blocks, size_t *n)
{
    size_t cap = 0; uint64_t overflow = 0;
    *out = NULL; *blocks = NULL; *n = 0; *recs = NULL; *nrecs = 0;
    pthread_mutex_lock(&pd->mu);
    for (struct nvg_surface_texture *st = pd->list; st; st = st->next) {
        if (st->cpu || nvg_hz_written(local, rid_of(st)) != 1) continue;   /* not written by this command buffer (P3: no NVGA) */
        /* diagnostic (black WebKit tiles, 23-dic): how a tile-sized plane came to be written; the log names the process */
        static atomic_uint tile_lines;
        if ((st->bytes == 1048576 || st->bytes == 778240) && pd->k.log && atomic_fetch_add(&tile_lines, 1) < 200) {
            char line[128];
            snprintf(line, sizeof line, "diag tile written: surface %u plane %u, access 0x%llx", st->surface, st->plane,
                     (unsigned long long)nvg_hz_access(local, rid_of(st)));
            pd->k.log(pd->k.ctx, line);
        }
        /* Bound each record so command-buffer bookkeeping cannot grow without limit. */
        size_t r = 0;
        for (; r < *nrecs; r++) {
            struct nvg_present_record *h = &(*recs)[r];
            nvg_present_record_note(h, st->surface, st->plane);
            if (!h->overflow) break;
            h->overflow = 0;
        }
        if (r == *nrecs) {
            if (nvg_grow((void **)recs, &cap, *nrecs + 1, sizeof **recs)) { pthread_mutex_unlock(&pd->mu); return -1; }
            nvg_present_record_reset(&(*recs)[*nrecs]);
            nvg_present_record_note(&(*recs)[*nrecs], st->surface, st->plane);
            if (*nrecs) overflow++;
            (*nrecs)++;
        }
    }
    size_t total = 0;
    for (size_t r = 0; r < *nrecs; r++)
        for (uint32_t i = 0; i < (*recs)[r].count; i++) total += (size_t)__builtin_popcount((*recs)[r].plane_mask[i]);
    if (total && (!(*out = calloc(total, sizeof **out)) || !(*blocks = calloc(total, sizeof **blocks)))) {
        pthread_mutex_unlock(&pd->mu); free(*out); *out = NULL; return -1;
    }
    for (size_t r = 0; r < *nrecs; r++)
        for (uint32_t i = 0; i < (*recs)[r].count; i++)
            for (uint32_t pl = 0; pl < 8; pl++) {
                if (!((*recs)[r].plane_mask[i] & (1u << pl))) continue;
                struct held *h = &(*out)[*n];
                h->surface = (*recs)[r].surface[i]; h->plane = pl; h->hold = 0;
                for (struct nvg_surface_texture *st = pd->list; st; st = st->next)
                    if (!st->cpu && st->surface == h->surface && st->plane == pl && !st->stale) { (*blocks)[*n] = st->block; break; }
                (*n)++;
            }
    pd->st.overflow_records += overflow;
    pthread_mutex_unlock(&pd->mu);
    return 0;
}

static void mark_stale(struct present_dev *pd, uint32_t surface, uint32_t plane)
{
    pthread_mutex_lock(&pd->mu);
    for (struct nvg_surface_texture *st = pd->list; st; st = st->next)
        if (!st->cpu && st->surface == surface && st->plane == plane) st->stale = 1;
    for (struct idle_import *e = pd->idle; e; e = e->next)
        if (e->surface == surface && e->plane == plane) e->stale = 1;
    pd->st.moved++;
    pthread_mutex_unlock(&pd->mu);
}

/* CPU writes since a plane's last grant reach its video memory only by another grant (NVGA §9.3): every plane the
 * command buffer uses whose seed moved is granted again, once per (surface, plane). 0, -1 (no memory) or -2 (why). */
struct stale_seed { void *owner; uint32_t surface, plane, block, seed; uint64_t bytes; };
static int refresh_used(struct present_dev *pd, struct nvg_hz *local, char *why, size_t why_len)
{
    struct stale_seed *v = NULL; size_t n = 0, cap = 0;
    int rc = 0, seed_err = 0;
    pthread_mutex_lock(&pd->mu);
    for (struct nvg_surface_texture *st = pd->list; st; st = st->next) {
        if (st->cpu || nvg_hz_written(local, rid_of(st)) < 0) continue;   /* not used by this command buffer (P3: seeds are its own) */
        if (st->stale) {
            nvg_say(why, why_len, "IOSurface %u plane %u: stale import; recreate the resource", st->surface, st->plane);
            rc = -2;
            break;
        }
        size_t i = 0;
        while (i < n && !(v[i].surface == st->surface && v[i].plane == st->plane)) i++;
        if (i < n) continue;
        uint32_t now = 0;
        const int e = pd->k.seed(pd->k.ctx, st->owner, &now);
        if (e) { seed_err = e; now = st->seed + 1; }   /* unknown: grant again, always right (nothing changed: nothing uploaded) */
        if (now == st->seed) continue;
        if (nvg_grow((void **)&v, &cap, n + 1, sizeof *v)) { rc = -1; break; }
        v[n++] = (struct stale_seed){ st->owner, st->surface, st->plane, st->block, now, st->bytes };
    }
    pthread_mutex_unlock(&pd->mu);
    if (seed_err) say_once(pd, LOG_SEED, "an IOSurface's seed could not be read (errno %d): its planes are granted again at every "
                           "commit that uses them", seed_err);
    uint64_t done = 0, refused = 0; uint32_t last = 0;
    for (size_t i = 0; !rc && i < n; i++) {
        uint32_t status = UINT32_MAX, block = 0;
        const int e = pd->k.refresh(pd->k.ctx, v[i].surface, v[i].plane, v[i].bytes, &status, &block);
        if (e || status != NVGA_ST_OK) {
            refused++; if (!e) last = status;
            nvg_say(why, why_len, "IOSurface %u plane %u written by the CPU: NVGA did not update its VRAM (errno %d, status 0x%x), "
                    "the GPU would read old pixels", v[i].surface, v[i].plane, e, e ? 0u : status);
            rc = -2;
            break;
        }
        done++;
        if (v[i].block && block != v[i].block) {
            mark_stale(pd, v[i].surface, v[i].plane);
            say_once(pd, LOG_REFRESH_MOVED, "IOSurface %u plane %u: NVGA moved the plane's video memory (block %u, now %u): "
                     "its textures read memory that is no longer the surface; they must be made again", v[i].surface,
                     v[i].plane, v[i].block, block);
            nvg_say(why, why_len, "IOSurface %u plane %u: VRAM moved; recreate the resource", v[i].surface, v[i].plane);
            rc = -2;
            break;
        }
        pthread_mutex_lock(&pd->mu);
        for (struct nvg_surface_texture *st = pd->list; st; st = st->next)
            if (!st->cpu && st->surface == v[i].surface && st->plane == v[i].plane) st->seed = v[i].seed;
        pthread_mutex_unlock(&pd->mu);
    }
    pthread_mutex_lock(&pd->mu);
    pd->st.refreshed += done; pd->st.refresh_refused += refused; if (last) pd->st.last_status = last;
    pthread_mutex_unlock(&pd->mu);
    free(v);
    return rc;
}

/* Another task's writes to a plane this command buffer uses (WindowServer sampling an app's drawable): NVGA says the
 * plane is not ready while a write hold of someone else is out or a CPU lock writes it. The commit waits for it, on
 * this thread, with a pause that grows from 20 us to 1 ms, up to reader_timeout_ns; then it reads the plane as it is and
 * does not wait for that plane again until NVGA says it is ready (K1 24H241 18:46: a hold of ControlCenter, whose channel
 * had faulted, made WindowServer's command buffer fail, and SkyLight then composes by CPU). The reference driver also lets a
 * reader go on after its bound.
 * Planes with a hold of this device are skipped: its own queue orders its own writes. Returns the planes waited for. */
struct wait_plane { uint32_t surface, plane; };
uint64_t now_ns(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec;
}
static int plane_ready(struct present_dev *pd, uint32_t surface, uint32_t plane)
{
    struct nvga_surf_state s = { .surface = surface, .plane = plane, .status = UINT32_MAX };
    const int e = pd->k.surf_state(pd->k.ctx, &s);
    return !e && s.status == NVGA_ST_OK && s.ready;
}
/* ready[i] for every plane of v, in as few calls as the kernel side allows */
static void planes_ready(struct present_dev *pd, const struct wait_plane *v, size_t n, uint8_t *ready)
{
    size_t i = 0;
    while (pd->k.surf_states && n - i > 1) {
        struct nvga_surf_state s[NVGA_SURF_STATES_MAX];
        const uint32_t m = n - i < NVGA_SURF_STATES_MAX ? (uint32_t)(n - i) : NVGA_SURF_STATES_MAX;
        memset(s, 0, m * sizeof *s);
        for (uint32_t j = 0; j < m; j++) { s[j].surface = v[i + j].surface; s[j].plane = v[i + j].plane; s[j].status = UINT32_MAX; }
        if (pd->k.surf_states(pd->k.ctx, s, m)) break;
        for (uint32_t j = 0; j < m; j++) ready[i + j] = s[j].status == NVGA_ST_OK && s[j].ready;
        i += m;
    }
    for (; i < n; i++) ready[i] = (uint8_t)plane_ready(pd, v[i].surface, v[i].plane);
}
static int wait_foreign_writers(struct present_dev *pd, struct nvg_hz *local)
{
    struct wait_plane *v = NULL; size_t n = 0, cap = 0;
    pthread_mutex_lock(&pd->mu);
    for (struct nvg_surface_texture *st = pd->list; st; st = st->next) {
        if (st->cpu || st->stale || nvg_hz_written(local, rid_of(st)) < 0) continue;   /* not used by this command buffer */
        uint32_t *own = own_slot(pd, st->surface, st->plane, 0);
        if (own && *own) continue;
        size_t i = 0;
        while (i < n && !(v[i].surface == st->surface && v[i].plane == st->plane)) i++;
        if (i < n) continue;
        if (nvg_grow((void **)&v, &cap, n + 1, sizeof *v)) {
            pthread_mutex_unlock(&pd->mu); free(v); return -1;
        }
        v[n++] = (struct wait_plane){ st->surface, st->plane };
    }
    pthread_mutex_unlock(&pd->mu);
    uint8_t *r = n ? malloc(n) : NULL;
    if (n && !r) { free(v); return -1; }
    planes_ready(pd, v, n, r);
    size_t busy = 0;
    for (size_t i = 0; i < n; i++) {
        const int ready = r[i];
        pthread_mutex_lock(&pd->mu);
        uint32_t k = 0;
        while (k < pd->nstuck && !(pd->stuck[k].surface == v[i].surface && pd->stuck[k].plane == v[i].plane)) k++;
        const int stuck = k < pd->nstuck;
        if (stuck && ready) pd->stuck[k] = pd->stuck[--pd->nstuck];   /* the write completed after all */
        pthread_mutex_unlock(&pd->mu);
        if (!ready && !stuck) v[busy++] = v[i];   /* a stuck writer is waited for once, not at every commit */
    }
    if (!busy) { free(r); free(v); return 0; }
    const uint64_t t0 = now_ns();
    const uint64_t limit = pd->k.reader_timeout_ns ? pd->k.reader_timeout_ns : NVGA_HOLD_OPEN_TIMEOUT_NS + 500000000ull;
    uint64_t pause = 20000, timeouts = 0;
    const uint64_t waited_planes = busy;
    while (busy) {
        if (now_ns() - t0 >= limit) {
            timeouts = busy;
            say_once(pd, LOG_READER, "IOSurface %u plane %u: another task's write was still out after %llu ms; reading it as it "
                     "is", v[0].surface, v[0].plane, (unsigned long long)(limit / 1000000ull));
            break;
        }
        struct timespec ts = { 0, (long)pause };
        nanosleep(&ts, NULL);
        if (pause < 1000000) pause *= 2;
        planes_ready(pd, v, busy, r);
        size_t still = 0;
        for (size_t i = 0; i < busy; i++)
            if (!r[i]) v[still++] = v[i];
        busy = still;
    }
    const uint64_t dt = now_ns() - t0;
    pthread_mutex_lock(&pd->mu);
    pd->st.reader_waits += waited_planes; pd->st.reader_wait_ns += dt; pd->st.reader_timeouts += timeouts;
    for (size_t i = 0; i < busy && pd->nstuck < sizeof pd->stuck / sizeof *pd->stuck; i++) {
        pd->stuck[pd->nstuck].surface = v[i].surface;
        pd->stuck[pd->nstuck++].plane = v[i].plane;
    }
    pthread_mutex_unlock(&pd->mu);
    free(r);
    free(v);
    return 0;
}

/* Two textures of one IOSurface plane in this process are two images over the same memory, which the queue's tracker knows
 * by their own ids, so nothing orders a command buffer that uses the plane after an earlier one of this device that wrote
 * it through another texture (VideoToolbox's conversion into a pool surface, then Unity sampling it through
 * CVMetalTextureCache: K1 15-dic, whole black frames in Angry Birds' Apple Arcade intro). Apple's driver orders IOSurface
 * users; here a command buffer with only a global memory barrier is submitted before this one whenever a plane it uses
 * has a write of this device still out: one queue, so the barrier orders everything submitted before it with everything
 * after. NVG_ALIAS_BARRIER=0 (nvg_live.h, live) leaves it out. 0, or -1 (why). */
static int alias_barrier(struct present_dev *pd, struct nvg_cmd *c, struct nvg_hz *local, char *why, size_t why_len)
{
    static struct nvg_live off;
    if (nvg_live_off(&off, "NVG_ALIAS_BARRIER")) return 0;
    int need = 0;
    pthread_mutex_lock(&pd->mu);
    for (struct nvg_surface_texture *st = pd->list; st && !need; st = st->next) {
        if (st->cpu || st->stale || nvg_hz_written(local, rid_of(st)) < 0) continue;
        const uint32_t *own = own_slot(pd, st->surface, st->plane, 0);
        need = own && *own;
    }
    if (need && !pd->cq) { VkResult vr = VK_SUCCESS; pd->cq = nvg_cq_create(nvg_device_queue(c->d), 0, &vr); }
    struct nvg_cq *cq = pd->cq;
    if (need) pd->st.alias_barriers++;
    pthread_mutex_unlock(&pd->mu);
    if (!need) return 0;
    PFN_vkCmdPipelineBarrier bar = (PFN_vkCmdPipelineBarrier)nvg_dev_proc(c->d, "vkCmdPipelineBarrier");
    struct nvg_cmd *cb = cq && bar ? nvg_cmd_create(c->d, cq) : NULL;
    if (!cb) { nvg_say(why, why_len, "no command buffer for the barrier between two textures of one IOSurface plane"); return -1; }
    const VkMemoryBarrier mb = { VK_STRUCTURE_TYPE_MEMORY_BARRIER, NULL, VK_ACCESS_MEMORY_WRITE_BIT,
                                 VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT };
    bar(nvg_cb_vk(nvg_cmd_cb(cb)), VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 1, &mb, 0, NULL, 0, NULL);
    struct nvg_cb *b = nvg_cmd_cb(cb);
    nvg_cb_retain(b);
    const int r = nvg_cb_commit(b);
    nvg_cmd_release(cb);
    nvg_cb_release(b);
    if (r) { nvg_say(why, why_len, "the barrier between two textures of one IOSurface plane could not be submitted"); return -1; }
    return 0;
}

/* ---- buffer views: the GPU copies at commit ------------------------------------------------------------------------------ */
struct p2_job { nvg_rid img, buf; VkImage image; VkBuffer buffer; uint32_t w, h, row; int written; uint64_t off; };

static void p2_region(const struct p2_job *j, VkBufferImageCopy *r)
{
    *r = (VkBufferImageCopy){ j->off, j->row, 0, { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, { 0, 0, 0 }, { j->w, j->h, 1 } };
}

/* every buffer view the command buffer uses: copied in from the buffer in a command buffer of presentation's own,
 * submitted (its place on the device's queue fixed) before this one, so the image's first use here sees the plane's
 * bytes; every one it wrote: copied back to the buffer at its end. After refresh_used and the reader wait. 0, or -1 (why) */
static int p2_copies(struct present_dev *pd, struct nvg_cmd *c, struct nvg_hz *local, char *why, size_t why_len)
{
    struct nvg_device *d = c->d;
    struct p2_job *j = NULL; size_t n = 0, cap = 0;
    cpu_sources_refresh(pd, local);
    pthread_mutex_lock(&pd->mu);
    for (struct nvg_buffer_view *v = pd->views; v; v = v->next) {
        const int w = nvg_hz_written(local, v->tex->rid);
        if (w < 0) continue;
        if (nvg_grow((void **)&j, &cap, n + 1, sizeof *j)) { pthread_mutex_unlock(&pd->mu); free(j); nvg_say(why, why_len, "no memory"); return -1; }
        j[n++] = (struct p2_job){ v->tex->rid, v->buf->rid, v->tex->image, v->buf->buffer, v->tex->desc.width,
                                  v->tex->desc.height, v->row_texels, w == 1, v->off };
    }
    if (n && !pd->cq) {
        VkResult vr = VK_SUCCESS;
        pd->cq = nvg_cq_create(nvg_device_queue(d), 0, &vr);
    }
    struct nvg_cq *cq = pd->cq;
    pthread_mutex_unlock(&pd->mu);
    if (!n) return 0;
    if (!cq) { free(j); nvg_say(why, why_len, "the copy route has no queue"); return -1; }
    PFN_vkCmdCopyBufferToImage in = (PFN_vkCmdCopyBufferToImage)nvg_dev_proc(d, "vkCmdCopyBufferToImage");
    PFN_vkCmdCopyImageToBuffer back = (PFN_vkCmdCopyImageToBuffer)nvg_dev_proc(d, "vkCmdCopyImageToBuffer");
    if (!in || !back) { free(j); nvg_say(why, why_len, "the driver has no buffer/image copies"); return -1; }
    /* in: one command buffer for all of them, without the commit hooks (it is presentation's own: no holds, no copies) */
    struct nvg_cmd *ci = nvg_cmd_create(d, cq);
    if (!ci) { free(j); nvg_say(why, why_len, "no command buffer for the copies in"); return -1; }
    int rc = 0;
    for (size_t i = 0; i < n && !rc; i++) {
        const struct nvg_hz_use u[2] = { { j[i].img, 0, 1, 0, 1, NVG_STAGE_TRANSFER, NVG_ACCESS_TRANSFER_WRITE, NVG_LAYOUT_TRANSFER_DST },
                                         { j[i].buf, 0, 0, 0, 0, NVG_STAGE_TRANSFER, NVG_ACCESS_TRANSFER_READ, 0 } };
        if (nvg_cmd_point(ci, u, 2)) { rc = -1; break; }
        VkBufferImageCopy r; p2_region(&j[i], &r);
        in(nvg_cb_vk(nvg_cmd_cb(ci)), j[i].buffer, j[i].image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &r);
    }
    struct nvg_cb *cb = nvg_cmd_cb(ci);
    nvg_cb_retain(cb);
    if (!rc && nvg_cb_commit(cb)) rc = -1;
    nvg_cmd_release(ci);
    if (!rc) nvg_cb_wait_submitted(cb);   /* before this command buffer is: the queue's tracker has the copies' writes */
    nvg_cb_release(cb);
    if (rc) { free(j); nvg_say(why, why_len, "the copies in from the IOSurface planes could not be recorded"); return -1; }
    /* back: at the end of this command buffer, for the textures it wrote */
    uint64_t outs = 0;
    for (size_t i = 0; i < n; i++) {
        if (!j[i].written) continue;
        const struct nvg_hz_use u[2] = { { j[i].img, 0, 1, 0, 1, NVG_STAGE_TRANSFER, NVG_ACCESS_TRANSFER_READ, NVG_LAYOUT_TRANSFER_SRC },
                                         { j[i].buf, 0, 0, 0, 0, NVG_STAGE_TRANSFER, NVG_ACCESS_TRANSFER_WRITE, 0 } };
        if (nvg_cmd_point(c, u, 2)) { free(j); nvg_say(why, why_len, "the copy back to an IOSurface plane could not be recorded"); return -1; }
        VkBufferImageCopy r; p2_region(&j[i], &r);
        back(nvg_cb_vk(nvg_cmd_cb(c)), j[i].image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, j[i].buffer, 1, &r);
        outs++;
    }
    free(j);
    pthread_mutex_lock(&pd->mu);
    pd->st.copies_in += n; pd->st.copies_out += outs;
    pthread_mutex_unlock(&pd->mu);
    return 0;
}

static int commit_main(struct nvg_cmd *c, char *why, size_t why_len)
{
    struct nvg_device *d = c->d;
    struct present_dev *pd = pd_of(d, 0);
    if (!pd) return 0;
    pthread_mutex_lock(&pd->mu);
    const int any = pd->attached && (pd->list || pd->views || pd->cpu_sources);
    pthread_mutex_unlock(&pd->mu);
    if (!any) return 0;
    struct nvg_cb *cb = nvg_cmd_cb(c);
    struct nvg_hz *local = nvg_cb_hazards(cb);
    if (!local) return -1;
    const int fr = refresh_used(pd, local, why, why_len);
    if (fr) return fr;
    const int wr = wait_foreign_writers(pd, local);
    if (wr) {
        nvg_say(why, why_len, "no memory to wait for the IOSurface writers");
        return wr;
    }
    if (alias_barrier(pd, c, local, why, why_len)) return -2;
    if (p2_copies(pd, c, local, why, why_len)) return -2;   /* the hook fails the command buffer with why */
    if (p3_copies(pd, c, local, why, why_len)) return -2;
    struct nvg_present_record *recs = NULL; size_t nrecs = 0, n = 0;
    struct held *h = NULL; uint32_t *blocks = NULL;
    if (collect(pd, local, &recs, &nrecs, &h, &blocks, &n)) { free(recs); return -1; }
    free(recs);
    if (!n) { free(h); free(blocks); return 0; }
    struct hold_rec *rec = malloc(sizeof *rec + n * sizeof rec->h[0]);
    if (!rec) { free(h); free(blocks); return -1; }
    rec->pd = pd; rec->n = n;
    memcpy(rec->h, h, n * sizeof *h);
    free(h);
    uint64_t opened = 0, refused = 0, not_owner = 0, compositor = 0, dirty = 0, dirty_refused = 0; uint32_t last = 0;
    int moved = 0;
    for (size_t i = 0; i < n; i++) {
        struct held *x = &rec->h[i];
        /* the hold first: from here a reader of the plane waits for this command buffer */
        struct nvga_hold_req q = { .op = NVGA_HOLD_OPEN, .surface = x->surface, .plane = x->plane, .status = UINT32_MAX };
        pthread_mutex_lock(&pd->mu);
        uint32_t *own = own_slot(pd, x->surface, x->plane, 1);
        if (own) (*own)++;            /* counted before NVGA sees it: this device's readers never wait for it */
        pthread_mutex_unlock(&pd->mu);
        int e = pd->k.hold(pd->k.ctx, &q);
        if (!e && q.status == NVGA_ST_OK && q.hold) { x->hold = q.hold; opened++; }
        else if (!e && (q.status == NVGA_ST_COMPOSITOR || q.status == NVGA_ST_NOT_OWNER)) {
            /* NVGA F4 (doc NVGA-A4 §10): a plane WindowServer took to the GPU first is held only by WindowServer, so no
             * other process can delay what the display shows. NVGA ABI 1.3 answers that with NVGA_ST_COMPOSITOR; before
             * 1.3 it was NOT_OWNER, which also means "no grant on this plane". Every plane here was imported through a
             * grant, so a NOT_OWNER is the compositor's plane on an older NVGA or a grant that is gone. The write is refused; each case is counted separately. */
            const int comp = q.status == NVGA_ST_COMPOSITOR;
            if (comp) compositor++; else not_owner++;
            last = q.status;
            if (comp)
                say_once(pd, LOG_COMPOSITOR, "IOSurface %u plane %u: WindowServer's plane, held only by it (NVGA F4): this write "
                         "is refused", x->surface, x->plane);
            else
                say_once(pd, LOG_NOT_OWNER, "IOSurface %u plane %u: NVGA answered NOT_OWNER to a write hold (a grant that is gone, "
                         "or WindowServer's plane on an NVGA before ABI 1.3): this write is refused", x->surface, x->plane);
        } else {
            refused++; if (!e) last = q.status;
            say_once(pd, LOG_OPEN, "IOSurface %u plane %u: NVGA refused a write hold (errno %d, status 0x%x): submission refused", x->surface, x->plane, e, q.status);
        }
        if (!x->hold) {   /* no hold of this device after all */
            pthread_mutex_lock(&pd->mu);
            if ((own = own_slot(pd, x->surface, x->plane, 0)) && *own) (*own)--;
            pthread_mutex_unlock(&pd->mu);
        }
        if (!x->hold) {
            nvg_say(why, why_len, "IOSurface %u plane %u: write hold refused", x->surface, x->plane);
            moved = 1;
            break;
        }
        /* then the newest copy is the video memory (a CPU lock waits for the hold, then pages it off) */
        struct nvga_surf_share s = { .version = NVGA_SURF_SHARE_VERSION, .surface = x->surface, .plane = x->plane,
                                     .block = blocks[i], .status = UINT32_MAX };
        e = pd->k.surf_dirty(pd->k.ctx, &s);
        if (!e && s.status == NVGA_ST_OK) dirty++;
        else if (!e && s.status == NVGA_ST_MOVED) {
            mark_stale(pd, x->surface, x->plane);
            say_once(pd, LOG_MOVED, "IOSurface %u plane %u: NVGA moved the plane's video memory (block %u is gone): this command "
                     "buffer's writes do not reach the surface; its textures must be made again", x->surface, x->plane, blocks[i]);
            nvg_say(why, why_len, "IOSurface %u plane %u: VRAM moved; recreate the resource", x->surface, x->plane);
            moved = 1;
            break;
        } else {
            dirty_refused++; if (!e) last = s.status;
            say_once(pd, LOG_DIRTY, "IOSurface %u plane %u: NVGA refused DIRTY (errno %d, status 0x%x)", x->surface, x->plane, e, s.status);
            nvg_say(why, why_len, "IOSurface %u plane %u: DIRTY refused", x->surface, x->plane);
            moved = 1;
            break;
        }
    }
    free(blocks);
    pthread_mutex_lock(&pd->mu);
    pd->st.holds_opened += opened; pd->st.holds_refused += refused; pd->st.holds_not_owner += not_owner; pd->st.holds_compositor += compositor; pd->st.dirty += dirty; pd->st.dirty_refused += dirty_refused;
    if (last) pd->st.last_status = last;
    pthread_mutex_unlock(&pd->mu);
    atomic_fetch_add(&pd->refs, 1);
    if (moved) {
        release_holds(rec, cb);  /* no submission: unwind every opened hold immediately */
        return -2;
    }
    if (nvg_cb_on_completed(cb, release_holds, rec)) {
        release_holds(rec, cb);   /* the command buffer takes no more handlers: let go of the holds now */
        return -1;
    }
    return (int)opened;
}

/* the commit hook's whole work: holds and copies, then the one completion handler of this command buffer's P3 copies out
 * and the work queued after them (nvg_present_after_out) */
/* ---- IOSurfaces in use while the command buffer runs -------------------------------------------------------------- */
struct used_rec { void (*unuse)(void *, void *); void *ctx; size_t n; void *owner[]; };
static void unuse_surfaces(void *ctx, struct nvg_cb *cb)
{
    (void)cb;
    struct used_rec *u = ctx;
    for (size_t i = 0; i < u->n; i++) u->unuse(u->ctx, u->owner[i]);
    free(u);
}
/* 0, or -1 (no memory) */
static int use_surfaces(struct present_dev *pd, struct nvg_cmd *c)
{
    struct nvg_cb *cb = nvg_cmd_cb(c);
    struct nvg_hz *local = nvg_cb_hazards(cb);
    if (!local) return 0;
    struct used_rec *u = NULL;
    int bad = 0;
    pthread_mutex_lock(&pd->mu);
    if (pd->k.surface_use && pd->k.surface_unuse) {
        size_t n = 0, i = 0;
        for (struct nvg_surface_texture *st = pd->list; st; st = st->next) n += st->owner && nvg_hz_written(local, rid_of(st)) >= 0;
        if (n && !(u = malloc(sizeof *u + n * sizeof u->owner[0]))) bad = -1;
        if (u) {
            for (struct nvg_surface_texture *st = pd->list; st; st = st->next)
                if (st->owner && nvg_hz_written(local, rid_of(st)) >= 0) pd->k.surface_use(pd->k.ctx, u->owner[i++] = st->owner);
            u->unuse = pd->k.surface_unuse; u->ctx = pd->k.ctx; u->n = i;
        }
    }
    pthread_mutex_unlock(&pd->mu);
    if (u && nvg_cb_on_completed(cb, unuse_surfaces, u)) { unuse_surfaces(u, cb); return -1; }
    return bad;
}

int nvg_present_commit(struct nvg_cmd *c, char *why, size_t why_len)
{
    struct nvg_device *d = c->d;
    struct present_dev *pd = pd_of(d, 0);
    const int r = commit_main(c, why, why_len);
    if (r < 0 || !pd) return r;
    if (use_surfaces(pd, c)) { nvg_say(why, why_len, "no memory to keep the IOSurfaces in use"); return -1; }
    struct p3_cmd *pc = nvg_cmd_ext(c, NVG_EXT_PRESENT, NULL, NULL);
    if (!pc || pc->armed || (!pc->nouts && !pc->nafter)) return r;
    atomic_fetch_add(&pc->refs, 1);
    if (nvg_cb_on_completed(nvg_cmd_cb(c), p3_done, pc)) {   /* no more handlers: what was queued after is lost, say so */
        p3cmd_unref(pc);
        nvg_say(why, why_len, "no memory for the completion of the CPU route's copies");
        return -2;
    }
    pc->armed = 1;
    return r;
}

/* ---- B5: a rebuilt device ----------------------------------------------------------------------------------------- *
 * NVGA's video memory outlives the lost device: each plane this process imported is imported again (a new grant, the
 * same block) and the textures package's image on it made again (nvg_tex_rebind); the planes' buffers too.
 * The caches (idle imports, idle P3/P2 images) go; the CPU route's imports of the plane's own pages go and are made again
 * at their next use. A buffer the app sees over a plane (nvg_present_buffer_create) cannot keep its GPU address. */
int nvg_tex_rebind(struct nvg_device *d, struct nvg_texture *t, VkDeviceMemory memory) __attribute__((weak));
static int rb_can(struct nvg_device *d, void *p, char *why, size_t n)
{
    (void)d;
    struct present_dev *pd = p;
    int bad = 0;
    pthread_mutex_lock(&pd->mu);
    for (struct nvg_surface_texture *st = pd->list; st && !bad; st = st->next) bad = st->buf && !st->tex && !st->cpu;
    pthread_mutex_unlock(&pd->mu);
    if (bad) { nvg_say(why, n, "a buffer over an IOSurface plane cannot keep its GPU address"); return 0; }
    return 1;
}
static void rb_detach(struct nvg_device *d, void *p)
{
    struct present_dev *pd = p;
    idle_trim(d, pd, 1);
    p3_evict(d, pd, 1);
    pthread_mutex_lock(&pd->mu);
    for (struct nvg_surface_texture *st = pd->list; st; st = st->next) {
        if (st->hbuf) {   /* the CPU route's pages: imported again at the next use (hstate 0) */
            struct nvg_buffer *hb = st->hbuf; struct nvg_nocopy *hn = st->hnc;
            st->hbuf = NULL; st->hnc = NULL; st->hbase = NULL; st->hstate = 0;
            pthread_mutex_unlock(&pd->mu);
            nvg_args_nocopy_destroy(d, hb, hn, NULL, NULL);
            pthread_mutex_lock(&pd->mu);
        }
        if (!st->memory || st->cpu) continue;
        int first = 1;
        for (struct nvg_surface_texture *o = pd->list; o != st; o = o->next) if (o->rb_old == st->memory) first = 0;
        if (first) d->vk.FreeMemory(d->dev, st->memory, NULL);   /* what is bound to it goes with the textures and the core */
        st->rb_old = st->memory; st->memory = VK_NULL_HANDLE;
    }
    pthread_mutex_unlock(&pd->mu);
}
static int rb_import(struct nvg_device *d, const struct nvg_present_kernel *k, const struct nvg_surface_texture *st,
                     uint64_t alloc, uint32_t type, int address, VkDeviceMemory *out)
{
    uint64_t need = ((alloc > st->bytes ? alloc : st->bytes) + NVG_PRESENT_GRANT_ALIGN - 1) / NVG_PRESENT_GRANT_ALIGN * NVG_PRESENT_GRANT_ALIGN;
    struct nvga_surf_state s0 = { .surface = st->surface, .plane = st->plane, .status = UINT32_MAX };
    /* the reservation NVGA kept (pages: never grown or shrunk) */
    if (!k->surf_state(k->ctx, &s0) && s0.status == NVGA_ST_OK && s0.bytes >= alloc)
        need = (s0.bytes + NVG_PRESENT_GRANT_ALIGN - 1) / NVG_PRESENT_GRANT_ALIGN * NVG_PRESENT_GRANT_ALIGN;
    int fd = -1;
    if (k->vram_fd(k->ctx, st->surface, st->plane, need, alloc, type, &fd) || fd < 0) return -1;
    VkImportMemoryFdInfoKHR imp = { VK_STRUCTURE_TYPE_IMPORT_MEMORY_FD_INFO_KHR, NULL, VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT, fd };
    VkMemoryAllocateFlagsInfo fl = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO, &imp, VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT, 0 };
    VkMemoryAllocateInfo ai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, address ? (void *)&fl : (void *)&imp, alloc, type };
    if (d->vk.AllocateMemory(d->dev, &ai, NULL, out)) { k->vram_fd_close(k->ctx, fd); *out = VK_NULL_HANDLE; return -1; }
    return 0;
}
static int rb_attach(struct nvg_device *d, void *p)
{
    struct present_dev *pd = p;
    pthread_mutex_lock(&pd->mu);
    const struct nvg_present_kernel k = pd->k;
    pthread_mutex_unlock(&pd->mu);
    lost_holds_cancel(pd);
    int bad = 0;
    const char *step = ""; uint32_t bs = 0, bp = 0;   /* what failed, of which plane: said below */
    for (;;) {   /* one entry at a time (the kernel's calls are not made under pd->mu) */
        struct nvg_surface_texture *st = NULL;
        pthread_mutex_lock(&pd->mu);
        for (struct nvg_surface_texture *x = pd->list; x && !st; x = x->next) if (x->rb_old) st = x;
        VkDeviceMemory mem = VK_NULL_HANDLE;
        if (st) for (struct nvg_surface_texture *x = pd->list; x && !mem; x = x->next) if (x != st && x->memory && x->rb_new_of == st->rb_old) mem = x->memory;
        pthread_mutex_unlock(&pd->mu);
        if (!st) break;
        const VkDeviceMemory old = st->rb_old;
        struct nvg_buffer *b = st->buf;
        if (!mem && !bad) {
            if (b) bad = rb_import(d, &k, st, b->al.size, b->al.memory_type, 1, &mem);
            else bad = rb_import(d, &k, st, st->alloc, st->mtype, 0, &mem);
            if (bad) step = "its video memory was not granted or not imported";
        }
        if (!bad && b) {   /* a plane's buffer (its address is the package's own) */
            VkExternalMemoryBufferCreateInfo eb = { VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_BUFFER_CREATE_INFO, NULL, VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT };
            VkBufferCreateInfo bi = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, &eb, 0, b->length, PRESENT_BUFFER_USAGE, VK_SHARING_MODE_EXCLUSIVE, 0, NULL };
            if (d->vk.CreateBuffer(d->dev, &bi, NULL, &b->buffer)) { b->buffer = VK_NULL_HANDLE; bad = 1; }
            else if (d->vk.BindBufferMemory(d->dev, b->buffer, mem, 0)) bad = 1;
            if (bad) step = "its buffer was not made on the memory";
            else {
                VkBufferDeviceAddressInfo bai = { VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO, NULL, b->buffer };
                b->address = d->vk.GetBufferDeviceAddress(d->dev, &bai);
                b->al.memory = (uint64_t)mem;
            }
        }
        if (!bad && st->tex && (!nvg_tex_rebind || nvg_tex_rebind(d, st->tex, mem))) { bad = 1; step = "its texture was not made on the memory"; }
        pthread_mutex_lock(&pd->mu);
        st->rb_old = VK_NULL_HANDLE; st->memory = mem; st->rb_new_of = old;
        if (bad) { bs = st->surface; bp = st->plane; }
        pthread_mutex_unlock(&pd->mu);
        if (bad) break;
    }
    pthread_mutex_lock(&pd->mu);
    for (struct nvg_surface_texture *x = pd->list; x; x = x->next) x->rb_new_of = VK_NULL_HANDLE;
    pthread_mutex_unlock(&pd->mu);
    if (bad) fprintf(stderr, "nvg: rebuild: an IOSurface plane could not be imported again (IOSurface %u plane %u: %s)\n", bs, bp, step);
    return bad ? -1 : 0;
}
