/* SPDX-License-Identifier: GPL-3.0-only
 *
 * Host test of NVGA's family events (kext/nvga_event_core.c, P5): mirror stamps over semaphore surfaces, the pairs of an
 * IOAccelEvent judged by the family's own rule (testEventUnlocked: (int32)(value - word) <= 0), merges, waiters, RM
 * waiter arming, abandon at the core's timeout, unbinding and the word that never goes back, 64-bit and 32-bit
 * semaphores (the max-submitted word), wrap of the 32-bit word. The semaphores are plain memory here; the kext reads the
 * RM's kernel mappings of them the same way.
 */
#include "nvga_event_core.h"
#include <stdio.h>
#include <string.h>

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

#define S 1000000000ull   /* ns */
static uint32_t words[1024];   /* the family's stamp memory (16 KiB is 4096 words in the kext) */
static struct nvga_ev ev;

/* one 64-bit semaphore per page, as the RM lays out a surface's entries (stride irrelevant here) */
static uint64_t sem64[4][512];
static struct nvga_ev_sem view64(int k) { struct nvga_ev_sem v = { (uint64_t) (uintptr_t) sem64[k], 0, 8, 0 }; return v; }
/* a 32-bit semaphore: low word in the entry, the max-submitted 64-bit value elsewhere */
static uint32_t sem32[512];
static uint64_t max32[512];
static struct nvga_ev_sem view32(void)
{
    struct nvga_ev_sem v = { (uint64_t) (uintptr_t) sem32, (uint64_t) (uintptr_t) max32, 16, 24 };
    return v;
}
#define SEM64(k) (sem64[k][1])
#define SEM32 (sem32[4])
#define MAX32 (max32[3])

static void empty(uint64_t e[NVGA_EV_PAIRS]) { for (int i = 0; i < 8; i++) e[i] = 0xffffffffull; }   /* initEvent */
static int done(const uint64_t e[NVGA_EV_PAIRS]) { return nvga_ev_test(e, words, 1024); }
static uint32_t pump(uint64_t t, int *busy, uint32_t *adv)
{
    uint32_t a[NVGA_EV_STAMPS];
    int b;
    uint32_t n = nvga_ev_pump(&ev, t, adv ? adv : a, busy ? busy : &b);
    return n;
}

static void test_bind_and_pairs(void)
{
    nvga_ev_init(&ev, words, 1024);
    SEM64(0) = 100;
    struct nvga_ev_sem v = view64(0);
    CHECK(nvga_ev_sem_value(&v) == 100);
    uint32_t stamp = 0, stamp2 = 0;
    int newly = 0;
    CHECK(nvga_ev_bind(&ev, 7, &v, 0, &stamp, &newly) == NVGA_EV_OK && newly == 1);
    CHECK(stamp == NVGA_EV_FIRST);
    CHECK(nvga_ev_bind(&ev, 7, &v, 0, &stamp2, &newly) == NVGA_EV_OK && newly == 0 && stamp2 == stamp);
    CHECK(nvga_ev_bind(&ev, 0, &v, 0, &stamp2, &newly) == NVGA_EV_INVALID);

    uint64_t e[8], p;
    empty(e);
    CHECK(done(e));
    CHECK(nvga_ev_pair(&ev, stamp, 105, 0, &p) == NVGA_EV_OK);
    CHECK((uint32_t) p == stamp);
    CHECK(nvga_ev_merge(e, p, words, 1024) == NVGA_EV_OK);
    CHECK(!done(e));                              /* the family would wait */
    int busy = 0;
    CHECK(pump(1, &busy, 0) == 0 && busy == 1);   /* semaphore still at 100: the word does not move */
    CHECK(!done(e));
    SEM64(0) = 104;
    uint32_t adv[NVGA_EV_STAMPS];
    CHECK(pump(2, &busy, adv) == 1 && adv[0] == stamp && busy == 1);
    CHECK(!done(e));                              /* 104 < 105: never a word ahead of the semaphore */
    SEM64(0) = 105;
    CHECK(pump(3, &busy, 0) == 1 && busy == 0);
    CHECK(done(e));
    CHECK(pump(4, &busy, 0) == 0);                /* no move, no signal */

    /* a value already reached is a complete pair; the same stamp keeps the later value */
    uint64_t e2[8];
    empty(e2);
    CHECK(nvga_ev_pair(&ev, stamp, 90, 5, &p) == NVGA_EV_OK);
    CHECK(nvga_ev_merge(e2, p, words, 1024) == NVGA_EV_OK && done(e2));
    CHECK(nvga_ev_pair(&ev, stamp, 110, 5, &p) == NVGA_EV_OK);
    CHECK(nvga_ev_merge(e2, p, words, 1024) == NVGA_EV_OK && !done(e2));
    CHECK(nvga_ev_pair(&ev, stamp, 108, 5, &p) == NVGA_EV_OK);
    CHECK(nvga_ev_merge(e2, p, words, 1024) == NVGA_EV_OK);
    int n = 0;
    for (int i = 0; i < 8; i++) n += (uint32_t) e2[i] == stamp;
    CHECK(n == 1);                                /* one pair per stamp, the later value kept */
    SEM64(0) = 108;
    pump(6, 0, 0);
    CHECK(!done(e2));                             /* waits for 110, not 108 */
    SEM64(0) = 200;
    pump(7, 0, 0);
    CHECK(done(e2));

    /* too far past the base for a 32-bit word */
    CHECK(nvga_ev_pair(&ev, stamp, 200 + NVGA_EV_FAR + 5, 8, &p) == NVGA_EV_LIMIT && ev.st.refused_far == 1);
    /* a family stamp and an unbound mirror are not mirrors one can pair */
    CHECK(nvga_ev_pair(&ev, 3, 1, 8, &p) == NVGA_EV_INVALID);
    CHECK(nvga_ev_pair(&ev, NVGA_EV_FIRST + 5, 1, 8, &p) == NVGA_EV_INVALID);
}

static void test_merge_full(void)
{
    uint64_t e[8];
    empty(e);
    for (uint32_t i = 0; i < 8; i++) {
        words[NVGA_EV_FIRST + 20 + i] = 10;
        CHECK(nvga_ev_merge(e, (uint64_t) (NVGA_EV_FIRST + 20 + i) | (20ull << 32), words, 1024) == NVGA_EV_OK);
    }
    /* full of pending pairs of other stamps: refused, the event unchanged */
    uint64_t before[8];
    memcpy(before, e, sizeof e);
    CHECK(nvga_ev_merge(e, (uint64_t) (NVGA_EV_FIRST + 40) | (5ull << 32), words, 1024) == NVGA_EV_LIMIT);
    CHECK(!memcmp(before, e, sizeof e));
    /* one of them completes: its pair is replaced */
    words[NVGA_EV_FIRST + 23] = 20;
    CHECK(nvga_ev_merge(e, (uint64_t) (NVGA_EV_FIRST + 40) | (5ull << 32), words, 1024) == NVGA_EV_OK);
    CHECK((uint32_t) e[3] == NVGA_EV_FIRST + 40);
}

static void test_wrap(void)
{
    nvga_ev_init(&ev, words, 1024);
    memset(words, 0, sizeof words);
    /* the word wraps through 2^32 and the family's signed rule still orders it */
    words[NVGA_EV_FIRST] = 0xfffffff0u;
    SEM64(1) = 5000;
    struct nvga_ev_sem v = view64(1);
    uint32_t stamp;
    int newly;
    CHECK(nvga_ev_bind(&ev, 9, &v, 0, &stamp, &newly) == NVGA_EV_OK && stamp == NVGA_EV_FIRST);
    uint64_t e[8], p;
    empty(e);
    CHECK(nvga_ev_pair(&ev, stamp, 5040, 0, &p) == NVGA_EV_OK);
    CHECK((uint32_t) (p >> 32) == 0x00000018u);   /* 0xfffffff0 + 40, wrapped */
    nvga_ev_merge(e, p, words, 1024);
    CHECK(!done(e));
    SEM64(1) = 5020;
    pump(1, 0, 0);
    CHECK(words[stamp] == 0x00000004u && !done(e));
    SEM64(1) = 5040;
    pump(2, 0, 0);
    CHECK(done(e));
}

static void test_sem32(void)
{
    nvga_ev_init(&ev, words, 1024);
    memset(words, 0, sizeof words);
    /* 32-bit semaphore at 0xfffffffe with 0x1_0000_0003 submitted: value 0x0_ffff_fffe */
    SEM32 = 0xfffffffeu;
    MAX32 = 0x100000003ull;
    struct nvga_ev_sem v = view32();
    CHECK(nvga_ev_sem_value(&v) == 0xfffffffeull);
    uint32_t stamp;
    int newly;
    CHECK(nvga_ev_bind(&ev, 11, &v, 0, &stamp, &newly) == NVGA_EV_OK);
    uint64_t e[8], p;
    empty(e);
    CHECK(nvga_ev_pair(&ev, stamp, 0x100000003ull, 0, &p) == NVGA_EV_OK);
    nvga_ev_merge(e, p, words, 1024);
    SEM32 = 1;                                    /* wrapped: 0x1_0000_0001 */
    CHECK(nvga_ev_sem_value(&v) == 0x100000001ull);
    pump(1, 0, 0);
    CHECK(!done(e));
    SEM32 = 3;
    pump(2, 0, 0);
    CHECK(done(e));
}

static void test_waiters_and_arming(void)
{
    nvga_ev_init(&ev, words, 1024);
    memset(words, 0, sizeof words);
    SEM64(2) = 50;
    struct nvga_ev_sem v = view64(2);
    uint32_t stamp;
    int newly;
    nvga_ev_bind(&ev, 21, &v, 0, &stamp, &newly);
    uint64_t p;
    struct nvga_ev_arm a[4];
    CHECK(nvga_ev_want_arm(&ev, a, 4) == 0);      /* nothing pending, no waiter */
    nvga_ev_pair(&ev, stamp, 60, 0, &p);
    CHECK(nvga_ev_want_arm(&ev, a, 4) == 0);      /* pending but no family waiter: polled, not armed */
    nvga_ev_waiter(&ev, stamp, +1, 0);
    CHECK(nvga_ev_want_arm(&ev, a, 4) == 1 && a[0].stamp == stamp && a[0].sem_ref == 21 && a[0].value == 60);
    CHECK(nvga_ev_want_arm(&ev, a, 4) == 0);      /* already arming */
    /* while arming, the mirror is not unbound */
    struct nvga_ev_release r[4];
    CHECK(nvga_ev_unbind(&ev, 100 * S, 0, r, 4) == 0);
    nvga_ev_armed(&ev, stamp, 60, 1);
    CHECK(ev.st.arms == 1);
    CHECK(nvga_ev_want_arm(&ev, a, 4) == 0);      /* armed for the pending value */
    nvga_ev_pair(&ev, stamp, 70, 1, &p);
    CHECK(nvga_ev_want_arm(&ev, a, 4) == 1 && a[0].value == 70);   /* a later value needs its own waiter */
    nvga_ev_armed(&ev, stamp, 70, 0);
    CHECK(ev.st.arm_failed == 1);
    CHECK(nvga_ev_want_arm(&ev, a, 4) == 1);      /* failed: asked again (the pump polls meanwhile) */
    SEM64(2) = 65;
    nvga_ev_armed(&ev, stamp, 70, 0);             /* the semaphore moved, not to 70: a failure */
    CHECK(ev.st.arm_failed == 2);
    CHECK(nvga_ev_want_arm(&ev, a, 4) == 1);
    SEM64(2) = 70;
    nvga_ev_armed(&ev, stamp, 70, 0);             /* the RM's ALREADY_SIGNALLED: reached, not a failure */
    CHECK(ev.st.arm_failed == 2 && ev.slot[0].arming == 0);
    CHECK(nvga_ev_want_arm(&ev, a, 4) == 1);
    nvga_ev_armed(&ev, stamp, 70, 1);
    pump(2, 0, 0);
    CHECK(ev.slot[0].armed == 0);                 /* reached: the RM waiter freed itself */
    nvga_ev_waiter(&ev, stamp, -1, 3);
    CHECK(ev.slot[0].waiters == 0);
    nvga_ev_waiter(&ev, stamp, -1, 3);
    CHECK(ev.slot[0].waiters == 0);               /* never below zero */
}

_Static_assert(NVGA_EV_ABANDON_NS < NVGA_EV_FAMILY_HANG_NS,
               "a pending value is given up before the family's waitForStamp takes it for a GPU hang");

static void test_abandon_unbind(void)
{
    nvga_ev_init(&ev, words, 1024);
    memset(words, 0, sizeof words);
    SEM64(3) = 1000;
    struct nvga_ev_sem v = view64(3);
    uint32_t stamp;
    int newly;
    nvga_ev_bind(&ev, 31, &v, 0, &stamp, &newly);
    uint64_t e[8], p;
    empty(e);
    nvga_ev_pair(&ev, stamp, 1010, 1 * S, &p);
    nvga_ev_merge(e, p, words, 1024);
    nvga_ev_waiter(&ev, stamp, +1, 1 * S);
    struct nvga_ev_arm a[2];
    CHECK(nvga_ev_want_arm(&ev, a, 2) == 1);
    nvga_ev_armed(&ev, stamp, 1010, 1);
    int busy;
    CHECK(pump(1 * S + NVGA_EV_ABANDON_NS - 1, &busy, 0) == 0 && busy == 1 && !done(e));
    CHECK(ev.st.abandoned == 0);
    CHECK(pump(1 * S + NVGA_EV_ABANDON_NS, &busy, 0) == 1 && busy == 0 && done(e));   /* given up, like the core */
    CHECK(ev.st.abandoned == 1);
    CHECK(pump(1 * S + NVGA_EV_ABANDON_NS + 1, &busy, 0) == 0 && ev.st.abandoned == 1);   /* once */
    /* a new value after the given up one waits for the semaphore again */
    uint64_t e2[8];
    empty(e2);
    nvga_ev_pair(&ev, stamp, 1012, 20 * S, &p);
    nvga_ev_merge(e2, p, words, 1024);
    CHECK(!done(e2));
    SEM64(3) = 1012;
    pump(20 * S + 1, &busy, 0);
    CHECK(done(e2) && busy == 0);
    /* waiters keep it bound; then idle for NVGA_EV_IDLE_NS: unbound, with its armed RM waiter to take back */
    struct nvga_ev_release r[4];
    CHECK(nvga_ev_unbind(&ev, 60 * S, 0, r, 4) == 0);
    nvga_ev_waiter(&ev, stamp, -1, 21 * S);
    CHECK(nvga_ev_unbind(&ev, 21 * S + NVGA_EV_IDLE_NS - 1, 0, r, 4) == 0);
    CHECK(nvga_ev_unbind(&ev, 21 * S + NVGA_EV_IDLE_NS, 0, r, 4) == 1);
    CHECK(r[0].sem_ref == 31 && r[0].disarm == 0);   /* its RM waiter fired when the semaphore got to 1010 */
    const uint32_t last = words[stamp];
    /* the next binding of the same stamp goes on from the word it left: old events stay complete */
    SEM64(0) = 3;
    struct nvga_ev_sem v0 = view64(0);
    CHECK(nvga_ev_bind(&ev, 41, &v0, 30 * S, &stamp, &newly) == NVGA_EV_OK && stamp == NVGA_EV_FIRST && newly);
    CHECK(done(e) && done(e2));
    uint64_t e3[8];
    empty(e3);
    nvga_ev_pair(&ev, stamp, 4, 30 * S, &p);
    CHECK((uint32_t) (p >> 32) == last + 1);
    nvga_ev_merge(e3, p, words, 1024);
    CHECK(!done(e3));
    SEM64(0) = 4;
    pump(30 * S + 1, 0, 0);
    CHECK(done(e3));
    /* stop: everything unbound, pending values given up so that no family waiter is left behind */
    nvga_ev_pair(&ev, stamp, 9, 31 * S, &p);
    uint64_t e4[8];
    empty(e4);
    nvga_ev_merge(e4, p, words, 1024);
    nvga_ev_waiter(&ev, stamp, +1, 31 * S);
    CHECK(nvga_ev_want_arm(&ev, a, 2) == 1 && a[0].value == 9);
    nvga_ev_armed(&ev, stamp, 9, 1);
    CHECK(nvga_ev_unbind(&ev, 31 * S, 1, r, 4) == 1 && r[0].sem_ref == 41 && r[0].disarm == 1 && r[0].value == 9);
    CHECK(done(e4));
}

static void test_slots_and_family(void)
{
    nvga_ev_init(&ev, words, 1024);
    memset(words, 0, sizeof words);
    static uint64_t many[NVGA_EV_STAMPS + 1][2];
    uint32_t stamp;
    int newly;
    for (uint32_t i = 0; i < NVGA_EV_STAMPS; i++) {
        struct nvga_ev_sem v = { (uint64_t) (uintptr_t) many[i], 0, 0, 0 };
        CHECK(nvga_ev_bind(&ev, 100 + i, &v, 0, &stamp, &newly) == NVGA_EV_OK && stamp == NVGA_EV_FIRST + i);
    }
    struct nvga_ev_sem v = { (uint64_t) (uintptr_t) many[NVGA_EV_STAMPS], 0, 0, 0 };
    CHECK(nvga_ev_bind(&ev, 999, &v, 0, &stamp, &newly) == NVGA_EV_LIMIT && ev.st.refused_slots == 1);
    /* the family writes its own stamps only */
    CHECK(nvga_ev_family_write(&ev, 0) == 1 && nvga_ev_family_write(&ev, NVGA_EV_FIRST - 1) == 1);
    CHECK(nvga_ev_family_write(&ev, NVGA_EV_FIRST) == 0 && nvga_ev_family_write(&ev, 4000) == 0);
    CHECK(ev.st.writes_refused == 2);
    /* a stamp memory smaller than the mirrors: the ones past it are never bound */
    static uint32_t small[NVGA_EV_FIRST + 2];
    struct nvga_ev ev2;
    nvga_ev_init(&ev2, small, NVGA_EV_FIRST + 2);
    CHECK(nvga_ev_bind(&ev2, 1, &v, 0, &stamp, &newly) == NVGA_EV_OK);
    CHECK(nvga_ev_bind(&ev2, 2, &v, 0, &stamp, &newly) == NVGA_EV_OK && stamp == NVGA_EV_FIRST + 1);
    CHECK(nvga_ev_bind(&ev2, 3, &v, 0, &stamp, &newly) == NVGA_EV_LIMIT);
    CHECK(NVGA_EV_NUM_STAMPS <= 128);             /* the family's own limit (IOAccelEventMachine2::init) */
}

int main(void)
{
    test_bind_and_pairs();
    test_merge_full();
    test_wrap();
    test_sem32();
    test_waiters_and_arming();
    test_abandon_unbind();
    test_slots_and_family();
    printf("nvga event core: %d/%d checks %s\n", checks - fails, checks, fails ? "FAIL" : "PASS");
    return fails ? 1 : 0;
}
