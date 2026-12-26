/* SPDX-License-Identifier: GPL-3.0-only */
/* nvg-core presentation, route P3 (nvg_present.h): a private image the CPU keeps in step with its IOSurface plane. */
#define _POSIX_C_SOURCE 200809L
#include "nvg_present.h"
#include "nvg_live.h"
#include "nvg_present_internal.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- route P3: a private image the CPU keeps in step with the plane ------------------------------------------------ */
/* Nothing here asks NVGA for anything: the image is the device's own memory (nvg_texture_create), the plane is reached
 * through the IOSurface's own lock (struct nvg_present_kernel.cpu_begin/cpu_end), like the reference driver's private surfaces.
 *   in : before a command buffer that uses the image, when the plane's seed is not the one the image was last in step
 *        with (or never was): the plane's rows are copied to a staging buffer under a read lock, and from it into the
 *        image by a command buffer of presentation's own, submitted before the user's (like route P2).
 *   out: at the end of a command buffer that wrote the image: its pixels are copied to a staging buffer; when the
 *        command buffer has completed, they are copied to the plane's pages under a write lock, and the seed the unlock
 *        left is the image's own (so the next use does not copy them back in).
 * The image is shared by every texture of the same (surface, plane, descriptor), and kept for a while after the last
 * (CoreAnimation wraps the same surfaces every frame). The image holds a reference to the IOSurface as long as it lives. */
#define P3_KEEP_BYTES (64ull << 20)

static uint64_t p3_bytes(const struct nvg_surface_texture *st) { return (uint64_t)st->width * st->bpe * st->height; }

/* The P3 import of a plane's pages (nvg_args.c, the args package; a build without it keeps the CPU copies) */
int nvg_args_buffer_nocopy(struct nvg_device *d, void *p, uint64_t length, struct nvg_buffer **out, struct nvg_nocopy **nc,
                           char *why, size_t why_len) __attribute__((weak));
void nvg_args_nocopy_destroy(struct nvg_device *d, struct nvg_buffer *b, struct nvg_nocopy *nc, void (*done)(void *ctx),
                             void *ctx) __attribute__((weak));
struct p3_unpin { void (*release)(void *, void *); void *ctx, *owner; };
void nvg_args_nocopy_internal(struct nvg_device *d, struct nvg_nocopy *nc) __attribute__((weak));
static void p3_unpinned(void *x)
{
    struct p3_unpin *u = x;
    if (u->release && u->owner) u->release(u->ctx, u->owner);
    free(u);
}
static int p3_direct_on(void)
{
    static int on = -1;
    if (on < 0) { const char *e = getenv("NVG_P3_DIRECT"); on = !(e && e[0] == '0'); }
    return on;
}
/* Under the plane's lock (base: where it is now). 1 when st->hbuf holds the plane's pages at that address, for copies
 * by the GPU straight from or to them; 0 when the copies go through the CPU (refused once, and logged once). */
static int p3_direct(struct nvg_device *d, struct present_dev *pd, struct nvg_surface_texture *st, void *base)
{
    if (!p3_direct_on() || !nvg_args_buffer_nocopy || !nvg_args_nocopy_destroy || !base) return 0;
    pthread_mutex_lock(&pd->mu);
    int state = st->hstate; void *hb = st->hbase;
    pthread_mutex_unlock(&pd->mu);
    if (state < 0) return 0;
    if (state > 0 && hb == base) return 1;
    if (state > 0) return 0;   /* the surface is mapped somewhere else now: the import names other pages (CPU copies) */
    const uint64_t al = d->caps.host_pointer_alignment;
    char why[160] = "";
    int ok = 0;
    struct nvg_buffer *b = NULL; struct nvg_nocopy *nc = NULL;
    const uint64_t last = (uint64_t)st->row_bytes * (st->height - 1) + (uint64_t)st->width * st->bpe;
    if (!al || (al & (al - 1)) || st->row_bytes % st->bpe) nvg_say(why, sizeof why, "rows of %u bytes, %u a texel, pages of %llu",
                                                               st->row_bytes, st->bpe, (unsigned long long)al);
    else {
        const uintptr_t lo = (uintptr_t)base & ~(uintptr_t)(al - 1), hi = ((uintptr_t)base + last + al - 1) & ~(uintptr_t)(al - 1);
        if (!(nvg_args_buffer_nocopy(d, (void *)lo, (uint64_t)(hi - lo), &b, &nc, why, sizeof why)) && b) {
            ok = 1;
            if (nvg_args_nocopy_internal) nvg_args_nocopy_internal(d, nc);   /* dropped and made again here on a rebuild */
            pthread_mutex_lock(&pd->mu);
            st->hbuf = b; st->hnc = nc; st->hbase = base; st->hoff = (uint64_t)((uintptr_t)base - lo); st->hstate = 1;
            pthread_mutex_unlock(&pd->mu);
        }
    }
    if (!ok) {
        pthread_mutex_lock(&pd->mu);
        st->hstate = -1; pd->st.cpu_direct_refused++;
        pthread_mutex_unlock(&pd->mu);
        say_once(pd, LOG_CPU_DIRECT_NO, "IOSurface %u plane %u: the CPU route copies by the CPU: its pages could not be "
                 "imported (%s)", st->surface, st->plane, why);
        return 0;
    }
    say_once(pd, LOG_CPU_DIRECT, "IOSurface %u plane %u: the CPU route without CPU copies (the GPU copies from and to the "
             "plane's own pages)", st->surface, st->plane);
    return 1;
}

/* frees an image no list holds (the GPU may still use it: the textures package defers the release) */
static void p3_free(struct nvg_device *d, struct present_dev *pd, struct nvg_surface_texture *st)
{
    if (st->tex) nvg_texture_destroy(d, st->tex);
    if (st->hbuf) {   /* the imported pages: the IOSurface is let go once the GPU is done with them, not before */
        struct p3_unpin *u = malloc(sizeof *u);
        if (u) {
            *u = (struct p3_unpin){ pd->k.surface_release, pd->k.ctx, st->owner };
            nvg_args_nocopy_destroy(d, st->hbuf, st->hnc, p3_unpinned, u);
            free(st);
            return;
        }
        d->vk.DeviceWaitIdle(d->dev);   /* no memory to wait for the GPU with: wait for it here */
        nvg_args_nocopy_destroy(d, st->hbuf, st->hnc, NULL, NULL);
    }
    if (pd->k.surface_release && st->owner) pd->k.surface_release(pd->k.ctx, st->owner);
    free(st);
}

/* the idle images the cache lets go of: the old ones, and the oldest while there are too many or they weigh too much.
 * force: all of them. Unlinked under the lock, freed after it. */
void p3_evict(struct nvg_device *d, struct present_dev *pd, int force)
{
    struct nvg_surface_texture *gone = NULL;
    const uint64_t now = now_ns();
    pthread_mutex_lock(&pd->mu);
    for (;;) {
        uint32_t idle = 0; uint64_t bytes = 0;
        struct nvg_surface_texture **oldest = NULL;
        struct nvg_surface_texture **victim = NULL;
        for (struct nvg_surface_texture **pp = &pd->list; *pp; pp = &(*pp)->next) {
            struct nvg_surface_texture *x = *pp;
            if (!x->cpu || x->users) continue;
            idle++; bytes += p3_bytes(x);
            if (!oldest || x->idle_ns < (*oldest)->idle_ns) oldest = pp;
            if (!victim && (force || x->stale || now - x->idle_ns >= NVG_PRESENT_P3_KEEP_NS)) victim = pp;
        }
        if (!victim && oldest && (idle > NVG_PRESENT_P3_KEEP_MAX || bytes > P3_KEEP_BYTES)) victim = oldest;
        if (!victim) break;
        struct nvg_surface_texture *x = *victim;
        *victim = x->next;
        x->next = gone; gone = x;
        pd->st.textures--; pd->st.cpu_evicted++;
    }
    pthread_mutex_unlock(&pd->mu);
    while (gone) { struct nvg_surface_texture *x = gone; gone = x->next; p3_free(d, pd, x); }
}

void p3_free_all(struct nvg_device *d, struct present_dev *pd)
{
    struct nvg_surface_texture *gone = NULL;
    pthread_mutex_lock(&pd->mu);
    for (struct nvg_surface_texture **pp = &pd->list; *pp;) {
        struct nvg_surface_texture *x = *pp;
        if (!x->cpu) { pp = &x->next; continue; }
        *pp = x->next; x->next = gone; gone = x; pd->st.textures--;
    }
    pthread_mutex_unlock(&pd->mu);
    while (gone) { struct nvg_surface_texture *x = gone; gone = x->next; p3_free(d, pd, x); }
}

void p3_trim(struct nvg_device *d, struct present_dev *pd) { p3_evict(d, pd, 0); }

void p3_unuse(struct nvg_device *d, struct present_dev *pd, struct nvg_surface_texture *st)
{
    pthread_mutex_lock(&pd->mu);
    if (st->users && !--st->users) st->idle_ns = now_ns();
    pthread_mutex_unlock(&pd->mu);
    p3_trim(d, pd);
}

int same_desc(const struct nvg_texture_desc *a, const struct nvg_texture_desc *b)
{
    return a->type == b->type && a->pixel_format == b->pixel_format && a->width == b->width && a->height == b->height &&
           a->depth == b->depth && a->mip_levels == b->mip_levels && a->array_length == b->array_length &&
           a->sample_count == b->sample_count && a->usage == b->usage && a->storage == b->storage && a->swizzle == b->swizzle;
}

int p3_create(struct nvg_device *d, struct present_dev *pd, const struct nvg_present_kernel *k,
                     const struct nvg_texture_desc *desc, const struct nvg_surface_plane *p, const char *prior,
                     struct nvg_surface_texture **out, char *why, size_t why_len)
{
    *out = NULL;
    uint32_t vk = 0, bpe = 0, bw = 0, bh = 0; const char *name = "?";
    if (!p->owner) { nvg_say(why, why_len, "the plane has no IOSurface to lock"); return -1; }
    /* V9: a protected surface has no pages this process can lock, so the CPU route can never carry its pixels. The
     * texture is still made (SkyLight aborts on nil, as with any texture of this route); a command buffer that uses it
     * fails, as the reference driver's does, and both say that the surface is a protected one */
    if (p->no_cpu && k->log) {
        char line[768];
        snprintf(line, sizeof line, "IOSurface %u plane %u has no CPU mapping in this process (a protected surface) and its "
                 "video memory was refused (%.512s): command buffers that use it fail", p->surface, p->plane, prior ? prior : "?");
        k->log(k->ctx, line);
    }
    if (desc->type != NVG_TEX_2D || desc->depth > 1 || desc->mip_levels > 1 || desc->array_length > 1 || desc->sample_count > 1) {
        nvg_say(why, why_len, "only a 2D texture of one mip level, one slice and one sample"); return -1;
    }
    if (nvg_present_format(desc->pixel_format, &vk, &bpe, &bw, &bh, &name) || !vk || bw != 1 || bh != 1 || !bpe) {
        nvg_say(why, why_len, "pixel format %u has no plain texel to copy by rows", desc->pixel_format); return -1;
    }
    /* a texel of another size reads the plane's rows as Metal does (another format of the same bytes): exactly the plane's
     * row, a whole number of texels in its pitch */
    if (p->bytes_per_element && p->bytes_per_element != bpe &&
        ((uint64_t)desc->width * bpe != (uint64_t)p->width * p->bytes_per_element || p->bytes_per_row % bpe)) {
        nvg_say(why, why_len, "%s has %u bytes a texel, the plane %u", name, bpe, p->bytes_per_element); return -1;
    }
    if (!desc->width || !desc->height || (uint64_t)desc->width * bpe > p->bytes_per_row || desc->height > p->height ||
        (p->alloc && p->offset + (uint64_t)p->bytes_per_row * desc->height > p->alloc)) {
        nvg_say(why, why_len, "%s %ux%u does not fit the plane (%u bytes a row x %u)", name, desc->width, desc->height,
                p->bytes_per_row, p->height);
        return -1;
    }
    /* the same surface, plane and descriptor: the image is shared (live, or cached after its last texture) */
    pthread_mutex_lock(&pd->mu);
    for (struct nvg_surface_texture *x = pd->list; x; x = x->next)
        if (x->cpu && x->surface == p->surface && x->plane == p->plane && x->row_bytes == p->bytes_per_row &&
            same_desc(&x->tex->desc, desc)) {
            x->users++;
            pd->st.cpu_shared++;
            pthread_mutex_unlock(&pd->mu);
            *out = x;
            return 0;
        }
    pthread_mutex_unlock(&pd->mu);
    p3_trim(d, pd);
    struct nvg_texture *t = NULL;
    int r = nvg_texture_create(d, desc, &t, why, why_len);
    if (r || !t) {
        /* no memory for the image (the reference driver's texrc_give_back_all): the cache's idle images go back first, then once more */
        p3_evict(d, pd, 1);
        nvg_device_collect(d);
        t = NULL;
        r = nvg_texture_create(d, desc, &t, why, why_len);
    }
    if (r || !t) return r ? r : -1;
    struct nvg_surface_texture *st = calloc(1, sizeof *st);
    if (!st) { nvg_texture_destroy(d, t); nvg_say(why, why_len, "no memory"); return VK_ERROR_OUT_OF_HOST_MEMORY; }
    st->tex = t; st->cpu = 1; st->users = 1; st->surface = p->surface; st->plane = p->plane; st->owner = p->owner;
    st->row_bytes = p->bytes_per_row; st->width = desc->width; st->height = desc->height; st->bpe = bpe;
    st->bytes = (uint64_t)p->bytes_per_row * desc->height;
    if (k->surface_retain) k->surface_retain(k->ctx, p->owner);
    pthread_mutex_lock(&pd->mu);
    st->next = pd->list; pd->list = st;
    pd->st.textures++; pd->st.cpu_textures++;
    pthread_mutex_unlock(&pd->mu);
    if (k->log) {   /* every surface on this route, with what the others said (NVG-ACC's log) */
        char line[768];
        snprintf(line, sizeof line, "IOSurface %u plane %u %s %ux%u: by the CPU route (a private image the CPU keeps in step); "
                 "NVGA's routes: %s", p->surface, p->plane, name, desc->width, desc->height, prior && prior[0] ? prior : "not attached");
        k->log(k->ctx, line);
    }
    *out = st;
    return 0;
}

/* ---- P3 at commit ---- */

void p3cmd_unref(struct p3_cmd *pc)
{
    if (atomic_fetch_sub(&pc->refs, 1) != 1) return;
    for (size_t i = 0; i < pc->nouts; i++) {   /* the command buffer never ran: no pixels to copy, the images are let go */
        struct nvg_surface_texture *st = pc->outs[i].st;
        if (pc->outs[i].locked) {   /* a direct copy out that never ran: its lock goes, and the plane is read in again */
            uint32_t a0 = 0;
            pc->pd->k.cpu_end(pc->pd->k.ctx, st->owner, st->plane, 1, &a0);
            pthread_mutex_lock(&pc->pd->mu); st->synced = 0; pthread_mutex_unlock(&pc->pd->mu);
        }
        if (pc->outs[i].b) nvg_buffer_destroy(pc->d, pc->outs[i].b);
        pthread_mutex_lock(&pc->pd->mu); if (st->outs_inflight) st->outs_inflight--; pthread_mutex_unlock(&pc->pd->mu);
        p3_unuse(pc->d, pc->pd, pc->outs[i].st);
    }
    free(pc->outs); free(pc->after);
    struct present_dev *pd = pc->pd;
    free(pc);
    pd_unref(pd);
}
static void *p3cmd_make(struct nvg_cmd *c)
{
    struct present_dev *pd = pd_of(c->d, 0);
    struct p3_cmd *pc = pd ? calloc(1, sizeof *pc) : NULL;
    if (!pc) return NULL;
    atomic_init(&pc->refs, 1);
    atomic_fetch_add(&pd->refs, 1);
    pc->d = c->d; pc->pd = pd;
    return pc;
}
static void p3cmd_release(struct nvg_cmd *c, void *p) { (void)c; p3cmd_unref(p); }

int nvg_present_after_out(struct nvg_cmd *c, void (*fn)(void *), void *ctx)
{
    struct p3_cmd *pc = nvg_cmd_ext(c, NVG_EXT_PRESENT, p3cmd_make, p3cmd_release);
    if (!pc || nvg_grow((void **)&pc->after, &pc->capafter, pc->nafter + 1, sizeof *pc->after)) return -1;
    pc->after[pc->nafter++] = (struct p3_after){ fn, ctx };
    return 0;
}

/* After this process's own write lock (the copy out): the generation that write left is the image's own, so the next
 * use does not read the pixels back in (ABI 1.5). A write of someone else in between is lost to this read only if it
 * came between the unlock and here, and then the seed or the residency still shows it. */
static void p3_own_gen(struct present_dev *pd, struct nvg_surface_texture *st)
{
    struct nvga_surf_state ss = { .surface = st->surface, .plane = st->plane, .status = UINT32_MAX };
    const int e = pd->k.surf_state ? pd->k.surf_state(pd->k.ctx, &ss) : -1;
    pthread_mutex_lock(&pd->mu);
    if (!e && ss.status == NVGA_ST_OK && ss.gen_valid) { st->gen = ss.gen; st->gen_known = 1; } else st->gen_known = 0;
    pthread_mutex_unlock(&pd->mu);
}

size_t nvg_present_cpu_outs(struct nvg_cmd *c)
{
    struct p3_cmd *pc = nvg_cmd_ext(c, NVG_EXT_PRESENT, NULL, NULL);
    return pc ? pc->nouts : 0;
}

/* the command buffer has completed: the images it wrote go to the planes' pages, then the work queued after them */
void p3_done(void *ctx, struct nvg_cb *cb)
{
    struct p3_cmd *pc = ctx;
    struct present_dev *pd = pc->pd;
    const int ok = nvg_cb_status(cb) == NVG_CB_COMPLETED;
    uint64_t outs = 0, bytes = 0, failed = 0, directs = 0;
    for (size_t i = 0; i < pc->nouts; i++) {
        struct nvg_surface_texture *st = pc->outs[i].st;
        struct nvg_buffer *b = pc->outs[i].b;
        int good = 0;
        if (pc->outs[i].locked) {   /* direct: the GPU wrote the pages; the unlock moves the seed to the pixels' own */
            uint32_t after = 0;
            const int e2 = pd->k.cpu_end(pd->k.ctx, st->owner, st->plane, 1, &after);
            p3_own_gen(pd, st);
            pthread_mutex_lock(&pd->mu);
            if (ok && !e2) { st->seed = after; st->synced = 1; } else st->synced = 0;
            pthread_mutex_unlock(&pd->mu);
            if (ok) { good = 1; outs++; directs++; bytes += (uint64_t)st->width * st->bpe * st->height; }
        } else if (ok) {
            void *base = NULL;
            const int e = pd->k.cpu_begin(pd->k.ctx, st->owner, st->plane, 1, &base);
            if (e || !base)
                say_once(pd, LOG_CPU_OUT, "IOSurface %u plane %u: the CPU could not lock the plane to write the GPU's pixels "
                         "(errno %d%s): they are not in the surface", st->surface, st->plane, e,
                         e == EFAULT ? ", no CPU mapping: a protected surface" : "");
            else {
                const size_t tight = (size_t)st->width * st->bpe;
                for (uint32_t y = 0; y < st->height; y++)
                    memcpy((char *)base + (size_t)y * st->row_bytes, (const char *)b->contents + (size_t)y * tight, tight);
                uint32_t after = 0;
                const int e2 = pd->k.cpu_end(pd->k.ctx, st->owner, st->plane, 1, &after);
                p3_own_gen(pd, st);
                pthread_mutex_lock(&pd->mu);
                if (!e2) { st->seed = after; st->synced = 1; } else st->synced = 0;   /* seed unknown: copy it back in next */
                pthread_mutex_unlock(&pd->mu);
                good = 1; outs++; bytes += (uint64_t)tight * st->height;
            }
        }
        if (!good) {
            failed++;
            pthread_mutex_lock(&pd->mu); st->synced = 0; pthread_mutex_unlock(&pd->mu);
        }
        if (b) nvg_buffer_destroy(pc->d, b);
        pthread_mutex_lock(&pd->mu); if (st->outs_inflight) st->outs_inflight--; pthread_mutex_unlock(&pd->mu);
        p3_unuse(pc->d, pd, st);
    }
    pc->nouts = 0;
    pthread_mutex_lock(&pd->mu);
    pd->st.cpu_outs += outs; pd->st.cpu_out_bytes += bytes; pd->st.cpu_out_failed += failed; pd->st.cpu_direct_out += directs;
    pthread_mutex_unlock(&pd->mu);
    for (size_t i = 0; i < pc->nafter; i++) pc->after[i].fn(pc->after[i].ctx);
    pc->nafter = 0;
    p3cmd_unref(pc);
}

struct p3_job { struct nvg_surface_texture *st; int written, upload; uint32_t seed_now; struct nvg_buffer *b; };

/* The P3 images the command buffer uses: copied in from their planes (those whose seed moved, in a command buffer of
 * presentation's own submitted before this one) and, for those it wrote, copied to a staging buffer at its end. 0, or -1 */
int p3_copies(struct present_dev *pd, struct nvg_cmd *c, struct nvg_hz *local, char *why, size_t why_len)
{
    struct nvg_device *d = c->d;
    struct p3_job *j = NULL; size_t n = 0, cap = 0;
    int rc = 0;
    pthread_mutex_lock(&pd->mu);
    for (struct nvg_surface_texture *st = pd->list; st; st = st->next) {
        if (!st->cpu || !st->users) continue;
        const int w = nvg_hz_written(local, st->tex->rid);
        if (w < 0) continue;   /* not used by this command buffer */
        if (nvg_grow((void **)&j, &cap, n + 1, sizeof *j)) { rc = -1; break; }
        st->users++;           /* kept for the command buffer, and for its copy out */
        j[n++] = (struct p3_job){ st, w == 1, 0, 0, NULL };
    }
    pthread_mutex_unlock(&pd->mu);
    if (rc) { for (size_t i = 0; i < n; i++) p3_unuse(d, pd, j[i].st); free(j); nvg_say(why, why_len, "no memory"); return -1; }
    if (!n) return 0;
    PFN_vkCmdCopyBufferToImage in = (PFN_vkCmdCopyBufferToImage)nvg_dev_proc(d, "vkCmdCopyBufferToImage");
    PFN_vkCmdCopyImageToBuffer back = (PFN_vkCmdCopyImageToBuffer)nvg_dev_proc(d, "vkCmdCopyImageToBuffer");
    if (!in || !back) { rc = -1; nvg_say(why, why_len, "the driver has no buffer/image copies"); goto done; }
    struct nvg_cmd *ci = NULL;
    uint64_t ups = 0, upbytes = 0, directs = 0;
    for (size_t i = 0; i < n && !rc; i++) {   /* in: the plane's rows into a staging buffer, then into the image */
        struct nvg_surface_texture *st = j[i].st;
        uint32_t now = 0;
        const int se = pd->k.seed(pd->k.ctx, st->owner, &now);
        pthread_mutex_lock(&pd->mu);
        /* The seed moves only with a CPU write. A plane an app's GPU wrote (a hold retired, SURF_DIRTY) is new content with
         * the seed where it was: NVGA says so as "only the video memory is valid"; the CPU lock below pages it off, which
         * makes the system copy valid again, so the next use is skipped until the next GPU write. The reference driver does the same with
         * a generation it bumps at each publication (plugin NVMTLObjects.m nvmtlSurfaceIn: seed AND vram gen). A page-off
         * by a third party between two uses hides one write: NVGA has no generation to tell it by. */
        struct nvga_surf_state ss = { .surface = st->surface, .plane = st->plane, .status = UINT32_MAX };
        const int ste = pd->k.surf_state ? pd->k.surf_state(pd->k.ctx, &ss) : -1;
        const int gpu_newer = !ste && ss.status == NVGA_ST_OK && (ss.valid & NVGA_VALID_VRAM) && !(ss.valid & NVGA_VALID_SYS);
        /* audit 14-dic: NVGA's write generation (ABI 1.5) moves with every write it hears of and never goes back, so a
         * write a third party's page-off made look old (both copies valid) is still seen */
        static struct nvg_live gen_live;   /* NVG_P3_GEN=0 (nvg_live.h, live): the seed alone decides (as before ABI 1.5) */
        const int gen_off = nvg_live_off(&gen_live, "NVG_P3_GEN");
        /* K1 0648 (flicker in every window): gen moves when a writer's hold opens, before its GPU has written; read then,
         * the pages are the old frame and the image kept them. While a write is outstanding (ready 0) only the seed and
         * the residency decide, and gen is not taken as the image's: the next use after the write reads it in. */
        const int gen_ok = !gen_off && !ste && ss.status == NVGA_ST_OK && ss.gen_valid && ss.ready;
        /* K1 0648: this process's own copy out in flight (the direct route takes its write lock at commit) moves gen
         * before its pixels are in the pages; reading them in then put an older frame over the image (QuickTime's
         * progress bar went back and forth, Angry Birds' video flickered again): only a seed change counts then */
        const int gen_moved = gen_ok && !st->outs_inflight && (!st->gen_known || ss.gen != st->gen);
        j[i].upload = !st->synced || se || now != st->seed || gpu_newer || gen_moved;
        const unsigned long long gen_was = (unsigned long long)st->gen;
        const uint32_t why_up = (!st->synced) | (se ? 2u : 0) | (now != st->seed ? 4u : 0) | (gpu_newer ? 8u : 0) | (gen_moved ? 16u : 0) |
                                (gen_ok ? 32u : 0) | (st->outs_inflight ? 64u : 0) | (!ste && ss.ready ? 128u : 0);
        if (gen_ok && !st->outs_inflight) { st->gen = ss.gen; st->gen_known = 1; } else if (!gen_ok) st->gen_known = 0;
        pthread_mutex_unlock(&pd->mu);
        j[i].seed_now = now;
        if (!j[i].upload) continue;
        const uint64_t bytes = p3_bytes(st);
        void *base = NULL;
        const int e = pd->k.cpu_begin(pd->k.ctx, st->owner, st->plane, 0, &base);
        if (e || !base) {
            const char *prot = e == EFAULT ? " (no CPU mapping: a protected surface)" : "";   /* V9 */
            say_once(pd, LOG_CPU_IN, "IOSurface %u plane %u: the CPU could not lock the plane to read it (errno %d%s): the "
                     "command buffer that uses it is refused", st->surface, st->plane, e, prot);
            nvg_say(why, why_len, "IOSurface %u plane %u: the CPU could not lock the plane (errno %d%s)", st->surface, st->plane, e, prot);
            rc = -1; break;
        }
        /* the lock paged the plane off (its system copy is the newest): the GPU reads the pages themselves, or the CPU
         * copies them to a staging buffer */
        const int direct = p3_direct(d, pd, st, base);
        if (!direct) {
            int r = nvg_buffer_create_staging(d, bytes, &j[i].b);   /* every row is copied in below */
            if (r || !j[i].b) {
                uint32_t a0 = 0;
                pd->k.cpu_end(pd->k.ctx, st->owner, st->plane, 0, &a0);
                nvg_say(why, why_len, "no memory for the %llu bytes of IOSurface %u plane %u", (unsigned long long)bytes,
                        st->surface, st->plane);
                rc = -1; break;
            }
            const size_t tight = (size_t)st->width * st->bpe;
            for (uint32_t y = 0; y < st->height; y++)
                memcpy((char *)j[i].b->contents + (size_t)y * tight, (const char *)base + (size_t)y * st->row_bytes, tight);
        }
        {   /* NVG_P3_TRACE=0 file (nvg_live.h, live): one line per read-in, its reasons and whether the pages it read are
             * all zero (never written: alpha 0 too), to find which surface brings black frames in */
            static struct nvg_live tr;
            if (pd->k.log && nvg_live_off(&tr, "NVG_P3_TRACE")) {
                int zero = 1;
                for (uint32_t k = 0; k < 16 && zero; k++) {
                    const uint8_t *r = (const uint8_t *)base + (size_t)((uint64_t)st->height * k / 16) * st->row_bytes;
                    for (uint32_t x = 0; x < 16 && zero; x++) {
                        const size_t o = (size_t)((uint64_t)st->width * x / 16) * st->bpe;
                        for (uint32_t b = 0; b < st->bpe; b++) if (r[o + b]) { zero = 0; break; }
                    }
                }
                char t[256];
                struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
                snprintf(t, sizeof t, "P3TRACE t=%lld.%03ld surf %u plane %u %ux%u in: why 0x%x (1 unsynced 2 seed-err 4 seed 8 vram-newer "
                         "16 gen 32 gen-ok 64 out-inflight 128 ready) seed %u->%u gen %llu->%llu %s", (long long)ts.tv_sec,
                         ts.tv_nsec / 1000000, st->surface, st->plane, st->width, st->height, why_up, st->seed, now,
                         gen_was, (unsigned long long)ss.gen, zero ? "ZERO" : "data");
                pd->k.log(pd->k.ctx, t);
            }
        }
        uint32_t after = 0;
        pd->k.cpu_end(pd->k.ctx, st->owner, st->plane, 0, &after);
        struct nvg_buffer *src = direct ? st->hbuf : j[i].b;
        if (!ci) {
            pthread_mutex_lock(&pd->mu);
            if (!pd->cq) { VkResult vr = VK_SUCCESS; pd->cq = nvg_cq_create(nvg_device_queue(d), 0, &vr); }
            struct nvg_cq *cq = pd->cq;
            pthread_mutex_unlock(&pd->mu);
            ci = cq ? nvg_cmd_create(d, cq) : NULL;
            if (!ci) { nvg_say(why, why_len, "no command buffer for the copies in"); rc = -1; break; }
        }
        const struct nvg_hz_use u[2] = { { st->tex->rid, 0, 1, 0, 1, NVG_STAGE_TRANSFER, NVG_ACCESS_TRANSFER_WRITE, NVG_LAYOUT_TRANSFER_DST },
                                         { src->rid, 0, 0, 0, 0, NVG_STAGE_TRANSFER, NVG_ACCESS_TRANSFER_READ, 0 } };
        if (nvg_cmd_point(ci, u, 2)) { nvg_say(why, why_len, "the copy in from an IOSurface plane could not be recorded"); rc = -1; break; }
        const VkBufferImageCopy rg = { direct ? st->hoff : 0, direct ? st->row_bytes / st->bpe : 0, 0,
                                       { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, { 0, 0, 0 }, { st->width, st->height, 1 } };
        in(nvg_cb_vk(nvg_cmd_cb(ci)), src->buffer, st->tex->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &rg);
        ups++; upbytes += bytes; directs += (uint64_t)direct;
    }
    if (ci) {
        struct nvg_cb *cb = nvg_cmd_cb(ci);
        nvg_cb_retain(cb);
        if (!rc && nvg_cb_commit(cb)) { rc = -1; nvg_say(why, why_len, "the copies in from the IOSurface planes could not be submitted"); }
        nvg_cmd_release(ci);
        /* No wait for its submission: it is committed before this command buffer (we are in its commit hook) and has no
         * waits, so the submit thread, which walks command buffers in arrival order, prepares it first (the queue's tracker
         * has the copies' writes when this one is resolved) and usually hands both to the same vkQueueSubmit2. */
        nvg_cb_release(cb);
    }
    for (size_t i = 0; i < n; i++) {          /* the staging of the copies in is done with (released after the GPU) */
        if (j[i].b) { nvg_buffer_destroy(d, j[i].b); j[i].b = NULL; }
        if (!rc && j[i].upload) {
            pthread_mutex_lock(&pd->mu);
            j[i].st->seed = j[i].seed_now; j[i].st->synced = 1;
            pthread_mutex_unlock(&pd->mu);
        }
    }
    pthread_mutex_lock(&pd->mu);
    pd->st.cpu_uploads += ups; pd->st.cpu_upload_bytes += upbytes; pd->st.cpu_direct_in += directs;
    pthread_mutex_unlock(&pd->mu);
    if (rc) goto done;
    /* out: for each image this command buffer wrote, to a staging buffer at its end; the handler does the rest */
    for (size_t i = 0; i < n && !rc; i++) {
        if (!j[i].written) continue;
        struct nvg_surface_texture *st = j[i].st;
        struct p3_cmd *pc = nvg_cmd_ext(c, NVG_EXT_PRESENT, p3cmd_make, p3cmd_release);
        struct nvg_buffer *b = NULL;
        if (!pc || nvg_grow((void **)&pc->outs, &pc->capouts, pc->nouts + 1, sizeof *pc->outs)) {
            nvg_say(why, why_len, "no memory for the copy of IOSurface %u plane %u back to its pages", st->surface, st->plane);
            rc = -1; break;
        }
        /* straight to the plane's pages: the write lock is taken now (its page-off lands before the GPU's write, not
         * after it) and let go when the command buffer has completed, which moves the seed */
        void *base = NULL;
        if (st->hstate >= 0 && p3_direct_on() && nvg_args_buffer_nocopy &&
            !pd->k.cpu_begin(pd->k.ctx, st->owner, st->plane, 1, &base)) {
            if (base && p3_direct(d, pd, st, base)) {
                const struct nvg_hz_use u[2] = { { st->tex->rid, 0, 1, 0, 1, NVG_STAGE_TRANSFER, NVG_ACCESS_TRANSFER_READ, NVG_LAYOUT_TRANSFER_SRC },
                                                 { st->hbuf->rid, 0, 0, 0, 0, NVG_STAGE_TRANSFER, NVG_ACCESS_TRANSFER_WRITE, 0 } };
                if (nvg_cmd_point(c, u, 2)) {
                    uint32_t a0 = 0;
                    pd->k.cpu_end(pd->k.ctx, st->owner, st->plane, 1, &a0);
                    nvg_say(why, why_len, "the copy back to an IOSurface plane could not be recorded"); rc = -1; break;
                }
                const VkBufferImageCopy rg = { st->hoff, st->row_bytes / st->bpe, 0, { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
                                               { 0, 0, 0 }, { st->width, st->height, 1 } };
                back(nvg_cb_vk(nvg_cmd_cb(c)), st->tex->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, st->hbuf->buffer, 1, &rg);
                pthread_mutex_lock(&pd->mu); st->users++; st->outs_inflight++; pthread_mutex_unlock(&pd->mu);
                pc->outs[pc->nouts++] = (struct p3_out){ st, NULL, 1 };
                continue;
            }
            uint32_t a0 = 0;
            pd->k.cpu_end(pd->k.ctx, st->owner, st->plane, 1, &a0);   /* the seed moves: the next use copies it in again */
            pthread_mutex_lock(&pd->mu); st->synced = 0; pthread_mutex_unlock(&pd->mu);
        }
        if (nvg_buffer_create_staging(d, p3_bytes(st), &b) || !b) {   /* the GPU copy writes all of it */
            nvg_say(why, why_len, "no memory for the copy of IOSurface %u plane %u back to its pages", st->surface, st->plane);
            rc = -1; break;
        }
        const struct nvg_hz_use u[2] = { { st->tex->rid, 0, 1, 0, 1, NVG_STAGE_TRANSFER, NVG_ACCESS_TRANSFER_READ, NVG_LAYOUT_TRANSFER_SRC },
                                         { b->rid, 0, 0, 0, 0, NVG_STAGE_TRANSFER, NVG_ACCESS_TRANSFER_WRITE, 0 } };
        if (nvg_cmd_point(c, u, 2)) { nvg_buffer_destroy(d, b); nvg_say(why, why_len, "the copy back to an IOSurface plane could not be recorded"); rc = -1; break; }
        const VkBufferImageCopy rg = { 0, 0, 0, { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, { 0, 0, 0 }, { st->width, st->height, 1 } };
        back(nvg_cb_vk(nvg_cmd_cb(c)), st->tex->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, b->buffer, 1, &rg);
        pthread_mutex_lock(&pd->mu); st->users++; st->outs_inflight++; pthread_mutex_unlock(&pd->mu);   /* the copy out's own use */
        pc->outs[pc->nouts++] = (struct p3_out){ st, b, 0 };
    }
done:
    for (size_t i = 0; i < n; i++) {
        if (j[i].b) nvg_buffer_destroy(d, j[i].b);
        p3_unuse(d, pd, j[i].st);        /* this function's use; a queued copy out took its own */
    }
    free(j);
    return rc ? -1 : 0;
}
