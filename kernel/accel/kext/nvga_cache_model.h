/* SPDX-License-Identifier: GPL-3.0-only
 *
 * NVGAccelerator A4, increment 2b: the decisions of NVGAResource::pageoff (slots 56/57) as a pure model, so that the
 * host test (host/test_cache_model.c) drives every path and order of events that the kext can meet.
 *
 * The family calls the page-off of an IOSurface's device cache resource from pageoffIfNeeded (slot 76), with its lock
 * held (deviceCacheControl op 0: a CPU lock of the IOSurface) or without it (op 4: the device cache goes away). The
 * page-off has to leave the IOSurface's own pages with the newest content of the plane, and the newest content may
 * still be in flight: a writer (NVGMetal, or WindowServer through it) opened a hold and its semaphore has not reached
 * the value. The page-off waits for those holds first:
 *
 *  - with the lock let go, for 2 s at most, when the current thread holds the lock at one level and has not pinned it
 *    (nvga_lock_owner.h). The writer's next step may need the lock (a hold, a dirty mark), so a wait with the lock held
 *    could stall the very write it waits for;
 *  - with the lock held, for 100 ms at most, otherwise (NVGA's own user client pinned it, or the thread does not hold
 *    it at one level). These local limits let the GPU writer reacquire the family lock to retire its hold.
 *
 * While the lock was free, anything may have happened: another page-off of the same plane, a dirty mark, the plane
 * given back. With the lock back the page-off reads everything again. A copy that began after this wait ended has made
 * this page-off's copy; one that began before may have read too early, so this one copies again. The local copy timeline
 * records successful copies by ticket.
 *
 * What it decides, the caller does: NVGA_PO_COPY is nvga_cpu_pageoff(force 0); NVGA_PO_FORCED is nvga_cpu_pageoff(force
 * 1) after the bound ran out with holds left (counted and logged with the writer); every other result copies nothing.
 * Plain C, valid C++, no kernel header.
 */
#ifndef NVGA_CACHE_MODEL_H
#define NVGA_CACHE_MODEL_H
#include <stdint.h>
#include "nvga_copy_timeline.h"

#define NVGA_PO_UNLOCKED_WAIT_NS 2000000000ull   /* 2 s with the family's lock let go                   */
#define NVGA_PO_LOCKED_WAIT_NS   100000000ull    /* 100 ms with it held                                 */

enum nvga_po_path {
    NVGA_PO_NOTHING = 1,   /* the plane's system memory is already current: nothing to copy, report done           */
    NVGA_PO_COPY,          /* no write in flight: copy now                                                         */
    NVGA_PO_DONE_BY_OTHER, /* while the lock was free, another page-off made this one's copy (or a newer): done     */
    NVGA_PO_FORCED,        /* the bound ran out with holds left: copy what the video memory holds now, counted     */
    NVGA_PO_GONE           /* while the lock was free the resource stopped naming the plane: the caller reads again */
};

/* What the model reads and does through the kext. Every call but pause and now_ns is made with the lock held. */
struct nvga_po_ops {
    void *ctx;
    int (*ready)(void *ctx);         /* no write outstanding on the plane (nvga_ready: also retires reached holds)  */
    int (*sys_current)(void *ctx);   /* the plane's system memory holds its newest content (NVGA_VALID_SYS)         */
    int (*same)(void *ctx);          /* the resource still names the plane, and the plane the same video memory     */
    void (*unlock)(void *ctx);       /* let the family's lock go (the family's way: will_unlock, unlock)            */
    void (*lock)(void *ctx);         /* take it back (lock, did_lock)                                               */
    void (*pause)(void *ctx, int locked);   /* about 1 ms                                                           */
    uint64_t (*now_ns)(void *ctx);
};

struct nvga_po_stats {
    uint64_t runs, nothing, copies, unlocked_waits, locked_pinned, locked_not_owner, timeouts_unlocked, timeouts_locked,
        already, recopied, changed;
    uint64_t max_unlocked_wait_ns;
};

/* Lock held on entry and on return. may_release: nvga_owner_may_release for the current thread. pinned:
 * nvga_owner_pinned_by (only for the counters). */
static inline enum nvga_po_path nvga_po_decide(const struct nvga_po_ops *o, nvga_copy_timeline *c, int may_release,
                                               int pinned, struct nvga_po_stats *st)
{
    st->runs++;
    if (o->sys_current(o->ctx)) {
        st->nothing++;
        return NVGA_PO_NOTHING;
    }
    if (o->ready(o->ctx))
        return NVGA_PO_COPY;
    if (!may_release) {
        if (pinned)
            st->locked_pinned++;
        else
            st->locked_not_owner++;
        const uint64_t t0 = o->now_ns(o->ctx);
        int r = 0;
        while (!(r = o->ready(o->ctx)) && o->now_ns(o->ctx) - t0 < NVGA_PO_LOCKED_WAIT_NS)
            o->pause(o->ctx, 1);
        if (r)
            return o->sys_current(o->ctx) ? NVGA_PO_NOTHING : NVGA_PO_COPY;
        st->timeouts_locked++;
        return o->sys_current(o->ctx) ? NVGA_PO_NOTHING : NVGA_PO_FORCED;
    }
    /* What the copy would act on, as it stood with the lock held. was_current is 0 here (sys_current said so). */
    const int was_current = 0;
    const unsigned long long copies0 = nvga_copy_timeline_snapshot(c);
    const uint64_t t0 = o->now_ns(o->ctx);
    st->unlocked_waits++;
    o->unlock(o->ctx);
    int r = 0;
    unsigned long long copies1;
    for (;;) {
        o->pause(o->ctx, 0);
        /* read before the lock is back: a copy that begins from here on reads the video memory after this wait ended */
        copies1 = nvga_copy_timeline_snapshot(c);
        o->lock(o->ctx);
        if (!o->same(o->ctx))
            break;
        if ((r = o->ready(o->ctx)) || o->now_ns(o->ctx) - t0 >= NVGA_PO_UNLOCKED_WAIT_NS)
            break;
        o->unlock(o->ctx);
    }
    const uint64_t waited = o->now_ns(o->ctx) - t0;
    if (waited > st->max_unlocked_wait_ns)
        st->max_unlocked_wait_ns = waited;
    if (!o->same(o->ctx)) {
        st->changed++;
        return NVGA_PO_GONE;
    }
    const int current_now = o->sys_current(o->ctx);
    if (nvga_pageoff_copy_is_redundant(c, was_current, current_now, copies0, copies1)) {
        st->already++;
        return NVGA_PO_DONE_BY_OTHER;
    }
    if (current_now && nvga_copy_completed_after(c, copies0))
        st->recopied++;
    if (r)
        return NVGA_PO_COPY;
    st->timeouts_unlocked++;
    return NVGA_PO_FORCED;
}

/* Pick the one validity lane represented by the family words. A fresh resource uses lane 0; ambiguous multi-lane state
 * is rejected so the caller leaves those words unchanged. */
static inline uint16_t nvga_po_valid_bit(uint16_t sys_valid, uint16_t vram_valid)
{
    const uint16_t m = (uint16_t) (sys_valid | vram_valid);
    if (!m)
        return 1;
    return (uint16_t) ((m & (m - 1)) ? 0 : m);
}

/* The family's words for one plane after NVGA's own state (NVGA_VALID_VRAM = 1, NVGA_VALID_SYS = 2, nvga_abi.h):
 * w[0] says system memory is current, w[6] that video memory is. requirePageoff (25G342) is true exactly when some
 * w[i + 6] bit is not in w[i], which is what makes an IOSurface CPU lock reach NVGA's page-off. */
static inline void nvga_po_words(volatile uint16_t *w, uint16_t bit, uint32_t valid)
{
    if (!w || !bit)
        return;
    if (valid & 2u)
        w[0] = (uint16_t) (w[0] | bit);
    else
        w[0] = (uint16_t) (w[0] & ~bit);
    if (valid & 1u)
        w[6] = (uint16_t) (w[6] | bit);
    else
        w[6] = (uint16_t) (w[6] & ~bit);
}

/* A CPU writer may have changed the IOSurface since NVGA last made its video memory current: the IOSurface's seed (shared page
 * +0xc, the low half of the counters: bumped by processorDataUpdated and set_current_device_cache; 25G342) is not what NVGA saw.
 * This is what IOSurfaceGetSeed returns, and what the reference driver compares (nvmtl_vram_tag_current: its tag is the seed of its last
 * write; a read-only lock does not move it). +0x10 (the high half) counts every unlockSurface, a read-only lock's too (the CPU
 * route of NVGMetal and the compositor's reads take one a frame): it is not a write and is not looked at. K1 24H241 17:35, with
 * it compared: 30 page-ons a second, 17.5 MiB each, with the desktop quiet. Read without the IOSurface's lock: a torn or racing
 * read only makes NVGA page on once more. */
static inline int nvga_po_cpu_may_have_written(uint64_t seen, int seen_valid, uint64_t now)
{
    return !seen_valid || (uint32_t) seen != (uint32_t) now;
}

/* cache_bind runs again each time the family wires the video memory anew (allocPhysical), with the plane already bound.
 * Only the first bind takes the surface's counters as seen: after that they are cache_acquire's to record, or a CPU write
 * made while the memory was unwired would be absorbed and never uploaded. */
static inline int nvga_po_bind_takes_counters(uint32_t bound_id)
{
    return !bound_id;
}

/* NVGA's own IOSurfaceDeviceCache::setCurrent bumps the seed too (the reference driver records the seed after its own dirty mark for the same
 * reason): when nothing else had moved it since the acquire (seen == before), the bump is NVGA's own and the seed seen becomes
 * what the call left; otherwise seen stays and the next acquire pages on. */
static inline uint64_t nvga_po_absorb_own(uint64_t seen, int seen_valid, uint64_t before, uint64_t after)
{
    if (!seen_valid || (uint32_t) seen != (uint32_t) before)
        return seen;
    return (seen & ~0xffffffffull) | (uint32_t) after;
}

/* P6: getLevelOffset (slot 60) and getBackingLevelOffset (61) of a plane NVGA owns. A plane is one face and one
 * level, pitch-linear: face 0, level 0 starts at 0 in the video memory and at sys_off in the IOSurface's memory, with
 * bpr bytes per row. Anything else, or no plane (bound 0), is refused: offset 0, *pitch 0. ok says which. */
static inline uint64_t nvga_level_offset(int bound, uint64_t bpr, uint64_t sys_off, unsigned face, unsigned level,
                                         int backing, int32_t *pitch, int *ok)
{
    const int good = bound && bpr && bpr <= 0x7fffffffull && face == 0 && level == 0;
    if (pitch)
        *pitch = good ? (int32_t) bpr : 0;
    if (ok)
        *ok = good;
    return good && backing ? sys_off : 0;
}

/* The last events of a plane, kept beside it and written to the log on demand (sysctl debug.nvga_dumpsurf), for a black
 * layer that is already on screen. A repeat of the newest event (same what, process and validity) only counts, so a
 * surface drawn every frame does not push its own start out. what: A add, G grant, E export, H hold, D GPU dirty mark,
 * U upload after a CPU write, R CPU write seen but not uploaded. */
#define NVGA_HIST 8u
struct nvga_hist_ev { char what; uint8_t valid; uint16_t status; uint32_t pid, count, ms; char who[12]; };
struct nvga_hist { uint32_t n; struct nvga_hist_ev ev[NVGA_HIST]; };   /* n: events kept so far, newest at (n-1) % NVGA_HIST */

static inline struct nvga_hist_ev *nvga_hist_add(struct nvga_hist *h, char what, uint32_t pid, uint32_t valid,
                                                 uint32_t status, uint32_t ms)
{
    struct nvga_hist_ev *e = h->n ? &h->ev[(h->n - 1) % NVGA_HIST] : 0;
    if (e && e->what == what && e->pid == pid && e->valid == (uint8_t) valid && e->status == (uint16_t) status) {
        e->count++;
        e->ms = ms;   /* the latest of them */
        return 0;
    }
    e = &h->ev[h->n++ % NVGA_HIST];
    e->what = what, e->pid = pid, e->valid = (uint8_t) valid, e->status = (uint16_t) status, e->count = 1, e->ms = ms;
    e->who[0] = 0;
    return e;   /* a new entry: the caller names the process */
}

#endif
