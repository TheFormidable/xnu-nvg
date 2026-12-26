/* SPDX-License-Identifier: GPL-3.0-only
 *
 * NVGAccelerator P5 (2508c38b:docs/historico/diseno/NVGA-A4-superficies.md §12): the family's events over the writers' semaphore surfaces, in plain
 * kernel C so that the host test runs it (host/test_nvga_event.c). No Apple or NVIDIA header.
 *
 * What the family does with an event (IOAcceleratorFamily2 487.4.4 on 25G342, read in the System KC):
 *  - IOAccelEvent is 8 pairs of 64 bits: the stamp index in the low word, the stamp value in the high word; index
 *    0xffffffff is an empty pair (IOAccelEventMachineFast2::initEvent, 0x14b95092).
 *  - A pair is complete when (int32_t)(value - word) <= 0, word being the stamp's 32-bit word in the stamp memory
 *    (testEventUnlocked 0x14b95414, testStamp 0x14b95710). The family reads the word through the address table that
 *    setStampBaseAddress built (base + getStampOffset(i) = base + 4 i).
 *  - finishEvent waits pair by pair in waitForStamp (0x14b77954): assert_wait on the word's address, 1 s at a time; the
 *    first waiter of a stamp calls enableStampInterrupt(i), the last disableStampInterrupt(i). signalStamp(i)
 *    (0x14b77ffa) wakes them. finishEvent keeps the family's lock while it waits.
 *  - The number of stamps is IOAccelConfig+0x18 (accelerator +0xca0, read by createEventMachine 0x14ba3863), at most 128.
 *
 * NVGA has no family channel (no GPU work goes through the family, D-A10): stamps [0, NVGA_EV_FIRST) stay the family's
 * own (writeStamp, by the CPU). Stamps [NVGA_EV_FIRST, NVGA_EV_NUM_STAMPS) are mirrors: each is bound to one writer's
 * semaphore surface (a sem_ref of the RM backend, retained), and its word only ever follows what the semaphore says:
 *
 *     word(v) = start + (uint32_t)(v - base)        for the semaphore value v (64 bits), v >= base
 *
 * where (base, start) is fixed while the stamp is bound and moved forward (rebased) only once nothing is pending, so
 * the word never goes back, also across bindings. A hold armed with (sem_ref, value) becomes the pair
 * (stamp, word(value)); the family's waiters then wait for the real semaphore. Nothing here writes a word the
 * semaphore has not reached, with one exception in the spirit of the core's own rule (NVGA-0 §4.4): a pending value
 * the semaphore has not reached in NVGA_EV_ABANDON_NS is given up (the word moves to it) and counted, so that a dead
 * or hung writer cannot hold a family waiter (WindowServer) forever, nor make the family take it for a GPU hang.
 *
 * No lock of its own: the kext serialises every call with its event lock (never the family's: nvga_event.cpp).
 */
#ifndef NVGA_EVENT_CORE_H
#define NVGA_EVENT_CORE_H
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define NVGA_EV_FIRST        8u    /* stamps the family keeps (writeStamp by the CPU, as in A3m)                    */
#define NVGA_EV_STAMPS       56u   /* mirror stamps                                                                  */
#define NVGA_EV_NUM_STAMPS   (NVGA_EV_FIRST + NVGA_EV_STAMPS)   /* IOAccelConfig+0x18; the family takes 1..128       */
#define NVGA_EV_PAIRS        8u    /* pairs in an IOAccelEvent                                                       */
#define NVGA_EV_EMPTY        0xffffffffu
#define NVGA_EV_FAR          (1ull << 30)   /* a value this far past base cannot be a 32-bit word safely: refused   */
/* A pending value the semaphore has not reached is given up after NVGA_EV_ABANDON_NS, for two readers of the family:
 *  - the IOSurface CPU lock (deviceCacheControl 0x14ba3d8c) runs pageoffIfNeeded (0x14ba4057: NVGA's page-off, which
 *    waits for the holds at most NVGA_PO_UNLOCKED_WAIT_NS with the family's lock let go, then copies anyway, counted)
 *    and THEN finishEvent(gartEvent) (0x14ba4063/0x14ba407b) with the family's lock held. Giving the value up at the
 *    page-off's own bound (from the arm, which comes before the lock) keeps that second wait from holding the lock
 *    after the page-off has already given the writer up: the same 2 s as without P5 (nvga_ctl cpulock, step D);
 *  - waitForStamp (0x14b77954) returns kIOReturnTimeout once the word has not moved for waitForGPUTimeoutSeconds
 *    (IOAccelConfig+0x68, accelerator +0xcf0; initializeConfigStructure 0x14b9f36a sets 5 and NVGA keeps it), and
 *    finishEvent then calls handleFinishChannelRestart (0x14b77cb0), finishEventUnlocked signalHardwareError
 *    (0x14b7811e): the value must be given up well before.
 * nvga_event.cpp checks that it equals NVGA_PO_UNLOCKED_WAIT_NS (kext/nvga_cache_model.h). */
#define NVGA_EV_ABANDON_NS     (2000ull * 1000 * 1000)
#define NVGA_EV_FAMILY_HANG_NS (5000ull * 1000 * 1000)   /* waitForGPUTimeoutSeconds as the family sets it        */
#define NVGA_EV_IDLE_NS      (1000ull * 1000 * 1000)        /* an idle mirror is unbound (its sem_ref given back)    */

/* Status values: NVGA's own (nvga_abi.h) */
#define NVGA_EV_OK           0u
#define NVGA_EV_LIMIT        0x80000007u   /* no free mirror; the event is full; the value is too far               */
#define NVGA_EV_INVALID      0x80000001u

/* Where the semaphore's value is (a snapshot of the RM backend's entry, rm/nvga_rm.h struct nvga_rm_sem): the kernel
 * mapping of the entry's page and, for 32-bit semaphores, of the max-submitted word. Valid while the mirror keeps its
 * sem_ref. Read as nvga_rm_int.h nvga_sem_value does. */
struct nvga_ev_sem {
    uint64_t map, max_map;
    uint32_t off, max_off;
};

enum nvga_ev_state { NVGA_EV_FREE = 0, NVGA_EV_BOUND = 1 };

struct nvga_ev_slot {
    uint32_t state;
    uint32_t sem_ref;
    struct nvga_ev_sem sem;
    uint64_t base;          /* semaphore value that the word `start` stands for                                    */
    uint32_t start;
    uint32_t waiters;       /* enableStampInterrupt - disableStampInterrupt                                       */
    uint64_t pending;       /* highest value put in an event; nothing pending while pending <= seen               */
    uint64_t seen;          /* the semaphore's value at the last pump                                             */
    uint64_t given;         /* highest pending value given up after NVGA_EV_ABANDON_NS (the word stands for it)   */
    uint64_t t_pending;     /* when the oldest unreached pending value was set (abandon clock)                    */
    uint64_t t_idle;        /* when it last had something pending or a waiter (unbind clock)                      */
    uint32_t arming;        /* a pump is registering an RM waiter for it: not to be unbound meanwhile             */
    uint32_t armed;         /* an RM waiter for armed_value is registered (until seen reaches it)                 */
    uint64_t armed_value;
};

struct nvga_ev_stats {
    uint64_t binds, unbinds, pairs, merged, reached, refused_far, refused_full, refused_slots;
    uint64_t advanced, abandoned, arms, arm_failed, pumps, writes_refused;
};

struct nvga_ev {
    volatile uint32_t *words;   /* the family's stamp memory: stamp i is words[i]                                   */
    uint32_t nwords;
    struct nvga_ev_slot slot[NVGA_EV_STAMPS];
    struct nvga_ev_stats st;
};

/* What the caller does after nvga_ev_unbind / nvga_ev_pump: give a reference back, take an RM waiter back. */
struct nvga_ev_release {
    uint32_t sem_ref;
    uint32_t disarm;          /* 1: an RM waiter for value may still be registered: disarm it before the unref        */
    uint64_t value;
};
struct nvga_ev_arm {
    uint32_t stamp, sem_ref;
    uint64_t value;
};

/* The semaphore's value, as the RM backend reads it (64-bit, or 32-bit with the max-submitted word). */
uint64_t nvga_ev_sem_value(const struct nvga_ev_sem *s);

void     nvga_ev_init(struct nvga_ev *ev, volatile uint32_t *words, uint32_t nwords);
static inline int nvga_ev_is_mirror(uint32_t stamp)
{
    return stamp >= NVGA_EV_FIRST && stamp < NVGA_EV_NUM_STAMPS;
}

/* The mirror stamp of sem_ref, bound now if it has none. *newly 1: the mirror took the caller's new reference (the
 * caller retains sem_ref for it and gives it back on the matching nvga_ev_release); 0: it already had one. now: the
 * semaphore's value (nvga_ev_sem_value of sem). NVGA_EV_LIMIT when every mirror is bound. */
uint32_t nvga_ev_bind(struct nvga_ev *ev, uint32_t sem_ref, const struct nvga_ev_sem *sem, uint64_t now_ns,
                      uint32_t *stamp, int *newly);

/* The pair that waits for `value` of the stamp's semaphore, and `value` becomes pending. NVGA_EV_LIMIT when value is
 * NVGA_EV_FAR or more past the stamp's base. A value already reached gives a pair that is complete. */
uint32_t nvga_ev_pair(struct nvga_ev *ev, uint32_t stamp, uint64_t value, uint64_t now_ns, uint64_t *pair);

/* Put a pair in an IOAccelEvent: the same stamp keeps the later value; else an empty pair takes it; else a pair that
 * is already complete (by words) is replaced. NVGA_EV_LIMIT when all 8 are other stamps still pending. */
uint32_t nvga_ev_merge(uint64_t event[NVGA_EV_PAIRS], uint64_t pair, const volatile uint32_t *words, uint32_t nwords);
/* 1 when every pair of the event is complete (testEventUnlocked's rule, without the device-terminated escape). */
int      nvga_ev_test(const uint64_t event[NVGA_EV_PAIRS], const volatile uint32_t *words, uint32_t nwords);

/* enableStampInterrupt (+1) and disableStampInterrupt (-1) of a mirror. */
void     nvga_ev_waiter(struct nvga_ev *ev, uint32_t stamp, int delta, uint64_t now_ns);

/* One pass: read every bound semaphore, move its word forward (or give up a pending value past NVGA_EV_ABANDON_NS),
 * rebase the idle ones. advanced[] gets the stamps whose word moved (the caller signalStamp()s them), up to
 * NVGA_EV_STAMPS; returns how many. *busy: 1 while some mirror still has an unreached pending value. */
uint32_t nvga_ev_pump(struct nvga_ev *ev, uint64_t now_ns, uint32_t *advanced, int *busy);

/* Mirrors that have waiters and an unreached pending value with no RM waiter registered for it: marked arming and
 * listed (up to max). The caller registers the waiters without the lock and reports each with nvga_ev_armed. */
uint32_t nvga_ev_want_arm(struct nvga_ev *ev, struct nvga_ev_arm *out, uint32_t max);
void     nvga_ev_armed(struct nvga_ev *ev, uint32_t stamp, uint64_t value, int ok);

/* Mirrors idle for NVGA_EV_IDLE_NS (nothing pending, no waiter, not arming), or every bound mirror when all is 1 (the
 * accelerator stops): unbound, their references listed (up to max). Their words stay where they are. */
uint32_t nvga_ev_unbind(struct nvga_ev *ev, uint64_t now_ns, int all, struct nvga_ev_release *out, uint32_t max);

/* The family asked writeStamp for a stamp: 1 when it may write it (one of its own), 0 for a mirror (counted). */
int      nvga_ev_family_write(struct nvga_ev *ev, uint32_t stamp);

#ifdef __cplusplus
}
#endif

#endif
