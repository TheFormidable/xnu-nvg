// SPDX-License-Identifier: GPL-3.0-only
// NVGAccelerator A4, increment 1 (2508c38b:docs/historico/diseno/NVGA-A4-superficies.md §1, §5.2): NVGA's own user client in the accelerator
// (NVGA_UC_CONTROL, include/nvga_abi.h) and IOSurface planes in video memory over NVGA's own RM client. Mac SDK only,
// like nvga_gate.cpp.
//
//  - The user client serves CAPS, SURF_GRANT, SURF_DIRTY, SURF_EXPORT, SURF_STATE and HOLD (increment 2a: open, arm by
//    RM handles or from an exported timeline with NVGA_HOLD_ARM_FD, cancel). PRESENT_STATS and PRESENT_SUBMIT
//    are nvga_present.cpp's (A5). CAPS announces nothing (caps 0) until each capability has been validated on the card (nvga_ctl surf, §4).
//  - A surface is looked up for the calling task (IOSurfaceRoot::lookupSurface: the task must hold it). Its plane is
//    registered in the nvga core on first use, with the IOSurface's own properties and a sub-range of its memory
//    descriptor as the system-memory side of page-on/page-off (rm/nvga_rm.c copies it through BAR1 in 16 MiB chunks).
//  - The core runs under the family's own lock (IOGraphicsAccelerator2's lock at +0x88, taken the way the family takes
//    it, 25G342): the family will call NVGA's resources under that lock (increment 2: pageoff/pageon), so it is the only
//    lock around the core and there is a single lock order.
//  - Lifetime in increment 1: NVGA holds the IOSurface (retained) while its plane is registered. A plane is given back
//    (paged off first if its video memory holds the newest content, then its video memory freed) when it has no grant,
//    hold, CPU lock or scan-out left: after a refused grant, and when a task's NVGA client closes.
//  - Increment 2b (nvga_cache.cpp, §9): a grant or an export goes through the IOSurface's device cache for NVGA. The
//    plane is then bound to the cache's resource, which owns its life: NVGA does not hold the IOSurface, and the
//    plane goes when the IOSurface lets the cache go (NVGAResource::free). Planes no cache owns (a flip's) keep the
//    increment 1 rules. IOSurfaces are released only after the family's lock is let go (a4_drain).
// Nothing here is declared working until it ran on the card.
#include "NVGAccelerator.h"
#include "nvga_selstat.h"
#include "nvga_ro_memo.h"
#include <IOKit/IOLib.h>
#include <IOKit/IOLocks.h>
#include <IOKit/IOMemoryDescriptor.h>
#include <IOKit/IOSubMemoryDescriptor.h>
#include <IOKit/IOUserClient.h>
#include <kern/clock.h>
#include <sys/proc.h>
#include <sys/sysctl.h>
#include <sys/kauth.h>
#include <kern/sched_prim.h>
#include <libkern/OSAtomic.h>
#include <libkern/c++/OSDictionary.h>
#include <string.h>

extern "C" {
#include "nvga_abi.h"
#include "nvga_core.h"
#include "nvga_rm.h"
#include "nvga_version.h"
}
#include "nvga_cache_model.h"

// IOSurface (com.apple.iokit.IOSurface 393.5.11, Boot KC) and IOAcceleratorFamily2 symbols that no SDK header
// declares, by their exported names on 25G342. The return widths were read from the KC: width, height, bytes per row,
// alloc size and the plane geometry are 64-bit loads; plane count, pixel format and cache mode are 32-bit.
extern "C" {
OSObject *nvga_ios_lookup(IOService *root, uint32_t id, task_t task) __asm__("__ZN13IOSurfaceRoot13lookupSurfaceEjP4task");
IOMemoryDescriptor *nvga_ios_md(const OSObject *s) __asm__("__ZNK9IOSurface19getMemoryDescriptorEv");
uint32_t nvga_ios_format(const OSObject *s) __asm__("__ZNK9IOSurface14getPixelFormatEv");
uint64_t nvga_ios_width(const OSObject *s) __asm__("__ZNK9IOSurface8getWidthEv");
uint64_t nvga_ios_height(const OSObject *s) __asm__("__ZNK9IOSurface9getHeightEv");
uint64_t nvga_ios_bpr(const OSObject *s) __asm__("__ZNK9IOSurface14getBytesPerRowEv");
uint64_t nvga_ios_alloc(const OSObject *s) __asm__("__ZNK9IOSurface12getAllocSizeEv");
uint32_t nvga_ios_planes(const OSObject *s) __asm__("__ZNK9IOSurface13getPlaneCountEv");
uint32_t nvga_ios_cache(const OSObject *s) __asm__("__ZNK9IOSurface12getCacheModeEv");
uint32_t nvga_ios_id(const OSObject *s) __asm__("__ZNK9IOSurface12getSurfaceIDEv");
uint64_t nvga_ios_plane_off(const OSObject *s, uint32_t j) __asm__("__ZNK9IOSurface14getPlaneOffsetEj");
uint64_t nvga_ios_plane_size(const OSObject *s, uint32_t j) __asm__("__ZNK9IOSurface12getPlaneSizeEj");
uint64_t nvga_ios_plane_w(const OSObject *s, uint32_t j) __asm__("__ZNK9IOSurface13getPlaneWidthEj");
uint64_t nvga_ios_plane_h(const OSObject *s, uint32_t j) __asm__("__ZNK9IOSurface14getPlaneHeightEj");
uint64_t nvga_ios_plane_bpr(const OSObject *s, uint32_t j) __asm__("__ZNK9IOSurface19getPlaneBytesPerRowEj");
uint32_t nvga_ios_unlock_seed(const OSObject *s) __asm__("__ZNK9IOSurface13getUnlockSeedEv");   // 0.6.38
void nvga_fam_lock_busy(void *a) __asm__("__ZN22IOGraphicsAccelerator29lock_busyEv");
void nvga_fam_unlock_busy(void *a) __asm__("__ZN22IOGraphicsAccelerator211unlock_busyEv");
}

// 0.6.37: the plane table grows on demand, as the reference driver has no fixed table (its video memory lives per
// resource). It starts at NVGA_A4_PLANES_MIN and doubles when a registration finds it full and reclaiming freed nothing,
// up to NVGA_A4_PLANES_MAX (kernel memory only, never reached in use). 0.6.33-0.6.35 had 128, 256 and 512 fixed slots,
// and a game filling them left WindowServer's surfaces on the CPU route (K1 14-dic 21:52).
#define NVGA_A4_PLANES_MIN 256u
#define NVGA_A4_PLANES_MAX 16384u

// What NVGA keeps beside each core plane it registered (same index as the core's table).
struct nvga_a4_side {
    OSObject *surface;            // the IOSurface, retained while the plane is registered; NULL once bound
    IOMemoryDescriptor *sys;      // the plane's range of its memory descriptor (sys_cookie of the core plane)
    IOMemoryDescriptor *whole;    // sys's parent and the offset in it: the plane's identity (sys keeps whole alive)
    uint64_t whole_off;
    NVGAResource *res;            // A4 2b: the IOSurface's device cache resource that owns the plane (nvga_cache.cpp),
                                  // not retained: its free unbinds it first
    bool detached;                 // cache destroyed before safe retirement; prevent rebinding stale backing
    struct nvga_hist hist;         // for debug.nvga_dumpsurf; starts at the registration
};

struct nvga_a4 {
    struct nvg_rm_ptrs ptrs;
    uint32_t bus, slot, function;
    bool rm_open;
    uint32_t open_status;         // nvga_rm_open's, 0xffffffff before the first try
    struct nvga_rm rm;
    struct nvga_backend be;
    uint32_t (*rm_copy)(void *, uint32_t, uint64_t, uint64_t, int);   // nvga_rm's copy, wrapped by a4_copy
    uint32_t (*rm_copy_rows)(void *, uint32_t, uint64_t, uint32_t, uint32_t, uint32_t, uint32_t, int);   // 0.6.43, a4_copy_rows
    struct nvga core;
    struct nvga_plane *planes;    // cap entries each (0.6.37), the core's table; grown under the family's lock
    struct nvga_a4_side *side;
    uint32_t cap;
    IOService *volatile root;     // IOSurfaceRoot, retained
    // A4 2b: IOSurfaces given up under the family's lock, released after it (a4_drain): a last release frees the
    // IOSurface, whose device caches call the family, which takes IOSurface's locks before the family's
    OSObject **dead;              // cap entries
    uint32_t ndead;
};

// ---- the family's lock (IOGraphicsAccelerator2, 25G342: IOLock * at +0x88, its waiter count at +0x90) ----
// As the family's own lockers do it (IOAccelSharedUserClient2 and the others, read in the KC): count the waiter, take
// the lock, lock_busy, acceleratorDidLock; and the reverse. The reference driver's accelerator kext takes it the same way (nvFamLock).

// A4 2b: NVGA's own paths pin the lock (nvga_lock_owner.h): a page-off they cause (a device cache let go) waits with
// it held rather than let it go under them. Only the page-off itself takes it unpinned (nvga_cache.cpp).
static struct nvgak::fam_wait_stats g_fam_wait;
const struct nvgak::fam_wait_stats *nvgak::fam_wait() { return &g_fam_wait; }

static bool family_lock_(NVGAccelerator *a, bool pin)
{
    if (!a) return false;
    uint8_t *b = (uint8_t *) a;
    IOLock *lk = *(IOLock *volatile *) (b + 0x88);
    if (!lk)
        return false;
    OSIncrementAtomic((volatile SInt32 *) (b + 0x90));
    if (!IOLockTryLock(lk)) {   // A7: contended; how long it waited is what a stutter report needs
        uint64_t t0, t1;
        absolutetime_to_nanoseconds(mach_absolute_time(), &t0);
        IOLockLock(lk);
        absolutetime_to_nanoseconds(mach_absolute_time(), &t1);
        const uint64_t w = t1 - t0;
        __atomic_add_fetch(&g_fam_wait.waits, 1, __ATOMIC_RELAXED);
        __atomic_add_fetch(&g_fam_wait.ns, w, __ATOMIC_RELAXED);
        uint64_t m = __atomic_load_n(&g_fam_wait.max_ns, __ATOMIC_RELAXED);
        while (w > m && !__atomic_compare_exchange_n(&g_fam_wait.max_ns, &m, w, false, __ATOMIC_RELAXED, __ATOMIC_RELAXED)) {}
        if (w > 100000000ull) __atomic_add_fetch(&g_fam_wait.over100ms, 1, __ATOMIC_RELAXED);
    }
    __atomic_add_fetch(&g_fam_wait.locks, 1, __ATOMIC_RELAXED);
    OSDecrementAtomic((volatile SInt32 *) (b + 0x90));
    nvga_fam_lock_busy(a);
    a->acceleratorDidLock("NVGA", 0);
    if (pin)
        nvgak::owner_pin();
    return true;
}

static void family_unlock_(NVGAccelerator *a, bool pin)
{
    if (pin)
        nvgak::owner_unpin();
    a->acceleratorWillUnlock("NVGA", 0);
    nvga_fam_unlock_busy(a);
    IOLockUnlock(*(IOLock *volatile *) ((uint8_t *) a + 0x88));
}

static bool family_lock(NVGAccelerator *a) { return family_lock_(a, true); }
static void family_unlock(NVGAccelerator *a) { family_unlock_(a, true); }

// ---- what the RM backend needs from IOKit ----

static uint32_t sys_copy(void *ctx, uint64_t cookie, uint64_t off, volatile void *va, uint64_t bytes, int to_vram)
{
    (void) ctx;
    IOMemoryDescriptor *md = (IOMemoryDescriptor *) (uintptr_t) cookie;
    if (!md || off + bytes > md->getLength() || off + bytes < off)
        return 1;
    // va: a write-combined BAR1 kernel mapping (plain loads and stores). md is prepared by a4_copy around the copy.
    IOByteCount n = to_vram ? md->readBytes(off, (void *) va, bytes) : md->writeBytes(off, (const void *) va, bytes);
    return n == bytes ? 0 : 1;
}

static struct nvga_ro_memo g_ro_memo;   // surfaces not to ask for writable pages for a while (nvga_ro_memo.h)

// PA4 (19-dic): the plane's memory wired for as long as the copy engine keeps its pages registered (nvga_ce.c host_map),
// and its pages listed for the RM. A plane's memory descriptor is its IOSurface's range; while it is prepared its pages
// stay where they are, so the list stays true until host_unwire completes it.
static uint32_t sys_host_pages(void *ctx, uint64_t cookie, const uint64_t **phys, uint64_t *n, uint32_t *off)
{
    (void) ctx;
    *phys = nullptr; *n = 0; *off = 0;
    IOMemoryDescriptor *md = (IOMemoryDescriptor *) (uintptr_t) cookie;
    const uint64_t len = md ? md->getLength() : 0;
    if (!len || len > (1ull << 32))
        return 1;
    uint64_t now = 0;
    absolutetime_to_nanoseconds(mach_absolute_time(), &now);
    if (nvga_ro_memo_has(&g_ro_memo, cookie, now))
        return 1;
    if (md->prepare(kIODirectionInOut) != kIOReturnSuccess) {
        if (nvga_ro_memo_add(&g_ro_memo, cookie, now))
            IOLog("NVGA: host pages of a plane (%llu bytes) not wired for writing: copied through staging\n",
                  (unsigned long long) len);
        return 1;
    }
    IOByteCount seg = 0;
    const addr64_t first = md->getPhysicalSegment(0, &seg, kIOMemoryMapperNone);
    const uint64_t lead = first & 0xfffull;
    const uint64_t pages = (lead + len + 0xfffull) >> 12;
    uint64_t *a = first ? (uint64_t *) IOMalloc((vm_size_t) (pages * sizeof(uint64_t))) : nullptr;
    uint64_t k = 0;
    for (uint64_t pos = 0; a && pos < len;) {
        seg = 0;
        const addr64_t pa = md->getPhysicalSegment(pos, &seg, kIOMemoryMapperNone);
        // only the first segment may start inside a page: every later one starts where a page of the range starts
        if (!pa || !seg || (pos && (pa & 0xfffull))) { k = 0; break; }
        const uint64_t take = seg < len - pos ? seg : len - pos;
        for (uint64_t pg = pa & ~0xfffull; pg < pa + take && k < pages; pg += 0x1000)
            a[k++] = pg;
        pos += take;
    }
    if (!a || k != pages) {
        if (a) IOFree(a, (vm_size_t) (pages * sizeof(uint64_t)));
        md->complete(kIODirectionInOut);
        return 1;
    }
    *phys = a; *n = pages; *off = (uint32_t) lead;
    return 0;
}

static void sys_host_pages_done(void *ctx, const uint64_t *phys, uint64_t n)
{
    (void) ctx;
    if (phys) IOFree((void *) phys, (vm_size_t) (n * sizeof(uint64_t)));
}

static void sys_host_unwire(void *ctx, uint64_t cookie)
{
    (void) ctx;
    IOMemoryDescriptor *md = (IOMemoryDescriptor *) (uintptr_t) cookie;
    if (md) md->complete(kIODirectionInOut);
}

// H1: one reference never given back, so that the descriptor (and its parent) outlives the plane and stays wired.
static void sys_host_keep(void *ctx, uint64_t cookie)
{
    (void) ctx;
    IOMemoryDescriptor *md = (IOMemoryDescriptor *) (uintptr_t) cookie;
    if (md) md->retain();
}

// A1 (docs/A1-pageoff-sin-cerrojo.md): the copy engine's own lock, recursive, so that a page-off may copy without the
// family's lock while every other copy-engine user still runs under both (order: family, then this one).
static IORecursiveLock *g_ce_lock;
static void sys_ce_lock(void *ctx) { (void) ctx; if (g_ce_lock) IORecursiveLockLock(g_ce_lock); }
static void sys_ce_unlock(void *ctx) { (void) ctx; if (g_ce_lock) IORecursiveLockUnlock(g_ce_lock); }

static void sys_log(void *ctx, const char *what, uint64_t a, uint64_t b)
{
    (void) ctx;
    IOLog("NVGA: %s 0x%llx 0x%llx\n", what, (unsigned long long) a, (unsigned long long) b);
}

static uint64_t sys_now(void *ctx)
{
    (void) ctx;
    uint64_t ns = 0;
    absolutetime_to_nanoseconds(mach_absolute_time(), &ns);
    return ns;
}

// A4 (D-A12), as NVGAControl.cpp: the copy engine's and the holds' waits. wake runs in the RM's notification context
// (the semaphore surface's waiter callback): thread_wakeup only. sleep asserts the wait first and then looks at gen, so
// no wakeup is lost; when gen already moved, the thread wakes its own wait and thread_block returns at once.
extern "C" boolean_t PE_parse_boot_argn(const char *arg_string, void *arg_ptr, int max_arg);

static void sys_wake(void *ctx, volatile uint32_t *gen)
{
    (void) ctx;
    thread_wakeup_prim((event_t) gen, FALSE, THREAD_AWAKENED);
    nvgak::present_wake();   // P8: the display's worker, when it sleeps until a hold is reached (nvga_present.cpp)
}

static void sys_sleep(void *ctx, volatile uint32_t *gen, uint32_t seen, uint64_t ns)
{
    (void) ctx;
    if (*gen != seen)
        return;
    uint64_t us = ns / 1000;
    assert_wait_timeout((event_t) gen, THREAD_UNINT, (uint32_t) (us ? (us < 0xffffffffull ? us : 0xffffffffull) : 1),
                        NSEC_PER_USEC);
    if (*gen != seen)
        thread_wakeup_prim((event_t) gen, FALSE, THREAD_AWAKENED);
    thread_block(THREAD_CONTINUE_NULL);
}

// The seed-order rule (docs/REFACTOR.md), off unless asked: `sudo sysctl debug.nvga_seedorder=1|0` turns it on and off
// while running; the boot-arg nvgaseedorder=1 sets the initial value. Read at each grant.
static int g_seed_order;
static SYSCTL_INT(_debug, OID_AUTO, nvga_seedorder, CTLFLAG_RW | CTLFLAG_KERN, &g_seed_order, 0, "NVGA: upload CPU writes by seed order");
// debug.nvga_sampleup=1: each upload's history event carries in `status` how many of 256 points of the system memory were
// all zero at that moment (a buffer shown empty and repainted before the dump looks fine by then: Strata, reinicio30)
static int g_sample_up;
static SYSCTL_INT(_debug, OID_AUTO, nvga_sampleup, CTLFLAG_RW | CTLFLAG_KERN, &g_sample_up, 0, "NVGA: sample memory at each upload");
static uint32_t sys_black(IOMemoryDescriptor *md, uint32_t *zero);
static void a4_dump_request(void);   // debug.nvga_dumpsurf=1 (below)
static void a4_dump(struct nvga_a4 *s);
static int sysctl_dumpsurf SYSCTL_HANDLER_ARGS
{
    int v = 0;
    const int e = sysctl_handle_int(oidp, &v, 0, req);
    if (!e && req->newptr && v == 1)
        a4_dump_request();
    return e;
}
static SYSCTL_PROC(_debug, OID_AUTO, nvga_dumpsurf, CTLTYPE_INT | CTLFLAG_RW | CTLFLAG_KERN, nullptr, 0, sysctl_dumpsurf, "I",
                   "NVGA: write the planes' state to the log");
static struct nvga_a4 *g_a4;   // one accelerator: a4_copy finds the wrapped copy here

static int a4_wire(void *md, int dir)
{
    return ((IOMemoryDescriptor *) md)->prepare((IODirection) dir) != kIOReturnSuccess;
}

// The core's page-on/page-off: the IOSurface's pages are wired (prepare) for the copy and only for it.
static struct { volatile uint64_t calls, bytes, ns, max_ns, failed; } g_copy_stats[2];   // [0] page-off, [1] page-on

static uint32_t a4_copy(void *ctx, uint32_t rm_memory, uint64_t sys_cookie, uint64_t bytes, int to_vram)
{
    struct nvga_a4 *s = __atomic_load_n(&g_a4, __ATOMIC_ACQUIRE);
    IOMemoryDescriptor *md = (IOMemoryDescriptor *) (uintptr_t) sys_cookie;
    if (!s || !md)
        return 1;
    uint64_t t0 = 0, t1 = 0;
    absolutetime_to_nanoseconds(mach_absolute_time(), &t0);
    if (!to_vram)
        nvga_ro_memo_forget(&g_ro_memo, sys_cookie);   // a page-off writes it: ask for read and write again
    int dir = 0;
    if (nvga_wire_for_copy(&g_ro_memo, sys_cookie, t0, a4_wire, md, kIODirectionInOut,
                           to_vram ? kIODirectionOut : kIODirectionIn, &dir)) {
        IOLog("NVGA: A4: prepare de la IOSurface failed\n");
        return 1;
    }
    uint32_t st = s->rm_copy(ctx, rm_memory, sys_cookie, bytes, to_vram);
    absolutetime_to_nanoseconds(mach_absolute_time(), &t1);
    md->complete((IODirection) dir);
    const int k = to_vram ? 1 : 0;
    const uint64_t dt = t1 - t0;
    OSIncrementAtomic64((volatile SInt64 *) &g_copy_stats[k].calls);
    OSAddAtomic64((SInt64) bytes, (volatile SInt64 *) &g_copy_stats[k].bytes);
    OSAddAtomic64((SInt64) dt, (volatile SInt64 *) &g_copy_stats[k].ns);
    if (dt > g_copy_stats[k].max_ns) g_copy_stats[k].max_ns = dt;
    if (st) OSIncrementAtomic64((volatile SInt64 *) &g_copy_stats[k].failed);
    return st;
}

// 0.6.43 (IOSurface rows of 64 bytes): the same, for a plane whose video memory has the driver's rows (copy_rows)
static uint32_t a4_copy_rows(void *ctx, uint32_t rm_memory, uint64_t sys_cookie, uint32_t sys_pitch, uint32_t vram_pitch,
                             uint32_t row_bytes, uint32_t rows, int to_vram)
{
    struct nvga_a4 *s = __atomic_load_n(&g_a4, __ATOMIC_ACQUIRE);
    IOMemoryDescriptor *md = (IOMemoryDescriptor *) (uintptr_t) sys_cookie;
    if (!s || !md || !s->rm_copy_rows)
        return 1;
    uint64_t t0 = 0, t1 = 0;
    absolutetime_to_nanoseconds(mach_absolute_time(), &t0);
    if (!to_vram)
        nvga_ro_memo_forget(&g_ro_memo, sys_cookie);   // a page-off writes it: ask for read and write again
    int dir = 0;
    if (nvga_wire_for_copy(&g_ro_memo, sys_cookie, t0, a4_wire, md, kIODirectionInOut,
                           to_vram ? kIODirectionOut : kIODirectionIn, &dir)) {
        IOLog("NVGA: A4: prepare de la IOSurface failed\n");
        return 1;
    }
    uint32_t st = s->rm_copy_rows(ctx, rm_memory, sys_cookie, sys_pitch, vram_pitch, row_bytes, rows, to_vram);
    absolutetime_to_nanoseconds(mach_absolute_time(), &t1);
    md->complete((IODirection) dir);
    const int k = to_vram ? 1 : 0;
    const uint64_t dt = t1 - t0, bytes = (uint64_t) row_bytes * rows;
    OSIncrementAtomic64((volatile SInt64 *) &g_copy_stats[k].calls);
    OSAddAtomic64((SInt64) bytes, (volatile SInt64 *) &g_copy_stats[k].bytes);
    OSAddAtomic64((SInt64) dt, (volatile SInt64 *) &g_copy_stats[k].ns);
    if (dt > g_copy_stats[k].max_ns) g_copy_stats[k].max_ns = dt;
    if (st) OSIncrementAtomic64((volatile SInt64 *) &g_copy_stats[k].failed);
    return st;
}

// ioreg "nvga-copy-stats": page-off (the CPU reads video memory, BAR1 reads ran at 9 MiB/s on the 11th K1) and page-on
// counted, with the bytes and the wall time they took. K1 24H241 15:51: WindowServer's thread spent 90% in the kernel
// at 12 flips a second and nothing said where.
void nvgak::a4_publish_copy_stats(NVGAccelerator *a)
{
    OSDictionary *d = OSDictionary::withCapacity(16);
    if (!d)
        return;
    static const char *const names[2] = { "page-off", "page-on" };
    for (int k = 0; k < 2; k++) {
        char key[32];
        const struct { const char *suffix; uint64_t v; } kv[] = {
            { "-calls", g_copy_stats[k].calls }, { "-mib", g_copy_stats[k].bytes >> 20 },
            { "-ms", g_copy_stats[k].ns / 1000000ull }, { "-max-ms", g_copy_stats[k].max_ns / 1000000ull },
            { "-failed", g_copy_stats[k].failed },
        };
        for (unsigned i = 0; i < sizeof kv / sizeof kv[0]; i++) {
            snprintf(key, sizeof key, "%s%s", names[k], kv[i].suffix);
            if (OSNumber *n = OSNumber::withNumber(kv[i].v, 64)) { d->setObject(key, n); n->release(); }
        }
    }
    // the direct copy on the IOSurface's own pages (PA4): host-copies still 0 means every copy goes through staging, and
    // host-status is then the RM's refusal (0: none). Read without the lock: perf_stop has run before a4_stop frees a4.
    if (const struct nvga_a4 *s = a->a4; s && s->rm_open) {
        const struct nvga_ce &ce = s->rm.ce;
        const struct { const char *key; uint64_t v; } host[] = {
            { "host-copies", ce.st.host_copies }, { "host-maps", ce.st.host_maps }, { "host-hits", ce.st.host_hits },
            { "host-evicted", ce.st.host_evicted }, { "host-refused", ce.st.host_refused }, { "host-status", ce.host_status },
        };
        for (const auto &h : host)
            if (OSNumber *n = OSNumber::withNumber(h.v, 64)) { d->setObject(h.key, n); n->release(); }
    }
    a->setProperty("nvga-copy-stats", d);
    d->release();
}

// ---- state ----

static bool a4_alloc(struct nvga_a4 *s, uint32_t cap);   // the plane table (below, with a4_grow)

bool nvgak::a4_init(NVGAccelerator *a, const struct nvg_rm_ptrs *ptrs, uint32_t bus, uint32_t slot, uint32_t function)
{
    struct nvga_a4 *s = (struct nvga_a4 *) IOMalloc(sizeof(*s));
    if (!s)
        return false;
    bzero(s, sizeof(*s));
    if (!a4_alloc(s, NVGA_A4_PLANES_MIN)) {
        IOFree(s, sizeof(*s));
        return false;
    }
    s->ptrs = *ptrs;
    s->bus = bus, s->slot = slot, s->function = function;
    s->open_status = 0xffffffffu;
    a->a4 = s;
    __atomic_store_n(&g_a4, s, __ATOMIC_RELEASE);
    return true;
}

// Under the family's lock. NVGA's RM side (as NVGAControl::openRM, validated in the 11th K1): its own client, device
// and subdevice on the GPU of the accelerator's PCI function. A failure is reported and retried on the next call.
static bool a4_open(NVGAccelerator *a, struct nvga_a4 *s)
{
    if (s->rm_open)
        return true;
    if (!g_ce_lock)
        g_ce_lock = IORecursiveLockAlloc();
    struct nvga_rm_sys sys = { nullptr, sys_copy, sys_log, sys_now, sys_wake, sys_sleep, sys_ce_lock, sys_ce_unlock,
                               nullptr, nullptr, nullptr };
    // PA4: the copy engine on the IOSurface's own pages (no staging); nvgahost=0 keeps every copy on the staging buffers
    uint32_t host = 1;
    if (!(PE_parse_boot_argn("nvgahost", &host, sizeof host) && host == 0)) {
        sys.host_pages = sys_host_pages; sys.host_pages_done = sys_host_pages_done; sys.host_unwire = sys_host_unwire;
        sys.host_keep = sys_host_keep;
    }
    s->open_status = nvga_rm_open(&s->rm, &s->ptrs, 0, s->bus, s->slot, s->function, &sys);
    s->rm_open = s->open_status == 0;
    if (s->rm_open) {
        // D-A12: the family's page-on/off stays on BAR1 (validated in the 11th K1) until the copy engine has passed its
        // K1 through NVGAControl (`nvga_ctl ce`, 2508c38b:docs/historico/diseno/NVGA-A4-copy-engine.md §7); nvgace=1 lets it try the copy
        // engine first (mode AUTO: BAR1 whenever the channel is not up or breaks) and holds to wake by callback.
        // validated on the card (K1 since 15-dic): on by default, nvgace=0 holds to BAR1
        uint32_t ce = 1;
        const bool try_ce = !(PE_parse_boot_argn("nvgace", &ce, sizeof ce) && ce == 0);
        nvga_ce_set_mode(&s->rm, try_ce ? NVGA_COPY_AUTO : NVGA_COPY_BAR1);
        a->setProperty("nvga-copy-mode", try_ce ? "auto" : "bar1");
        // Holds' RM waiters (REGISTER_WAITER on the writer's semaphore) under the same switch: off, holds are polled as
        // in 0.4.x, until the callback path has passed `nvga_ctl ce` on the card.
        nvga_rm_sem_wakeups(&s->rm, try_ce ? 1 : 0);
        a->setProperty("nvga-hold-wakeups", try_ce ? "callback" : "polled");
        nvga_rm_backend(&s->rm, &s->be);
        s->rm_copy = s->be.copy;
        s->be.copy = a4_copy;
        s->rm_copy_rows = s->be.copy_rows;
        s->be.copy_rows = s->rm_copy_rows ? a4_copy_rows : nullptr;
        nvgak::present_attach(a, &s->rm, &s->be);   // A5: scan-out memory and flips (nvga_present.cpp)
        nvga_init(&s->core, &s->be, s->planes, s->cap, NVGA_A4_BUDGET);
        // 0.6.43: planes of rows not a multiple of 128 bytes get video memory of the driver's rows (route P1 instead of
        // P3); nvgapitch=0 keeps the IOSurface's rows in video memory, as before
        uint32_t pitch_rows = 1;
        if (PE_parse_boot_argn("nvgapitch", &pitch_rows, sizeof pitch_rows) && pitch_rows == 0)
            nvga_set_pitch_rows(&s->core, 0);
        int order = 0;
        g_seed_order = PE_parse_boot_argn("nvgaseedorder", &order, sizeof order) && order == 1;
        sysctl_register_oid(&sysctl__debug_nvga_seedorder);
        sysctl_register_oid(&sysctl__debug_nvga_dumpsurf);
        sysctl_register_oid(&sysctl__debug_nvga_sampleup);
        a->setProperty("nvga-pitch-rows", s->core.pitch_rows ? "driver" : "iosurface");
    }
    IOLog("NVGA: A4: RM %s (0x%x), gpu 0x%x, cliente 0x%x\n", s->rm_open ? "abierto" : "no abierto", s->open_status,
          s->rm.gpu_id, s->rm.h_client);
    a->setProperty("nvga-rm", s->rm_open ? "open" : "open-failed");
    a->setProperty("nvga-rm-open-status", s->open_status, 32);
    return s->rm_open;
}

static IOService *a4_root(struct nvga_a4 *s)
{
    IOService *r = __atomic_load_n(&s->root, __ATOMIC_ACQUIRE);
    if (r)
        return r;
    OSDictionary *m = IOService::serviceMatching("IOSurfaceRoot");
    if (!m)
        return nullptr;
    r = IOService::waitForMatchingService(m, 5ull * 1000 * 1000 * 1000);   // retained
    m->release();
    if (!r)
        return nullptr;
    IOService *none = nullptr;
    if (!__atomic_compare_exchange_n(&s->root, &none, r, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        r->release();
        r = none;
    }
    return r;
}

static int plane_slot(struct nvga_a4 *s, uint32_t surface, uint32_t plane)
{
    for (uint32_t i = 0; i < s->cap; i++)
        if (s->planes[i].surface == surface && s->planes[i].plane == plane)
            return (int) i;
    return -1;
}

// The plane `plane` of the IOSurface `surf` as NVGA registers it: its offset in the IOSurface's memory descriptor and
// its description. NVGA_ST_OK or the refusal. Takes no lock.
static uint32_t plane_geometry(OSObject *surf, uint32_t plane, IOMemoryDescriptor **mdp, uint64_t *offp,
                               struct nvga_plane_desc *dp)
{
    uint32_t count = nvga_ios_planes(surf);
    if (count == 0 ? plane != 0 : plane >= count)
        return NVGA_ST_NO_SURFACE;
    IOMemoryDescriptor *md = nvga_ios_md(surf);
    if (!md)
        return NVGA_ST_NO_SURFACE;
    uint64_t md_len = md->getLength(), off, size, width, height, pitch;
    struct nvga_plane_desc d;
    bzero(&d, sizeof(d));
    if (count == 0) {
        off = 0;
        size = nvga_ios_alloc(surf);
        width = nvga_ios_width(surf);
        height = nvga_ios_height(surf);
        pitch = nvga_ios_bpr(surf);
    } else {
        off = nvga_ios_plane_off(surf, plane);
        size = nvga_ios_plane_size(surf, plane);
        width = nvga_ios_plane_w(surf, plane);
        height = nvga_ios_plane_h(surf, plane);
        pitch = nvga_ios_plane_bpr(surf, plane);
    }
    // 0.6.45 (K1 17-dic, 0.6.44's log: a two-plane 1920x1080 surface, plane 1 at 18696320 said 9200064 bytes but the memory
    // ends 8927104 after it): the plane's rows fit, its size counts padding past the memory; the plane is what is there.
    if (count && off < md_len && size > md_len - off && height <= (md_len - off) / (pitch ? pitch : 1))
        size = md_len - off;
    // 0.6.47 (K1 17-dic reinicio6, surface 33: 258x258, 1040 bytes a row, size 268312 = 257 rows + 1032): the size leaves
    // out the last row's padding, which every copy of whole rows touches. For a plane nothing follows (one plane, or the
    // last) the memory holds it: the plane is its whole rows. Another plane's first bytes are never taken.
    if ((!count || plane + 1 == count) && pitch && height && off < md_len && height <= UINT64_MAX / pitch &&
        size < pitch * height && pitch * height <= md_len - off)
        size = pitch * height;
    // Reject narrowing and out-of-bounds geometry before importing a plane into the ICD.
    if (!size || off >= md_len || size > md_len - off ||
        !width || !height || !pitch || width > UINT32_MAX ||
        height > UINT32_MAX || pitch > UINT32_MAX ||
        height > size / pitch) {
        // 0.6.44 (K1 17-dic, WindowServer's IOSurface 58 plane 1, RG16 1920x1080: "bind of surface 58 plane 1 refused:
        // 0x80000008"): what the IOSurface said, so a refused plane can be told apart from a geometry read wrong
        static volatile uint32_t n_geo;
        const uint32_t n = __atomic_add_fetch(&n_geo, 1u, __ATOMIC_RELAXED);
        if (!(n & (n - 1)) || !(n & 1023))
            IOLog("NVGA: 0.6.44 superficie %u plano %u de %u: geometria rechazada (off %llu size %llu md %llu %llux%llu bpr %llu); %u\n",
                  nvga_ios_id(surf), plane, count, (unsigned long long) off, (unsigned long long) size,
                  (unsigned long long) md_len, (unsigned long long) width, (unsigned long long) height,
                  (unsigned long long) pitch, n);
        return NVGA_ST_UNSUPPORTED;
    }
    d.width = (uint32_t) width;
    d.height = (uint32_t) height;
    d.bytes_per_row = (uint32_t) pitch;
    // Never round a multi-plane subrange into adjacent chroma/luma storage.
    // RM may pad its own VRAM allocation, but DMA into IOSurface is bounded
    // by the actual logical plane.
    uint64_t bytes = size;
    if (!count && size <= UINT64_MAX - 0xfffull) {
        const uint64_t rounded = (size + 0xfffull) & ~0xfffull;
        if (rounded <= md_len - off)
            bytes = rounded;
    }
    d.format = nvga_ios_format(surf);
    d.bytes = bytes;
    d.layout = NVGA_LAYOUT_PITCH;
    d.cpu_cacheable = nvga_ios_cache(surf) == 0;   // the IOSurface's default (cacheable) CPU mapping
    d.vram_min = nvga_vram_min(d.bytes_per_row, d.height);   // 0.5.9: the ICD's padded layout must fit the grant
    *mdp = md, *offp = off, *dp = d;
    return NVGA_ST_OK;
}

static void a4_dump_request(void)
{
    NVGAccelerator *a = nvgak::accelerator();
    if (!a || !family_lock(a))
        return;
    if (a->a4 && a->a4->rm_open)
        a4_dump(a->a4);
    family_unlock(a);
}

uint64_t nvgak::a4_plane_bytes(OSObject *surf, uint32_t plane, uint64_t *bpr, uint64_t *vram)
{
    IOMemoryDescriptor *md;
    uint64_t off;
    struct nvga_plane_desc d;
    if (!surf || plane_geometry(surf, plane, &md, &off, &d) != NVGA_ST_OK)
        return 0;
    if (bpr)
        *bpr = d.bytes_per_row;
    if (vram)
        *vram = d.vram_min > d.bytes ? d.vram_min : d.bytes;
    return d.bytes;
}

uint64_t nvgak::a4_plane_offset(OSObject *surf, uint32_t plane)
{
    IOMemoryDescriptor *md;
    uint64_t off;
    struct nvga_plane_desc d;
    if (!surf || plane_geometry(surf, plane, &md, &off, &d) != NVGA_ST_OK)
        return 0;
    return off;
}

// Under the family's lock, RM open. The plane `plane` (an index, NVGA_PLANE_RANGED stripped) of the IOSurface `surf`
// (looked up for the caller) in the core: registered now if it is not yet. NVGA_ST_OK or the refusal. keep: NVGA
// holds the IOSurface while the plane is registered (a plane no device cache owns, increment 1).
// Under the family's lock. An IOSurface id is reused once its surface is gone, and our grants keep the old plane's slot
// until the task ends: a slot of this id on other memory belongs to a dead surface (K1 24H241 18:03: surface 4 was
// 1920x1080, then 1920x24 with the old 8 MB of video memory, and every bind of a reused id answered BUSY). Dropped:
// RM keeps the video memory while a client still holds its dup of it. A slot a device cache or a flip still holds stays.
static void a4_drop_stale(struct nvga_a4 *s, OSObject *surf, uint32_t id)
{
    IOMemoryDescriptor *md = surf && id ? nvga_ios_md(surf) : nullptr;
    if (!md)
        return;
    for (uint32_t k = 0; k < s->cap; k++) {
        struct nvga_plane *p = &s->planes[k];
        if (p->surface != id || !s->side[k].sys || s->side[k].res || s->side[k].surface || s->side[k].whole == md ||
            p->po_inflight)   // A1: an unlocked page-off still copies into its memory
            continue;
        IOLog("NVGA: A4: superficie %u plano %u: el id es de otra IOSurface ahora; plano viejo retirado\n", id, p->plane);
        nvga_plane_remove(&s->core, id, p->plane);
        if (s->rm_open && s->side[k].sys) nvga_ce_host_forget(&s->rm, (uint64_t) (uintptr_t) s->side[k].sys);   // PA4
        OSSafeReleaseNULL(s->side[k].sys);
        s->side[k].whole = nullptr;
        s->side[k].detached = false;
    }
}

static uint32_t a4_reclaim(struct nvga_a4 *s);
static void hist_add(struct nvga_a4 *s, int k, char what, uint32_t status);

static bool a4_alloc(struct nvga_a4 *s, uint32_t cap)
{
    struct nvga_plane *p = (struct nvga_plane *) IOMalloc(sizeof(*p) * cap);
    struct nvga_a4_side *sd = (struct nvga_a4_side *) IOMalloc(sizeof(*sd) * cap);
    OSObject **dd = (OSObject **) IOMalloc(sizeof(*dd) * cap);
    if (!p || !sd || !dd) {
        if (p) IOFree(p, sizeof(*p) * cap);
        if (sd) IOFree(sd, sizeof(*sd) * cap);
        if (dd) IOFree(dd, sizeof(*dd) * cap);
        return false;
    }
    bzero(p, sizeof(*p) * cap); bzero(sd, sizeof(*sd) * cap); bzero(dd, sizeof(*dd) * cap);
    const uint32_t old = s->cap;
    if (old) {
        memcpy(p, s->planes, sizeof(*p) * old);
        memcpy(sd, s->side, sizeof(*sd) * old);
        memcpy(dd, s->dead, sizeof(*dd) * s->ndead);
        IOFree(s->planes, sizeof(*p) * old);
        IOFree(s->side, sizeof(*sd) * old);
        IOFree(s->dead, sizeof(*dd) * old);
    }
    s->planes = p; s->side = sd; s->dead = dd; s->cap = cap;
    return true;
}

// Under the family's lock (0.6.37): doubles the plane table. Planes are named by (surface, plane), never by address,
// outside one locked call, so moving them is safe; the core is pointed at the new table.
static bool a4_grow(struct nvga_a4 *s)
{
    if (s->cap >= NVGA_A4_PLANES_MAX)
        return false;
    const uint32_t old = s->cap, cap = old * 2 > NVGA_A4_PLANES_MAX ? NVGA_A4_PLANES_MAX : old * 2;
    if (!a4_alloc(s, cap)) {
        IOLog("NVGA: 0.6.37 A4: sin memoria para crecer la tabla de planos de %u a %u\n", old, cap);
        return false;
    }
    s->core.planes = s->planes; s->core.nplanes = cap;
    IOLog("NVGA: 0.6.37 A4: tabla de planos de %u a %u\n", old, cap);
    return true;
}

static uint32_t a4_plane(struct nvga_a4 *s, OSObject *surf, uint32_t id, uint32_t plane, task_t task, bool keep)
{
    a4_drop_stale(s, surf, id);
    const int existing = plane_slot(s, id, plane);
    if (existing >= 0)
        return s->side[existing].detached ? NVGA_ST_BUSY : NVGA_ST_OK;
    IOMemoryDescriptor *md;
    uint64_t off;
    struct nvga_plane_desc d;
    uint32_t gst = plane_geometry(surf, plane, &md, &off, &d);
    if (gst != NVGA_ST_OK)
        return gst;
    const uint64_t bytes = d.bytes;
    IOSubMemoryDescriptor *sub = IOSubMemoryDescriptor::withSubRange(md, off, bytes, kIODirectionInOut);
    if (!sub)
        return NVGA_ST_LIMIT;
    uint32_t st = nvga_plane_add(&s->core, id, plane, (uint64_t) (uintptr_t) task, &d, (uint64_t) (uintptr_t) sub);
    if (st == NVGA_ST_LIMIT && (a4_reclaim(s) || a4_grow(s)))   // 0.6.35: detached planes back; 0.6.37: else grow
        st = nvga_plane_add(&s->core, id, plane, (uint64_t) (uintptr_t) task, &d, (uint64_t) (uintptr_t) sub);
    int k = st == NVGA_ST_OK ? plane_slot(s, id, plane) : -1;
    if (k < 0) {
        sub->release();
        return st == NVGA_ST_OK ? NVGA_ST_INVALID : st;
    }
    if (keep)
        surf->retain();
    s->side[k].surface = keep ? surf : nullptr;
    s->side[k].sys = sub;
    s->side[k].whole = md;
    s->side[k].whole_off = off;
    s->side[k].res = nullptr;
    s->side[k].detached = false;
    bzero(&s->side[k].hist, sizeof(s->side[k].hist));
    hist_add(s, k, 'A', 0);
    // 0.6.38, from the registration on: a CPU write between the first page-on (at the bind) and the first grant was not
    // seen (seed unknown) and video memory kept the bind's content (black WebKit tile, 23-dic)
    if (surf)
        nvga_seed_note(&s->core, id, plane, nvga_ios_unlock_seed(surf));
    return NVGA_ST_OK;
}

// Black WebKit tiles (23-dic), no behaviour change: who marks a tile-sized plane GPU-written and what the IOSurface's
// counters said then and at each upload. A mark with no later move of +0xc by the writer, followed by refused CPU writes,
// names the process that only reads it. Under the family's lock; the first 4000 lines of a boot.
static void diag_tile(struct nvga_a4 *s, OSObject *surf, uint32_t id, uint32_t plane, const char *what)
{
    static uint32_t n, n_big;
    static struct { uint32_t surface, pid, valid; char what; } seen[64];
    static uint32_t next;
    struct nvga_surf_state st = { .surface = id, .plane = plane };
    nvga_state(&s->core, &st);
    if (st.status != NVGA_ST_OK)
        return;
    const bool tile = st.bytes == 1048576 || st.bytes == 778240;
    // a large plane (a page's background layer, 23-dic) is marked every frame: one line per change of who, what or state
    if (!tile) {
        if (st.bytes < 4ull << 20 || n_big >= 2000)
            return;
        for (const auto &e : seen)
            if (e.surface == id && e.pid == (uint32_t) proc_selfpid() && e.valid == st.valid && e.what == what[0])
                return;
        seen[next++ % 64] = { id, (uint32_t) proc_selfpid(), st.valid, what[0] };
        ++n_big;
    } else if (n >= 4000) {
        return;
    } else {
        ++n;
    }
    char who[32] = "";
    proc_selfname(who, (int) sizeof(who));
    const uint64_t c = nvgak::cache_counters(surf);
    IOLog("NVGA: diag %s %s: superficie %u plano %u (%llu B) por %s[%d], valid %u, +0xc %u, +0x10 %u\n",
          tile ? "tile" : "layer", what, id, plane, (unsigned long long) st.bytes, who, proc_selfpid(), st.valid,
          (uint32_t) c, (uint32_t) (c >> 32));
}

// Under the family's lock: one event of plane k's history (nvga_cache_model.h).
static void hist_add(struct nvga_a4 *s, int k, char what, uint32_t status)
{
    if (k < 0)
        return;
    uint64_t ns = 0;
    absolutetime_to_nanoseconds(mach_absolute_time(), &ns);
    struct nvga_hist_ev *e = nvga_hist_add(&s->side[k].hist, what, (uint32_t) proc_selfpid(), s->planes[k].valid, status,
                                           (uint32_t) (ns / 1000000ull));
    if (e)
        proc_selfname(e->who, (int) sizeof(e->who));
}

// How many of 256 points spread over the plane's system memory are black (first three bytes zero): tells a layer whose
// painter left it black from one that has content there and shows black (25-dic, Strata's page background). Read only.
static uint32_t sys_black(IOMemoryDescriptor *md, uint32_t *zero)
{
    *zero = 0;
    const uint64_t len = md ? md->getLength() : 0;
    if (len < 4096 || md->prepare(kIODirectionOut) != kIOReturnSuccess)
        return ~0u;
    uint32_t black = 0;
    for (uint32_t i = 0; i < 256; i++) {
        uint8_t px[4] = { 1, 1, 1, 1 };
        md->readBytes((((len - 4) * i) / 255) & ~3ull, px, sizeof(px));
        black += !px[0] && !px[1] && !px[2];
        *zero += !px[0] && !px[1] && !px[2] && !px[3];   // never painted or emptied, not painted black
    }
    md->complete(kIODirectionOut);
    return black;
}

// `sudo sysctl debug.nvga_dumpsurf=1` with a black layer on screen: every plane of 512 KiB or more with its state, the
// IOSurface's counters against what NVGA last saw, and its last events. Under the family's lock.
static void a4_dump(struct nvga_a4 *s)
{
    uint64_t ns = 0;
    absolutetime_to_nanoseconds(mach_absolute_time(), &ns);
    IOLog("NVGA: dumpsurf at %u ms\n", (uint32_t) (ns / 1000000ull));
    for (uint32_t k = 0; k < s->cap; k++) {
        const struct nvga_plane *p = &s->planes[k];
        if (!p->surface || p->desc.bytes < (512ull << 10))
            continue;
        OSObject *surf = s->side[k].surface ? s->side[k].surface : nvgak::cache_surface(s->side[k].res);
        const uint64_t c = surf ? nvgak::cache_counters(surf) : 0;
        uint32_t zero = 0;
        const uint32_t black = sys_black(s->side[k].sys, &zero);
        IOLog("NVGA: dumpsurf %u.%u %ux%u %llu B valid %u writes %llu why %u seed %u/%u(%s) +0xc %u +0x10 %u%s sys-black %u/256 zero %u\n",
              p->surface, p->plane, p->desc.width, p->desc.height, (unsigned long long) p->desc.bytes, p->valid,
              (unsigned long long) p->writes, p->vram_why, p->seed, surf ? nvga_ios_unlock_seed(surf) : 0,
              p->seed_known ? "known" : "unknown", (uint32_t) c, (uint32_t) (c >> 32),
              s->side[k].detached ? " detached" : "", black, zero);
        const struct nvga_hist *h = &s->side[k].hist;
        for (uint32_t i = h->n > NVGA_HIST ? h->n - NVGA_HIST : 0; i < h->n; i++) {
            const struct nvga_hist_ev *e = &h->ev[i % NVGA_HIST];
            IOLog("NVGA: dumpsurf %u.%u   %c %s[%u] valid %u status %u x%u at %u ms\n", p->surface, p->plane, e->what,
                  e->who, e->pid, e->valid, e->status, e->count, e->ms);
        }
    }
}

// Under the family's lock: an IOSurface to release once the lock is let go.
static void a4_defer(struct nvga_a4 *s, OSObject *o)
{
    if (!o)
        return;
    if (s->ndead < s->cap)
        s->dead[s->ndead++] = o;
    else
        o->release();   // cannot happen: one per plane slot between two drains; released here rather than leaked
}

// Without the family's lock: release what a4_defer kept, one at a time.
static void a4_drain(NVGAccelerator *a)
{
    struct nvga_a4 *s = a->a4;
    while (s && __atomic_load_n(&s->ndead, __ATOMIC_RELAXED)) {   // a stale read only skips or repeats a check
        OSObject *o = nullptr;
        if (!family_lock(a))
            return;
        if (s->ndead)
            o = s->dead[--s->ndead];
        family_unlock(a);
        if (!o)
            return;
        o->release();
    }
}

// Under the family's lock. Give back a plane NVGA registered once nothing holds it: no grant, hold, CPU lock or
// scan-out. Its video memory, if it holds the newest content, is paged off first; a plane whose page-off fails is kept
// (and logged by the core), never dropped with its content. force (stop): without looking at grants or holds.
// grants_too (0.6.35): a detached plane (its device cache is gone) is given back even with grants left. They are
// other tasks' rights to dup the memory: the RM keeps the memory while any dup of it lives, the revoke only stops new
// ones. A plane whose IOSurface is still alive comes back on its next bind, with its content paged off below.
static void a4_sweep(struct nvga_a4 *s, uint32_t k, bool force, bool grants_too = false)
{
    struct nvga_plane *p = &s->planes[k];
    if (!p->surface || !s->side[k].sys || p->po_inflight)   // A1: never under an unlocked page-off's copy
        return;
    if (s->side[k].res && !force)
        return;   // A4 2b: a device cache owns the plane; it goes with the resource (NVGAResource::free)
    if (!force) {
        if (p->cpu_locks || p->scanout || p->kernel_pins)
            return;
        for (unsigned j = 0; j < NVGA_MAX_GRANTS && !(grants_too && s->side[k].detached); j++)
            if (p->grants[j].task)
                return;
        // retires only holds whose semaphore got there; unresolved holds pin this plane
        if (!nvga_ready(&s->core, p->surface, p->plane))
            return;
    }
    /* Nobody but this table holds the IOSurface any more (its last task closed, as WindowServer at shutdown): its
     * content can never be read again, so it is not paged off. Copying every such plane back through BAR1 under the
     * family's and the CPU lock is what held WindowServer's exit for minutes (shutdown_stall 11-dic 01:33, 15:15,
     * 13-dic 13:18: clientClose -> a4_sweep -> pageoff -> bcopy, ps_run and a4_reap_detached waiting behind). */
    const bool orphan = s->side[k].surface && s->side[k].surface->getRetainCount() <= 1;
    if (p->rm_memory && !(p->valid & NVGA_VALID_SYS) && !orphan) {
        uint32_t st = nvga_cpu_lock(&s->core, p->surface, p->plane, 0);
        if (st == NVGA_ST_OK)
            nvga_cpu_unlock(&s->core, p->surface, p->plane);
        else if (!force)
            return;
        else
            IOLog("NVGA: A4: superficie %u plano %u: page-off al parar 0x%x; su VRAM se pierde\n", p->surface, p->plane, st);
    }
    nvga_plane_remove(&s->core, p->surface, p->plane);
    if (s->rm_open && s->side[k].sys) nvga_ce_host_forget(&s->rm, (uint64_t) (uintptr_t) s->side[k].sys);   // PA4
    OSSafeReleaseNULL(s->side[k].sys);
    a4_defer(s, s->side[k].surface);
    s->side[k].surface = nullptr;
    s->side[k].detached = false;
    if (s->side[k].res) {   // stop: the resource outlives the plane and must not touch it again
        s->side[k].res->nv.id = 0;
        s->side[k].res = nullptr;
    }
}

// Under the family's lock (0.6.35): give back the detached planes that only grants keep. Used when the table is
// three quarters full and when a registration found it full. Returns how many slots it freed.
static uint32_t a4_reclaim(struct nvga_a4 *s)
{
    uint32_t freed = 0;
    for (uint32_t k = 0; k < s->cap; k++)
        if (s->side[k].detached && s->planes[k].surface) {
            a4_sweep(s, k, false, true);
            freed += s->planes[k].surface ? 0 : 1;
        }
    static uint64_t calls;
    const uint64_t n = ++calls;
    if (freed && (!(n & (n - 1)) || !(n & 255)))
        IOLog("NVGA: 0.6.35 A4: %u planos sueltos (sin caché, solo grants) devueltos; llamada %llu\n", freed, (unsigned long long) n);
    return freed;
}

static uint32_t a4_used(const struct nvga_a4 *s)
{
    uint32_t n = 0;
    for (uint32_t k = 0; k < s->cap; k++)
        n += s->planes[k].surface ? 1 : 0;
    return n;
}

// Publisher work loop is cancelled before a4_stop. Reap detached planes
// independently of future user-client closes, without reclaiming live caches.
void nvgak::a4_reap_detached(NVGAccelerator *a)
{
    if (!a || !family_lock(a)) return;
    struct nvga_a4 *s = a->a4;
    if (s && s->rm_open) {
        for (uint32_t k = 0; k < s->cap; k++)
            if (s->side[k].detached)
                a4_sweep(s, k, false);
        if (a4_used(s) > s->cap * 3 / 4)
            a4_reclaim(s);
    }
    family_unlock(a);
    a4_drain(a);
}

static void a4_task_gone(NVGAccelerator *a, task_t task)
{
    struct nvga_a4 *s = a->a4;
    if (!s || !family_lock(a))
        return;
    if (s->rm_open) {
        nvga_task_gone(&s->core, (uint64_t) (uintptr_t) task);
        /* Not swept here: a sweep pages each plane's newest VRAM content off through the CPU under the family's lock,
         * and here that held the closing task (WindowServer at shutdown) for minutes. The planes it leaves are
         * handed to the publisher's reaper (a4_reap_detached), one sweep per plane outside this close; by then the
         * IOSurfaces nobody else holds are gone and skip the copy (orphan, a4_sweep). */
        for (uint32_t k = 0; k < s->cap; k++)
            if (s->planes[k].surface && !s->side[k].res)
                s->side[k].detached = true;
    }
    family_unlock(a);
    a4_drain(a);
}

void nvgak::a4_stop(NVGAccelerator *a)
{
    struct nvga_a4 *s = a->a4;
    if (!s)
        return;
    bool locked = family_lock(a);
    if (s->rm_open) {
        for (uint32_t k = 0; k < s->cap; k++)
            a4_sweep(s, k, true);
        sysctl_unregister_oid(&sysctl__debug_nvga_seedorder);
        sysctl_unregister_oid(&sysctl__debug_nvga_dumpsurf);
        sysctl_unregister_oid(&sysctl__debug_nvga_sampleup);
        nvga_rm_close(&s->rm);
        s->rm_open = false;
    }
    if (locked)
        family_unlock(a);
    a4_drain(a);
    while (s->ndead)   // no lock any more (the family is going away): nothing can race these
        s->dead[--s->ndead]->release();
    __atomic_store_n(&g_a4, (struct nvga_a4 *) nullptr, __ATOMIC_RELEASE);
    a->a4 = nullptr;
    if (s->root)
        s->root->release();
    IOFree(s->planes, sizeof(*s->planes) * s->cap);
    IOFree(s->side, sizeof(*s->side) * s->cap);
    IOFree(s->dead, sizeof(*s->dead) * s->cap);
    bzero(s, sizeof(*s));
    IOFree(s, sizeof(*s));
}

// ---- NVGA's user client ----

class NVGAUserClient final : public IOUserClient {
    OSDeclareDefaultStructors(NVGAUserClient)
public:
    bool initWithTask(task_t owningTask, void *securityID, UInt32 type, OSDictionary *properties) override;
    bool start(IOService *provider) override;
    IOReturn clientClose(void) override;
    IOReturn clientDied(void) override;
    IOReturn externalMethod(uint32_t selector, IOExternalMethodArguments *args, IOExternalMethodDispatch *dispatch,
                            OSObject *target, void *reference) override;

private:
    task_t task_;
    NVGAccelerator *accel_;
    bool closed_;
    bool compositor_, compositor_known_;   // F4: WindowServer as a system account; told to the core once it is open
    void compositor_once(struct nvga_a4 *s);
    IOReturn call(uint32_t selector, IOExternalMethodArguments *args);
};

OSDefineMetaClassAndStructors(NVGAUserClient, IOUserClient)

IOReturn nvgak::new_client(NVGAccelerator *a, task *owner, void *security, unsigned int type, IOUserClient **handler)
{
    if (type != NVGA_UC_CONTROL)
        return kIOReturnUnsupported;   // NVGA_UC_RMT_CTL / NVGA_UC_RMT_GPU: not in A4
    if (!a->a4 || !handler)
        return kIOReturnNotReady;
    NVGAUserClient *uc = OSTypeAlloc(NVGAUserClient);
    if (!uc)
        return kIOReturnNoMemory;
    if (!uc->initWithTask(owner, security, type, nullptr) || !uc->attach(a)) {
        uc->release();
        return kIOReturnError;
    }
    if (!uc->start(a)) {
        uc->detach(a);
        uc->release();
        return kIOReturnError;
    }
    *handler = uc;
    return kIOReturnSuccess;
}

bool NVGAUserClient::initWithTask(task_t owningTask, void *securityID, UInt32 type, OSDictionary *properties)
{
    if (!IOUserClient::initWithTask(owningTask, securityID, type, properties))
        return false;
    task_ = owningTask;
    accel_ = nullptr;
    closed_ = false;
    // F4 (as the reference driver's GPU marks): the compositor is WindowServer running as a system account (uid < 500: root and
    // _windowserver). The name alone never counts: any user can name an executable WindowServer. Opening runs in the
    // caller's context, so these are the opener's.
    char name[32] = { 0 };
    proc_selfname(name, (int) sizeof(name));
    compositor_ = !strcmp(name, "WindowServer") && kauth_getuid() < 500;
    compositor_known_ = false;
    return true;
}

bool NVGAUserClient::start(IOService *provider)
{
    accel_ = OSDynamicCast(NVGAccelerator, provider);
    return accel_ && IOUserClient::start(provider);
}

// Under the family's lock, with the core open: a compositor's connection registers its task (nvga_task_gone forgets it).
void NVGAUserClient::compositor_once(struct nvga_a4 *s)
{
    if (!compositor_ || compositor_known_ || !s->rm_open)
        return;
    const uint32_t st = nvga_compositor(&s->core, (uint64_t) (uintptr_t) task_, 1);
    compositor_known_ = st == NVGA_ST_OK;
    IOLog("NVGA: compositor (WindowServer, pid %d): %s\n", proc_selfpid(), compositor_known_ ? "registered" : "table full");
}

IOReturn NVGAUserClient::clientClose(void)
{
    // The task's grants and holds go with its connection (nvga_task_gone), and the planes nobody holds any more are
    // given back. A task with two NVGA connections loses both connections' grants with the first close: NVGMetal
    // keeps one per process.
    if (!closed_ && accel_) {
        closed_ = true;
        a4_task_gone(accel_, task_);
    }
    terminate();
    return kIOReturnSuccess;
}

IOReturn NVGAUserClient::clientDied(void)
{
    return clientClose();
}

IOReturn NVGAUserClient::externalMethod(uint32_t selector, IOExternalMethodArguments *args,
                                        IOExternalMethodDispatch *dispatch, OSObject *target, void *reference)
{
    (void) dispatch, (void) target, (void) reference;
    selector = nvga_sel_canonical(selector);   // NVGA_SEL_HOLD_SANDBOX: the number Safari's sandbox lets through
    IOReturn r = call(selector, args);
    nvgak::count_call(NVGA_UC_NVGA, selector, r);
    return r;
}


static bool sizes(IOExternalMethodArguments *args, uint32_t in, uint32_t out)
{
    return args->structureInputSize == in && args->structureOutputSize == out && !args->structureInputDescriptor &&
           !args->structureOutputDescriptor && (!in || args->structureInput) && (!out || args->structureOutput);
}

IOReturn NVGAUserClient::call(uint32_t selector, IOExternalMethodArguments *args)
{
    struct nvga_a4 *s = accel_ ? accel_->a4 : nullptr;
    if (!s || closed_)
        return kIOReturnNotAttached;

    if (selector == NVGA_SEL_CAPS) {
        if (!sizes(args, 0, sizeof(struct nvga_caps)))
            return kIOReturnBadArgument;
        struct nvga_caps c;
        bzero(&c, sizeof(c));
        c.abi_major = NVGA_ABI_MAJOR;
        c.abi_minor = NVGA_ABI_MINOR;
        c.caps = 0;   // A4: nothing is announced until nvga_ctl surf has validated it on the card
        if (!nvga_parse_version_triplet(s->ptrs.version, c.rm_version))
            return kIOReturnNotReady;  // never advertise the historical .70.06 release for an unknown RM
        c.vram_budget = NVGA_A4_BUDGET;
        c.max_grants_per_plane = NVGA_MAX_GRANTS;
        c.max_holds_per_plane = NVGA_MAX_HOLDS;
        bcopy(&c, args->structureOutput, sizeof(c));
        return kIOReturnSuccess;
    }

    if (selector == NVGA_SEL_PRESENT_STATS || selector == NVGA_SEL_PRESENT_SUBMIT)
        return nvgak::present_call(accel_, task_, selector, args);   // A5 (nvga_present.cpp)

    if (selector == NVGA_SEL_HOLD) {
        // Write holds (NVGA_HOLD_OPEN/ARM/ARM_FD/CANCEL): on a plane the task holds a grant of, so no IOSurface lookup;
        // the writer is logged by pid.
        struct nvga_hold_req h;
        if (!sizes(args, sizeof(h), sizeof(h)))
            return kIOReturnBadArgument;
        bcopy(args->structureInput, &h, sizeof(h));
        if (!family_lock(accel_)) {
            h.status = NVGA_ST_BUSY;
        } else {
            compositor_once(s);
            if (s->rm_open) {
                nvga_hold(&s->core, (uint64_t) (uintptr_t) task_, (uint32_t) proc_selfpid(), &h);
                if (h.op == NVGA_HOLD_OPEN)
                    hist_add(s, plane_slot(s, h.surface, h.plane), 'H', h.status);
                // P5: the plane's armed holds into its device cache resource's gartEvent (nvga_event.cpp)
                const int k = h.status == NVGA_ST_OK && (h.op == NVGA_HOLD_ARM || h.op == NVGA_HOLD_ARM_FD)
                            ? plane_slot(s, h.surface, h.plane) : -1;
                if (k >= 0)
                    nvgak::ev_hold_armed(accel_, h.surface, h.plane, s->side[k].res);
            } else
                h.status = NVGA_ST_NO_SURFACE;   // nothing granted yet on this boot
            family_unlock(accel_);
        }
        if (h.status == NVGA_ST_COMPOSITOR) {
            // F4: a hold refused on a compositor's plane; read without the lock (a count, published for K1 checks)
            const uint64_t n = __atomic_load_n(&s->core.stats.holds_refused_compositor, __ATOMIC_RELAXED);
            accel_->setProperty("nvga-holds-refused-compositor", n, 64);
        }
        if (h.status != NVGA_ST_OK && h.op == NVGA_HOLD_OPEN)
            h.hold = 0;
        bcopy(&h, args->structureOutput, sizeof(h));
        return kIOReturnSuccess;
    }

    if (selector == NVGA_SEL_SURF_STATES) {
        const uint32_t bytes = args->structureInputSize, rec = sizeof(struct nvga_surf_state);
        const uint32_t n = bytes / rec;
        if (!n || n > NVGA_SURF_STATES_MAX || bytes % rec || !sizes(args, bytes, bytes))
            return kIOReturnBadArgument;
        struct nvga_surf_state *v = (struct nvga_surf_state *) IOMalloc(bytes);
        OSObject *surfs[NVGA_SURF_STATES_MAX] = {};
        if (!v)
            return kIOReturnNoMemory;
        bcopy(args->structureInput, v, bytes);
        IOService *root = a4_root(s);
        for (uint32_t i = 0; i < n; i++)   // the surfaces, for this task, before the family's lock
            surfs[i] = root && v[i].surface ? nvga_ios_lookup(root, v[i].surface, task_) : nullptr;
        const bool locked = family_lock(accel_);
        const bool open = locked && a4_open(accel_, s);
        if (open)
            compositor_once(s);
        for (uint32_t i = 0; i < n; i++) {
            const uint32_t id = v[i].surface, plane = v[i].plane;
            const uint32_t fail = !locked ? NVGA_ST_BUSY : !open ? NVGA_ST_RM : !surfs[i] ? NVGA_ST_NO_SURFACE : 0;
            if (open)
                a4_drop_stale(s, surfs[i], id);
            if (!fail) {
                nvga_state(&s->core, &v[i]);
            } else {
                bzero(&v[i], rec);
                v[i].surface = id, v[i].plane = plane, v[i].status = fail;
            }
        }
        if (locked)
            family_unlock(accel_);
        a4_drain(accel_);
        for (uint32_t i = 0; i < n; i++)
            if (surfs[i])
                surfs[i]->release();
        bcopy(v, args->structureOutput, bytes);
        IOFree(v, bytes);
        return kIOReturnSuccess;
    }

    union {
        struct nvga_surf_share share;
        struct nvga_surf_export exp;
        struct nvga_surf_state state;
    } r;
    uint32_t id, plane, size;
    switch (selector) {
    case NVGA_SEL_SURF_GRANT:
    case NVGA_SEL_SURF_DIRTY:
        size = sizeof(r.share);
        break;
    case NVGA_SEL_SURF_EXPORT:
        size = sizeof(r.exp);
        break;
    case NVGA_SEL_SURF_STATE:   // 64 bytes (ABI 1.6, with the pitch), 56 (1.5, the generation) or the 48 of earlier callers
        size = args->structureInputSize == NVGA_SURF_STATE_V1_SIZE ? NVGA_SURF_STATE_V1_SIZE
             : args->structureInputSize == NVGA_SURF_STATE_V2_SIZE ? NVGA_SURF_STATE_V2_SIZE : sizeof(r.state);
        break;
    default:
        return kIOReturnUnsupported;
    }
    if (!sizes(args, size, size))
        return kIOReturnBadArgument;
    bzero(&r, sizeof(r));
    bcopy(args->structureInput, &r, size);
    id = selector == NVGA_SEL_SURF_EXPORT ? r.exp.surface : selector == NVGA_SEL_SURF_STATE ? r.state.surface : r.share.surface;
    plane = selector == NVGA_SEL_SURF_EXPORT ? r.exp.plane : selector == NVGA_SEL_SURF_STATE ? r.state.plane : r.share.plane;

    // The surface, for this task, before the family's lock (IOSurface takes its own locks)
    IOService *root = a4_root(s);
    OSObject *surf = root && id ? nvga_ios_lookup(root, id, task_) : nullptr;   // retained
    const uint64_t task = (uint64_t) (uintptr_t) task_;
    uint32_t fail = 0;
    // A4 2b: a grant or an export goes through the IOSurface's device cache for NVGA (made on first use, with the
    // plane bound to its resource and in video memory); the dirty mark reaches it from the plane, under the lock.
    // After the lock it is made the IOSurface's current cache.
    // 0.6.6 (28.º K1, panic "Attempt to remove resource not on the resident list" when SecurityAgent's orphaned
    // device caches were pruned): deviceCacheForIOSurface puts the new resource on the accelerator's resident list
    // (accel+0xb00, IOAccelResourceList::addResource, unlocked list code), and the family calls it only with its lock
    // held (newResourceWithIOSurface, set_transaction_args). NVGA called it before the lock, racing every other list
    // change. Now under the family's lock, the family's own order (accelerator lock, then IOSurface's locks);
    // allocPhysical takes the lock only if it is not already held (lock_if_needed).
    OSObject *cache = nullptr;
    if (!family_lock(accel_)) {
        fail = NVGA_ST_BUSY;
    } else {
        if (surf && (selector == NVGA_SEL_SURF_GRANT || selector == NVGA_SEL_SURF_EXPORT))
            cache = nvgak::cache_get(accel_, surf, plane & 0xffffu);
        if (!a4_open(accel_, s)) {
            fail = NVGA_ST_RM;
        } else {
            compositor_once(s);
            a4_drop_stale(s, surf, id);
            uint32_t idx = plane & 0xffffu;
            switch (selector) {
            case NVGA_SEL_SURF_GRANT:
            case NVGA_SEL_SURF_EXPORT: {
                // Only a plane a device cache of NVGA owns is granted: without it a CPU lock of the IOSurface would
                // never page off what the GPU wrote. The refusal is counted (nvga-slots) and the family logs why.
                NVGAResource *res = nvgak::cache_resource(cache);
                // 25G342 (A4 §9.1): the family gives the device cache its video memory only when it wires it for GPU
                // work, never in deviceCacheForIOSurface, so the first grant or export binds the plane here.
                uint32_t bind = NVGA_ST_OK;
                if (res && surf && !res->nv.id) {
                    bind = nvgak::cache_bind(accel_, res, surf);
                    if (bind == NVGA_ST_OK)
                        NVGA_SLOT("cache: bound at grant/export");
                    else {
                        NVGA_NOT_YET("cache: bind at grant/export refused");
                        IOLog("NVGA: cache: bind of surface %u plane %u refused: 0x%x\n", id, idx, bind);
                    }
                }
                // 15th K1: the family pages a device cache off on a CPU lock only when its video memory is wired
                // (IOAccelResource2::pageoffIfNeeded, 25G342), which its own GPU use does and NVGA's grant did not.
                if (bind == NVGA_ST_OK && res && res->nv.id)
                    bind = nvgak::cache_wire(res);
                const int k = plane_slot(s, id, idx);
                uint32_t st = !surf ? NVGA_ST_NO_SURFACE
                            : !cache ? nvgak::cache_refusal()
                            : bind != NVGA_ST_OK ? bind
                            : !res || !res->nv.id || res->nv.id != id || k < 0 || s->side[k].res != res ? NVGA_ST_UNSUPPORTED
                            : nvgak::cache_acquire(accel_, res, surf);
                if (st == NVGA_ST_UNSUPPORTED && cache)
                    NVGA_NOT_YET("cache: the device cache's resource is not bound to this plane");
                if (st != NVGA_ST_OK) {
                    fail = st;
                } else {
                    if (selector == NVGA_SEL_SURF_GRANT) {
                        // 0.6.38 (Angry Birds' video, K1 14-dic: a pool of 6 surfaces written by the CPU, old frames
                        // between new ones): a CPU write the family did not page off before is seen by the seed, and
                        // the system memory goes on again at this grant
                        const uint32_t seed = nvga_ios_unlock_seed(surf);
                        s->core.seed_order = g_seed_order == 1;
                        const bool moved = k >= 0 && s->planes[k].seed_known && s->planes[k].seed != seed;
                        const bool up = nvga_cpu_seed(&s->core, id, idx, seed);
                        if (moved) {
                            uint32_t zero = 0;
                            if (up && g_sample_up && s->planes[k].desc.bytes >= (512ull << 10))
                                sys_black(s->side[k].sys, &zero);
                            hist_add(s, k, up ? 'U' : 'R', zero);
                        }
                        if (up) {
                            diag_tile(s, surf, id, idx, "upload");
                            static uint64_t n_cpu;
                            const uint64_t n = ++n_cpu;
                            if (!(n & (n - 1)) || !(n & 1023))
                                IOLog("NVGA: 0.6.38 superficie %u plano %u: escrita por CPU sin page-off (seed %u), se vuelve a subir; %llu\n",
                                      id, idx, seed, (unsigned long long) n);
                        }
                        nvga_grant(&s->core, task, 1, &r.share);
                        hist_add(s, k, 'G', r.share.status);
                    } else {
                        nvga_export(&s->core, task, 1, &r.exp);
                        hist_add(s, k, 'E', r.exp.status);
                    }
                    nvgak::cache_words(accel_, res);
                }
                break;
            }
            case NVGA_SEL_SURF_DIRTY: {
                nvga_dirty(&s->core, task, surf != nullptr, &r.share);
                if (r.share.status == NVGA_ST_OK && surf)
                    diag_tile(s, surf, id, idx, "DIRTY");
                if (r.share.status == NVGA_ST_OK && surf)   // the GPU is newer than any CPU write seen until now
                    nvga_seed_note(&s->core, id, idx, nvga_ios_unlock_seed(surf));
                const int k = plane_slot(s, id, idx);
                hist_add(s, k, 'D', r.share.status);
                if (r.share.status == NVGA_ST_OK && k >= 0 && s->side[k].res) {   // the video memory is newer: a CPU lock must page it off
                    nvgak::cache_words(accel_, s->side[k].res);
                    cache = nvgak::cache_of(s->side[k].res);
                }
                break;
            }
            case NVGA_SEL_SURF_STATE:
                if (surf) {
                    nvga_state(&s->core, &r.state);
                    // 0.6.43: a plane not in NVGA yet still answers the row pitch its video memory will have, so an
                    // importer lays its image out before the grant that adds the plane (status stays NO_SURFACE)
                    IOMemoryDescriptor *gmd;
                    uint64_t goff;
                    struct nvga_plane_desc gd;
                    if (r.state.status == NVGA_ST_NO_SURFACE &&
                        plane_geometry(surf, r.state.plane & 0xffffu, &gmd, &goff, &gd) == NVGA_ST_OK) {
                        const uint32_t vp = nvga_vram_pitch_for(&s->core, &gd);
                        r.state.pitch = vp ? vp : gd.bytes_per_row;
                        r.state.pitch_valid = 1;
                    }
                } else
                    fail = NVGA_ST_NO_SURFACE;
                break;
            }
        }
        family_unlock(accel_);
    }
    if (cache) {
        const bool accepted = !fail && (selector == NVGA_SEL_SURF_EXPORT
                                      ? r.exp.status == NVGA_ST_OK
                                      : r.share.status == NVGA_ST_OK);
        if (accepted && surf)
            nvgak::cache_current(cache, surf);
        cache->release();
    }
    a4_drain(accel_);
    if (surf)
        surf->release();
    if (fail) {   // the record says why, as the core's own refusals do; nothing else in it is an answer
        switch (selector) {
        case NVGA_SEL_SURF_GRANT:
        case NVGA_SEL_SURF_DIRTY:
            r.share.source_client = r.share.source_memory = r.share.block = 0;
            r.share.status = fail;
            break;
        case NVGA_SEL_SURF_EXPORT:
            r.exp.block = r.exp.pad = 0;
            r.exp.status = fail;
            break;
        case NVGA_SEL_SURF_STATE:
            bzero(&r.state, sizeof(r.state));
            r.state.surface = id, r.state.plane = plane;
            r.state.status = fail;
            break;
        }
    }
    bcopy(&r, args->structureOutput, size);
    return kIOReturnSuccess;
}

// ---- for the other parts of NVGA (nvga_present.cpp, nvga_cache.cpp): the family's lock, the core, a plane from an
// IOSurface object (the family hands objects, not ids, to performTransaction and the device cache) ----

bool nvgak::fam_lock(NVGAccelerator *a)
{
    return family_lock(a);
}

void nvgak::fam_unlock(NVGAccelerator *a)
{
    family_unlock(a);
}

// A1: a page-off copies without the family's lock (38-acc-captura passed on the card); boot-arg nvgapounlocked=0 turns it off
bool nvgak::a4_po_unlocked()
{
    static int on = -1;
    if (on < 0) {
        uint32_t v = 0;
        on = !(PE_parse_boot_argn("nvgapounlocked", &v, sizeof v) && v == 0);
    }
    return on == 1;
}

struct nvga *nvgak::a4_core(NVGAccelerator *a)
{
    struct nvga_a4 *s = a ? a->a4 : nullptr;
    return s && s->rm_open ? &s->core : nullptr;
}

struct nvga_rm *nvgak::a4_rm(NVGAccelerator *a)
{
    struct nvga_a4 *s = a ? a->a4 : nullptr;
    return s && s->rm_open ? &s->rm : nullptr;
}

uint32_t nvgak::a4_plane_of(NVGAccelerator *a, OSObject *surf, uint32_t plane, uint32_t *surface_id)
{
    struct nvga_a4 *s = a ? a->a4 : nullptr;
    if (surface_id)
        *surface_id = 0;
    if (!s || !surf)
        return NVGA_ST_NO_SURFACE;
    if (!a4_open(a, s))
        return NVGA_ST_RM;
    const uint32_t id = nvga_ios_id(surf);
    if (!id)
        return NVGA_ST_NO_SURFACE;
    // accounted to the task that calls: WindowServer for a display-pipe transaction
    const uint32_t st = a4_plane(s, surf, id, plane & 0xffffu, current_task(), true);
    if (st == NVGA_ST_OK && surface_id)
        *surface_id = id;
    return st;
}

// ---- A4 2b, for nvga_cache.cpp: the planes the IOSurfaces' device caches own ----

bool nvgak::fam_lock_unpinned(NVGAccelerator *a)
{
    return family_lock_(a, false);
}

void nvgak::fam_unlock_unpinned(NVGAccelerator *a)
{
    family_unlock_(a, false);
}

uint32_t nvgak::a4_bind(NVGAccelerator *a, OSObject *surf, uint32_t plane, NVGAResource *res, uint32_t *surface_id)
{
    struct nvga_a4 *s = a ? a->a4 : nullptr;
    *surface_id = 0;
    if (!s || !surf || !res)
        return NVGA_ST_NO_SURFACE;
    if (!a4_open(a, s))
        return NVGA_ST_RM;
    const uint32_t id = nvga_ios_id(surf);
    if (!id)
        return NVGA_ST_NO_SURFACE;
    a4_drop_stale(s, surf, id);
    int k = plane_slot(s, id, plane);
    if (k >= 0 && s->side[k].detached) {
        // The process dropped this IOSurface's texture and makes one again: our grants keep the slot until the task
        // ends, so it never retires and every later import was BUSY (K1 24H241 17:40, WindowServer, surfaces 3, 4,
        // 12). Rebound when the new cache names the very same memory; another backing under a reused id stays refused.
        IOMemoryDescriptor *md = nullptr;
        uint64_t off = 0;
        struct nvga_plane_desc d;
        if (plane_geometry(surf, plane, &md, &off, &d) != NVGA_ST_OK || md != s->side[k].whole ||
            off != s->side[k].whole_off || d.bytes != s->planes[k].desc.bytes)
            return NVGA_ST_BUSY;
        s->side[k].detached = false;
    }
    if (k >= 0 && s->side[k].res && s->side[k].res != res) {
        IOLog("NVGA: A4: superficie %u plano %u: ya tiene otra caché de dispositivo\n", id, plane);
        return NVGA_ST_INVALID;
    }
    if (k < 0) {
        // accounted to the task that makes the device cache (the one granting, for NVGA's own grants)
        const uint32_t st = a4_plane(s, surf, id, plane, current_task(), false);
        if (st != NVGA_ST_OK)
            return st;
        k = plane_slot(s, id, plane);
        if (k < 0)
            return NVGA_ST_INVALID;
    }
    // A plane registered before without a device cache (a flip of increment 1) stops holding its IOSurface: the
    // resource owns it now. The caller holds the IOSurface, so this is never its last release.
    a4_defer(s, s->side[k].surface);
    s->side[k].surface = nullptr;
    s->side[k].res = res;
    res->nv.id = id;
    *surface_id = id;
    return NVGA_ST_OK;
}

NVGAResource *nvgak::a4_res_of(NVGAccelerator *a, uint32_t id, uint32_t plane)
{
    struct nvga_a4 *s = a ? a->a4 : nullptr;
    if (!s || !s->rm_open || !id)
        return nullptr;
    const int k = plane_slot(s, id, plane);
    NVGAResource *r = k >= 0 && !s->side[k].detached ? s->side[k].res : nullptr;
    if (r && r->nv.id == id && r->nv.plane == plane) {
        r->retain();
        return r;
    }
    return nullptr;
}

void nvgak::a4_unbind(NVGAccelerator *a, NVGAResource *res)
{
    struct nvga_a4 *s = a ? a->a4 : nullptr;
    const uint32_t id = res->nv.id;
    res->nv.id = 0;
    if (!s || !s->rm_open || !id)
        return;
    const int k = plane_slot(s, id, res->nv.plane);
    if (k < 0 || s->side[k].res != res)
        return;
    // Detach the dying cache object, but retain its IOSubMemoryDescriptor and RM
    // allocation until grants, scanout and outstanding writes are all gone.
    s->side[k].res = nullptr;
    s->side[k].detached = true;
    a4_sweep(s, (uint32_t)k, false);

}
