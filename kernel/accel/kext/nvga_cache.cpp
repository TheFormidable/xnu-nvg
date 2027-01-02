// SPDX-License-Identifier: GPL-3.0-only
// NVGAccelerator A4, increment 2b (2508c38b:docs/historico/diseno/NVGA-A4-superficies.md §9): NVGA as the device cache of an IOSurface. Mac SDK
// only, like nvga_surf.cpp. Read in the 25G342 kernel collections (§9 has the addresses):
//
//  - IOGraphicsAccelerator2::deviceCacheForIOSurface(surface, plane) makes, on first use, the IOSurface's device cache
//    for this accelerator and plane, and its resource: newResource (NVGAResource, type 0xc0), slot 62 for the video
//    memory size, then allocMemory, which makes NVGAVidMemory and calls its allocPhysical. NVGA binds the resource to
//    the core plane there: from then on the resource owns the plane's life (its free drops the plane).
//  - IOSurface pages off only its current device cache on a CPU lock (lockSurface -> synchronize_device_caches ->
//    deviceCacheControl op 0, with the family's lock held), and only when the resource's validity words say the video
//    memory is newer (requirePageoff). NVGA keeps those words after the core's state and makes its cache current
//    (IOSurfaceDeviceCache::setCurrent) after each grant, export and dirty mark.
//  - The family never pages the cache on after a CPU write (pageonIfNeeded is reached from load, lockForCPUAccess and
//    pageoffInLinear only). NVGA sees a CPU write by the IOSurface's own counters (shared page +0xc, +0x10) and pages
//    on at the next grant or export: a reader that imported earlier must grant again when IOSurfaceGetSeed changes.
//  - The page-off waits for the plane's holds (nvga_cache_model.h): with the family's lock let go for 2 s at most when
//    the thread holds it at one level and NVGA did not pin it, or with it held for 100 ms; then it copies by the core
//    (nvga_cpu_pageoff), forced and counted if the bound ran out.
// The family's lock is not recursive: every slot here takes it only when this thread does not hold it already
// (acceleratorDidLock/WillUnlock, slots 266/267, record the owner). Every path is counted in nvga-slots.
#include "NVGAccelerator.h"
#include "nvga_lock_owner.h"
#include <IOKit/IOLib.h>
#include <IOKit/graphics/IOFramebuffer.h>
#include <kern/clock.h>
#include <kern/thread.h>

extern "C" {
#include "nvga_abi.h"
#include "nvga_core.h"
}

// Exported (N_EXT) by IOAcceleratorFamily2 and com.apple.iokit.IOSurface on 25G342, declared by no SDK header.
extern "C" {
OSObject *nvga_fam_device_cache(void *accel, OSObject *surf, uint32_t plane)
    __asm__("__ZN22IOGraphicsAccelerator223deviceCacheForIOSurfaceEP9IOSurfacej");
void nvga_ios_cache_set_current(OSObject *cache) __asm__("__ZN20IOSurfaceDeviceCache10setCurrentEv");
}

// Fields read in the 25G342 KCs (§9). IOAccelResource2: the validity words, their count, the type, the device cache.
#define RES_WORDS   0x30    // uint16_t *: w[i] system memory current, w[i + 6] video memory current
#define RES_NWORDS  0xac    // uint8_t
#define RES_TYPE    0x14    // uint8_t: 0xc0 for an IOSurface device cache
#define RES_CACHE   0xe0    // IOSurfaceDeviceCache *
#define RES_MEMORY  0x88    // IOAccelMemory *: what allocMemory made (NVGAVidMemory for a device cache), KDK 25G342
#define MEM_FLAGS   0x0c    // IOAccelMemory flags: 0x2 wired (IOAccelVidMemory::wire), 0x4 video memory
// IOSurfaceDeviceCache: its IOSurface, its control context (the resource), its plane.
#define CACHE_SURF  0x10
#define CACHE_CTX   0x20
#define CACHE_PLANE 0x54
// IOSurface: its shared page; +0xc counts processorDataUpdated and set_current_device_cache, +0x10 unlockSurface.
#define IOS_SHARED  0x178

static inline uint8_t *at(const void *o, unsigned off) { return (uint8_t *) o + off; }

// ---- the family's lock: who holds it (slots 266/267) ----

static struct nvga_lock_owner g_owner;
static inline void *self_thread() { return (void *) current_thread(); }

nvga_ret_t NVGAccelerator::acceleratorDidLock(char const *who, int line)   // slot 266
{
    nvga_ret_t r = IOGraphicsAccelerator2::acceleratorDidLock(who, line);
    nvga_owner_did_lock(&g_owner, self_thread());
    return r;
}

nvga_ret_t NVGAccelerator::acceleratorWillUnlock(char const *who, int line)   // slot 267
{
    nvga_owner_will_unlock(&g_owner, self_thread());
    return IOGraphicsAccelerator2::acceleratorWillUnlock(who, line);
}

bool nvgak::fam_held() { return nvga_owner_held(&g_owner, self_thread()) != 0; }
void nvgak::owner_pin() { nvga_owner_pin(&g_owner, self_thread()); }
void nvgak::owner_unpin() { nvga_owner_unpin(&g_owner, self_thread()); }
bool nvgak::owner_held() { return nvga_owner_held(&g_owner, self_thread()) != 0; }

// The lock for a slot the family may call with it held or not: taken (pinned, NVGA's own path) only when this thread
// does not hold it. false: there is no lock (the family is not started or is going away).
static bool lock_if_needed(NVGAccelerator *a, bool *took)
{
    *took = false;
    if (nvga_owner_held(&g_owner, self_thread()))
        return true;
    if (!a || !nvgak::fam_lock(a))
        return false;
    *took = true;
    return true;
}

// ---- helpers ----

static struct nvga_plane *core_plane(struct nvga *g, uint32_t id, uint32_t plane)
{
    if (!g || !id)
        return nullptr;
    for (uint32_t i = 0; i < g->nplanes; i++)
        if (g->planes[i].surface == id && g->planes[i].plane == plane)
            return &g->planes[i];
    return nullptr;
}

static uint64_t ios_counters(OSObject *surf)
{
    const uint8_t *sh = surf ? *(const uint8_t *const volatile *) at(surf, IOS_SHARED) : nullptr;
    if (!sh)
        return 0;
    return (uint64_t) *(const volatile uint32_t *) (sh + 0xc) | (uint64_t) *(const volatile uint32_t *) (sh + 0x10) << 32;
}

uint64_t nvgak::cache_counters(OSObject *surf)
{
    return ios_counters(surf);
}

static volatile uint16_t *res_words(NVGAResource *r)
{
    if (*at(r, RES_NWORDS) < 1)
        return nullptr;
    return *(volatile uint16_t *volatile *) at(r, RES_WORDS);
}

static uint64_t now_ns()
{
    uint64_t ns = 0;
    absolutetime_to_nanoseconds(mach_absolute_time(), &ns);
    return ns;
}

// Under the family's lock: the family's words for the plane after the core's state.
void nvgak::cache_words(NVGAccelerator *a, NVGAResource *res)
{
    struct nvga_plane *p = res ? core_plane(nvgak::a4_core(a), res->nv.id, res->nv.plane) : nullptr;
    volatile uint16_t *w = p ? res_words(res) : nullptr;
    if (!w)
        return;
    if (!res->nv.bit) {
        res->nv.bit = nvga_po_valid_bit(w[0], w[6]);
        if (!res->nv.bit) {   // the family set more than one bit: the plane is level 0, bit 0 (its first own write
            res->nv.bit = 1;  // merges the rest: pageoffIfNeeded ORs w[i + 6] into w[i])
            NVGA_SLOT("cache: validity words with more than one bit (bit 0 used)");
        }
    }
    nvga_po_words(w, res->nv.bit, p->valid);
}

// ---- the device cache, for nvga_surf.cpp ----

static volatile uint32_t g_refusal;   // allocPhysical's last refusal, for cache_refusal

// "nvga-aperture" (K1 macOS 27, 2-ene: 29 video memory wires refused, 13 apertures refused, 15 CPU locks with no memory):
// what the CPU aperture gave and refused, and which resources NVGA gave no video memory. A type is the family's byte at
// +0x14 (0xc0: an IOSurface device cache), +1 so that 0 means none seen. kind of the last refused aperture: 1 video
// memory of NVGA's that is not a framebuffer front buffer (page-off, D-A12), 2 a framebuffer resource without its
// front buffer, 3 system memory without a descriptor that holds it, 4 any other memory.
static struct {
    volatile uint64_t sys, sys_removed, fb, refused, vid_refused, changes;
    volatile uint32_t refused_type1, refused_kind, vid_refused_type1;
    volatile uint64_t refused_bytes, vid_refused_bytes;
} g_ap;

static inline void ap_bump(volatile uint64_t *c)
{
    __atomic_fetch_add(c, 1, __ATOMIC_RELAXED);
    __atomic_fetch_add(&g_ap.changes, 1, __ATOMIC_RELAXED);
}

void nvgak::cache_publish(NVGAccelerator *a)
{
    static uint64_t shown = ~0ull;
    const uint64_t now = __atomic_load_n(&g_ap.changes, __ATOMIC_RELAXED);
    if (!a || now == shown)
        return;
    OSDictionary *d = OSDictionary::withCapacity(12);
    if (!d)
        return;
    const struct { const char *k; uint64_t v; } n[] = {
        { "system-memory", g_ap.sys }, { "system-memory-removed", g_ap.sys_removed }, { "front-buffer", g_ap.fb },
        { "refused", g_ap.refused }, { "refused-kind", g_ap.refused_kind }, { "refused-bytes", g_ap.refused_bytes },
        { "vid-refused", g_ap.vid_refused }, { "vid-refused-bytes", g_ap.vid_refused_bytes },
    };
    for (const auto &e : n)
        if (OSNumber *o = OSNumber::withNumber(e.v, 64)) {
            d->setObject(e.k, o);
            o->release();
        }
    const struct { const char *k; uint32_t v1; } t[] = {
        { "refused-type", g_ap.refused_type1 }, { "vid-refused-type", g_ap.vid_refused_type1 },
    };
    for (const auto &e : t)
        if (e.v1)
            if (OSNumber *o = OSNumber::withNumber((uint64_t) (e.v1 - 1u), 32)) {
                d->setObject(e.k, o);
                o->release();
            }
    a->setProperty("nvga-aperture", d);
    d->release();
    shown = now;
}

uint32_t nvgak::cache_refusal()
{
    const uint32_t st = __atomic_load_n(&g_refusal, __ATOMIC_RELAXED);
    return st ? st : NVGA_ST_UNSUPPORTED;
}

OSObject *nvgak::cache_get(NVGAccelerator *a, OSObject *surf, uint32_t plane)
{
    __atomic_store_n(&g_refusal, 0u, __ATOMIC_RELAXED);
    OSObject *c = a && surf ? nvga_fam_device_cache(a, surf, plane) : nullptr;   // retained
    if (c)
        NVGA_SLOT("cache: deviceCacheForIOSurface");
    else
        NVGA_NOT_YET("cache: deviceCacheForIOSurface refused (the family logs why)");
    return c;
}

NVGAResource *nvgak::cache_resource(OSObject *cache)
{
    return cache ? OSDynamicCast(NVGAResource, *(OSObject *volatile *) at(cache, CACHE_CTX)) : nullptr;
}

OSObject *nvgak::cache_surface(NVGAResource *res)
{
    OSObject *c = res ? *(OSObject *volatile *) at(res, RES_CACHE) : nullptr;
    return c ? *(OSObject *volatile *) at(c, CACHE_SURF) : nullptr;
}

// Under the family's lock. The IOSurface that the caller holds keeps its device caches alive.
OSObject *nvgak::cache_of(NVGAResource *res)
{
    OSObject *c = res ? *(OSObject *volatile *) at(res, RES_CACHE) : nullptr;
    if (c)
        c->retain();
    return c;
}

uint32_t nvgak::cache_acquire(NVGAccelerator *a, NVGAResource *res, OSObject *surf)
{
    struct nvga *g = nvgak::a4_core(a);
    struct nvga_plane *p = res ? core_plane(g, res->nv.id, res->nv.plane) : nullptr;
    if (!p)
        return NVGA_ST_NO_SURFACE;
    // A CPU writer can only have written after a page-off (the words make every CPU lock page off while the video
    // memory is newer), so system memory is current; the video memory is brought up to it.
    const uint64_t now = ios_counters(surf);
    bool written = nvga_po_cpu_may_have_written(res->nv.seen, (int) res->nv.seen_valid, now);
    // The seed (+0xc) is what the reference driver compares (nvga_cache_model.h); +0x10 is any unlock, a read-only lock's too, and is not looked
    // at. The slot counts the grants that the old rule (either counter) would have paged on for nothing.
    if (!written && res->nv.seen_valid && (res->nv.seen >> 32) != (now >> 32))
        NVGA_SLOT("cache: only +0x10 moved (an unlock), no page-on");
    if (written && p->rm_memory && (p->valid & NVGA_VALID_SYS)) {
        uint32_t st = nvga_cpu_lock(g, res->nv.id, res->nv.plane, 1);
        if (st == NVGA_ST_OK)
            st = nvga_cpu_unlock(g, res->nv.id, res->nv.plane);
        if (st == NVGA_ST_BUSY) {
            // the CPU wrote while a GPU write is outstanding: the writer's hold decides what the plane holds
            NVGA_NOT_YET("cache: CPU write while a GPU write is outstanding (video memory kept)");
            return st;
        } else if (st != NVGA_ST_OK) {
            IOLog("NVGA: A4: superficie %u plano %u: page-on tras escritura de CPU 0x%x\n", res->nv.id, res->nv.plane, st);
            return st;
        } else {
            NVGA_SLOT("cache: page-on after a CPU write");
        }
    }
    // Record only counters actually covered by successful residency acquisition,
    // not a new CPU write observed after dropping the family lock.
    if (ios_counters(surf) != now) {
        __atomic_store_n(&res->nv.seen_valid, 0u, __ATOMIC_RELEASE);
        return NVGA_ST_BUSY;
    }
    __atomic_store_n(&res->nv.seen, now, __ATOMIC_RELAXED);
    __atomic_store_n(&res->nv.seen_valid, 1u, __ATOMIC_RELEASE);
    nvgak::cache_words(a, res);
    return NVGA_ST_OK;
}

void nvgak::cache_current(OSObject *cache, OSObject *surf)
{
    if (!cache)
        return;
    const uint64_t before = surf ? ios_counters(surf) : 0;
    nvga_ios_cache_set_current(cache);
    NVGA_SLOT("cache: IOSurfaceDeviceCache::setCurrent");
    // setCurrent bumps the surface's +0xc counter itself: that is not a CPU write (nvga_po_absorb_own), or every grant and
    // export would page the surface on again.
    NVGAResource *res = surf ? nvgak::cache_resource(cache) : nullptr;
    if (res && __atomic_load_n(&res->nv.seen_valid, __ATOMIC_ACQUIRE)) {
        const uint64_t seen = __atomic_load_n(&res->nv.seen, __ATOMIC_RELAXED);
        const uint64_t now = nvga_po_absorb_own(seen, 1, before, ios_counters(surf));
        if (now != seen) {
            __atomic_store_n(&res->nv.seen, now, __ATOMIC_RELAXED);
            NVGA_SLOT("cache: setCurrent's own counter bump absorbed");
        }
    }
}

// ---- NVGAResource: the device cache's resource ----

void NVGAResource::free()   // slot 18
{
    if (OSObject *md = (OSObject *) __atomic_exchange_n(&nv.sys_aperture, (void *) nullptr, __ATOMIC_ACQ_REL))
        md->release();   // added and never removed (the family removes it in unlock_vidmem)
    if (nv.id) {
        NVGA_SLOT("NVGAResource::free (bound plane dropped)");
        NVGAccelerator *a = nvgak::accelerator();
        bool took;
        if (lock_if_needed(a, &took)) {
            nvgak::a4_unbind(a, this);
            if (took)
                nvgak::fam_unlock(a);
        }
    }
    IOAccelResource2::free();
}

static void pageon_bound(NVGAResource *r)
{
    NVGAccelerator *a = nvgak::accelerator();
    bool took;
    if (!lock_if_needed(a, &took)) {
        NVGA_NOT_YET("NVGAResource::pageon (no family lock)");
        return;
    }
    uint32_t st = r->nv.id ? nvga_plane_vram(nvgak::a4_core(a), r->nv.id, r->nv.plane) : NVGA_ST_OK;
    nvgak::cache_words(a, r);
    if (took)
        nvgak::fam_unlock(a);
    if (st) {
        NVGA_NOT_YET("NVGAResource::pageon refused");
        IOLog("NVGA: A4: page-on de la caché 0x%x\n", st);
    }
}

nvga_ret_t NVGAResource::pageon(IOAccelEvent *ev, bool b)   // slot 54
{
    if (!nv.id)
        return IOAccelResource2::pageon(ev, b);
    NVGA_SLOT("NVGAResource::pageon");
    pageon_bound(this);
    return 0;
}

nvga_ret_t NVGAResource::pageon(IOAccelEvent *ev, bool b, unsigned long long trace)   // slot 55
{
    if (!nv.id)
        return IOAccelResource2::pageon(ev, b, trace);   // the family's forwards to slot 54
    NVGA_SLOT("NVGAResource::pageon");
    pageon_bound(this);
    return 0;
}

// What nvga_po_decide reads and does through the kext (nvga_cache_model.h).
struct po_ctx {
    NVGAccelerator *a;
    NVGAResource *r;
    uint32_t id, plane, block;
};

static struct nvga_plane *po_plane(po_ctx *c) { return core_plane(nvgak::a4_core(c->a), c->id, c->plane); }
static int po_ready(void *x)
{
    po_ctx *c = (po_ctx *) x;
    return nvga_ready(nvgak::a4_core(c->a), c->id, c->plane);
}
static int po_sys_current(void *x)
{
    struct nvga_plane *p = po_plane((po_ctx *) x);
    return p && (p->valid & NVGA_VALID_SYS) && nvga_ready(nvgak::a4_core(((po_ctx *) x)->a), p->surface, p->plane);
}
static int po_same(void *x)
{
    po_ctx *c = (po_ctx *) x;
    struct nvga_plane *p = po_plane(c);
    return c->r->nv.id == c->id && c->r->nv.plane == c->plane && p && p->block == c->block;
}
static void po_unlock(void *x) { nvgak::fam_unlock_unpinned(((po_ctx *) x)->a); }
static void po_lock(void *x)
{
    if (!nvgak::fam_lock_unpinned(((po_ctx *) x)->a))
        IOLog("NVGA: A4: page-off: el lock de la familia ya no existe\n");   // only while the family goes away
}
static void po_pause(void *x, int locked) { (void) x, (void) locked; IOSleep(1); }
static uint64_t po_now(void *x) { (void) x; return now_ns(); }

static struct nvga_po_stats g_po;   // under the family's lock

// Under the family's lock (let go and taken again while it waits for the holds): plane r's system memory made current.
static bool pageoff_plane(NVGAccelerator *a, NVGAResource *r, void *me)
{
    bool ok = false;  // a vanished plane or exhausted retry budget is not a completed copy
    for (int round = 0; round < 4 && r->nv.id; round++) {
        struct nvga_plane *p = core_plane(nvgak::a4_core(a), r->nv.id, r->nv.plane);
        if (!p)
            break;
        po_ctx c = { a, r, r->nv.id, r->nv.plane, p->block };
        const struct nvga_po_ops ops = { &c, po_ready, po_sys_current, po_same, po_unlock, po_lock, po_pause, po_now };
        const uint64_t unlocked0 = g_po.unlocked_waits, locked0 = g_po.locked_pinned + g_po.locked_not_owner;
        const enum nvga_po_path path = nvga_po_decide(&ops, &r->nv.copies, nvga_owner_may_release(&g_owner, me),
                                                      nvga_owner_pinned_by(&g_owner, me), &g_po);
        if (g_po.unlocked_waits != unlocked0)
            NVGA_SLOT("NVGAResource::pageoff: waited for the holds with the family's lock let go (2 s at most)");
        if (g_po.locked_pinned + g_po.locked_not_owner != locked0)
            NVGA_SLOT("NVGAResource::pageoff: waited for the holds with the family's lock held (100 ms at most)");
        if (path == NVGA_PO_GONE) {   // the plane moved or went while the lock was free: read it again
            NVGA_SLOT("NVGAResource::pageoff: plane changed during the wait");
            continue;
        }
        if (path == NVGA_PO_NOTHING) {
            ok = true;
            NVGA_SLOT("NVGAResource::pageoff: system memory already current");
        } else if (path == NVGA_PO_DONE_BY_OTHER) {
            ok = true;
            NVGA_SLOT("NVGAResource::pageoff: copied by another page-off during the wait");
        } else if (path == NVGA_PO_FORCED) {
            // Recheck under the lock; a timeout is not authorization for DMA.
            const uint32_t st = nvga_cpu_pageoff(nvgak::a4_core(a), c.id, c.plane, 1);
            ok = st == NVGA_ST_OK;
            if (!ok)
                NVGA_NOT_YET("NVGAResource::pageoff: GPU write still outstanding");
        } else if (nvgak::a4_po_unlocked() && nvga_owner_may_release(&g_owner, me)) {
            // A1 (docs/A1-pageoff-sin-cerrojo.md, the reference's nvPoCopyUnlocked): the copy runs with the family's
            // lock let go, so WindowServer does not wait for a CPU reader's page-off. The plane is marked in flight
            // (no eviction, removal or second page-off meanwhile); a write that overtakes the copy makes it go again.
            struct nvga *g = nvgak::a4_core(a);
            struct nvga_po_ticket t;
            int copy = 0;
            uint32_t st = nvga_pageoff_begin(g, c.id, c.plane, &t, &copy);
            if (st == NVGA_ST_OK && copy) {
                const unsigned long long n = nvga_copy_ticket_issue(&r->nv.copies);
                nvgak::fam_unlock_unpinned(a);
                const uint32_t cst = nvga_pageoff_copy(g->be, &t);
                if (!nvgak::fam_lock_unpinned(a)) {
                    IOLog("NVGA: A1: page-off: el lock de la familia ya no existe\n");   // only while the family goes away
                    return false;
                }
                st = nvga_pageoff_end(g, &t, cst);
                if (st == NVGA_ST_OK) {
                    nvga_copy_ticket_complete(&r->nv.copies, n);
                    NVGA_SLOT("NVGAResource::pageoff: copied without the family's lock (A1)");
                } else if (st == NVGA_ST_BUSY) {
                    NVGA_SLOT("NVGAResource::pageoff: a write overtook the unlocked copy, copied again (A1)");
                    continue;
                }
            } else if (st == NVGA_ST_OK) {
                NVGA_SLOT("NVGAResource::pageoff: system memory already current");
            }
            ok = st == NVGA_ST_OK;
            if (!ok) {
                NVGA_NOT_YET("NVGAResource::pageoff: copy refused (CPU reads stale pixels)");
                IOLog("NVGA: A1: superficie %u plano %u: page-off sin cerrojo 0x%x\n", c.id, c.plane, st);
            }
        } else {
            const unsigned long long n = nvga_copy_ticket_issue(&r->nv.copies);
            const uint32_t st = nvga_cpu_pageoff(nvgak::a4_core(a), c.id, c.plane, 0);
            if (st == NVGA_ST_OK) {
                ok = true;
                nvga_copy_ticket_complete(&r->nv.copies, n);
                NVGA_SLOT("NVGAResource::pageoff: copied");
            } else {
                ok = false;
                NVGA_NOT_YET("NVGAResource::pageoff: copy refused (CPU reads stale pixels)");
                IOLog("NVGA: A4: superficie %u plano %u: page-off 0x%x (%s)\n", c.id, c.plane, st,
                      "sin escritor");
            }
        }
        break;
    }
    return ok;
}

static bool pageoff_bound(NVGAResource *r)
{
    NVGAccelerator *a = nvgak::accelerator();
    void *me = self_thread();
    bool took = false;
    if (!nvga_owner_held(&g_owner, me)) {
        if (!a || !nvgak::fam_lock_unpinned(a)) {
            NVGA_NOT_YET("NVGAResource::pageoff (no family lock)");
            return false;
        }
        took = true;
    }
    bool ok = pageoff_plane(a, r, me);
    // A4 §9.4: an IOSurface has one current device cache, and a CPU lock pages off only that one. The other planes of a
    // two-plane surface (nv12, x420) kept what system memory had: frame 0 lost its chroma, the next ones their luma (K1
    // 12-dic, VTPixelTransfer from 1280x720 up). Their video memory is brought down here too, while its plane is newer.
    NVGAResource *sib[3] = { nullptr, nullptr, nullptr };
    const uint32_t id = r->nv.id, own = r->nv.plane;
    for (uint32_t q = 0, n = 0; id && q < 4 && n < 3; q++) {
        if (q == own || !(sib[n] = nvgak::a4_res_of(a, id, q)))
            continue;
        NVGAResource *o = sib[n++];
        struct nvga_plane *p = core_plane(nvgak::a4_core(a), id, q);
        if (!p || (p->valid & NVGA_VALID_SYS))
            continue;
        if (pageoff_plane(a, o, me))
            NVGA_SLOT("NVGAResource::pageoff: another plane of the IOSurface copied too");
        else
            NVGA_NOT_YET("NVGAResource::pageoff: another plane of the IOSurface not copied (CPU reads stale pixels)");
        nvgak::cache_words(a, o);
    }
    if (!ok)
        NVGA_NOT_YET("NVGAResource::pageoff: no completed copy");
    nvgak::cache_words(a, r);
    if (took)
        nvgak::fam_unlock_unpinned(a);
    // released without the family's lock: a last release frees the resource, whose free takes it
    for (NVGAResource *o : sib)
        if (o)
            o->release();
    return ok;
}

nvga_ret_t NVGAResource::pageoff(IOAccelEvent *ev, bool b, bool *done)   // slot 56
{
    if (!nv.id)
        return IOAccelResource2::pageoff(ev, b, done);
    NVGA_SLOT("NVGAResource::pageoff");
    const bool ok = pageoff_bound(this);
    if (done)
        *done = ok;
    return 0;
}

nvga_ret_t NVGAResource::pageoff(IOAccelEvent *ev, bool b, bool *done, unsigned long long trace)   // slot 57
{
    if (!nv.id)
        return IOAccelResource2::pageoff(ev, b, done, trace);   // the family's forwards to slot 56
    NVGA_SLOT("NVGAResource::pageoff");
    const bool ok = pageoff_bound(this);
    if (done)
        *done = ok;
    return 0;
}

// P6 (2508c38b:docs/historico/diseno/NVGA-A4-superficies.md §11). lockForCPUAccess calls it (0x14b8b58d) just before pageoffIfNeeded(1, 1),
// when +0xc bit 6 is clear: a vendor rebuilds there the GPU paging buffer it copies with. NVGA's page-off has no such
// buffer: it copies on its own copy-engine channel (or BAR1), set up per copy by the RM backend. Nothing to rebuild,
// for every resource; counted.
nvga_ret_t NVGAResource::rebuildPagingBuffer()   // slot 58
{
    NVGA_SLOT("NVGAResource::rebuildPagingBuffer (nothing to rebuild: NVGA copies on its own channel)");
    return 0;
}

// P6. The family itself never calls slots 60 and 61 of a resource on 25G342 (§11): they are the vendor's, for its own
// GPU commands. NVGA answers them for the planes it owns: a plane is one face and one level, pitch-linear, so face
// 0, level 0 starts at 0 in the video memory, at the plane's offset in the IOSurface's memory (the family's system
// memory of the resource covers the whole IOSurface), with the plane's bytes per row. Any other face or level, or a
// resource without an NVGA plane, is refused: 0 and pitch 0.
nvga_ret_t NVGAResource::getLevelOffset(unsigned char face, unsigned char level, int *pitch)   // slot 60
{
    int ok = 0;
    const uint64_t off = nvga_level_offset(nv.id != 0, nv.bpr, nv.sys_off, face, level, 0, pitch, &ok);
    if (ok)
        NVGA_SLOT("NVGAResource::getLevelOffset");
    else
        NVGA_SLOT("NVGAResource::getLevelOffset refused (not face 0, level 0 of an NVGA plane)");
    return off;
}

nvga_ret_t NVGAResource::getBackingLevelOffset(unsigned char face, unsigned char level, int *pitch)   // slot 61
{
    int ok = 0;
    const uint64_t off = nvga_level_offset(nv.id != 0, nv.bpr, nv.sys_off, face, level, 1, pitch, &ok);
    if (ok)
        NVGA_SLOT("NVGAResource::getBackingLevelOffset");
    else
        NVGA_SLOT("NVGAResource::getBackingLevelOffset refused (not face 0, level 0 of an NVGA plane)");
    return off;
}

// newResourceWithIOSurfaceDeviceCache, for type 0xc0 only, with (&+0xc8, &+0xb8): the video memory size that
// allocMemory then asks createVidMemory for, and the bytes per row (getLevelOffset's pitch). Its result is not read.
// No lock is held and none is taken: the plane is only measured here, and bound in allocPhysical.
nvga_ret_t NVGAResource::calculateIOSurfaceDeviceCacheVRAMBytes(unsigned long long *vram, unsigned long long *pitch)   // slot 62
{
    OSObject *cache = *(OSObject *volatile *) at(this, RES_CACHE);
    OSObject *surf = cache ? *(OSObject *volatile *) at(cache, CACHE_SURF) : nullptr;
    const uint32_t plane = cache ? *(volatile uint32_t *) at(cache, CACHE_PLANE) : 0;
    uint64_t bpr = 0, vmin = 0;
    const uint64_t bytes = surf ? nvgak::a4_plane_bytes(surf, plane, &bpr, &vmin) : 0;
    nv.surf = surf;
    nv.plane = plane;
    nv.sys_off = bytes ? nvgak::a4_plane_offset(surf, plane) : 0;
    nv.bytes = bytes ? (vmin + 0xffffull) & ~0xffffull : 0;   // the core's allocation: 64 KiB multiple, ICD rows (0.5.9)
    nv.bpr = bpr;
    if (vram)
        *vram = nv.bytes;
    if (pitch)
        *pitch = bpr;
    if (bytes)
        NVGA_SLOT("NVGAResource::calculateIOSurfaceDeviceCacheVRAMBytes");
    else   // P6, §11: no video memory, so no device cache, so no grant of it (counted, by design)
        NVGA_SLOT("NVGAResource::calculateIOSurfaceDeviceCacheVRAMBytes refused (a plane NVGA cannot use)");
    return 0;
}

// P6, §11: the aperture is the vendor's CPU window on the video memory. IOAccelResource2::lock_vidmem is its only
// user (read in 26C60's IOAcceleratorFamily2): with no mapping yet, addToAperture, then getApertureMemoryDescriptor
// (&offset) for a descriptor it maps into the task (createMappingInTask at offset, the resource's +0xc8 bytes) and does
// not release; unlock_vidmem drops the mapping and, with none left, calls removeFromAperture.
//  - A display pipe's framebuffer resource (NVGADisplayPipe::initFramebufferResource) is the screen: a CPU lock of it
//    is WindowServer's software compositor drawing the desktop, which it does when Metal has no device (macOS 27 with
//    no NVGMetal installed, or a bundle that does not load). Its aperture is the framebuffer's front buffer, the BAR1
//    range NVGFramebuffer gives any CPU drawer (getApertureRange), so the desktop is drawn where it is shown, as with
//    no accelerator. Refusing it left the lock with no memory at all, and WindowServer wrote to address 0 (K1 macOS 27
//    2-ene: 17 restarts, "after pageoff, sys memory data still invalid").
//  - A resource whose memory is system memory (the family's fallback, see sys_descriptor) gets that memory itself.
//  - Video memory of NVGA's is refused by design: a CPU reader gets an IOSurface plane through system memory, paged off by
//    the copy engine (D-A12: CPU reads through BAR1 ran at 9 MiB/s on the card, and BAR1 is 64 MiB in K1, too little to
//    keep planes mapped). The refusal is the family's own fallback: lockForCPUAccess goes on to pageoffIfNeeded when
//    lock_vidmem gives nothing, which reaches NVGA's page-off; pageoffWithCPU and pageonWithCPU (the other callers) run
//    only with accel+0xccc set, which NVGA leaves clear; allocDataBufferMemory is for resources NVGA gives no video
//    memory (allocPhysical below).
static NVGAVidMemory *fb_memory(IOAccelResource2 *res)
{
    NVGAVidMemory *vm = OSDynamicCast(NVGAVidMemory, *(OSObject *volatile *) at(res, RES_MEMORY));
    return vm && vm->nv.fbres && vm->nv.fb ? vm : nullptr;
}

// 0.6.47 (K1 macOS 27, 2-ene: WindowServer with IOPresentment off). A resource NVGA gives no video memory (allocPhysical
// below: a legacy surface's buffer, a data buffer) is moved by the family to system memory when its wire fails
// (IOAccelResource2::prepare, "trying to fall back to system memory"; fallback() puts the IOAccelSysMemory in +0x88). A
// CPU lock of it then calls lock_vidmem, which asks this slot for an aperture onto +0x88; refusing it left the lock on
// the family's own page-off, which has nothing to copy from, and WindowServer wrote to address 0 ("after pageoff, sys
// memory data still invalid or non-linear", 15 times). The aperture of system memory is that memory: the descriptor the
// family made it from (IOAccelSysMemory +0xd0, withMemoryDescriptor, KDK 25G342 and 26C60), when it holds what
// lock_vidmem maps (+0xc8). Video memory of NVGA's stays on page-off (D-A12).
#define SYSMEM_DESC 0xd0
static IOMemoryDescriptor *sys_descriptor(IOAccelResource2 *res, uint32_t *kind)
{
    OSObject *m = *(OSObject *volatile *) at(res, RES_MEMORY);
    IOAccelSysMemory *sm = OSDynamicCast(IOAccelSysMemory, m);
    if (!sm) {
        *kind = OSDynamicCast(NVGAVidMemory, m) ? (OSDynamicCast(NVGAVidMemory, m)->nv.fbres ? 2u : 1u) : 4u;
        return nullptr;
    }
    IOMemoryDescriptor *md = OSDynamicCast(IOMemoryDescriptor, *(OSObject *volatile *) at(sm, SYSMEM_DESC));
    const uint64_t bytes = *(const volatile uint64_t *) at(res, 0xc8);   // what lock_vidmem maps
    if (!md || !bytes || md->getLength() < bytes) {
        *kind = 3;
        return nullptr;
    }
    return md;
}

IOMemoryDescriptor *nvgak::cache_sys_memory(IOAccelResource2 *res)
{
    uint32_t kind = 0;
    return res ? sys_descriptor(res, &kind) : nullptr;
}

IODeviceMemory *nvgak::cache_front_buffer(IOAccelResource2 *res)
{
    NVGAVidMemory *vm = res ? fb_memory(res) : nullptr;
    IOFramebuffer *fb = vm ? OSDynamicCast(IOFramebuffer, (OSObject *) vm->nv.fb) : nullptr;
    return fb ? fb->getApertureRange(kIOFBSystemAperture) : nullptr;   // retained by getApertureRange
}

static void ap_refused(IOAccelResource2 *res, uint32_t kind)
{
    __atomic_store_n(&g_ap.refused_type1, (uint32_t) *at(res, RES_TYPE) + 1u, __ATOMIC_RELAXED);
    __atomic_store_n(&g_ap.refused_kind, kind, __ATOMIC_RELAXED);
    __atomic_store_n(&g_ap.refused_bytes, *(const volatile uint64_t *) at(res, 0xc8), __ATOMIC_RELAXED);
    ap_bump(&g_ap.refused);
}

nvga_ret_t NVGAResource::addToAperture()   // slot 63
{
    NVGAVidMemory *vm = fb_memory(this);
    if (!vm) {
        uint32_t kind = 0;
        IOMemoryDescriptor *md = sys_descriptor(this, &kind);
        if (!md) {
            ap_refused(this, kind);
            NVGA_SLOT("NVGAResource::addToAperture refused (CPU access by page-off, D-A12)");
            return 0;
        }
        md->retain();
        if (OSObject *old = (OSObject *) __atomic_exchange_n(&nv.sys_aperture, (void *) md, __ATOMIC_ACQ_REL))
            old->release();
        ap_bump(&g_ap.sys);
        NVGA_SLOT("NVGAResource::addToAperture (system memory)");
        return 1;
    }
    IOFramebuffer *fb = OSDynamicCast(IOFramebuffer, (OSObject *) vm->nv.fb);
    IODeviceMemory *ap = fb ? fb->getApertureRange(kIOFBSystemAperture) : nullptr;   // retained by getApertureRange
    const uint64_t bytes = *(const volatile uint64_t *) at(this, 0xc8);   // what lock_vidmem maps
    if (!ap || ap->getLength() < bytes) {
        ap_refused(this, 2);
        NVGA_NOT_YET("NVGAResource::addToAperture refused (framebuffer without a front buffer that holds it)");
        if (ap)
            ap->release();
        return 0;
    }
    if (IODeviceMemory *old = (IODeviceMemory *) __atomic_exchange_n(&vm->nv.aperture, (void *) ap, __ATOMIC_ACQ_REL))
        old->release();   // a lock that found no mapping after an unlock that did not remove (never seen): the newest wins
    ap_bump(&g_ap.fb);
    NVGA_SLOT("NVGAResource::addToAperture (framebuffer front buffer)");
    return 1;
}

nvga_ret_t NVGAResource::removeFromAperture()   // slot 64
{
    NVGAVidMemory *vm = fb_memory(this);
    IODeviceMemory *ap = vm ? (IODeviceMemory *) __atomic_exchange_n(&vm->nv.aperture, (void *) nullptr, __ATOMIC_ACQ_REL)
                            : nullptr;
    OSObject *md = (OSObject *) __atomic_exchange_n(&nv.sys_aperture, (void *) nullptr, __ATOMIC_ACQ_REL);
    if (ap)
        ap->release();   // the family's mapping is gone (unlock_vidmem), or it never made one
    if (md) {
        md->release();
        ap_bump(&g_ap.sys_removed);
    }
    if (ap)
        NVGA_SLOT("NVGAResource::removeFromAperture (framebuffer front buffer)");
    else if (md)
        NVGA_SLOT("NVGAResource::removeFromAperture (system memory)");
    else
        NVGA_SLOT("NVGAResource::removeFromAperture");
    return 0;
}

nvga_ret_t NVGAResource::getApertureMemoryDescriptor(unsigned long long *offset)   // slot 65
{
    NVGAVidMemory *vm = fb_memory(this);
    void *ap = vm ? __atomic_load_n(&vm->nv.aperture, __ATOMIC_ACQUIRE) : nullptr;
    void *md = ap ? nullptr : __atomic_load_n(&nv.sys_aperture, __ATOMIC_ACQUIRE);
    if (ap)
        NVGA_SLOT("NVGAResource::getApertureMemoryDescriptor (framebuffer front buffer)");
    else if (md)
        NVGA_SLOT("NVGAResource::getApertureMemoryDescriptor (system memory)");
    else
        NVGA_SLOT("NVGAResource::getApertureMemoryDescriptor refused (no aperture)");
    if (offset)
        *offset = 0;
    return (nvga_ret_t) (uintptr_t) (ap ? ap : md);   // not retained for the caller: lock_vidmem maps it and keeps no reference
}

// P6, §11: a GPU address of the video memory, for the family's GPU page tables (IOAccelMemory::
// createMappingInTaskAtAddressLength, IOAccelMemoryMap::getGPUVirtualAddress) and for IOAccelSharedUserClient2::
// get_resource_offset through getPhysicalOffset (which hands it to the user process). NVGA refuses it by design: the
// family's GPU address spaces carry no work of NVGA's (NVGAMemoryMap refuses commits, A3m §4), a plane's video memory
// is reached by RM handle (grant, export) in the reader's own address space, and a physical layout is not handed to a
// process. Zero length: nothing is mapped.
nvga_ret_t NVGAVidMemory::getPhysicalSegment(unsigned long long, unsigned long long *length)   // slot 43
{
    NVGA_SLOT("NVGAVidMemory::getPhysicalSegment refused (no GPU address through the family)");
    if (length)
        *length = 0;
    return 0;
}

nvga_ret_t NVGAVidMemory::init(IOGraphicsAccelerator2 *a, IOAccelShared2 *shared, IOAccelResource2 *res,
                                unsigned long long bytes, void *param)   // slot 60
{
    nv.res = res;
    nv.backed = 0;
    nv.fbres = 0;
    nv.fb = nullptr;
    nv.aperture = nullptr;
    return IOAccelVidMemory::init(a, shared, res, bytes, param);
}

void NVGAVidMemory::free()   // slot 18
{
    if (IODeviceMemory *ap = (IODeviceMemory *) __atomic_exchange_n(&nv.aperture, (void *) nullptr, __ATOMIC_ACQ_REL))
        ap->release();
    if (OSObject *fb = (OSObject *) __atomic_exchange_n(&nv.fb, (void *) nullptr, __ATOMIC_ACQ_REL))
        fb->release();
    IOAccelVidMemory::free();
}

// Under the family's lock: the resource bound to its core plane (registered first if needed) and the plane given video
// memory within the budget, with its content paged on; the validity words follow. A resource already bound only gets
// its video memory again (after a deallocPhysical). `surf` is the device cache's IOSurface, held by the caller.
// 25G342 (A4 §9.1): newResourceWithIOSurfaceDeviceCache does not call allocMemory, so allocPhysical runs only when the
// family wires the video memory (IOAccelVidMemory::wire); a grant or an export binds here first (nvga_surf.cpp).
uint32_t nvgak::cache_bind(NVGAccelerator *a, NVGAResource *res, OSObject *surf)
{
    if (!res || !res->nv.bytes || (!res->nv.id && !surf)) {
        // 0.6.44: which of the three (K1 17-dic, IOSurface 58 plane 1 refused 0x80000008)
        if (res)
            IOLog("NVGA: 0.6.44 cache: bind refusado: plano %u bytes %llu id %u surf %d\n", res->nv.plane,
                  (unsigned long long) res->nv.bytes, res->nv.id, surf ? 1 : 0);
        return NVGA_ST_UNSUPPORTED;
    }
    const uint32_t bound = res->nv.id;
    uint32_t id = bound;
    uint32_t st = id ? NVGA_ST_OK : nvgak::a4_bind(a, surf, res->nv.plane, res, &id);
    struct nvga *g = nvgak::a4_core(a);
    if (st == NVGA_ST_OK)
        st = nvga_plane_vram(g, id, res->nv.plane);
    struct nvga_plane *p = st == NVGA_ST_OK ? core_plane(g, id, res->nv.plane) : nullptr;
    if (!p)
        return st ? st : (uint32_t) NVGA_ST_INVALID;
    if (surf && nvga_po_bind_takes_counters(bound)) {
        res->nv.seen = ios_counters(surf);
        res->nv.seen_valid = 1;
    }
    nvgak::cache_words(a, res);
    return NVGA_ST_OK;
}

// Under the family's lock, after cache_bind: the family's video memory object of the resource wired, as the family's
// own GPU use would (IOAccelVidMemory::wire: allocPhysical, which finds the plane bound, then the wired flag and the
// family's accounting). 15th K1: without it IOAccelResource2::pageoffIfNeeded (KDK 25G342, 0x25270) sees video memory
// that is not wired, logs and returns, so a CPU lock of the IOSurface never reached NVGA's page-off. NVGA_ST_OK or why.
uint32_t nvgak::cache_wire(NVGAResource *res)
{
    if (!res || !res->nv.id)
        return NVGA_ST_NO_SURFACE;
    NVGAVidMemory *vm = OSDynamicCast(NVGAVidMemory, *(OSObject *volatile *) at(res, RES_MEMORY));
    if (!vm) {
        NVGA_NOT_YET("cache: wire refused (the resource has no NVGAVidMemory)");
        return NVGA_ST_UNSUPPORTED;
    }
    if (*(volatile uint32_t *) at(vm, MEM_FLAGS) & 0x2u)
        return NVGA_ST_OK;   // wired already
    if (!vm->wire()) {
        NVGA_NOT_YET("cache: wire refused (allocPhysical)");
        return __atomic_load_n(&g_refusal, __ATOMIC_RELAXED) ? __atomic_load_n(&g_refusal, __ATOMIC_RELAXED)
                                                             : (uint32_t) NVGA_ST_INVALID;
    }
    NVGA_SLOT("cache: wired at grant/export");
    return NVGA_ST_OK;
}

// The video memory of an IOSurface device cache resource of NVGA is its core plane's: the plane is registered and
// bound to the resource here (the resource owns its life from now on), and given video memory now, within the
// budget, with the plane's content paged on. Any other video memory through the family is refused, as in A3m (§4).
// deviceCacheForIOSurface calls this without the family's lock; another caller may hold it.
nvga_ret_t NVGAVidMemory::allocPhysical()   // slot 61
{
    if (nv.fbres) {   // NVGADisplayPipe::initFramebufferResource: no GPU work reads it, so nothing to back
        NVGA_SLOT("NVGAVidMemory::allocPhysical (framebuffer resource)");
        return 1;
    }
    NVGAResource *res = OSDynamicCast(NVGAResource, (OSObject *) nv.res);
    // The device cache's IOSurface, read from the resource's cache now: allocPhysical runs when the family wires the
    // video memory (IOAccelVidMemory::wire), long after slot 62, so slot 62's pointer is never used here.
    OSObject *cache = res ? *(OSObject *volatile *) at(res, RES_CACHE) : nullptr;
    OSObject *surf = cache ? *(OSObject *volatile *) at(cache, CACHE_SURF) : nullptr;
    if (!res || *at(res, RES_TYPE) != 0xc0 || (!res->nv.id && !surf) || !res->nv.bytes) {
        // P6, §11: video memory for any other resource of the family (new_resource, data buffers) is refused by
        // design: nothing NVGA runs reads it (the family's channels and page tables carry no GPU work, A3m §4; Metal's
        // memory is NVGMetal's, through the RM). createVidMemory then fails and allocMemory logs it.
        // ASCII only: a slot name with other bytes shows in ioreg with no name (K1 macOS 27, 2-ene)
        NVGA_SLOT("NVGAVidMemory::allocPhysical refused (not an IOSurface plane: no family GPU work, A3m s4)");
        if (res) {
            __atomic_store_n(&g_ap.vid_refused_type1, (uint32_t) *at(res, RES_TYPE) + 1u, __ATOMIC_RELAXED);
            __atomic_store_n(&g_ap.vid_refused_bytes, *(const volatile uint64_t *) at(res, 0xc8), __ATOMIC_RELAXED);
        }
        ap_bump(&g_ap.vid_refused);
        return 0;
    }
    NVGAccelerator *a = nvgak::accelerator();
    bool took;
    if (!lock_if_needed(a, &took)) {
        NVGA_NOT_YET("NVGAVidMemory::allocPhysical (no family lock)");
        return 0;
    }
    uint32_t st = nvgak::cache_bind(a, res, surf);
    const uint32_t id = res->nv.id;
    struct nvga_plane *p = st == NVGA_ST_OK ? core_plane(nvgak::a4_core(a), id, res->nv.plane) : nullptr;
    if (p)
        nv.backed = p->vram_bytes;
    if (took)
        nvgak::fam_unlock(a);
    if (!p) {
        __atomic_store_n(&g_refusal, st ? st : (uint32_t) NVGA_ST_INVALID, __ATOMIC_RELAXED);
        NVGA_NOT_YET("NVGAVidMemory::allocPhysical refused for an IOSurface plane");
        IOLog("NVGA: A4: VRAM para la caché de la superficie %u plano %u: 0x%x\n", id, res->nv.plane, st);
        return 0;
    }
    NVGA_SLOT("NVGAVidMemory::allocPhysical (IOSurface plane)");
    return 1;
}

// The core plane keeps its video memory (it is freed with the plane, or evicted under the budget).
nvga_ret_t NVGAVidMemory::deallocPhysical()   // slot 62
{
    NVGA_SLOT("NVGAVidMemory::deallocPhysical");
    nv.backed = 0;
    return 0;
}
