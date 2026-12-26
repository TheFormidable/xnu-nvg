/* SPDX-License-Identifier: GPL-3.0-only
 *
 * nvga_ctl cpulock (A4 increment 2b, 2508c38b:docs/historico/diseno/NVGA-A4-superficies.md §9): NVGA as the device cache of a real IOSurface,
 * checked on the card through IOSurfaceLock itself, without Metal. Included by nvga_ctl.c (one translation unit, as
 * control/build_kext.sh builds it); uses its helpers. Same needs as `nvga_ctl surf` (nvga=1 nvgaccel=1, no root).
 *
 * The writer is this process: it writes the plane's video memory through BAR1 from the CPU and sets its own semaphore
 * surface from the CPU (SET_VALUE), as `nvga_ctl hold` does. Nothing stands in for the GPU in the kernel: NVGA waits on
 * the RM's semaphore and copies with the copy engine. Every check is the kernel's, the RM's or IOSurface's own answer.
 *
 *   1. IOSurface 1920x1080 BGRA filled with pattern A by the CPU; GRANT (NVGA's device cache is made: the plane is
 *      bound, given video memory and paged on); the VRAM, mapped through a DUP, holds A.
 *   2. Pattern B into the VRAM, SURF_DIRTY: an IOSurfaceLock (read-only) must see B (page-off by the device cache).
 *   3. Pattern C written 300 ms later by a second thread, which then sets the semaphore: a hold opened and armed
 *      before, SURF_DIRTY before. IOSurfaceLock must wait for it (>= 250 ms) and see C.
 *   4. A hold armed with a value the semaphore never reaches: IOSurfaceLock waits about 2 s and gets what the VRAM
 *      holds (pattern D), counted as forced; the hold is then cancelled.
 *   5. The CPU writes pattern E through IOSurfaceLock; a new GRANT pages it on: the VRAM holds E.
 *   6. The IOSurface goes (CFRelease) with NVGA's connection closed: the device cache's resource drops the plane.
 *   Each step that the kernel counts is also read back from nvga-slots (published every 2 s).
 */
#include <pthread.h>
#include <time.h>

static uint64_t ctl_now_ns(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t) t.tv_sec * 1000000000ull + (uint64_t) t.tv_nsec;
}

/* One counter of NVGAccelerator's nvga-slots, 0 when absent. */
static uint64_t slot_hits(const char *name)
{
    uint64_t v = 0;
    io_service_t s = IOServiceGetMatchingService(MACH_PORT_NULL, IOServiceMatching("NVGAccelerator"));
    if (!s)
        return 0;
    CFTypeRef d = IORegistryEntryCreateCFProperty(s, CFSTR("nvga-slots"), kCFAllocatorDefault, 0);
    if (d && CFGetTypeID(d) == CFDictionaryGetTypeID()) {
        CFStringRef k = CFStringCreateWithCString(kCFAllocatorDefault, name, kCFStringEncodingUTF8);
        CFNumberRef n = k ? CFDictionaryGetValue(d, k) : NULL;
        if (n && CFGetTypeID(n) == CFNumberGetTypeID())
            CFNumberGetValue(n, kCFNumberSInt64Type, &v);
        if (k)
            CFRelease(k);
    }
    if (d)
        CFRelease(d);
    IOObjectRelease(s);
    return v;
}

#define SLOT_COPIED  "NVGAResource::pageoff: copied"
#define SLOT_FORCED  "NVGAResource::pageoff: forced after the wait for the holds ran out"
#define SLOT_UNLOCKW "NVGAResource::pageoff: waited for the holds with the family's lock let go (2 s at most)"
#define SLOT_LOCKW   "NVGAResource::pageoff: waited for the holds with the family's lock held (100 ms at most)"
#define SLOT_PAGEON  "cache: page-on after a CPU write"
#define SLOT_FREE    "NVGAResource::free (bound plane dropped)"
#define SLOT_ALLOC   "NVGAVidMemory::allocPhysical (IOSurface plane)"
#define SLOT_CURRENT "cache: IOSurfaceDeviceCache::setCurrent"

static void slots_settle(void) { usleep(2600 * 1000); }   /* nvga-slots is refreshed every 2 s */

/* This process's semaphore surface (index 0), as `nvga_ctl hold` makes it. 0 or the failing status. */
static uint32_t cpulock_sem(struct rm_proc *r)
{
    NV2080_ALLOC_PARAMETERS sd;
    memset(&sd, 0, sizeof sd);
    NvHandle hsub = H_SUBDEV, hmem = H_SEMMEM, hsem = H_SEMSURF;
    uint32_t st = rm_alloc(r->ctl, r->client, r->dev, &hsub, NV20_SUBDEVICE_0, &sd, sizeof sd);
    NV2080_CTRL_FB_GET_SEMAPHORE_SURFACE_LAYOUT_PARAMS lay;
    memset(&lay, 0, sizeof lay);
    if (st == NV_OK)
        st = rm_control(r->ctl, r->client, H_SUBDEV, NV2080_CTRL_CMD_FB_GET_SEMAPHORE_SURFACE_LAYOUT, &lay, sizeof lay);
    if (st == NV_OK) {
        NV_MEMORY_ALLOCATION_PARAMS m;
        memset(&m, 0, sizeof m);
        m.owner = 0x4e474100u, m.size = 4096;
        m.attr = DRF_DEF(OS32, _ATTR, _LOCATION, _PCI) | DRF_DEF(OS32, _ATTR, _PHYSICALITY, _NONCONTIGUOUS) |
                 DRF_DEF(OS32, _ATTR, _FORMAT, _PITCH) | DRF_DEF(OS32, _ATTR, _COHERENCY, _WRITE_BACK);
        m.attr2 = DRF_DEF(OS32, _ATTR2, _GPU_CACHEABLE, _NO);
        st = rm_alloc(r->ctl, r->client, r->dev, &hmem, NV01_MEMORY_SYSTEM, &m, sizeof m);
    }
    if (st == NV_OK) {
        NV_SEMAPHORE_SURFACE_ALLOC_PARAMETERS a;
        memset(&a, 0, sizeof a);
        a.hSemaphoreMem = H_SEMMEM;
        a.hMaxSubmittedMem = (lay.caps & NV2080_CTRL_FB_GET_SEMAPHORE_SURFACE_LAYOUT_CAPS_64BIT_SEMAPHORES_SUPPORTED) ?
                             NV01_NULL_OBJECT : H_SEMMEM;
        st = rm_alloc(r->ctl, r->client, H_SUBDEV, &hsem, NV_SEMAPHORE_SURFACE, &a, sizeof a);
    }
    if (st == NV_OK)
        st = sem_set(r, 0, 0);
    return st;
}

static void fill(volatile uint32_t *p, uint64_t bytes, uint32_t seed)
{
    for (uint64_t i = 0; i < bytes / 4; i++)
        p[i] = pat(i, seed);
    __sync_synchronize();
    (void) p[0];   /* through BAR1: a read back flushes the write-combined stores */
}

/* IOSurfaceLock (read-only) and the first word that is not `seed`; *ns how long the lock took. */
static uint64_t cpu_read(IOSurfaceRef s, uint64_t bytes, uint32_t seed, uint64_t *ns)
{
    uint64_t t0 = ctl_now_ns();
    IOReturn kr = IOSurfaceLock(s, kIOSurfaceLockReadOnly, NULL);
    *ns = ctl_now_ns() - t0;
    if (kr != kIOReturnSuccess)
        return 0;
    uint64_t bad = mismatch((volatile uint32_t *) IOSurfaceGetBaseAddress(s), bytes, seed);
    IOSurfaceUnlock(s, kIOSurfaceLockReadOnly, NULL);
    return bad;
}

static uint32_t dirty(io_connect_t nv, uint32_t id, uint32_t block)
{
    struct nvga_surf_share d;
    memset(&d, 0, sizeof d);
    d.version = NVGA_SURF_SHARE_VERSION, d.surface = id, d.block = block;
    uint32_t kr = surf_call(nv, NVGA_SEL_SURF_DIRTY, &d, sizeof d);
    return kr ? kr : d.status;
}

struct late_writer { struct rm_proc *r; volatile uint32_t *vram; uint64_t bytes; uint32_t seed, value; uint32_t st; };

static void *late_write(void *x)
{
    struct late_writer *w = x;
    usleep(300 * 1000);
    fill(w->vram, w->bytes, w->seed);
    w->st = sem_set(w->r, 0, w->value);
    return NULL;
}

static int cpulock(void)
{
    struct rm_proc r;
    if (!rm_proc_open(&r)) {
        rm_proc_close(&r);
        printf("FAIL: sin cliente RM del proceso\n");
        return 1;
    }
    struct cpu_map m;
    memset(&m, 0, sizeof m);
    struct nvga_surf_share g;
    memset(&g, 0, sizeof g);
    uint32_t d = 1, kr = 1;
    uint64_t free0 = 0;
    int granted = 0;
    uint32_t st = cpulock_sem(&r);
    step("semaphore surface del proceso (índice 0 a 0)", st == NV_OK, "status 0x%x", st);
    const uint32_t A = 0x4e474341u, B = 0x4e474342u, C = 0x4e474343u, D = 0x4e474344u, E = 0x4e474345u;
    IOSurfaceRef s = make_surface(1920, 1080);
    io_connect_t nv = open_service("NVGAccelerator", NVGA_UC_CONTROL);
    step("IOSurface 1920x1080 y cliente NVGA", s && nv, "%s", "");
    if (!s || !nv || st != NV_OK)
        goto out;
    caps(nv);
    const uint32_t id = IOSurfaceGetID(s);
    const uint64_t bytes = IOSurfaceGetAllocSize(s);
    IOSurfaceLock(s, 0, NULL);
    fill((volatile uint32_t *) IOSurfaceGetBaseAddress(s), bytes, A);
    IOSurfaceUnlock(s, 0, NULL);
    slots_settle();
    const uint64_t alloc0 = slot_hits(SLOT_ALLOC), cur0 = slot_hits(SLOT_CURRENT), copied0 = slot_hits(SLOT_COPIED),
                   forced0 = slot_hits(SLOT_FORCED), unlockw0 = slot_hits(SLOT_UNLOCKW), lockw0 = slot_hits(SLOT_LOCKW),
                   pageon0 = slot_hits(SLOT_PAGEON);
    free0 = slot_hits(SLOT_FREE);

    /* 1 */
    g.version = NVGA_SURF_SHARE_VERSION, g.surface = id, g.client = r.client, g.size = bytes;
    kr = surf_call(nv, NVGA_SEL_SURF_GRANT, &g, sizeof g);
    step("1. SURF_GRANT por la caché de dispositivo", !kr && g.status == NVGA_ST_OK, "kr 0x%x, status 0x%x, bloque %u",
         kr, g.status, g.block);
    if (kr || g.status != NVGA_ST_OK)
        goto out;
    granted = 1;
    d = rm_dup(r.ctl, r.client, r.dev, H_DUP, g.source_client, g.source_memory);
    uint32_t mp = d == NV_OK ? map_cpu(r.ctl, r.gpu, r.client, r.dev, H_DUP, bytes, &m) : 1;
    step("DUP y mapeo BAR1 de la VRAM del plano", d == NV_OK && mp == 0, "dup 0x%x, mapeo 0x%x", d, mp);
    if (d != NV_OK || mp)
        goto out_dup;
    volatile uint32_t *v = (volatile uint32_t *) (uintptr_t) m.addr;
    uint64_t bad = mismatch(v, bytes, A);
    step("la VRAM tiene el patrón A (page-on al crear la caché)", bad == ~0ull, "primer error en 0x%llx",
         (unsigned long long) bad);

    /* 2 */
    fill(v, bytes, B);
    uint32_t ds = dirty(nv, id, g.block);
    uint64_t ns = 0;
    bad = cpu_read(s, bytes, B, &ns);
    step("2. DIRTY e IOSurfaceLock: la CPU ve el patrón B (page-off de la caché)", ds == NVGA_ST_OK && bad == ~0ull,
         "dirty 0x%x, primer error en 0x%llx, lock %llu us", ds, (unsigned long long) bad, (unsigned long long) (ns / 1000));
    bad = cpu_read(s, bytes, B, &ns);
    step("   un segundo lock no copia (palabras de validez al día)", bad == ~0ull && ns < 20 * 1000 * 1000,
         "primer error en 0x%llx, lock %llu us", (unsigned long long) bad, (unsigned long long) (ns / 1000));

    /* 3 */
    struct nvga_hold_req h = { .op = NVGA_HOLD_OPEN, .surface = id };
    uint32_t hs = hold_call(nv, &h);
    struct nvga_hold_req a = { .op = NVGA_HOLD_ARM, .surface = id, .hold = h.hold, .sem_client = r.client,
                               .sem_object = H_SEMSURF, .sem_index = 0, .value = 9 };
    uint32_t as = hs == NVGA_ST_OK ? hold_call(nv, &a) : 1;
    ds = dirty(nv, id, g.block);
    step("3. hold abierto y armado (valor 9), DIRTY", hs == NVGA_ST_OK && as == NVGA_ST_OK && ds == NVGA_ST_OK,
         "open 0x%x, arm 0x%x, dirty 0x%x", hs, as, ds);
    struct late_writer w = { &r, v, bytes, C, 9, 1 };
    pthread_t th;
    int started = hs == NVGA_ST_OK && as == NVGA_ST_OK && !pthread_create(&th, NULL, late_write, &w);
    if (started) {
        bad = cpu_read(s, bytes, C, &ns);
        pthread_join(th, NULL);
        step("   IOSurfaceLock espera al hold y ve el patrón C", w.st == NV_OK && bad == ~0ull && ns >= 250ull * 1000 * 1000,
             "semáforo 0x%x, primer error en 0x%llx, lock %llu ms", w.st, (unsigned long long) bad,
             (unsigned long long) (ns / 1000000));
    }

    /* 4 */
    fill(v, bytes, D);
    h = (struct nvga_hold_req){ .op = NVGA_HOLD_OPEN, .surface = id };
    hs = hold_call(nv, &h);
    a = (struct nvga_hold_req){ .op = NVGA_HOLD_ARM, .surface = id, .hold = h.hold, .sem_client = r.client,
                                .sem_object = H_SEMSURF, .sem_index = 0, .value = 100 };
    as = hs == NVGA_ST_OK ? hold_call(nv, &a) : 1;
    ds = dirty(nv, id, g.block);
    bad = cpu_read(s, bytes, D, &ns);
    step("4. hold que nunca llega: IOSurfaceLock espera ~2 s y NO fuerza la copia (K1-42: un plazo no es una valla)",
         hs == NVGA_ST_OK && as == NVGA_ST_OK && ds == NVGA_ST_OK && bad != ~0ull && ns >= 1900ull * 1000 * 1000 &&
         ns < 4000ull * 1000 * 1000, "open 0x%x, arm 0x%x, dirty 0x%x, primer error en 0x%llx, lock %llu ms", hs, as, ds,
         (unsigned long long) bad, (unsigned long long) (ns / 1000000));
    /* K1-42: a hold whose GPU value has not arrived is retained, not cancelled (BUSY); once the GPU gets there it goes */
    a = (struct nvga_hold_req){ .op = NVGA_HOLD_CANCEL, .surface = id, .hold = h.hold };
    hs = hold_call(nv, &a);
    step("   HOLD CANCEL sin el valor de la GPU: retenido (BUSY)", hs == NVGA_ST_BUSY, "status 0x%x", hs);
    uint32_t ss = sem_set(&r, 0, 100);
    hs = hold_call(nv, &a);
    step("   HOLD CANCEL con el valor cumplido", ss == NV_OK && hs == NVGA_ST_OK, "semáforo 0x%x, status 0x%x", ss, hs);

    /* 5 */
    IOSurfaceLock(s, 0, NULL);
    fill((volatile uint32_t *) IOSurfaceGetBaseAddress(s), bytes, E);
    IOSurfaceUnlock(s, 0, NULL);
    struct nvga_surf_share g2;
    memset(&g2, 0, sizeof g2);
    g2.version = NVGA_SURF_SHARE_VERSION, g2.surface = id, g2.client = r.client, g2.size = bytes;
    kr = surf_call(nv, NVGA_SEL_SURF_GRANT, &g2, sizeof g2);
    bad = mismatch(v, bytes, E);
    step("5. escritura de CPU y nuevo GRANT: la VRAM tiene el patrón E", !kr && g2.status == NVGA_ST_OK &&
         g2.block == g.block && bad == ~0ull, "kr 0x%x, status 0x%x, bloque %u/%u, primer error en 0x%llx", kr, g2.status,
         g2.block, g.block, (unsigned long long) bad);

    slots_settle();
    const uint64_t alloc1 = slot_hits(SLOT_ALLOC), cur1 = slot_hits(SLOT_CURRENT), copied1 = slot_hits(SLOT_COPIED),
                   forced1 = slot_hits(SLOT_FORCED), unlockw1 = slot_hits(SLOT_UNLOCKW), lockw1 = slot_hits(SLOT_LOCKW),
                   pageon1 = slot_hits(SLOT_PAGEON);
    printf("      nvga-slots: allocPhysical +%llu, setCurrent +%llu, copias +%llu, forzadas +%llu, esperas sin lock +%llu,"
           " con lock +%llu, page-on tras CPU +%llu\n", (unsigned long long) (alloc1 - alloc0),
           (unsigned long long) (cur1 - cur0), (unsigned long long) (copied1 - copied0),
           (unsigned long long) (forced1 - forced0), (unsigned long long) (unlockw1 - unlockw0),
           (unsigned long long) (lockw1 - lockw0), (unsigned long long) (pageon1 - pageon0));
    step("   contadores: 1 allocPhysical, copias >= 2, 0 forzadas, esperas >= 2, page-on tras CPU >= 1",
         alloc1 - alloc0 == 1 && copied1 - copied0 >= 2 && forced1 - forced0 == 0 &&
         (unlockw1 - unlockw0) + (lockw1 - lockw0) >= 2 && pageon1 - pageon0 >= 1, "%s", "");
    unmap_cpu(r.ctl, r.gpu, r.client, r.dev, H_DUP, &m);
out_dup:
    if (d == NV_OK)
        rm_free(r.ctl, r.client, r.dev, H_DUP);
out:
    if (nv)
        IOServiceClose(nv);
    if (s) {
        /* 6 */
        CFRelease(s);
        s = NULL;
        if (granted) {
            slots_settle();
            step("6. la IOSurface se va: el recurso de la caché suelta el plano", slot_hits(SLOT_FREE) > free0, "%s", "");
        }
    }
    rm_proc_close(&r);
    printf("%s: %d pasos fallidos\n", failed ? "FAIL" : "PASS", failed);
    return failed ? 1 : 0;
}
