// SPDX-License-Identifier: GPL-3.0-only
// Provenance: NVGA A8 (2508c38b:docs/historico/diseno/NVGA-A8-sala-limpia.md §12), written from the clean-room specification (spec 09 §2),
// NVIDIA's public open-gpu-kernel-modules control headers from the selected release and NVGA's own code only.
//
// NVGA A8: PerformanceStatistics (spec 09 §2), the kext's side. Mac SDK only, like nvga_gate.cpp: it uses IOKit beyond
// the family layer. What is published and why is nvga_fam_perf_core.c's (host-tested); the RM reads are
// rm/nvga_fam_perf_rm.c's (host-tested against a double of the RM ops); this file runs them and merges the keys.
//
//  - The sampler: a timer on a private work loop, every 250 ms from 5 s after start. Each tick reads the temperature;
//    every 4th (once a second, spec 09 §2.2) also the utilization ring and the VRAM. The RM controls may wait for the
//    GSP firmware, so they never run on the family's work loop and never under the family's lock: the sampler takes
//    that lock only for an instant, to see whether NVGA's own RM client is open yet (nvgak::a4_rm). Until it is, the
//    telemetry opens nothing (no GPU open ahead of NVGA's, which itself waits for the first use of NVGA's user
//    client, nvga_surf.cpp); once it is, the telemetry opens its own client on the same GPU (rm/nvga_fam_perf_rm.h).
//  - The merge: a timer on the accelerator's work loop (spec 09 §2), every 250 ms from 5 s: copy of the family's
//    dictionary (the family replaces it whole every 0.25-2 s), NVGA's keys set or removed, setProperty. It takes only
//    the small lock of the core's state, never waits for the RM, and does not touch the registry when nothing of
//    NVGA's differs from what the dictionary already holds.
//  - Stop (spec 09 §2): every timer cancelled, taken off its work loop (which waits for a read in flight), cancelled
//    again (it may have re-armed itself); then the client is closed, before NVGA's own (a4_stop), and NVGA's keys
//    leave the dictionary.
//
// "nvga-perf" (diagnostics, not read by macOS): the state of the telemetry's RM client, the sensor found, the last
// verdict of each source and the read counts, refreshed once a second.
#include "NVGAccelerator.h"
#include "nvga_fam.h"
#include <IOKit/IOLib.h>
#include <IOKit/IOLocks.h>
#include <IOKit/IOTimerEventSource.h>
#include <IOKit/IOWorkLoop.h>
#include <kern/clock.h>
#include <libkern/c++/OSDictionary.h>
#include <libkern/c++/OSNumber.h>
#include <libkern/c++/OSString.h>
#include <mach/mach_time.h>

extern "C" {
#include "nvga_fam_perf_rm.h"
}

#define NVGA_PERF_KEY "PerformanceStatistics"
#define NVGA_PERF_OPEN_RETRY 16u   // ticks between two tries of a failed open (4 s)

struct nvga_perf {
    NVGAccelerator *a;
    struct nvg_rm_ptrs ptrs;
    uint32_t bus, slot, function;
    IOLock *lock;                    // st only; never held across an RM call or a registry call
    struct nvga_perf_state st;
    struct nvga_perf_rm rm;          // the sampler's alone: its work loop serialises every use
    IOWorkLoop *sample_loop, *merge_loop;
    IOTimerEventSource *sampler, *merger;
    volatile uint32_t stopping;
    uint32_t ticks;
    struct nvga_perf_pace pace;      // slow RM reads pause the sampler, three in a row stop it (nvga_fam_perf_core.h)
    bool pace_logged;
    uint32_t open_logged;            // the last open status logged + 1 (0: none yet)
    uint32_t open_fails;             // failed opens in a row
    uint64_t merges, merges_written;
};

static struct nvga_perf *g_perf;   // one accelerator (nvgak::accelerator())

static uint64_t now_ns(void)
{
    uint64_t ns = 0;
    absolutetime_to_nanoseconds(mach_continuous_time(), &ns);   // spec 09 §2.2: continuous time
    return ns;
}

static void perf_log(void *, const char *what, uint64_t a, uint64_t b)
{
    IOLog("NVGA: perf: %s 0x%llx 0x%llx\n", what, (unsigned long long) a, (unsigned long long) b);
}

static uint64_t perf_now(void *) { return now_ns(); }

// The telemetry's client never pages anything (it holds no video memory): the copy is refused if ever asked.
static uint32_t perf_copy(void *, uint64_t, uint64_t, volatile void *, uint64_t, int) { return 1; }

// ---- "nvga-perf" ----

static void set_num(OSDictionary *d, const char *k, uint64_t v)
{
    if (OSNumber *n = OSNumber::withNumber(v, 64)) {
        d->setObject(k, n);
        n->release();
    }
}

static void set_str(OSDictionary *d, const char *k, const char *v)
{
    if (OSString *s = OSString::withCString(v)) {
        d->setObject(k, s);
        s->release();
    }
}

static void publish_diag(struct nvga_perf *p, const char *rm_state)
{
    struct nvga_perf_state st;
    IOLockLock(p->lock);
    st = p->st;
    IOLockUnlock(p->lock);
    OSDictionary *d = OSDictionary::withCapacity(16);
    if (!d)
        return;
    set_str(d, "rm", rm_state);
    set_num(d, "rm-open-status", p->rm.open_status);
    if (p->rm.sensor_known)
        set_num(d, "thermal-sensor", p->rm.sensor);
    set_num(d, "thermal-discoveries", p->rm.discoveries);
    set_str(d, "temperature", nvga_perf_why_name(st.temp_why));
    set_str(d, "utilization", nvga_perf_why_name(st.util_why));
    set_str(d, "vram", nvga_perf_why_name(st.vram_why));
    set_num(d, "temperature-rm-status", p->rm.temp.status);
    set_num(d, "utilization-rm-status", p->rm.util.status);
    set_num(d, "vram-rm-status", p->rm.fb.status);
    set_num(d, "temperature-reads", st.temp_reads);
    set_num(d, "utilization-reads", st.util_reads);
    set_num(d, "pace-slow-reads", p->pace.slow_reads);
    set_num(d, "pace-skipped", p->pace.skipped);
    set_num(d, "pace-stopped", p->pace.stopped);
    set_num(d, "vram-reads", st.vram_reads);
    set_num(d, "utilization-samples-averaged", st.util_n);
    set_num(d, "merges", p->merges);
    set_num(d, "merges-written", p->merges_written);
    p->a->setProperty("nvga-perf", d);
    d->release();
    nvgak::a4_publish_copy_stats(p->a);
}

// ---- the sampler (private work loop) ----

// Whether NVGA's own RM client is open: the telemetry opens nothing before it.
static bool nvga_rm_is_open(NVGAccelerator *a)
{
    if (!nvgak::fam_lock(a))
        return false;
    const bool open = nvgak::a4_rm(a) != nullptr;
    nvgak::fam_unlock(a);
    return open;
}

static void log_first(int first, const char *what, uint32_t why, uint32_t rm_status)
{
    if (first)
        IOLog("NVGA: perf: %s no se publica: %s (RM 0x%x); se registra solo el primer fallo seguido\n", what,
              nvga_perf_why_name(why), rm_status);
}

static void perf_sample(OSObject *, IOTimerEventSource *t)
{
    struct nvga_perf *p = __atomic_load_n(&g_perf, __ATOMIC_ACQUIRE);
    if (!p || __atomic_load_n(&p->stopping, __ATOMIC_ACQUIRE))
        return;
    // as the reference driver: telemetry is optional, a GPU asleep is skipped rather than waited for
    if (p->ptrs.pm_enter) {
        if (!p->ptrs.pm_enter(0)) {
            t->setTimeoutMS(1000);
            return;
        }
        p->ptrs.pm_leave();
    }
    if (!p->rm.open) {
        const char *state = p->open_fails ? "open-failed" : "waiting-for-nvga-rm";
        // after a failed open, one more try every NVGA_PERF_OPEN_RETRY ticks, and only the first one logs the RM's
        // own messages
        if ((!p->open_fails || p->ticks % NVGA_PERF_OPEN_RETRY == 0) && nvga_rm_is_open(p->a)) {
            struct nvga_rm_sys sys = { nullptr, perf_copy, p->open_fails ? nullptr : perf_log, perf_now, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr };
            const uint32_t st = nvga_perf_rm_open(&p->rm, &p->ptrs, p->bus, p->slot, p->function, &sys);
            if (p->open_logged != st + 1) {
                IOLog("NVGA: perf: cliente RM de telemetría %s (0x%x)\n", st ? "no abierto" : "abierto", st);
                p->open_logged = st + 1;
            }
            p->open_fails = p->rm.open ? 0 : p->open_fails + 1;
            if (p->rm.open)
                p->rm.rm.sys.log = perf_log;   // a retry opened quietly: the reads log again
            state = p->rm.open ? "open" : "open-failed";
        }
        if (!p->rm.open) {
            IOLockLock(p->lock);
            nvga_perf_forget(&p->st, NVGA_PERF_NOT_OPEN);
            IOLockUnlock(p->lock);
            if ((p->ticks++ % NVGA_PERF_UTIL_EVERY) == 0)
                publish_diag(p, state);
            if (!__atomic_load_n(&p->stopping, __ATOMIC_ACQUIRE))
                t->setTimeoutMS(NVGA_PERF_SAMPLE_MS);
            return;
        }
        p->ticks = 0;
    }
    // a firmware that stopped answering must not keep the RM's locks every 250 ms: paused or stopped, no read (the keys
    // already published age out; none is invented)
    if (!nvga_perf_pace_due(&p->pace, now_ns())) {
        p->ticks++;
        if (p->pace.stopped && !p->pace_logged) {
            p->pace_logged = true;
            IOLog("NVGA: perf: %llu lecturas lentas seguidas del RM: telemetría parada hasta el reinicio\n",
                  (unsigned long long) p->pace.slow_reads);
        }
        if (!__atomic_load_n(&p->stopping, __ATOMIC_ACQUIRE) && !p->pace.stopped)
            t->setTimeoutMS(NVGA_PERF_SAMPLE_MS);
        return;
    }
    // the RM reads: no lock held
    const uint64_t t0 = now_ns();
    const uint32_t tv = nvga_perf_rm_read_temp(&p->rm);
    const bool full = (p->ticks++ % NVGA_PERF_UTIL_EVERY) == 0;
    if (full) {
        nvga_perf_rm_read_util(&p->rm);
        nvga_perf_rm_read_fb(&p->rm);
    }
    const uint64_t now = now_ns();
    if (nvga_perf_pace_after(&p->pace, t0, now))
        IOLog("NVGA: perf: lectura lenta del RM (%llu ms): pausa de %llu s (%u seguidas)\n",
              (unsigned long long) ((now - t0) / 1000000ull), (unsigned long long) (NVGA_PERF_BACKOFF_NS / 1000000000ull),
              p->pace.slow_in_row);
    int lt = 0, lu = 0, lf = 0;
    uint32_t vt = tv, vu = NVGA_PERF_OK, vf = NVGA_PERF_OK;
    IOLockLock(p->lock);
    if (tv == NVGA_PERF_OK)
        vt = nvga_perf_take_temp(&p->st, &p->rm.temp, p->rm.sensor, &lt);
    else
        nvga_perf_temp_fail(&p->st, tv, &lt);
    if (full) {
        vu = nvga_perf_take_util(&p->st, &p->rm.util, now, &lu);
        vf = nvga_perf_take_fb(&p->st, &p->rm.fb, &lf);
    }
    IOLockUnlock(p->lock);
    // As the reference driver's NVRM: the card's memory on its PCI device, which is where System Information reads it (without it,
    // it shows the framebuffer's aperture: "7 MB").
    if (full && vf == NVGA_PERF_OK) {
        IOService *pci = p->a->getProvider();
        const uint64_t kib = p->rm.fb.kib[NVGA_PERF_FB_TOTAL];
        if (pci && !pci->getProperty("VRAM,totalsize")) {
            pci->setProperty("VRAM,totalsize", kib << 10, 64);
            pci->setProperty("VRAM,totalMB", kib >> 10, 32);
        }
    }
    log_first(lt, "Temperature(C)", vt, tv == NVGA_PERF_OK ? p->rm.temp.status : p->rm.info.status);
    log_first(lu, "la utilización", vu, p->rm.util.status);
    if (lu && vu == NVGA_PERF_BAD_RING)   // 0.6.2 (21st K1): what the RM answered, to fix the ring's reading
        IOLog("NVGA: perf: utilización del RM: tracker %u, count %u (ring %u)\n", p->rm.util.tracker, p->rm.util.count,
              NVGA_PERF_RING);
    log_first(lf, "la VRAM", vf, p->rm.fb.status);
    if (full)
        publish_diag(p, "open");
    if (!__atomic_load_n(&p->stopping, __ATOMIC_ACQUIRE))
        t->setTimeoutMS(NVGA_PERF_SAMPLE_MS);
}

// ---- the merge (the accelerator's work loop) ----

static bool same_number(OSObject *o, const struct nvga_perf_kv *kv)
{
    OSNumber *n = OSDynamicCast(OSNumber, o);
    return n && n->unsigned64BitValue() == kv->value && n->numberOfBits() == kv->bits;
}

// Spec 09 §2: copy of the family's dictionary (or a new one), NVGA's keys set or removed, setProperty. Nothing is
// written when the dictionary already says what NVGA would.
static void merge(struct nvga_perf *p, const struct nvga_perf_kv *kv)
{
    OSObject *cur = p->a->copyProperty(NVGA_PERF_KEY);
    OSDictionary *d = OSDynamicCast(OSDictionary, cur);
    bool differs = false, any = false;
    for (uint32_t k = 0; k < NVGA_PERF_KEYS; k++) {
        OSObject *o = d ? d->getObject(kv[k].key) : nullptr;
        any |= kv[k].present != 0;
        differs |= kv[k].present ? !same_number(o, &kv[k]) : o != nullptr;
    }
    p->merges++;
    if (!differs || (!d && !any)) {
        if (cur)
            cur->release();
        return;
    }
    OSDictionary *n = d ? OSDynamicCast(OSDictionary, d->copyCollection()) : OSDictionary::withCapacity(8);
    if (cur)
        cur->release();
    if (!n)
        return;
    for (uint32_t k = 0; k < NVGA_PERF_KEYS; k++) {
        if (!kv[k].present) {
            n->removeObject(kv[k].key);
            continue;
        }
        if (OSNumber *num = OSNumber::withNumber((unsigned long long) kv[k].value, kv[k].bits)) {
            n->setObject(kv[k].key, num);
            num->release();
        }
    }
    p->a->setProperty(NVGA_PERF_KEY, n);
    n->release();
    p->merges_written++;
}

static void perf_merge(OSObject *, IOTimerEventSource *t)
{
    struct nvga_perf *p = __atomic_load_n(&g_perf, __ATOMIC_ACQUIRE);
    if (!p || __atomic_load_n(&p->stopping, __ATOMIC_ACQUIRE))
        return;
    struct nvga_perf_kv kv[NVGA_PERF_KEYS];
    IOLockLock(p->lock);
    nvga_perf_keys(&p->st, now_ns(), kv);
    IOLockUnlock(p->lock);
    merge(p, kv);
    if (!__atomic_load_n(&p->stopping, __ATOMIC_ACQUIRE))
        t->setTimeoutMS(NVGA_PERF_MERGE_MS);
}

// ---- start and stop ----

static IOTimerEventSource *add_timer(NVGAccelerator *a, IOWorkLoop *wl, IOTimerEventSource::Action act)
{
    IOTimerEventSource *t = wl ? IOTimerEventSource::timerEventSource(a, act) : nullptr;
    if (t && wl->addEventSource(t) != kIOReturnSuccess) {
        t->release();
        t = nullptr;
    }
    if (t)
        t->setTimeoutMS(NVGA_PERF_FIRST_MS);
    return t;
}

static void drop_timer(IOWorkLoop *wl, IOTimerEventSource *t)
{
    if (!t)
        return;
    t->cancelTimeout();
    wl->removeEventSource(t);   // takes the work loop's gate: waits for a read or a merge in flight
    t->cancelTimeout();         // it may have re-armed itself before it saw `stopping`
    t->release();
}

void nvgak::perf_start(NVGAccelerator *a, const struct nvg_rm_ptrs *ptrs, uint32_t bus, uint32_t slot,
                       uint32_t function)
{
    if (__atomic_load_n(&g_perf, __ATOMIC_ACQUIRE))
        return;
    struct nvga_perf *p = (struct nvga_perf *) IOMallocZero(sizeof(*p));
    if (!p) {
        IOLog("NVGA: perf: sin memoria; PerformanceStatistics sin claves de NVGA\n");
        return;
    }
    p->a = a;
    p->ptrs = *ptrs;
    p->bus = bus, p->slot = slot, p->function = function;
    p->lock = IOLockAlloc();
    nvga_perf_init(&p->st);
    nvga_perf_pace_init(&p->pace);
    p->sample_loop = IOWorkLoop::workLoop();
    // spec 09 §2: the merge runs on the accelerator's work loop; a private one if it has none
    p->merge_loop = a->getWorkLoop();
    if (p->merge_loop)
        p->merge_loop->retain();
    else
        p->merge_loop = IOWorkLoop::workLoop();
    if (!p->lock || !p->sample_loop || !p->merge_loop) {
        IOLog("NVGA: perf: no se pudo crear el lock o los work loops\n");
        if (p->sample_loop)
            p->sample_loop->release();
        if (p->merge_loop)
            p->merge_loop->release();
        if (p->lock)
            IOLockFree(p->lock);
        IOFree(p, sizeof(*p));
        return;
    }
    __atomic_store_n(&g_perf, p, __ATOMIC_RELEASE);
    p->sampler = add_timer(a, p->sample_loop, perf_sample);
    p->merger = add_timer(a, p->merge_loop, perf_merge);
    if (!p->sampler || !p->merger)
        IOLog("NVGA: perf: temporizadores %s/%s; sin ellos no hay claves de NVGA\n", p->sampler ? "sí" : "no",
              p->merger ? "sí" : "no");
    publish_diag(p, "waiting-for-nvga-rm");
}

void nvgak::perf_stop(NVGAccelerator *a)
{
    struct nvga_perf *p = __atomic_load_n(&g_perf, __ATOMIC_ACQUIRE);
    if (!p || p->a != a)
        return;
    __atomic_store_n(&p->stopping, 1u, __ATOMIC_RELEASE);
    drop_timer(p->merge_loop, p->merger);
    drop_timer(p->sample_loop, p->sampler);
    p->merger = p->sampler = nullptr;
    p->merge_loop->release();
    p->sample_loop->release();
    __atomic_store_n(&g_perf, (struct nvga_perf *) nullptr, __ATOMIC_RELEASE);
    // no read in flight any more: the telemetry's client goes before NVGA's (a4_stop)
    nvga_perf_rm_close(&p->rm);
    nvga_perf_forget(&p->st, NVGA_PERF_NOT_OPEN);
    struct nvga_perf_kv kv[NVGA_PERF_KEYS];
    nvga_perf_keys(&p->st, now_ns(), kv);
    merge(p, kv);   // NVGA's keys leave the dictionary
    a->removeProperty("nvga-perf");
    IOLockFree(p->lock);
    IOFree(p, sizeof(*p));
}
