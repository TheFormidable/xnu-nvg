// SPDX-License-Identifier: Apache-2.0
// NVGAccelerator P5 (docs/NVGA-A4-superficies.md §12): the family's events over the writers' semaphores, and the
// family's GPU page tables over NVGA's video memory. Mac SDK only (IOKit, threads); the decisions are in plain C and
// host-tested: kext/nvga_event_core.c (host/test_nvga_event.c) and rm/nvga_vamap.c (rm/host/test_nvga_vamap.c).
//
// Events (IOAcceleratorFamily2 487.4.4, 25G342; the addresses are in nvga_event_core.h):
//  - init (slot 35) is NVGA's: the family's own init, then setStampBaseAddress on NVGA's stamp memory, which only a
//    vendor's init calls. Without it the family's stamp address table (event machine +0x28) stays NULL and the first
//    signalStamp or waitForStamp dereferences it. Fails (the family then has no event machine) rather than leave it so.
//  - Stamps [0, 8) stay the family's (writeStamp by the CPU, as in A3m). Stamps [8, 64) mirror the writers' semaphore
//    surfaces (the holds' sem_ref, retained): a hold armed on an IOSurface plane becomes a pair in its resource's
//    gartEvent (slot 78), the event a CPU lock of the IOSurface waits on (deviceCacheControl op 2/4), so the family
//    waits for the real semaphore.
//  - A pump thread moves the mirror words forward as the semaphores move, and wakes the family's waiters with
//    signalStamp (slot 69). It sleeps on NVGA's RM wake-up (rm->gen: the holds' REGISTER_WAITER callbacks, nvgace=1),
//    with a 16 ms backstop when callbacks are on and 1 ms polling when they are off, only while a value is pending.
//
// LOCKS. finishEvent waits for a stamp with the family's lock held (IOGraphicsAccelerator2 +0x88; waitForStamp
// 0x14b77954 sleeps 1 s at a time without letting it go). So the pump must move the words WITHOUT the family's lock
// and must never call anything of NVGA's that takes it (fam_lock, a4_*, cache_*, present_*): it would wait for a
// thread that waits for the pump. The pump takes only g_ev.lock, and calls signalStamp, nvga_rm_sem_arm and
// nvga_ev_* only. Order: the family's lock, then g_ev.lock; nothing is called with g_ev.lock held that takes another
// lock (signalStamp and the RM run after it is let go), because waitForStamp calls enableStampInterrupt (which takes
// g_ev.lock) with the event machine's own lock held.
//
// Memory maps: commitIntoGPUPageTable (slot 46) maps an IOSurface plane's video memory (NVGAVidMemory) at the map's
// GPU address in NVGA's RM VA space (rm/nvga_vamap.c); system memory and memory without a plane are refused, counted.
#include "NVGAccelerator.h"
#include <IOKit/IOLib.h>
#include <IOKit/IOLocks.h>
#include <kern/clock.h>
#include <kern/thread.h>
#include <kern/sched_prim.h>
#include <libkern/c++/OSDictionary.h>
#include <libkern/c++/OSNumber.h>
#include "nvga_abi.h"
#include "nvga_core.h"
#include "nvga_rm.h"
#include "nvga_event_core.h"

static_assert(NVGA_EV_ABANDON_NS == NVGA_PO_UNLOCKED_WAIT_NS,
              "a mirror gives a value up when the page-off gives its hold up (nvga_event_core.h)");
static_assert(NVGA_EV_ABANDON_NS < NVGA_EV_FAMILY_HANG_NS, "and well before the family takes the wait for a GPU hang");

// IOAccelEventMachine2 (25G342): the stamp address table setStampBaseAddress builds (0x14b778be)
#define EM_STAMP_TABLE 0x28
// IOAccelMemoryMap (25G342, 0x118 bytes): its memory, flags, and the flag of a reserved (user-chosen) address
#define MAP_MEMORY     0x18
#define MAP_FLAGS      0x10
#define MAP_RESERVED   0x4000u   // reserveGPUVirtualAddress (0x14bb75ae): length in +0xc8, slot 50

#define PUMP_POLL_NS     (1000ull * 1000)          // no RM callbacks (nvgace off): poll while a value is pending
#define PUMP_BACKSTOP_NS (16ull * 1000 * 1000)     // callbacks on: a missed wake-up costs at most this
#define PUMP_IDLE_NS     (1000ull * 1000 * 1000)   // nothing pending: woken by a hold or a family waiter

namespace {
struct ev_stats {
    uint64_t holds_seen, holds_merged, merge_full, bind_failed, retain_failed, no_resource, no_event_machine;
    uint64_t signals, pump_passes, pump_failed;
    uint64_t commits, commit_sys, commit_no_plane, commit_failed, releases, updates, remaps;
};
struct ev_state {
    IOLock *lock;                 // g_ev's own lock: never the family's (see LOCKS above)
    struct nvga_ev ev;            // the mirrors (nvga_event_core.h), under lock
    NVGAEventMachine *em;         // the family's event machine, not retained: its free() clears it, after the pump
                                  // is out of signalStamp (signalling)
    uint32_t signalling;
    // the pump
    struct nvga_rm *rm;           // NVGA's RM while the pump runs (set under the family's lock, before the pump)
    bool pump_started, pump_done, stop;
    uint32_t kicked;
    // the memory maps: under the family's lock
    struct nvga_vamap va;
    struct ev_stats st;
    uint64_t published;
};
ev_state g_ev;
struct nvga_ev_release g_rel[NVGA_EV_STAMPS];   // ev_gc's list: under the family's lock
}

static uint64_t now_ns()
{
    uint64_t ns;
    absolutetime_to_nanoseconds(mach_absolute_time(), &ns);
    return ns;
}

static bool ev_lock_ready()
{
    if (__atomic_load_n(&g_ev.lock, __ATOMIC_ACQUIRE))
        return true;
    IOLock *l = IOLockAlloc();
    if (!l)
        return false;
    IOLock *none = nullptr;
    if (!__atomic_compare_exchange_n(&g_ev.lock, &none, l, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
        IOLockFree(l);
    return true;
}

static struct nvga_plane *core_plane(struct nvga *g, uint32_t id, uint32_t plane)
{
    if (!g || !id)
        return nullptr;
    for (uint32_t i = 0; i < g->nplanes; i++)
        if (g->planes[i].surface == id && g->planes[i].plane == plane)
            return &g->planes[i];
    return nullptr;
}

static void kick(struct nvga_rm *rm)
{
    // the pump sleeps on rm->gen, the RM callbacks' wake-up: another sleeper there (nvga_rm_wait) re-checks and sleeps
    if (rm)
        thread_wakeup_prim((event_t) &rm->gen, FALSE, THREAD_AWAKENED);
}

// ---- the pump: NEVER the family's lock ----

static void pump_main(void *, wait_result_t)
{
    static uint32_t adv[NVGA_EV_STAMPS];   // one pump
    static struct nvga_ev_arm arms[8];
    IOLockLock(g_ev.lock);
    struct nvga_rm *rm = g_ev.rm;
    while (!g_ev.stop) {
        const uint32_t gen = __atomic_load_n(&rm->gen, __ATOMIC_ACQUIRE);
        g_ev.kicked = 0;
        int busy = 0;
        const uint32_t n = nvga_ev_pump(&g_ev.ev, now_ns(), adv, &busy);
        const bool callbacks = __atomic_load_n(&rm->sem_wakeups, __ATOMIC_RELAXED) != 0;
        const uint32_t na = callbacks ? nvga_ev_want_arm(&g_ev.ev, arms, 8) : 0;
        NVGAEventMachine *em = n ? g_ev.em : nullptr;
        if (em)
            g_ev.signalling++;
        g_ev.st.pump_passes++;
        IOLockUnlock(g_ev.lock);

        bool all_armed = true;
        for (uint32_t k = 0; k < na; k++) {
            // a REGISTER_WAITER on the writer's semaphore (its callback bumps rm->gen and wakes this thread); the entry
            // is the mirror's own reference, and nvga_ev_want_arm marked it arming so that no unbind takes it meanwhile
            const uint32_t st = nvga_rm_sem_arm(rm, arms[k].sem_ref, arms[k].value);
            IOLockLock(g_ev.lock);
            nvga_ev_armed(&g_ev.ev, arms[k].stamp, arms[k].value, st == 0);
            IOLockUnlock(g_ev.lock);
            if (st != 0)
                all_armed = false;
        }
        if (em)
            for (uint32_t i = 0; i < n; i++)
                em->signalStamp((int) adv[i], 0);   // wakes waitForStamp; the family's lock is not taken here

        IOLockLock(g_ev.lock);
        if (em) {
            g_ev.st.signals += n;
            if (--g_ev.signalling == 0)
                IOLockWakeup(g_ev.lock, &g_ev.signalling, false);
        }
        if (g_ev.stop)
            break;
        if (n || g_ev.kicked || __atomic_load_n(&rm->gen, __ATOMIC_ACQUIRE) != gen)
            continue;   // something moved: look again now
        const uint64_t ns = !busy ? PUMP_IDLE_NS : callbacks && all_armed ? PUMP_BACKSTOP_NS : PUMP_POLL_NS;
        uint64_t deadline;
        nanoseconds_to_absolutetime(ns, &deadline);
        deadline += mach_absolute_time();
        IOLockSleepDeadline(g_ev.lock, (event_t) &rm->gen, deadline, THREAD_UNINT);
    }
    g_ev.pump_done = true;
    IOLockWakeup(g_ev.lock, &g_ev.pump_done, false);
    IOLockUnlock(g_ev.lock);
    thread_terminate(current_thread());
}

// Under the family's lock.
static bool pump_start(struct nvga_rm *rm)
{
    IOLockLock(g_ev.lock);
    if (g_ev.pump_started || g_ev.stop) {
        const bool ok = g_ev.pump_started && !g_ev.stop;
        IOLockUnlock(g_ev.lock);
        return ok;
    }
    g_ev.rm = rm;
    g_ev.pump_started = true;
    g_ev.pump_done = false;
    IOLockUnlock(g_ev.lock);
    thread_t t = nullptr;
    if (kernel_thread_start(pump_main, nullptr, &t) != KERN_SUCCESS) {
        IOLockLock(g_ev.lock);
        g_ev.pump_started = false;
        g_ev.rm = nullptr;
        g_ev.st.pump_failed++;
        IOLockUnlock(g_ev.lock);
        IOLog("NVGA: P5: no se pudo crear el hilo de eventos\n");
        return false;
    }
    thread_deallocate(t);
    return true;
}

// Under the family's lock: idle mirrors (or all of them) unbound; their RM waiters taken back and references given back.
static void ev_gc(struct nvga_rm *rm, bool all)
{
    IOLockLock(g_ev.lock);
    const uint32_t n = nvga_ev_unbind(&g_ev.ev, now_ns(), all ? 1 : 0, g_rel, NVGA_EV_STAMPS);
    IOLockUnlock(g_ev.lock);
    for (uint32_t i = 0; i < n; i++) {
        if (g_rel[i].disarm)
            nvga_rm_sem_disarm(rm, g_rel[i].sem_ref, g_rel[i].value);
        nvga_rm_sem_unref(rm, g_rel[i].sem_ref);
    }
}

// ---- the family's event machine ----

nvga_ret_t NVGAEventMachine::init(IOGraphicsAccelerator2 *fam, unsigned int timeout, int num)   // slot 35
{
    NVGA_SLOT("NVGAEventMachine::init");
    NVGAccelerator *a = OSDynamicCast(NVGAccelerator, fam);
    unsigned int words = 0;
    if (!a || num < (int) NVGA_EV_NUM_STAMPS || !ev_lock_ready())
        return 0;   // NVGA's populateAccelConfig asks for NVGA_EV_NUM_STAMPS (IOAccelConfig+0x18)
    nvgak::stamp_memory(a, &words);
    if (!a->stamp_base || words < (unsigned int) num) {
        IOLog("NVGA: P5: sin memoria de sellos (%u palabras para %d sellos): sin máquina de eventos\n", words, num);
        return 0;
    }
    if (!IOAccelEventMachineFast2::init(fam, timeout, num))
        return 0;
    // As a vendor's init: the family's stamp address table over NVGA's stamp memory (getStampOffset(i) = 4 i). The
    // family allocates the table itself (num x 8 bytes, a blocking allocation) and fills it in the same call.
    setStampBaseAddress(a->stamp_base);
    if (!*(void *volatile *) ((uint8_t *) this + EM_STAMP_TABLE)) {
        IOLog("NVGA: P5: la familia no creó la tabla de sellos: sin máquina de eventos\n");
        return 0;
    }
    IOLockLock(g_ev.lock);
    if (!g_ev.pump_started)
        nvga_ev_init(&g_ev.ev, a->stamp_base, (uint32_t) num);
    g_ev.em = this;
    IOLockUnlock(g_ev.lock);
    return 1;
}

void NVGAEventMachine::free()   // slot 18
{
    if (g_ev.lock) {
        IOLockLock(g_ev.lock);
        if (g_ev.em == this) {
            g_ev.em = nullptr;   // no new signalStamp on it; wait for the pump's pass that may still be in one
            while (g_ev.signalling)
                IOLockSleep(g_ev.lock, &g_ev.signalling, THREAD_UNINT);
        }
        IOLockUnlock(g_ev.lock);
    }
    IOAccelEventMachineFast2::free();
}

// The family's own enable/disable are empty (0x14b7830c, 0x14b78312): for a mirror they count its waiters, so that
// the pump arms an RM waiter only for a value someone waits on.
nvga_ret_t NVGAEventMachine::enableStampInterrupt(int stamp)   // slot 72
{
    NVGA_SLOT("NVGAEventMachine::enableStampInterrupt");
    if (!nvga_ev_is_mirror((uint32_t) stamp) || !g_ev.lock)
        return 0;
    IOLockLock(g_ev.lock);
    nvga_ev_waiter(&g_ev.ev, (uint32_t) stamp, +1, now_ns());
    g_ev.kicked = 1;
    struct nvga_rm *rm = g_ev.rm;
    IOLockUnlock(g_ev.lock);
    kick(rm);
    return 0;
}

nvga_ret_t NVGAEventMachine::disableStampInterrupt(int stamp)   // slot 73
{
    NVGA_SLOT("NVGAEventMachine::disableStampInterrupt");
    if (!nvga_ev_is_mirror((uint32_t) stamp) || !g_ev.lock)
        return 0;
    IOLockLock(g_ev.lock);
    nvga_ev_waiter(&g_ev.ev, (uint32_t) stamp, -1, now_ns());
    IOLockUnlock(g_ev.lock);
    return 0;
}

// The stamp of a family event, written by the CPU. That is right only because no family channel carries GPU work
// (the family has no work of NVGA's to wait for). A mirror stamp is never the family's to write: refused, counted.
nvga_ret_t NVGAEventMachine::writeStamp(int index, vendevtCommandRec*, unsigned int value)   // slot 84
{
    NVGA_SLOT("NVGAEventMachine::writeStamp");
    NVGAccelerator *a = nvgak::accelerator();
    if (!a || !a->stamp_base || index < 0 || (uint32_t) index >= a->stamp_count)
        return 0;
    if (g_ev.lock && nvga_ev_is_mirror((uint32_t) index)) {
        IOLockLock(g_ev.lock);
        const int mine = nvga_ev_family_write(&g_ev.ev, (uint32_t) index);
        IOLockUnlock(g_ev.lock);
        if (!mine) {
            NVGA_NOT_YET("NVGAEventMachine::writeStamp refused (a mirror stamp)");
            return 0;
        }
    }
    a->stamp_base[index] = value;
    return 0;
}

nvga_ret_t NVGAEventMachine::prepareBarrier(vendevtBarrierRec*)   // slot 85
{
    NVGA_SLOT("NVGAEventMachine::prepareBarrier");   // no GPU work of the family's to order
    return 0;
}

nvga_ret_t NVGAEventMachine::completeBarrier(vendevtBarrierRec*)   // slot 86
{
    NVGA_SLOT("NVGAEventMachine::completeBarrier");   // no GPU work of the family's to order
    return 0;
}

nvga_ret_t NVGAEventMachine::writeBarrierElement(vendevtBarrierRec*, int, unsigned int)   // slot 87
{
    NVGA_SLOT("NVGAEventMachine::writeBarrierElement");   // no GPU work of the family's to order
    return 0;
}

// ---- holds into the family's events (nvga_surf.cpp, NVGA_SEL_HOLD; under the family's lock) ----

void nvgak::ev_hold_armed(NVGAccelerator *a, uint32_t id, uint32_t plane, NVGAResource *res)
{
    struct nvga *g = nvgak::a4_core(a);
    struct nvga_rm *rm = nvgak::a4_rm(a);
    if (!g || !rm || !g_ev.lock)
        return;
    ev_gc(rm, false);
    struct nvga_plane *p = core_plane(g, id, plane);
    if (!p)
        return;
    IOLockLock(g_ev.lock);
    const bool have_em = g_ev.em != nullptr;
    if (!have_em)
        g_ev.st.no_event_machine++;
    else if (!res)
        g_ev.st.no_resource++;   // a plane no device cache of NVGA's owns: no family event waits on it
    IOLockUnlock(g_ev.lock);
    if (!have_em || !res || !pump_start(rm))
        return;
    uint64_t *event = (uint64_t *) (uintptr_t) res->gartEvent();
    if (!event)
        return;
    const uint64_t now = now_ns();
    for (uint32_t k = 0; k < NVGA_MAX_HOLDS; k++) {
        const struct nvga_hold *h = &p->holds[k];
        if (!h->id || !h->armed || !h->sem_ref)
            continue;
        // the mirror's own reference: taken first, given back at once when the mirror already holds one
        if (nvga_rm_sem_retain(rm, h->sem_ref) != 0) {
            IOLockLock(g_ev.lock);
            g_ev.st.retain_failed++;
            IOLockUnlock(g_ev.lock);
            continue;
        }
        const struct nvga_rm_sem *e = &rm->sem[h->sem_ref - 1];
        const struct nvga_ev_sem sem = { e->map, e->max_map, e->off, e->max_off };
        uint32_t stamp = 0;
        int newly = 0;
        uint64_t pair = 0;
        IOLockLock(g_ev.lock);
        g_ev.st.holds_seen++;
        uint32_t st = nvga_ev_bind(&g_ev.ev, h->sem_ref, &sem, now, &stamp, &newly);
        if (st == NVGA_EV_OK)
            st = nvga_ev_pair(&g_ev.ev, stamp, h->value, now, &pair);
        if (st == NVGA_EV_OK)
            st = nvga_ev_merge(event, pair, g_ev.ev.words, g_ev.ev.nwords);
        if (st == NVGA_EV_OK)
            g_ev.st.holds_merged++;
        else if (pair)
            g_ev.st.merge_full++;   // the event already waits on 8 other stamps: the family's CPU lock does not wait
        else
            g_ev.st.bind_failed++;
        g_ev.kicked = 1;
        IOLockUnlock(g_ev.lock);
        if (!newly)
            nvga_rm_sem_unref(rm, h->sem_ref);
    }
    kick(rm);
}

// ---- the family's GPU page tables ----

// The family's lock for a slot it may call with or without it.
static bool map_lock(NVGAccelerator *a, bool *took)
{
    *took = false;
    if (nvgak::fam_held())
        return true;
    if (!a || !nvgak::fam_lock(a))
        return false;
    *took = true;
    return true;
}

enum map_why { MAP_OK = 0, MAP_SYS = 1, MAP_NO_PLANE = 2, MAP_SIZE = 3 };

// Under the family's lock: what the map stands for, when it is a plane's video memory.
static uint32_t map_target(NVGAccelerator *a, NVGAMemoryMap *m, uint32_t *h, uint64_t *va, uint64_t *bytes)
{
    OSObject *mem = *(OSObject *const volatile *) ((const uint8_t *) m + MAP_MEMORY);
    NVGAVidMemory *vm = OSDynamicCast(NVGAVidMemory, mem);
    if (!vm)
        return MAP_SYS;   // system memory (NVGASysMemory): its RM object is the next step (§12)
    NVGAResource *res = OSDynamicCast(NVGAResource, (OSObject *) vm->nv.res);
    struct nvga_plane *p = res && res->nv.id ? core_plane(nvgak::a4_core(a), res->nv.id, res->nv.plane) : nullptr;
    if (!p || !p->rm_memory || !vm->nv.backed)
        return MAP_NO_PLANE;
    const uint32_t flags = *(const volatile uint32_t *) ((const uint8_t *) m + MAP_FLAGS);
    uint64_t len = (flags & MAP_RESERVED) ? (uint64_t) m->getAssignedGPUVirtualAddressLength() : (uint64_t) m->getLength();
    if (len > UINT64_MAX - 0xfffu) return MAP_SIZE;
    len = (len + 0xfffu) & ~0xfffull;
    if (!len || len > p->vram_bytes)
        return MAP_SIZE;   // more GPU addresses than the plane has memory: refused, never a partial map
    *h = p->rm_memory;
    *va = (uint64_t) m->getGPUVirtualAddress();
    *bytes = len;
    return MAP_OK;
}

nvga_ret_t NVGAMemoryMap::commitIntoGPUPageTable()   // slot 46: true when committed (commit_pte 0x14bb77d0)
{
    // A pipe's framebuffer resource (nvga_present.cpp): the family must map it for the pipe to become active; no GPU
    // work goes through these page tables (A3m §4), so there is no entry to write.
    NVGAVidMemory *fbres = OSDynamicCast(NVGAVidMemory, *(OSObject *const volatile *) ((const uint8_t *) this + MAP_MEMORY));
    if (fbres && fbres->nv.fbres) {
        NVGA_SLOT("NVGAMemoryMap::commitIntoGPUPageTable (framebuffer resource)");
        return 1;
    }
    NVGAccelerator *a = nvgak::accelerator();
    bool took;
    if (!map_lock(a, &took)) {
        NVGA_NOT_YET("NVGAMemoryMap::commitIntoGPUPageTable (no family lock)");
        return 0;
    }
    struct nvga_rm *rm = nvgak::a4_rm(a);
    uint32_t h = 0;
    uint64_t va = 0, bytes = 0;
    const uint32_t why = rm ? map_target(a, this, &h, &va, &bytes) : (uint32_t) MAP_NO_PLANE;
    uint32_t st = why;
    if (why == MAP_OK) {
        if (nv.committed && h == nv.h_memory && va == nv.va && bytes == nv.bytes) {
            if (took) nvgak::fam_unlock(a);
            return 1;
        }
        if (nv.committed && nvga_vamap_unmap(rm, &g_ev.va, nv.h_memory, nv.va) != 0) {
            g_ev.st.commit_failed++;
            if (took) nvgak::fam_unlock(a);
            return 0;
        }
        nv.committed = 0;
        if (!g_ev.va.open && !__atomic_load_n(&g_ev.stop, __ATOMIC_ACQUIRE))
            nvga_vamap_open(&g_ev.va);
        st = nvga_vamap_map(rm, &g_ev.va, h, va, bytes);
        if (st == 0) {
            nv.h_memory = h, nv.va = va, nv.bytes = bytes, nv.committed = 1;
            g_ev.st.commits++;
        } else {
            g_ev.st.commit_failed++;
        }
    } else {
        why == MAP_SYS ? g_ev.st.commit_sys++ : g_ev.st.commit_no_plane++;
    }
    if (took)
        nvgak::fam_unlock(a);
    if (why == MAP_SYS)
        NVGA_NOT_YET("NVGAMemoryMap::commitIntoGPUPageTable refused (system memory)");
    else if (why != MAP_OK)
        NVGA_NOT_YET("NVGAMemoryMap::commitIntoGPUPageTable refused (not a plane's video memory)");
    else if (st)
        NVGA_NOT_YET("NVGAMemoryMap::commitIntoGPUPageTable refused by the RM");
    else
        NVGA_SLOT("NVGAMemoryMap::commitIntoGPUPageTable");
    return st == 0 ? 1 : 0;
}

static void map_release(NVGAMemoryMap *m)
{
    NVGAccelerator *a = nvgak::accelerator();
    bool took;
    if (!m->nv.committed || !map_lock(a, &took))
        return;
    if (struct nvga_rm *rm = nvgak::a4_rm(a))
        nvga_vamap_unmap(rm, &g_ev.va, m->nv.h_memory, m->nv.va);
    m->nv.committed = 0;
    g_ev.st.releases++;
    if (took)
        nvgak::fam_unlock(a);
}

nvga_ret_t NVGAMemoryMap::releaseFromGPUPageTable()   // slot 47 (release_pte 0x14bb7488)
{
    NVGA_SLOT("NVGAMemoryMap::releaseFromGPUPageTable");
    map_release(this);
    return 0;
}

// update_pte (0x14bb7834): after the map's event, when its memory changed (flag 0x400). The mapping follows the plane's
// current video memory: unchanged, nothing; moved, unmapped and mapped again; gone, unmapped.
nvga_ret_t NVGAMemoryMap::updateGPUPageTable()   // slot 48
{
    NVGA_SLOT("NVGAMemoryMap::updateGPUPageTable");
    NVGAccelerator *a = nvgak::accelerator();
    bool took;
    if (!map_lock(a, &took))
        return 0;
    g_ev.st.updates++;
    struct nvga_rm *rm = nvgak::a4_rm(a);
    uint32_t h = 0;
    uint64_t va = 0, bytes = 0;
    const uint32_t why = rm ? map_target(a, this, &h, &va, &bytes) : (uint32_t) MAP_NO_PLANE;
    if (rm && nv.committed && (why != MAP_OK || h != nv.h_memory || va != nv.va || bytes != nv.bytes)) {
        if (nvga_vamap_unmap(rm, &g_ev.va, nv.h_memory, nv.va) != 0) {
            g_ev.st.commit_failed++;
            if (took) nvgak::fam_unlock(a);
            return 0;
        }
        nv.committed = 0;
        if (why == MAP_OK && nvga_vamap_map(rm, &g_ev.va, h, va, bytes) == 0) {
            nv.h_memory = h, nv.va = va, nv.bytes = bytes, nv.committed = 1;
            g_ev.st.remaps++;
        }
    }
    if (took)
        nvgak::fam_unlock(a);
    return 0;
}

void NVGAMemoryMap::free()   // slot 18
{
    map_release(this);
    IOAccelMemoryMap::free();
}

// ---- stop and telemetry ----

void nvgak::ev_stop(NVGAccelerator *a)
{
    if (!g_ev.lock)
        return;
    IOLockLock(g_ev.lock);
    __atomic_store_n(&g_ev.stop, true, __ATOMIC_RELEASE);
    if (g_ev.pump_started) {
        kick(g_ev.rm);
        while (!g_ev.pump_done)
            IOLockSleep(g_ev.lock, &g_ev.pump_done, THREAD_UNINT);
    }
    IOLockUnlock(g_ev.lock);
    if (nvgak::fam_lock(a)) {
        if (struct nvga_rm *rm = nvgak::a4_rm(a)) {
            ev_gc(rm, true);   // the words go to every pending value: no family waiter is left behind
            if (g_ev.va.open)
                nvga_vamap_close(rm, &g_ev.va);   // every mapping goes with its window
        }
        nvgak::fam_unlock(a);
    }
    IOLockLock(g_ev.lock);
    g_ev.rm = nullptr;
    IOLockUnlock(g_ev.lock);
}

static void put(OSDictionary *d, const char *k, uint64_t v)
{
    if (OSNumber *n = OSNumber::withNumber(v, 64)) {
        d->setObject(k, n);
        n->release();
    }
}

// "nvga-events" on the accelerator, from NVGA's publisher timer (nvga_gate.cpp): g_ev.lock only.
void nvgak::ev_publish(NVGAccelerator *a)
{
    if (!g_ev.lock)
        return;
    IOLockLock(g_ev.lock);
    const struct nvga_ev_stats c = g_ev.ev.st;
    const struct ev_stats s = g_ev.st;
    uint32_t bound = 0;
    for (uint32_t i = 0; i < NVGA_EV_STAMPS; i++)
        bound += g_ev.ev.slot[i].state == NVGA_EV_BOUND;
    IOLockUnlock(g_ev.lock);
    const struct nvga_vamap_stats v = g_ev.va.st;   // the family's lock writes it: a torn read only skews a count
    const uint64_t sum = c.binds + c.pairs + c.advanced + c.abandoned + c.writes_refused + c.arms + s.holds_seen +
                         s.commits + s.commit_sys + s.commit_no_plane + s.commit_failed + s.releases + s.updates +
                         v.maps + v.unmaps + v.map_failed + v.window_failed + v.refused + bound + s.pump_failed;
    if (sum == g_ev.published)
        return;
    OSDictionary *d = OSDictionary::withCapacity(40);
    if (!d)
        return;
    put(d, "mirrors-bound", bound);
    put(d, "binds", c.binds), put(d, "unbinds", c.unbinds), put(d, "pairs", c.pairs), put(d, "merged", c.merged);
    put(d, "reached", c.reached), put(d, "advanced", c.advanced), put(d, "abandoned", c.abandoned);
    put(d, "refused-far", c.refused_far), put(d, "refused-full", c.refused_full);
    put(d, "refused-slots", c.refused_slots), put(d, "arms", c.arms), put(d, "arm-failed", c.arm_failed);
    put(d, "pump-passes", s.pump_passes), put(d, "pump-failed", s.pump_failed), put(d, "signals", s.signals);
    put(d, "family-writes-refused", c.writes_refused);
    put(d, "holds-seen", s.holds_seen), put(d, "holds-merged", s.holds_merged), put(d, "merge-full", s.merge_full);
    put(d, "bind-failed", s.bind_failed), put(d, "retain-failed", s.retain_failed);
    put(d, "no-resource", s.no_resource), put(d, "no-event-machine", s.no_event_machine);
    put(d, "map-commits", s.commits), put(d, "map-refused-sysmem", s.commit_sys);
    put(d, "map-refused-no-plane", s.commit_no_plane), put(d, "map-failed", s.commit_failed);
    put(d, "map-releases", s.releases), put(d, "map-updates", s.updates), put(d, "map-remaps", s.remaps);
    put(d, "va-windows", v.windows), put(d, "va-window-failed", v.window_failed), put(d, "va-maps", v.maps);
    put(d, "va-map-failed", v.map_failed), put(d, "va-unmaps", v.unmaps), put(d, "va-unmap-failed", v.unmap_failed);
    put(d, "va-refused", v.refused), put(d, "va-bytes", v.bytes);
    a->setProperty("nvga-events", d);
    d->release();
    g_ev.published = sum;
}
