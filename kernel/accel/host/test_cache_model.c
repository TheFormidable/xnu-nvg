/* SPDX-License-Identifier: GPL-3.0-only
 *
 * Host test of kext/nvga_cache_model.h: every path of NVGAResource::pageoff, driven by a scripted clock. Time moves only
 * in pause (1 ms); events are scheduled at a time and happen at the first pause or lock at or after it, as the other
 * threads would make them while the lock is free (and, for the locked waits, as a writer's semaphore release would
 * land). Every run checks that the lock is held on return and that it was let go exactly as often as taken back.
 * Exit 0 when every check passed.
 */
#include <stdio.h>
#include <string.h>
#include "nvga_cache_model.h"

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

#define NEVER (~0ull)
struct world {
    uint64_t now;
    int locked, unlocks, relocks, locked_pauses;
    int sys_current, same;
    uint64_t t_ready;          /* the holds reach their values                                            */
    uint64_t t_other_copy;     /* another page-off of the plane runs (begins and ends a copy, sys current) */
    int other_copy_begins_only_before; /* 1: that copy began before this wait ended (it read too early)   */
    uint64_t t_family_current; /* the family makes system memory current by itself (no copy of NVGA's)    */
    uint64_t t_gone;           /* the resource stops naming the plane                                     */
    uint64_t t_ready_takeover; /* another thread takes the lock first, at this time, and copies           */
    nvga_copy_timeline *c;
};

static void events(struct world *w)
{
    if (w->now >= w->t_other_copy) {
        unsigned long long n = nvga_copy_ticket_issue(w->c);
        nvga_copy_ticket_complete(w->c, n);
        w->sys_current = 1;
        w->t_other_copy = NEVER;
    }
    if (w->now >= w->t_family_current) {
        w->sys_current = 1;
        w->t_family_current = NEVER;
    }
    if (w->now >= w->t_gone) {
        w->same = 0;
        w->t_gone = NEVER;
    }
}

static int ready(void *ctx) { struct world *w = ctx; CHECK(w->locked); return w->now >= w->t_ready; }
static int sys_current(void *ctx) { struct world *w = ctx; CHECK(w->locked); return w->sys_current; }
static int same(void *ctx) { struct world *w = ctx; CHECK(w->locked); return w->same; }
static void unlock(void *ctx) { struct world *w = ctx; CHECK(w->locked); w->locked = 0; w->unlocks++; }
static void lock(void *ctx)
{
    struct world *w = ctx;
    CHECK(!w->locked);
    /* another thread got the lock first: it pages the plane off after this wait has ended (its copy reads later) */
    if (w->now >= w->t_ready_takeover) {
        unsigned long long n = nvga_copy_ticket_issue(w->c);
        nvga_copy_ticket_complete(w->c, n);
        w->sys_current = 1;
        w->t_ready_takeover = NEVER;
    }
    w->locked = 1;
    w->relocks++;
}
static void pause_(void *ctx, int locked)
{
    struct world *w = ctx;
    CHECK(w->locked == locked);
    if (locked)
        w->locked_pauses++;
    w->now += 1000000ull;
    events(w);
}
static uint64_t now_ns(void *ctx) { return ((struct world *) ctx)->now; }

static const struct nvga_po_ops OPS = { 0, ready, sys_current, same, unlock, lock, pause_, now_ns };

static enum nvga_po_path run(struct world *w, int may_release, int pinned, struct nvga_po_stats *st,
                             nvga_copy_timeline *c)
{
    struct nvga_po_ops o = OPS;
    o.ctx = w;
    w->c = c;
    w->locked = 1;
    enum nvga_po_path p = nvga_po_decide(&o, c, may_release, pinned, st);
    CHECK(w->locked);
    CHECK(w->unlocks == w->relocks);
    if (!may_release)
        CHECK(w->unlocks == 0);
    return p;
}

static struct world fresh(void)
{
    struct world w;
    memset(&w, 0, sizeof w);
    w.same = 1;
    w.t_ready = 0;
    w.t_other_copy = w.t_family_current = w.t_gone = w.t_ready_takeover = NEVER;
    return w;
}

static void paths(void)
{
    struct nvga_po_stats st;
    nvga_copy_timeline c;

    /* system memory already current: nothing, at once */
    memset(&st, 0, sizeof st); memset(&c, 0, sizeof c);
    struct world w = fresh();
    w.sys_current = 1;
    CHECK(run(&w, 1, 0, &st, &c) == NVGA_PO_NOTHING && st.nothing == 1 && w.now == 0);

    /* no write in flight: copy at once, the lock never let go */
    memset(&st, 0, sizeof st);
    w = fresh();
    CHECK(run(&w, 1, 0, &st, &c) == NVGA_PO_COPY && w.unlocks == 0 && st.unlocked_waits == 0);

    /* a hold reached 5 ms later: waited without the lock, then copy */
    memset(&st, 0, sizeof st);
    w = fresh();
    w.t_ready = 5000000ull;
    CHECK(run(&w, 1, 0, &st, &c) == NVGA_PO_COPY && st.unlocked_waits == 1 && w.unlocks >= 1 && w.now == 5000000ull);
    CHECK(st.max_unlocked_wait_ns == 5000000ull && st.timeouts_unlocked == 0);

    /* never reached: 2 s without the lock, then the forced copy */
    memset(&st, 0, sizeof st);
    w = fresh();
    w.t_ready = NEVER;
    CHECK(run(&w, 1, 0, &st, &c) == NVGA_PO_FORCED && st.timeouts_unlocked == 1 && w.now == NVGA_PO_UNLOCKED_WAIT_NS);

    /* pinned (NVGA's own user client holds it): 100 ms with the lock held */
    memset(&st, 0, sizeof st);
    w = fresh();
    w.t_ready = 50000000ull;
    CHECK(run(&w, 0, 1, &st, &c) == NVGA_PO_COPY && st.locked_pinned == 1 && w.locked_pauses == 50);
    memset(&st, 0, sizeof st);
    w = fresh();
    w.t_ready = 200000000ull;
    CHECK(run(&w, 0, 1, &st, &c) == NVGA_PO_FORCED && st.timeouts_locked == 1 && w.now == NVGA_PO_LOCKED_WAIT_NS);

    /* not the owner at one level: the same locked wait, counted apart */
    memset(&st, 0, sizeof st);
    w = fresh();
    w.t_ready = 3000000ull;
    CHECK(run(&w, 0, 0, &st, &c) == NVGA_PO_COPY && st.locked_not_owner == 1 && st.locked_pinned == 0);

    /* locked wait during which the family made system memory current: nothing to copy */
    memset(&st, 0, sizeof st);
    w = fresh();
    w.t_ready = NEVER;
    w.t_family_current = 10000000ull;
    CHECK(run(&w, 0, 0, &st, &c) == NVGA_PO_NOTHING);
}

/* The ticket ordering after an unlocked wait, exercised through the production model. */
static void rechecks(void)
{
    struct nvga_po_stats st;
    nvga_copy_timeline c;
    struct world w;

    /* another page-off copied during the wait, before it ended: it may have read too early, copy again */
    memset(&st, 0, sizeof st); memset(&c, 0, sizeof c);
    w = fresh();
    w.t_ready = 10000000ull;
    w.t_other_copy = 4000000ull;
    CHECK(run(&w, 1, 0, &st, &c) == NVGA_PO_COPY && st.recopied == 1 && st.already == 0);

    /* another thread took the lock as this wait ended and paged off then: its copy is this one's, done */
    memset(&st, 0, sizeof st); memset(&c, 0, sizeof c);
    w = fresh();
    w.t_ready = 10000000ull;
    w.t_ready_takeover = 10000000ull;
    CHECK(run(&w, 1, 0, &st, &c) == NVGA_PO_DONE_BY_OTHER && st.already == 1);

    /* the family made system memory current by a path of its own (no copy of NVGA's finished): done */
    memset(&st, 0, sizeof st); memset(&c, 0, sizeof c);
    w = fresh();
    w.t_ready = 10000000ull;
    w.t_family_current = 3000000ull;
    CHECK(run(&w, 1, 0, &st, &c) == NVGA_PO_DONE_BY_OTHER && st.already == 1);

    /* the plane given back while the lock was free: the caller reads the resource again */
    memset(&st, 0, sizeof st); memset(&c, 0, sizeof c);
    w = fresh();
    w.t_ready = NEVER;
    w.t_gone = 7000000ull;
    CHECK(run(&w, 1, 0, &st, &c) == NVGA_PO_GONE && st.changed == 1 && w.now == 7000000ull);

    /* the bound ran out, but another page-off made system memory current after the wait ended: done, not forced */
    memset(&st, 0, sizeof st); memset(&c, 0, sizeof c);
    w = fresh();
    w.t_ready = NEVER;
    w.t_ready_takeover = NVGA_PO_UNLOCKED_WAIT_NS;
    CHECK(run(&w, 1, 0, &st, &c) == NVGA_PO_DONE_BY_OTHER && st.timeouts_unlocked == 0);
}

static void words(void)
{
    uint16_t w[12];
    memset(w, 0, sizeof w);
    CHECK(nvga_po_valid_bit(0, 0) == 1 && nvga_po_valid_bit(2, 0) == 2 && nvga_po_valid_bit(0, 4) == 4);
    CHECK(nvga_po_valid_bit(1, 2) == 0 && nvga_po_valid_bit(3, 0) == 0);
    /* GPU wrote (VRAM only): requirePageoff's test w[6] & ~w[0] holds */
    nvga_po_words(w, 1, 1u);
    CHECK(w[0] == 0 && w[6] == 1 && (w[6] & ~w[0]));
    /* paged off (both current): requirePageoff false */
    nvga_po_words(w, 1, 3u);
    CHECK(w[0] == 1 && w[6] == 1 && !(w[6] & ~w[0]));
    /* video memory given back (system only) */
    nvga_po_words(w, 1, 2u);
    CHECK(w[0] == 1 && w[6] == 0);
    /* other bits are left alone; bit 0 (not understood) changes nothing */
    w[0] = 0x10; w[6] = 0x20;
    nvga_po_words(w, 1, 1u);
    CHECK(w[0] == 0x10 && w[6] == 0x21);
    nvga_po_words(w, 0, 3u);
    CHECK(w[0] == 0x10 && w[6] == 0x21);
    nvga_po_words(NULL, 1, 3u);
    /* CPU writes seen through the IOSurface's counters */
    CHECK(nvga_po_cpu_may_have_written(0, 0, 0));
    CHECK(!nvga_po_cpu_may_have_written(0x500000004ull, 1, 0x500000004ull));
    CHECK(!nvga_po_cpu_may_have_written(0x500000004ull, 1, 0x600000004ull));   /* +0x10 only: an unlock, a read-only lock's too */
    CHECK(nvga_po_cpu_may_have_written(0x500000004ull, 1, 0x500000005ull));    /* the seed (+0xc) moved: a CPU write */
    /* NVGA's own setCurrent (+0xc) is absorbed only when nothing else moved the seed */
    /* cache_bind: a resource bound for the first time starts from the counters; a second bind (the family wired its video
     * memory again) keeps what was seen, or a CPU write made meanwhile is taken as uploaded */
    {
        static struct nvga_hist h;
        CHECK(nvga_hist_add(&h, 'A', 7, 1, 0, 1) != 0);
        CHECK(nvga_hist_add(&h, 'D', 7, 2, 0, 2) != 0);
        CHECK(nvga_hist_add(&h, 'D', 7, 2, 0, 3) == 0 && h.n == 2 && h.ev[1].count == 2 && h.ev[1].ms == 3);
        CHECK(nvga_hist_add(&h, 'D', 8, 2, 0, 4) != 0 && h.n == 3);   /* another process is another event */
        for (uint32_t i = 0; i < NVGA_HIST; i++)
            nvga_hist_add(&h, 'G', 100 + i, 3, 0, 10 + i);
        CHECK(h.n == 3 + NVGA_HIST && h.ev[(h.n - 1) % NVGA_HIST].pid == 100 + NVGA_HIST - 1);
    }
    CHECK(nvga_po_bind_takes_counters(0));
    CHECK(!nvga_po_bind_takes_counters(1));
    CHECK(nvga_po_absorb_own(0x500000004ull, 1, 0x500000004ull, 0x500000005ull) == 0x500000005ull);
    CHECK(nvga_po_absorb_own(0x500000004ull, 1, 0x500000004ull, 0x600000005ull) == 0x500000005ull);   /* an unlock in the call: not the seed */
    CHECK(nvga_po_absorb_own(0x500000003ull, 1, 0x500000004ull, 0x500000005ull) == 0x500000003ull);   /* moved since the acquire */
    CHECK(nvga_po_absorb_own(0x500000004ull, 0, 0x500000004ull, 0x500000005ull) == 0x500000004ull);   /* seen not valid */
}

/* P6: the level offsets of a plane NVGA owns */
static void levels(void)
{
    int32_t pitch = -1;
    int ok = -1;
    CHECK(nvga_level_offset(1, 7680, 0x40000, 0, 0, 0, &pitch, &ok) == 0 && pitch == 7680 && ok == 1);
    CHECK(nvga_level_offset(1, 7680, 0x40000, 0, 0, 1, &pitch, &ok) == 0x40000 && pitch == 7680 && ok == 1);
    CHECK(nvga_level_offset(1, 7680, 0x40000, 1, 0, 1, &pitch, &ok) == 0 && pitch == 0 && ok == 0);   /* face 1 */
    CHECK(nvga_level_offset(1, 7680, 0x40000, 0, 1, 0, &pitch, &ok) == 0 && pitch == 0 && ok == 0);   /* level 1 */
    CHECK(nvga_level_offset(0, 7680, 0x40000, 0, 0, 1, &pitch, &ok) == 0 && pitch == 0 && ok == 0);   /* unbound */
    CHECK(nvga_level_offset(1, 0, 0, 0, 0, 0, &pitch, &ok) == 0 && pitch == 0 && ok == 0);            /* no pitch */
    CHECK(nvga_level_offset(1, 0x80000000ull, 0, 0, 0, 0, &pitch, &ok) == 0 && pitch == 0 && ok == 0);   /* > int */
    CHECK(nvga_level_offset(1, 64, 0, 0, 0, 0, 0, 0) == 0);                                           /* NULL outs */
}

int main(void)
{
    paths();
    levels();
    rechecks();
    words();
    printf("test_cache_model: %d/%d\n", checks - failures, checks);
    return failures != 0;
}
