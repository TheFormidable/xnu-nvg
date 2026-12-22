// SPDX-License-Identifier: Apache-2.0
// NVGAccelerator A5 (docs/NVGA-A5-pantalla.md): IOSurfaces on screen through NVGFramebuffer's flips. Mac SDK only.
//
//  - NVGADisplayPipe, one per framebuffer the family finds (newDisplayPipe, slot 329). On NVGFramebuffer it asks the
//    framebuffer for NVGFramebuffer's table (nvgfbExportPointers, nvgfb_export.h); once armed ({"nvga-present": true},
//    root only), performTransaction queues the transaction's IOSurface (plane 0) in the nvga core, which flips it
//    through nvgfb_flip when its writer is done, or at once with the writer's semaphore for the display to wait on.
//    Anywhere else, and before that, the family's own pipe answers.
//  - The core's backend goes through kext/nvga_present_core.c (scan-out memory, free order, semaphore imports); this
//    file gives it NVGFramebuffer, NVKMS KAPI and nvga_rm.
//  - Locks. The family takes its lock (+0x88) inside framebuffer notifications, with IOGraphics' controller gate held
//    (IOAccelDisplayMachine::display_mode_will_change, read in the 25G342 KC), and every NVGFramebuffer call takes that
//    gate. So nothing here calls NVGFramebuffer with the family's lock held: what the core asks for under the lock
//    (a flip, a forget, the RM handles of a scan-out allocation) is handed to NVGA's own work loop, which calls
//    NVGFramebuffer without it. Scan-out allocations come from a small pool the work loop prepares for the current
//    mode. NVGFramebuffer's callbacks (done, invalidate) run on that gate and never take the family's lock.
//    Order: family lock -> kapi_lock -> lock (leaf); the gate is never taken under any of them.
//  - Nothing is published (IOAccelDisplayPipeCapabilities) until armed, and arming waits for `nvga_ctl flip` on the
//    card (D-A8). Nothing here is declared working until it ran there.
#include "NVGAccelerator.h"
#include "nvga_fam.h"   // A8: late framebuffer registration and enableAccelerator (nvga_fam_fbreg.cpp)
#include <IOKit/IOLib.h>
#include <IOKit/IOLocks.h>
#include <IOKit/IOWorkLoop.h>
#include <IOKit/IOInterruptEventSource.h>
#include <IOKit/IOTimerEventSource.h>
#include <IOKit/IOUserClient.h>
#include <libkern/c++/OSDictionary.h>
#include <libkern/c++/OSNumber.h>
#include <libkern/c++/OSBoolean.h>
#include <libkern/c++/OSSymbol.h>
#include <kern/clock.h>
#include <sys/proc.h>
#include <string.h>

extern "C" {
#include "nvga_abi.h"
#include "nvga_core.h"
#include "nvga_rm.h"
#include "nvga_present_core.h"
#include "nvga_gamma_core.h"   // 0.6.46: gamma by the pipe
#include <kern/thread_call.h>
// NVKMS's headers (nv_dpy_id.h, nv_common_utils.h through nvgfb_export.h) convert signedness implicitly: theirs, as
// shipped, so only silenced around the include
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wsign-conversion"
#include "nvgfb_export.h"
#pragma clang diagnostic pop
}
#include "nvga_gamma_fb.h"   // C++ (IOService *): outside the extern "C" block

// struct NvKmsKapiPrivImportSemaphoreSurfaceParams of src/nvidia-modeset/kapi/interface/nvkms-kapi-private.h
// from the selected OGKM release, copied: that header pulls the whole NVKMS API in. NVKMS refuses any other size (nvkms-kapi-sync.c).
struct nvga_kapi_import_ss {
    NvHandle hClient;
    NvHandle hSemaphoreSurface;
    NvU64 semaphoreSurfaceSize;
};
static_assert(sizeof(struct nvga_kapi_import_ss) == 16 && offsetof(struct nvga_kapi_import_ss, semaphoreSurfaceSize) == 8,
              "NvKmsKapiPrivImportSemaphoreSurfaceParams (selected OGKM release)");
#if __has_include("nvga_wsurf.h")
#include "nvga_wsurf.h"   // A6 (PR #53): WindowServer's legacy swap (submitSwapCopy) comes here
#define NVGA_HAVE_WSURF 1
#endif

// The NVKMS formats nvga_present_core.h names by value come from the selected OGKM release
static_assert(NvKmsSurfaceMemoryFormatA8R8G8B8 == NVGA_NVKMS_A8R8G8B8, "nvkms format");
static_assert(NvKmsSurfaceMemoryFormatX8R8G8B8 == NVGA_NVKMS_X8R8G8B8, "nvkms format");
static_assert(NvKmsSurfaceMemoryFormatA2B10G10R10 == NVGA_NVKMS_A2B10G10R10, "nvkms format");
static_assert(NvKmsSurfaceMemoryFormatX2B10G10R10 == NVGA_NVKMS_X2B10G10R10, "nvkms format");
static_assert(NvKmsSurfaceMemoryFormatA8B8G8R8 == NVGA_NVKMS_A8B8G8R8, "nvkms format");
static_assert(NvKmsSurfaceMemoryFormatX8B8G8R8 == NVGA_NVKMS_X8B8G8R8, "nvkms format");
static_assert(NvKmsSurfaceMemoryFormatRF16GF16BF16AF16 == NVGA_NVKMS_RF16GF16BF16AF16, "nvkms format");
static_assert(NvKmsSurfaceMemoryFormatRF16GF16BF16XF16 == NVGA_NVKMS_RF16GF16BF16XF16, "nvkms format");

#define NVGA_NVGFB_FLIP_BUSY 18u   // enum nvgfb_status (kernel/nvgfb/include/nvgfb_core.h): NVGFB_ERR_FLIP_BUSY

// IOAcceleratorFamily2 (25G342) members no SDK header declares, by their exported names. The transaction's plane
// surface is borrowed (the transaction holds it); signalTransactionInterrupt only wakes the pipe's event source.
extern "C" {
OSObject *nvga_txn_surface(const void *txn, uint32_t plane, uint32_t j) __asm__("__ZNK30IOAccelDisplayPipeTransaction217getPlaneIOSurfaceEjj");
void nvga_pipe_signal(void *pipe, void *arg) __asm__("__ZN18IOAccelDisplayPipe26signalTransactionInterruptEPv");
OSObject *nvga_ios_lookup2(IOService *root, uint32_t id, task_t task) __asm__("__ZN13IOSurfaceRoot13lookupSurfaceEjP4task");
// 0.6.46 (gamma by the pipe, research/display-pipe-gamma/TRANSACCION.md, IOAcceleratorFamily2 487.4.4): the pipe's
// post-gamma table a transaction carries, and its entries. Floats are written through the pointers (no FP here).
const void *nvga_txn_postgamma(const void *txn) __asm__("__ZNK30IOAccelDisplayPipeTransaction221getPipePostGammaTableEv");
uint32_t nvga_gamma_count(const void *table) __asm__("__ZNK29IOAccelDisplayPipeGammaTable213getTableCountEv");
void nvga_gamma_entry(const void *table, uint32_t i, uint32_t *r, uint32_t *g, uint32_t *b)
    __asm__("__ZNK29IOAccelDisplayPipeGammaTable213getTableEntryEjPfS0_S0_");
}

#define PS_POOL    6u                      // scan-out allocations prepared ahead (not yet a plane's)
#define PS_KM      (NVGA_PRES_SCANS + PS_POOL)
#define PS_WANT    4u                      // allocation sizes asked for that the pool did not have
#define PS_PIPES   8u
#define PS_RECS    8u                      // transactions per pipe NVGA is presenting
#define PS_RING    32u
#define PS_IMPORTS 8u
#define PS_SLACK   (1ull << 20)            // a pooled allocation serves a plane up to 1 MiB smaller
#define PS_GEN_BACKSTOP_MS 16u             // P8: sleeping for a hold's wake-up, looked at again after this anyway
#define PS_FLIP_CANCEL_MS  1000u           // 0.5.10: a flip NVGFramebuffer took without done after this is cancelled
#define PS_FORGET_RETRY_MS 100u            // 0.5.9: a forget NVGFramebuffer called busy is asked again after a done, or this
#define PS_FORGET_ASKED  1u                // ps_km.forget: the core asked, the work loop asks NVGFramebuffer next
#define PS_FORGET_DONE   2u                // nvgfb_forget agreed
#define PS_FORGET_PARKED 3u                // nvgfb_forget said busy: no kick until a done or PS_FORGET_RETRY_MS

static volatile uint32_t g_plane_pick;     // 0.6.34: see ps_txn_find
enum { KM_FREE = 0, KM_POOL = 1, KM_TAKEN = 2 };
struct ps_km {                             // one NVKMS scan-out allocation NVGA made
    uint32_t state;
    uint32_t forget;                       // PS_FORGET_ASKED, PS_FORGET_DONE, PS_FORGET_PARKED (0: not asked)
    struct NvKmsKapiMemory *mem;
    uint32_t h_client, h_memory;           // NVKMS's handles (nvgfb_memory_rm), for nvga_rm_adopt
    uint64_t bytes;
};

struct ps_flip {                           // a flip the core asked for, for the work loop to hand to NVGFramebuffer
    uint32_t want, home;
    struct NvKmsKapiMemory *mem;
    uint32_t w, h, pitch, format;
    struct NvKmsKapiSemaphoreSurface *ss;
    uint64_t index, value;
};

struct ps_done { uint32_t head, home; int32_t status; };

// REC_PENDING (0.6.22): performTransaction only notes the transaction; the work loop queues it in the core under the family's
// lock. The family calls performTransaction under the display pipe's lock and its own paths take the accelerator's lock first,
// so taking the accelerator's lock there deadlocked the two (K1 24H241 16:03). The reference driver's performTransaction takes none.
enum { REC_FREE = 0, REC_QUEUED = 1, REC_DONE = 2, REC_PENDING = 3 };
struct ps_rec {
    const void *txn;
    uint32_t state, head, surface, plane;
    uint64_t t_commit;
    OSObject *surf;                        // REC_PENDING: retained, until the work loop queued it or gave it up
    uint32_t pplane, tries;
};

struct nvga_pipe_state {
    NVGADisplayPipe *pipe;
    IOService *fb;                         // the IOFramebuffer (the family holds it)
    bool nvgfb;                            // it answered nvgfbExportPointers
    bool signal;                           // a record completed: wake the pipe
    struct ps_rec recs[PS_RECS];
    uint64_t ours, base, refused, no_surface, full, lock_timeouts;
    uint32_t last_refusal;                 // ps_queue's status of the last transaction refused
    uint32_t from_resource;                // surfaces found through the plane's resource, not its IOSurface slot
    uint32_t last_mask;                    // the last transaction without a surface: its planes mask and, per
    uint64_t last_planes;                  // plane and slot (16 bits each), 0x100 | the resource's type
    // 0.6.34 (full-screen black): transactions with an IOSurface on plane 1, with more than one, and the last mask (bit p*2+j)
    uint64_t txn_p1, txn_multi;
    uint32_t last_slots;
};

struct ps_stats {
    uint64_t passes, kicks, timer_ticks, flips, homes, flip_refused, dones, home_dones, forgets, forget_busy;
    uint64_t pool_made, pool_failed, pool_dropped, pool_misses, imports, import_failed, invalidations, binds;
    uint64_t sink_presented, sink_refused, submits_root;
    uint64_t gen_sleeps, gen_wakes;        // P8: passes that slept until a hold's wake-up, and the wake-ups that came
    uint64_t forget_parked;                // 0.5.9: forgets NVGFramebuffer called busy, parked until a done or the timer
    uint64_t flip_cancels, flip_cancel_failed;   // 0.5.10: nvgfb_cancel after PS_FLIP_CANCEL_MS without done
    uint32_t last_flip_status, last_bind_status;
};

struct nvga_ps {
    NVGAccelerator *a;
    struct nvga_rm *rm;
    struct nvga_pres pres;
    bool attached;
    volatile bool armed, stopping;
    struct nvga_pres_arming arming;        // P8: who armed or disarmed it last (setProperties, present_stop)
    // NVGFramebuffer and NVKMS
    struct nvgfb_export_table fbt;
    volatile bool have_table;
    bool invalidate_set;
    struct NvKmsKapiDevice *dev;
    const struct NvKmsKapiFunctionsTable *kapi;
    volatile bool alive;                   // dev usable; false from NVGFramebuffer's invalidate on
    volatile bool need_invalidate;         // the core's side of it is still to do (work loop)
    IOLock *kapi_lock;                     // around each direct KAPI call, and the device going away
    IOLock *lock;                          // leaf: everything below
    struct nvga_pres_head head;
    int head_ok;
    struct ps_km km[PS_KM];
    uint64_t want[PS_WANT];
    struct ps_flip flips[NVGA_MAX_HEADS];
    uint32_t home_pending[NVGA_MAX_HEADS];
    struct ps_done ring[PS_RING];
    uint32_t ring_r, ring_w;
    struct nvga_pipe_state *pipes[PS_PIPES];
    IOService *root;                       // IOSurfaceRoot (retained), for NVGA_SEL_PRESENT_SUBMIT
    // work loop
    IOWorkLoop *wl;
    IOInterruptEventSource *kick;
    IOTimerEventSource *timer;
    uint64_t published_ns;
    uint64_t forget_retry_ns;              // 0.5.9: the last time the parked forgets were asked again
    uint64_t flight_ns[NVGA_MAX_HEADS];    // 0.5.10: when NVGFramebuffer took the flip in flight (0: none)
    uint8_t flight_cancelled[NVGA_MAX_HEADS];
    struct ps_stats st;
    volatile uint32_t stop_home_done;
    // P8: the worker sleeps until a hold's wake-up (nvga-hold-wakeups callback): present_wake kicks while on_gen;
    // wake_inflight keeps the kick source alive for a wake-up running while present_stop takes it away
    volatile uint32_t on_gen, wake_inflight;
    // 0.6.29: until when (ps_now) the display is changing its mode; performTransaction completes at once meanwhile
    volatile uint64_t mode_until;
};

static struct nvga_ps g_ps;   // one accelerator; NVGA stays loaded once started, so this lives as long as the kext
// 0.6.46: gamma by the pipe (see ps_gamma_take)
#define PS_GAMMA_SAMPLES 4096u   // a longer table is sampled down to this many entries before resampling to the LUT
static struct {
    IOLock *lock;
    thread_call_t call;
    IOService *fb;               // the pipe's framebuffer (NVGFramebuffer), set with the table
    bool pending;
    uint16_t lut[3 * NVGA_GAMMA_ENTRIES];
    uint32_t in[PS_GAMMA_SAMPLES][3];        // under lock: the transaction's floats
    uint64_t seen, applied, failed, bad;
    uint32_t last_count;
    IOReturn last_rc;
} g_gam;
static bool ps_setup(NVGAccelerator *a);
static IOReturn ps_arm(NVGAccelerator *a, OSBoolean *arm);
static bool ps_setup_loop(NVGAccelerator *a);

static uint64_t ps_now(void)
{
    uint64_t ns = 0;
    absolutetime_to_nanoseconds(mach_absolute_time(), &ns);
    return ns;
}

static void ps_kick(void)
{
    IOInterruptEventSource *k = __atomic_load_n(&g_ps.kick, __ATOMIC_ACQUIRE);
    if (k && !g_ps.stopping) {
        g_ps.st.kicks++;
        k->interruptOccurred(nullptr, nullptr, 0);
    }
}

static struct ps_km *km_of(struct NvKmsKapiMemory *mem)   // under g_ps.lock
{
    for (unsigned i = 0; mem && i < PS_KM; i++)
        if (g_ps.km[i].state != KM_FREE && g_ps.km[i].mem == mem)
            return &g_ps.km[i];
    return nullptr;
}

// ---- what nvga_present_core.c calls (under the family's lock): no NVGFramebuffer call from here ----

static int op_head_info(void *ctx, struct nvga_pres_head *out)
{
    (void) ctx;
    IOLockLock(g_ps.lock);
    const int ok = g_ps.head_ok;
    if (ok)
        *out = g_ps.head;
    IOLockUnlock(g_ps.lock);
    return ok ? 0 : 1;
}

static void *op_kalloc(void *ctx, uint64_t bytes)
{
    (void) ctx;
    struct ps_km *best = nullptr;
    IOLockLock(g_ps.lock);
    for (unsigned i = 0; i < PS_KM; i++) {
        struct ps_km *k = &g_ps.km[i];
        if (k->state == KM_POOL && k->bytes >= bytes && k->bytes - bytes < PS_SLACK && (!best || k->bytes < best->bytes))
            best = k;
    }
    if (best) {
        best->state = KM_TAKEN;
        best->forget = 0;
    } else {
        g_ps.st.pool_misses++;
        bool known = false;
        for (unsigned i = 0; i < PS_WANT; i++)
            known |= g_ps.want[i] == bytes;
        for (unsigned i = 0; !known && i < PS_WANT; i++)
            if (!g_ps.want[i]) {
                g_ps.want[i] = bytes;
                known = true;
            }
    }
    IOLockUnlock(g_ps.lock);
    // a miss: the pool makes one for the next plane of that size. A hit (0.5.12, 19th K1): the pool refills, and the
    // pass publishes scan-allocs (the grant runs on the caller's thread; without a pass ioreg kept the old count)
    ps_kick();
    return best ? best->mem : nullptr;
}

static void kapi_free_memory(struct NvKmsKapiMemory *mem)
{
    IOLockLock(g_ps.kapi_lock);
    if (g_ps.alive && mem)
        g_ps.kapi->freeMemory(g_ps.dev, mem);
    IOLockUnlock(g_ps.kapi_lock);
}

static void op_kfree(void *ctx, void *kmem)
{
    (void) ctx;
    IOLockLock(g_ps.lock);
    struct ps_km *k = km_of((struct NvKmsKapiMemory *) kmem);
    if (k)
        bzero(k, sizeof(*k));
    IOLockUnlock(g_ps.lock);
    kapi_free_memory((struct NvKmsKapiMemory *) kmem);
}

static int op_memory_rm(void *ctx, void *kmem, uint32_t *h_client, uint32_t *h_memory)
{
    (void) ctx;
    IOLockLock(g_ps.lock);
    struct ps_km *k = km_of((struct NvKmsKapiMemory *) kmem);
    const bool ok = k && k->state == KM_TAKEN && k->h_client && k->h_memory;
    if (ok)
        *h_client = k->h_client, *h_memory = k->h_memory;
    IOLockUnlock(g_ps.lock);
    return ok ? 0 : 1;
}

static uint32_t op_adopt(void *ctx, uint32_t h_client, uint32_t h_memory, uint64_t bytes, uint32_t *handle)
{
    (void) ctx;
    return g_ps.rm ? nvga_rm_adopt(g_ps.rm, h_client, h_memory, bytes, handle) : 1;
}

// nvgfb_forget takes the gate: the first ask always waits (busy), the work loop asks NVGFramebuffer, and the core's
// retry (nvga_pres_reap) then finds the answer here.
static int op_forget(void *ctx, void *kmem)
{
    (void) ctx;
    int busy = 1, first = 0;
    IOLockLock(g_ps.lock);
    struct ps_km *k = km_of((struct NvKmsKapiMemory *) kmem);
    if (!k || k->forget == PS_FORGET_DONE)
        busy = 0;            // forgotten, or not NVGA's any more (the device went away with it)
    else if (!k->forget)
        k->forget = PS_FORGET_ASKED, first = 1;
    IOLockUnlock(g_ps.lock);
    // 0.5.9: only the first ask kicks. The core's retry (nvga_pres_reap) runs on every pass; kicking from it again
    // while NVGFramebuffer still says busy spun the work loop without end (15th K1: a flip that never gave its done)
    if (first)
        ps_kick();
    return busy;
}

static int op_flip(void *ctx, uint32_t head, void *kmem, uint32_t w, uint32_t h, uint32_t pitch, uint32_t format,
                   void *ss, uint64_t index, uint64_t value)
{
    (void) ctx;
    if (head >= NVGA_MAX_HEADS || !g_ps.alive)
        return 1;
    int rc = 0;
    IOLockLock(g_ps.lock);
    struct ps_flip *f = &g_ps.flips[head];
    if (f->want || g_ps.home_pending[head]) {
        rc = (int) NVGA_NVGFB_FLIP_BUSY;
    } else {
        f->want = 1, f->home = 0;
        f->mem = (struct NvKmsKapiMemory *) kmem;
        f->w = w, f->h = h, f->pitch = pitch, f->format = format;
        f->ss = (struct NvKmsKapiSemaphoreSurface *) ss;
        f->index = index, f->value = value;
    }
    IOLockUnlock(g_ps.lock);
    if (!rc)
        ps_kick();
    return rc;
}

static void op_sem_free(void *ctx, void *ss)
{
    (void) ctx;
    IOLockLock(g_ps.kapi_lock);
    if (g_ps.alive && ss)
        g_ps.kapi->freeSemaphoreSurface(g_ps.dev, (struct NvKmsKapiSemaphoreSurface *) ss);
    IOLockUnlock(g_ps.kapi_lock);
}

static void op_kick(void *ctx)
{
    (void) ctx;
    ps_kick();
}

// ---- NVGFramebuffer's callbacks (on its gate): count, queue, kick ----

static void ps_push_done(uint32_t head, int32_t status, uint32_t home)
{
    IOLockLock(g_ps.lock);
    if (g_ps.ring_w - g_ps.ring_r < PS_RING) {
        struct ps_done *d = &g_ps.ring[g_ps.ring_w++ % PS_RING];
        d->head = head, d->status = status, d->home = home;
    }   // full ring: impossible with one flip in flight per head
    IOLockUnlock(g_ps.lock);
    ps_kick();
}

static void ps_fb_done(void *ctx, uint32_t head, uint64_t vblank_ns, int status)
{
    (void) ctx, (void) vblank_ns;
    ps_push_done(head, status, 0);
}

static void ps_fb_home_done(void *ctx, uint32_t head, uint64_t vblank_ns, int status)
{
    (void) ctx, (void) vblank_ns;
    if (g_ps.stopping)
        __atomic_store_n(&g_ps.stop_home_done, 1u, __ATOMIC_RELEASE);
    ps_push_done(head, status, 1);
}

// The device and every NVKMS object made on it go when this returns: no direct KAPI call after it (alive), and the
// core forgets its side on the work loop (need_invalidate) before the device may be bound again.
static void ps_fb_invalidate(void *ctx, uint32_t gpu_id)
{
    (void) ctx, (void) gpu_id;
    IOLockLock(g_ps.kapi_lock);
    g_ps.alive = false;
    g_ps.need_invalidate = true;
    g_ps.dev = nullptr;
    IOLockUnlock(g_ps.kapi_lock);
    IOLockLock(g_ps.lock);
    g_ps.head_ok = 0;
    for (unsigned h = 0; h < NVGA_MAX_HEADS; h++)
        if (g_ps.flips[h].want) {   // never handed to NVGFramebuffer: abandoned
            bzero(&g_ps.flips[h], sizeof(g_ps.flips[h]));
            if (g_ps.ring_w - g_ps.ring_r < PS_RING) {
                struct ps_done *d = &g_ps.ring[g_ps.ring_w++ % PS_RING];
                d->head = h, d->status = -1, d->home = 0;
            }
        }
    IOLockUnlock(g_ps.lock);
    g_ps.st.invalidations++;
    ps_kick();
}

// ---- the work loop ----

// Without any lock. The table, once NVGFramebuffer opened its device; the device of NVGA's GPU.
__attribute__((noinline)) static void ps_bind(void)
{
    if (g_ps.alive || g_ps.need_invalidate || !g_ps.have_table)
        return;
    if (g_ps.rm && g_ps.fbt.gpu_id != g_ps.rm->gpu_id) {
        g_ps.st.last_bind_status = 1;   // NVGFramebuffer drives another GPU
        return;
    }
    struct NvKmsKapiDevice *dev = g_ps.fbt.kapi_device(g_ps.fbt.gpu_id);
    const struct NvKmsKapiFunctionsTable *kapi = g_ps.fbt.kapi_table();
    if (!dev || !kapi || !kapi->allocateMemory || !kapi->freeMemory || !kapi->importSemaphoreSurface ||
        !kapi->freeSemaphoreSurface) {
        g_ps.st.last_bind_status = 2;
        return;
    }
    if (!g_ps.invalidate_set) {
        if (g_ps.fbt.set_invalidate(ps_fb_invalidate, &g_ps)) {
            g_ps.st.last_bind_status = 3;   // another client registered: NVGA must not use a device it cannot follow
            return;
        }
        g_ps.invalidate_set = true;
    }
    IOLockLock(g_ps.kapi_lock);
    g_ps.dev = dev, g_ps.kapi = kapi;
    g_ps.alive = true;
    IOLockUnlock(g_ps.kapi_lock);
    g_ps.st.binds++;
    g_ps.st.last_bind_status = 0;
}

__attribute__((noinline)) static void ps_refresh_head(void)
{
    struct nvga_pres_head hd;
    bzero(&hd, sizeof(hd));
    const int r = g_ps.alive ? g_ps.fbt.head_info(&hd.head, &hd.width, &hd.height, &hd.pitch_align, &hd.formats) : 1;
    const bool ok = !r && hd.head < NVGA_MAX_HEADS && hd.pitch_align;
    IOLockLock(g_ps.lock);
    const bool changed = ok != (g_ps.head_ok != 0) ||
                         (ok && (hd.width != g_ps.head.width || hd.height != g_ps.head.height || hd.head != g_ps.head.head));
    g_ps.head_ok = ok;
    if (ok)
        g_ps.head = hd;
    if (changed)
        bzero(g_ps.want, sizeof(g_ps.want));   // the sizes planes asked for belong to the old mode
    IOLockUnlock(g_ps.lock);
}

static uint64_t ps_round(uint64_t v, uint64_t a)
{
    return a ? (v + a - 1) / a * a : v;
}

// Without any lock: pooled allocations of the sizes planes of the current mode take (BGRA8/RGBA8 and RGBA16F, page
// rounded, and the exact sizes planes asked for), two of each; pooled ones of other sizes are freed.
__attribute__((noinline)) // 0.5.11: a scan-out plane of the mode, as the core sizes its video memory (src/nvga_core.c ensure_vram)
static uint64_t ps_pool_size(const struct nvga_pres_head *h, uint32_t bpp)
{
    const uint64_t pitch = ps_round((uint64_t) h->width * bpp, h->pitch_align);
    const uint64_t plain = ps_round(pitch * h->height, 4096);
    const uint64_t padded = nvga_vram_min((uint32_t) pitch, h->height);
    return padded > plain ? padded : plain;
}

static void ps_pool(void)
{
    if (!g_ps.alive || !g_ps.armed)
        return;
    // not while a mode change runs (displayModeWillChange to displayModeDidChange): WindowServer waits for this thread's
    // transactions then, and the pool is made for the new mode once it is set (22-dic 17:38)
    if (__atomic_load_n(&g_ps.mode_until, __ATOMIC_ACQUIRE) > ps_now())
        return;
    uint64_t sizes[2 + PS_WANT];
    unsigned n = 0;
    IOLockLock(g_ps.lock);
    if (g_ps.head_ok) {
        const struct nvga_pres_head *h = &g_ps.head;
        // 0.5.11 (16th K1): what the core asks for, max(plane, nvga_vram_min) since 0.5.9 (the ICD's 1152 rows for
        // 1080); sized to the bare mode, every plane missed the pool and fell back to ordinary video memory
        sizes[n++] = ps_pool_size(h, 4);
        if (h->formats & ((1ull << NVGA_NVKMS_RF16GF16BF16AF16) | (1ull << NVGA_NVKMS_RF16GF16BF16XF16)))
            sizes[n++] = ps_pool_size(h, 8);
        for (unsigned i = 0; i < PS_WANT; i++)
            if (g_ps.want[i])
                sizes[n++] = g_ps.want[i];
    }
    static struct NvKmsKapiMemory *drop[PS_KM];   // the work loop only (P8: off its stack)
    unsigned nd = 0;
    for (unsigned i = 0; i < PS_KM; i++) {   // pooled sizes no plane of this mode can take
        struct ps_km *k = &g_ps.km[i];
        bool fits = false;
        for (unsigned j = 0; j < n; j++)
            fits |= k->bytes >= sizes[j] && k->bytes - sizes[j] < PS_SLACK;
        if (k->state == KM_POOL && !fits) {
            drop[nd++] = k->mem;
            bzero(k, sizeof(*k));
        }
    }
    IOLockUnlock(g_ps.lock);
    for (unsigned i = 0; i < nd; i++) {
        kapi_free_memory(drop[i]);
        g_ps.st.pool_dropped++;
    }
    for (unsigned j = 0; j < n; j++) {
        for (;;) {
            unsigned have = 0, pooled = 0, free_slots = 0;
            IOLockLock(g_ps.lock);
            for (unsigned i = 0; i < PS_KM; i++) {
                const struct ps_km *k = &g_ps.km[i];
                if (k->state == KM_POOL) {
                    pooled++;
                    if (k->bytes >= sizes[j] && k->bytes - sizes[j] < PS_SLACK)
                        have++;
                }
                if (k->state == KM_FREE)
                    free_slots++;
            }
            IOLockUnlock(g_ps.lock);
            if (have >= 2 || pooled >= PS_POOL || !free_slots)
                break;
            NvU8 compressible = 0;
            struct NvKmsKapiAllocateMemoryParams prm;
            bzero(&prm, sizeof(prm));
            prm.layout = NvKmsSurfaceMemoryLayoutPitch;
            prm.type = NVKMS_KAPI_ALLOCATION_TYPE_SCANOUT;
            prm.size = sizes[j];
            prm.noDisplayCaching = NV_FALSE;
            prm.useVideoMemory = NV_TRUE;
            prm.compressible = &compressible;
            struct NvKmsKapiMemory *mem = nullptr;
            IOLockLock(g_ps.kapi_lock);
            if (g_ps.alive)
                mem = g_ps.kapi->allocateMemory(g_ps.dev, &prm);
            IOLockUnlock(g_ps.kapi_lock);
            uint32_t hc = 0, hm = 0;
            if (!mem || g_ps.fbt.memory_rm(mem, &hc, &hm) || !hc || !hm) {
                kapi_free_memory(mem);
                const uint64_t nf = ++g_ps.st.pool_failed;
                // the first failure and every 1024th leave a time in the log (19-dic: 8460 with no trace of when)
                if (nf == 1 || !(nf & 1023))
                    IOLog("NVGA: present: scan-out pool allocation of %llu bytes failed (%s), %llu so far\n",
                          (unsigned long long)sizes[j], mem ? "no RM handles" : "allocateMemory", (unsigned long long)nf);
                return;   // tried again on the next miss or mode change, not in a loop
            }
            bool kept = false;
            IOLockLock(g_ps.lock);
            for (unsigned i = 0; !kept && i < PS_KM; i++)
                if (g_ps.km[i].state == KM_FREE) {
                    struct ps_km *k = &g_ps.km[i];
                    k->state = KM_POOL, k->forget = 0, k->mem = mem, k->h_client = hc, k->h_memory = hm;
                    k->bytes = sizes[j];
                    kept = true;
                }
            IOLockUnlock(g_ps.lock);
            if (!kept) {
                kapi_free_memory(mem);
                return;
            }
            g_ps.st.pool_made++;
        }
    }
}

static bool ps_in_queue(const struct nvga *core, const struct ps_rec *r)
{
    const struct nvga_head *h = &core->heads[r->head];
    for (unsigned k = 0; k < NVGA_PRESENT_Q; k++)
        if (h->q[k].state && h->q[k].surface == r->surface && h->q[k].plane == r->plane && h->q[k].t_commit == r->t_commit)
            return true;
    return false;
}

struct ps_import { uint32_t ref, index, h_client, h_surface; uint64_t size; void *ss; };

__attribute__((noinline)) static void ps_publish(const struct nvga_pres_stats *ps)
{
    NVGAccelerator *a = g_ps.a;
    OSDictionary *d = a ? OSDictionary::withCapacity(40) : nullptr;
    if (!d)
        return;
#define PUT(k, v) do { OSNumber *n_ = OSNumber::withNumber((unsigned long long) (v), 64); if (n_) { d->setObject(k, n_); n_->release(); } } while (0)
    PUT("armed", g_ps.armed); PUT("arms", g_ps.arming.arms); PUT("disarms", g_ps.arming.disarms);
    {   // P8: "name (pid n)" of the last arming or disarming; "stop (kernel)" for present_stop
        char by[64];
        if (!g_ps.arming.arms && !g_ps.arming.disarms)
            snprintf(by, sizeof(by), "-");
        else if (g_ps.arming.pid >= 0)
            snprintf(by, sizeof(by), "%s (pid %d)", g_ps.arming.by, g_ps.arming.pid);
        else
            snprintf(by, sizeof(by), "%s (kernel)", g_ps.arming.by[0] ? g_ps.arming.by : "-");
        OSString *str = OSString::withCString(by);
        if (str) { d->setObject("armed-by", str); str->release(); }
    }
    PUT("device", g_ps.alive); PUT("table", g_ps.have_table);
    PUT("head", g_ps.head.head); PUT("width", g_ps.head.width); PUT("height", g_ps.head.height); PUT("head-ok", g_ps.head_ok);
    PUT("pitch-align", g_ps.head.pitch_align); PUT("formats", g_ps.head.formats);
    PUT("rgb10a2-fourcc", nvga_pres_rgb10a2());
    {   // P8: the IOSurface FourCCs this head scans out now
        uint32_t fc[4];
        const uint32_t nfc = nvga_pres_fourccs(g_ps.head.formats, fc, 4);
        OSArray *arr = OSArray::withCapacity(4);
        for (uint32_t i = 0; arr && i < nfc; i++) {
            const char c[5] = { (char) (fc[i] >> 24), (char) (fc[i] >> 16), (char) (fc[i] >> 8), (char) fc[i], 0 };
            OSString *str = OSString::withCString(c);
            if (str) { arr->setObject(str); str->release(); }
        }
        if (arr) { d->setObject("scanout-fourccs", arr); arr->release(); }
    }
    PUT("scan-allocs", ps->scan_allocs); PUT("scan-alloc-failed", ps->scan_alloc_failed); PUT("plain-allocs", ps->plain_allocs); PUT("scan-table-full", ps->scan_table_full);
    PUT("forget-waits", ps->forget_busy); PUT("forget-retried", ps->forget_retried);
    PUT("flips", ps->flips); PUT("flip-waits", ps->flip_waits); PUT("flip-not-scanout", ps->flip_not_scanout);
    PUT("flip-wrong-size", ps->flip_wrong_size); PUT("flip-wait-not-ready", ps->flip_wait_not_ready);
    PUT("sem-imports", ps->sem_imports); PUT("sem-import-failed", ps->sem_import_failed);
    PUT("done-ok", ps->done_ok); PUT("done-abandoned", ps->done_abandoned);
    PUT("wl-passes", g_ps.st.passes); PUT("wl-kicks", g_ps.st.kicks); PUT("wl-timer", g_ps.st.timer_ticks);
    PUT("wl-gen-sleeps", g_ps.st.gen_sleeps); PUT("wl-gen-wakes", g_ps.st.gen_wakes);
    PUT("nvgfb-flips", g_ps.st.flips); PUT("nvgfb-homes", g_ps.st.homes); PUT("nvgfb-flip-refused", g_ps.st.flip_refused);
    PUT("nvgfb-last-flip-status", g_ps.st.last_flip_status); PUT("nvgfb-dones", g_ps.st.dones);
    PUT("nvgfb-forgets", g_ps.st.forgets); PUT("nvgfb-forget-busy", g_ps.st.forget_busy);
    PUT("nvgfb-forget-parked", g_ps.st.forget_parked);
    PUT("nvgfb-flip-cancels", g_ps.st.flip_cancels); PUT("nvgfb-flip-cancel-failed", g_ps.st.flip_cancel_failed);
    PUT("pool-made", g_ps.st.pool_made); PUT("pool-failed", g_ps.st.pool_failed); PUT("pool-dropped", g_ps.st.pool_dropped);
    PUT("pool-misses", g_ps.st.pool_misses); PUT("kapi-imports", g_ps.st.imports); PUT("kapi-import-failed", g_ps.st.import_failed);
    PUT("invalidations", g_ps.st.invalidations); PUT("binds", g_ps.st.binds); PUT("bind-status", g_ps.st.last_bind_status);
    PUT("swap-presented", g_ps.st.sink_presented); PUT("swap-refused", g_ps.st.sink_refused);
    PUT("root-submits", g_ps.st.submits_root);
    uint64_t ours = 0, base = 0, refused = 0, no_surface = 0, full = 0, lock_timeouts = 0;
    uint64_t active = 0, deferred = 0, last_refusal = 0, from_resource = 0, last_mask = 0, last_planes = 0;
    uint64_t txn_p1 = 0, txn_multi = 0, last_slots = 0;
    IOService *fbs[PS_PIPES] = {};
    IOLockLock(g_ps.lock);
    for (unsigned i = 0; i < PS_PIPES; i++)
        if (g_ps.pipes[i]) {
            ours += g_ps.pipes[i]->ours, base += g_ps.pipes[i]->base, refused += g_ps.pipes[i]->refused;
            no_surface += g_ps.pipes[i]->no_surface, full += g_ps.pipes[i]->full;
            lock_timeouts += g_ps.pipes[i]->lock_timeouts;
            // the family's gates before performTransaction (IOAccelDisplayPipeUserClient2::transactionEnd, 24H241)
            const uint8_t *p = (const uint8_t *) g_ps.pipes[i]->pipe;
            active += p[0x298] ? 1 : 0;
            deferred += p[0x282] ? 1 : 0;
            if (g_ps.pipes[i]->last_refusal)
                last_refusal = g_ps.pipes[i]->last_refusal;
            from_resource += g_ps.pipes[i]->from_resource;
            txn_p1 += g_ps.pipes[i]->txn_p1, txn_multi += g_ps.pipes[i]->txn_multi;
            if (g_ps.pipes[i]->last_slots)
                last_slots = g_ps.pipes[i]->last_slots;
            if (g_ps.pipes[i]->no_surface)
                last_mask = g_ps.pipes[i]->last_mask, last_planes = g_ps.pipes[i]->last_planes;
            if ((fbs[i] = g_ps.pipes[i]->fb))
                fbs[i]->retain();   // read below without the lock
        }
    IOLockUnlock(g_ps.lock);
    PUT("pipe-transactions", ours); PUT("pipe-base", base); PUT("pipe-refused", refused);
    PUT("pipe-no-surface", no_surface); PUT("pipe-full", full);
    PUT("pipe-active", active); PUT("pipe-wsaa-deferred", deferred); PUT("pipe-last-refusal", last_refusal);
    PUT("pipe-from-resource", from_resource); PUT("pipe-lock-timeouts", lock_timeouts); PUT("pipe-txn-mask", last_mask); PUT("pipe-txn-planes", last_planes);
    PUT("pipe-txn-p1", txn_p1); PUT("pipe-txn-multi", txn_multi); PUT("pipe-txn-slots", last_slots); PUT("plane-pick", g_plane_pick);
    PUT("gamma-pipe-seen", g_gam.seen); PUT("gamma-pipe-applied", g_gam.applied); PUT("gamma-pipe-failed", g_gam.failed);
    PUT("gamma-pipe-bad", g_gam.bad); PUT("gamma-pipe-count", g_gam.last_count);
#undef PUT
    {   // 0.6.20: ioreg is gone after a reboot and the log is not: the display path in one line, while it changes
        static uint64_t seen_sum;   // the work loop only
        static uint32_t lines;
        const uint64_t sum = ours + base + refused + no_surface + full + ps->flips + ps->flip_waits +
                             ps->flip_not_scanout + ps->flip_wrong_size + ps->flip_refused + ps->scan_allocs +
                             ps->scan_alloc_failed + g_ps.st.dones;
        if (sum != seen_sum && lines < 120) {
            seen_sum = sum, lines++;
            IOLog("NVGA: present: txn %llu base %llu refused %llu (0x%llx) nosurf %llu full %llu | flips %llu waits %llu "
                  "done %llu not-scanout %llu wrong-size %llu flip-refused %llu (0x%x) | scan-allocs %llu failed %llu "
                  "plain %llu\n", ours, base, refused, last_refusal, no_surface, full, ps->flips, ps->flip_waits,
                  (uint64_t) g_ps.st.dones, ps->flip_not_scanout, ps->flip_wrong_size, ps->flip_refused,
                  ps->last_flip_status, ps->scan_allocs, ps->scan_alloc_failed, ps->plain_allocs);
        }
    }
    // 0.6.3 (23.º K1, "Unable to find display pipe for IOFB service"): what the family's IOAccelDisplayPipe::init
    // writes on the framebuffer (IOAccelTypes = the accelerator's path, IOAccelIndex, IOAccelRevision), as it reads
    // now, beside the accelerator's own path and the framebuffer's class and provider. Only read here.
    if (OSArray *arr = OSArray::withCapacity(PS_PIPES)) {
        for (unsigned i = 0; i < PS_PIPES; i++) {
            OSDictionary *pd = fbs[i] ? OSDictionary::withCapacity(8) : nullptr;
            if (!pd)
                continue;
            static const char *const keys[] = { "IOAccelTypes", "IOAccelIndex", "IOAccelRevision", "IOFBDependentIndex",
                                                "IOFBDependentID" };
            for (const char *k : keys)
                if (OSObject *o = fbs[i]->copyProperty(k)) {
                    pd->setObject(k, o);
                    o->release();
                }
            if (const OSString *c = OSString::withCString(fbs[i]->getMetaClass()->getClassName())) {
                pd->setObject("class", c);
                c->release();
            }
            if (IOService *pv = fbs[i]->getProvider())
                if (const OSString *c = OSString::withCString(pv->getMetaClass()->getClassName())) {
                    pd->setObject("provider", c);
                    c->release();
                }
            if (OSNumber *n = OSNumber::withNumber(fbs[i]->getRegistryEntryID(), 64)) {
                pd->setObject("regid", n);
                n->release();
            }
            arr->setObject(pd);
            pd->release();
            fbs[i]->release();
        }
        d->setObject("pipes", arr);
        arr->release();
    } else {
        for (unsigned i = 0; i < PS_PIPES; i++)
            if (fbs[i])
                fbs[i]->release();
    }
    {
        char path[512];
        int len = (int) sizeof(path);
        if (a->getPath(path, &len, gIOServicePlane))
            if (OSString *str = OSString::withCString(path)) {
                d->setObject("accel-path", str);
                str->release();
            }
    }
    a->setProperty("nvga-present", d);
    d->release();
}

// ps_run's working set: only the work loop runs ps_run (ps_work, ps_timeout), one at a time, so it is kept here and
// not on the work loop thread's stack (P8)
static struct {
    struct nvga_pres_stats snap;
    struct ps_done dones[PS_RING];
    struct ps_import imp[PS_IMPORTS];
    uint32_t refs[PS_IMPORTS], idx[PS_IMPORTS];
    struct NvKmsKapiMemory *fg[PS_KM];
} g_run;

static uint32_t ps_queue(NVGAccelerator *a, OSObject *surf, uint32_t plane, uint32_t vsync, struct ps_rec *rec);

// Pending transactions that cannot be queued (no core, no lock path): completed without a scan-out, never left for good.
static void ps_drop_pending(void)
{
    OSObject *drop[PS_PIPES * PS_RECS];
    unsigned n = 0;
    IOLockLock(g_ps.lock);
    for (unsigned i = 0; i < PS_PIPES; i++) {
        struct nvga_pipe_state *s = g_ps.pipes[i];
        for (unsigned j = 0; s && j < PS_RECS; j++)
            if (s->recs[j].state == REC_PENDING) {
                if (s->recs[j].surf)
                    drop[n++] = s->recs[j].surf;
                const void *txn = s->recs[j].txn;
                bzero(&s->recs[j], sizeof(s->recs[j]));
                s->recs[j].txn = txn;
                s->recs[j].state = REC_DONE;
                s->refused++;
                s->signal = true;
            }
    }
    IOLockUnlock(g_ps.lock);
    for (unsigned i = 0; i < n; i++)
        drop[i]->release();
}

static void ps_run(void)
{
    NVGAccelerator *a = g_ps.a;
    if (!a || g_ps.stopping)
        return;
    bool waiting = false, woken = false;
    // a wake-up after this read moves rm->gen: looked at once on_gen is set, so none is lost (see the end)
    const uint32_t gen0 = g_ps.rm ? __atomic_load_n(&g_ps.rm->gen, __ATOMIC_ACQUIRE) : 0;
    __atomic_store_n(&g_ps.on_gen, 0u, __ATOMIC_RELEASE);
    struct nvga_pres_stats &snap = g_run.snap;
    bzero(&snap, sizeof(snap));
    for (unsigned pass = 0; pass < 4; pass++) {
        g_ps.st.passes++;
        bool more = false;
        // the device: the core's side of an invalidate first, then (armed) a new bind
        if (g_ps.need_invalidate && g_ps.attached && nvgak::fam_lock(a)) {
            nvga_pres_invalidate(&g_ps.pres);
            IOLockLock(g_ps.lock);
            bzero(g_ps.km, sizeof(g_ps.km));   // NVKMS freed them with the device
            bzero(g_ps.flight_ns, sizeof(g_ps.flight_ns));   // 0.5.10: and the flips in flight with it
            IOLockUnlock(g_ps.lock);
            g_ps.need_invalidate = false;
            nvgak::fam_unlock(a);
        }
        if (g_ps.armed)
            ps_bind();
        ps_refresh_head();

        // under the family's lock: NVGFramebuffer's answers, retried frees, the queues, finished transactions
        struct ps_done *const dones = g_run.dones;
        unsigned nd = 0;
        IOLockLock(g_ps.lock);
        while (g_ps.ring_r != g_ps.ring_w)
            dones[nd++] = g_ps.ring[g_ps.ring_r++ % PS_RING];
        IOLockUnlock(g_ps.lock);
        struct ps_import *const imp = g_run.imp;
        unsigned ni = 0;
        if (g_ps.attached && nvgak::fam_lock(a)) {
            struct nvga *core = nvgak::a4_core(a);
            if (core) {
                g_ps.pres.enabled = g_ps.alive;
                for (unsigned i = 0; i < nd; i++) {
                    const uint32_t h = dones[i].head;
                    if (h >= NVGA_MAX_HEADS)
                        continue;
                    if (dones[i].home) {
                        g_ps.st.home_dones++;
                        g_ps.flight_ns[h] = 0, g_ps.flight_cancelled[h] = 0;   // 0.5.11: the return home is watched too
                        IOLockLock(g_ps.lock);
                        g_ps.home_pending[h] = 0;
                        IOLockUnlock(g_ps.lock);
                        if (dones[i].status == 0)
                            nvga_present_off(core, h);
                        continue;
                    }
                    g_ps.st.dones++;
                    g_ps.flight_ns[h] = 0, g_ps.flight_cancelled[h] = 0;   // 0.5.10: on screen, refused or cancelled
                    if (nvga_pres_done(&g_ps.pres, h, dones[i].status))
                        nvga_present_vblank(core, h);
                    else
                        nvga_present_flip_failed(core, h);
                }
                nvga_pres_reap(&g_ps.pres);
                for (uint32_t h = 0; h < NVGA_MAX_HEADS; h++)
                    nvga_present_tick(core, h);
                uint32_t *const refs = g_run.refs, *const idx = g_run.idx;
                const uint32_t n = g_ps.alive ? nvga_pres_imports_to_do(&g_ps.pres, refs, idx, PS_IMPORTS) : 0;
                for (uint32_t i = 0; i < n; i++) {
                    const uint32_t slot = refs[i] - 1;   // nvga_rm: sem_ref = slot + 1
                    if (slot >= NVGA_RM_MAX_SEM || !g_ps.rm->sem[slot].h_surface || !g_ps.rm->sem_stride) {
                        nvga_pres_imported(&g_ps.pres, refs[i], nullptr);
                        continue;
                    }
                    struct ps_import *m = &imp[ni++];
                    m->ref = refs[i], m->index = idx[i];
                    m->h_client = g_ps.rm->h_client, m->h_surface = g_ps.rm->sem[slot].h_surface;
                    m->size = ps_round(((uint64_t) idx[i] + 1) * g_ps.rm->sem_stride, 4096);
                    m->ss = nullptr;
                }
                // the transactions performTransaction left (REC_PENDING), queued in the core now, under the family's lock
                for (unsigned i = 0; i < PS_PIPES; i++) {
                    for (unsigned j = 0; j < PS_RECS; j++) {
                        IOLockLock(g_ps.lock);
                        struct nvga_pipe_state *s = g_ps.pipes[i];
                        if (!s || s->recs[j].state != REC_PENDING) {
                            IOLockUnlock(g_ps.lock);
                            continue;
                        }
                        OSObject *surf = s->recs[j].surf;
                        const uint32_t pl = s->recs[j].pplane, tries = s->recs[j].tries;
                        const void *txn = s->recs[j].txn;
                        IOLockUnlock(g_ps.lock);
                        struct ps_rec r;
                        bzero(&r, sizeof(r));
                        const uint32_t st = ps_queue(a, surf, pl, 1, &r);
                        bool give_up = false;
                        IOLockLock(g_ps.lock);
                        s = g_ps.pipes[i];   // the pipe may have gone meanwhile (its record with it, the surface released there)
                        if (s && s->recs[j].state == REC_PENDING && s->recs[j].txn == txn) {
                            if (st == NVGA_ST_OK) {
                                r.txn = txn;
                                r.state = REC_QUEUED;
                                s->recs[j] = r;
                                s->ours++;
                                give_up = true;   // the surface is released below: the core holds what it needs
                            } else if (st == NVGA_ST_LIMIT && tries < 200) {
                                s->recs[j].tries = tries + 1;   // the next pass or tick asks again
                                more = true;
                            } else {
                                s->refused++;
                                s->last_refusal = st;
                                bzero(&s->recs[j], sizeof(s->recs[j]));
                                s->recs[j].txn = txn;
                                s->recs[j].state = REC_DONE;   // completed without a scan-out: the next one carries newer content
                                s->signal = true;
                                give_up = true;
                            }
                        } else {
                            surf = nullptr;
                        }
                        IOLockUnlock(g_ps.lock);
                        if (give_up && surf)
                            surf->release();
                    }
                }
                IOLockLock(g_ps.lock);
                for (unsigned i = 0; i < PS_PIPES; i++) {
                    struct nvga_pipe_state *s = g_ps.pipes[i];
                    for (unsigned j = 0; s && j < PS_RECS; j++)
                        if (s->recs[j].state == REC_QUEUED && !ps_in_queue(core, &s->recs[j])) {
                            s->recs[j].state = REC_DONE;
                            s->signal = true;
                        }
                }
                IOLockUnlock(g_ps.lock);
                for (uint32_t h = 0; h < NVGA_MAX_HEADS; h++)
                    waiting |= core->heads[h].q[0].state == NVGA_TX_WAITING;
                woken = waiting && g_ps.rm && g_ps.rm->sem_wakeups && nvga_pres_waits_woken(core);
                snap = g_ps.pres.stats;
            } else {
                ps_drop_pending();
            }
            nvgak::fam_unlock(a);
        } else {
            ps_drop_pending();
        }

        // without it: flips, forgets, imports, the pool
        for (uint32_t h = 0; h < NVGA_MAX_HEADS; h++) {
            struct ps_flip f;
            IOLockLock(g_ps.lock);
            f = g_ps.flips[h];
            bzero(&g_ps.flips[h], sizeof(g_ps.flips[h]));
            if (f.want && f.home)
                g_ps.home_pending[h] = 1;
            IOLockUnlock(g_ps.lock);
            if (!f.want)
                continue;
            int rc;
            if (f.home) {
                rc = g_ps.fbt.flip(h, nullptr, 0, 0, 0, 0, NvKmsSurfaceMemoryLayoutPitch, nullptr, 0, 0, ps_fb_home_done, &g_ps);
                g_ps.st.homes++;
            } else {
                rc = g_ps.fbt.flip(h, f.mem, f.w, f.h, f.pitch, f.format, NvKmsSurfaceMemoryLayoutPitch, f.ss, f.index,
                                   f.value, ps_fb_done, &g_ps);
                g_ps.st.flips++;
            }
            if (!rc)   // 0.5.10: watched for its done; 0.5.11: a return home too (16th K1: one waited for ever)
                g_ps.flight_ns[h] = ps_now(), g_ps.flight_cancelled[h] = 0;
            if (rc) {   // refused: done() will not come; the core learns it as abandoned
                g_ps.st.flip_refused++;
                g_ps.st.last_flip_status = (uint32_t) rc;
                ps_push_done(h, -1, f.home);
                more = true;
            }
        }
        // 0.5.10: a flip without done for PS_FLIP_CANCEL_MS is cancelled once (15th K1: none came, NVGFB waited for
        // ever). The done follows from NVGFramebuffer (-2, or -1 after 120 vblanks); nothing is freed on cancel alone.
        for (uint32_t h = 0; h < NVGA_MAX_HEADS; h++) {
            const uint64_t t0 = g_ps.flight_ns[h];
            if (!t0 || g_ps.flight_cancelled[h] || ps_now() - t0 < PS_FLIP_CANCEL_MS * 1000ull * 1000 || !g_ps.fbt.cancel)
                continue;
            g_ps.flight_cancelled[h] = 1;
            if (g_ps.fbt.cancel(h))
                g_ps.st.flip_cancel_failed++;
            else
                g_ps.st.flip_cancels++;
            IOLog("NVGA: A5: flip del head %u sin done tras %u ms: cancelado en NVGFramebuffer\n", h, PS_FLIP_CANCEL_MS);
        }
        struct NvKmsKapiMemory **const fg = g_run.fg;
        unsigned nf = 0;
        // 0.5.9: a parked forget is asked again only after a done (the plane may have left the screen) or every
        // PS_FORGET_RETRY_MS; never from a kick of its own, so a flip whose done never comes cannot spin the loop
        const uint64_t fnow = ps_now();
        const bool unpark = nd || fnow - g_ps.forget_retry_ns >= PS_FORGET_RETRY_MS * 1000ull * 1000;
        IOLockLock(g_ps.lock);
        for (unsigned i = 0; i < PS_KM; i++)
            if (g_ps.km[i].state == KM_TAKEN &&
                (g_ps.km[i].forget == PS_FORGET_ASKED || (unpark && g_ps.km[i].forget == PS_FORGET_PARKED)))
                fg[nf++] = g_ps.km[i].mem;
        IOLockUnlock(g_ps.lock);
        if (unpark)
            g_ps.forget_retry_ns = fnow;
        for (unsigned i = 0; i < nf; i++) {
            g_ps.st.forgets++;
            const int busy = g_ps.fbt.forget(fg[i]);
            IOLockLock(g_ps.lock);
            struct ps_km *k = km_of(fg[i]);
            if (k && busy && k->forget != PS_FORGET_PARKED)
                g_ps.st.forget_parked++;
            if (k)
                k->forget = busy ? PS_FORGET_PARKED : PS_FORGET_DONE;
            IOLockUnlock(g_ps.lock);
            if (busy) {
                g_ps.st.forget_busy++;   // on screen or pending: parked until the next done or the retry timer
                continue;
            }
            more = true;   // the core's retry frees it now
        }
        for (unsigned i = 0; i < ni; i++) {
            struct nvga_kapi_import_ss prm;
            bzero(&prm, sizeof(prm));
            prm.hClient = imp[i].h_client;
            prm.hSemaphoreSurface = imp[i].h_surface;
            prm.semaphoreSurfaceSize = imp[i].size;
            void *sem_map = nullptr, *max_map = nullptr;
            IOLockLock(g_ps.kapi_lock);
            // NVKMS copies the parameters in with nvkms_copyin: from this kernel thread, a kernel address ([H], A5 §4)
            if (g_ps.alive)
                imp[i].ss = g_ps.kapi->importSemaphoreSurface(g_ps.dev, (NvU64) (uintptr_t) &prm, sizeof(prm), &sem_map,
                                                              &max_map);
            IOLockUnlock(g_ps.kapi_lock);
            g_ps.st.imports++;
            if (!imp[i].ss)
                g_ps.st.import_failed++;
            more = true;
        }
        if (ni && g_ps.attached && nvgak::fam_lock(a)) {
            for (unsigned i = 0; i < ni; i++)
                nvga_pres_imported(&g_ps.pres, imp[i].ref, imp[i].ss);
            nvgak::fam_unlock(a);
        } else {
            for (unsigned i = 0; i < ni; i++)
                op_sem_free(nullptr, imp[i].ss);
        }
        ps_pool();

        // the pipes whose transactions finished (signalTransactionInterrupt only wakes their event source)
        IOLockLock(g_ps.lock);
        for (unsigned i = 0; i < PS_PIPES; i++)
            if (g_ps.pipes[i] && g_ps.pipes[i]->signal) {
                g_ps.pipes[i]->signal = false;
                nvga_pipe_signal(g_ps.pipes[i]->pipe, nullptr);
            }
        more |= g_ps.ring_r != g_ps.ring_w;
        for (uint32_t h = 0; h < NVGA_MAX_HEADS; h++)
            more |= g_ps.flips[h].want != 0;
        IOLockUnlock(g_ps.lock);
        if (!more)
            break;
        if (pass == 3)
            ps_kick();
    }
    // without the writer's semaphore in NVKMS, a frame waits for its writer: looked at again each millisecond, or
    // (P8, nvgace=1) when the RM wakes the holds' waiters, with a 16 ms backstop for a wake-up that never comes
    if (waiting && woken && g_ps.timer) {
        g_ps.st.gen_sleeps++;
        __atomic_store_n(&g_ps.on_gen, 1u, __ATOMIC_SEQ_CST);
        g_ps.timer->setTimeoutMS(PS_GEN_BACKSTOP_MS);
        if (__atomic_load_n(&g_ps.rm->gen, __ATOMIC_SEQ_CST) != gen0)
            ps_kick();   // a wake-up came during the pass
    } else if (waiting && g_ps.timer) {
        g_ps.timer->setTimeoutUS(1000);
    }
    const uint64_t now = ps_now();
    if (now - g_ps.published_ns >= 500ull * 1000 * 1000) {   // ioreg "nvga-present", at most twice a second
        g_ps.published_ns = now;
        ps_publish(&snap);
    } else if (!waiting && g_ps.timer) {
        g_ps.timer->setTimeoutMS(500);   // what changed now is published by that pass
    }
    if (!waiting && g_ps.timer) {   // 0.5.9: a parked forget is asked again by the timer, not by kicks
        bool parked = false;
        IOLockLock(g_ps.lock);
        for (unsigned i = 0; i < PS_KM && !parked; i++)
            parked = g_ps.km[i].state == KM_TAKEN && g_ps.km[i].forget == PS_FORGET_PARKED;
        IOLockUnlock(g_ps.lock);
        if (parked)
            g_ps.timer->setTimeoutMS(PS_FORGET_RETRY_MS);
        else
            for (uint32_t h = 0; h < NVGA_MAX_HEADS; h++)
                if (g_ps.flight_ns[h] && !g_ps.flight_cancelled[h]) {   // 0.5.10: looked at for the cancel
                    g_ps.timer->setTimeoutMS(PS_FLIP_CANCEL_MS / 4);
                    break;
                }
    }
}

// P8: from nvga_surf.cpp's sys_wake, in the RM's notification context (a semaphore waiter's callback; the copy
// engine's too): only a kick, and only while the worker sleeps for it.
void nvgak::present_wake(void)
{
    if (!__atomic_load_n(&g_ps.on_gen, __ATOMIC_ACQUIRE))
        return;
    __atomic_add_fetch(&g_ps.wake_inflight, 1u, __ATOMIC_SEQ_CST);
    if (__atomic_exchange_n(&g_ps.on_gen, 0u, __ATOMIC_SEQ_CST)) {
        g_ps.st.gen_wakes++;
        ps_kick();
    }
    __atomic_sub_fetch(&g_ps.wake_inflight, 1u, __ATOMIC_SEQ_CST);
}

static void ps_work(OSObject *owner, IOInterruptEventSource *src, int count)
{
    (void) owner, (void) src, (void) count;
    ps_run();
}

static void ps_timeout(OSObject *owner, IOTimerEventSource *t)
{
    (void) owner, (void) t;
    g_ps.st.timer_ticks++;
    ps_run();
}

// ---- WindowServer's legacy swap (A6's sink: IOAccelLegacySurface::submitSwapCopy, under the family's lock) ----

static uint32_t ps_queue(NVGAccelerator *a, OSObject *surf, uint32_t plane, uint32_t vsync, struct ps_rec *rec);

#if NVGA_HAVE_WSURF
// A resource of type 0xc0 is an IOSurface's: its device cache at +0xe0, the IOSurface at cache+0x10 and the plane at
// cache+0x54 (25G342, docs/NVGA-A4-superficies.md §7). Which of the two resources holds the new frame is [P] (A5 §6):
// the first IOSurface one is shown, and the choice is counted.
static bool ps_sink_present(void *ctx, IOAccelLegacySurface *surface, IOAccelResource2 *ra, IOAccelResource2 *rb)
{
    (void) ctx, (void) surface;
    NVGAccelerator *a = g_ps.a;
    if (!a || !g_ps.armed || !g_ps.alive) {
        g_ps.st.sink_refused++;
        return false;
    }
    IOAccelResource2 *r[2] = { ra, rb };
    for (unsigned i = 0; i < 2; i++) {
        const uint8_t *b = (const uint8_t *) r[i];
        if (!b || *(const uint32_t *) (b + 0x14) != 0xc0)
            continue;
        const uint8_t *cache = *(const uint8_t *const *) (b + 0xe0);
        OSObject *surf = cache ? *(OSObject *const *) (cache + 0x10) : nullptr;
        if (!surf)
            continue;
        const uint32_t st = ps_queue(a, surf, *(const uint32_t *) (cache + 0x54), 1, nullptr);
        if (st == NVGA_ST_OK) {
            g_ps.st.sink_presented++;
            ps_kick();
            return true;
        }
        break;
    }
    g_ps.st.sink_refused++;
    return false;
}
static const struct nvga_swap_sink g_sink = { ps_sink_present, &g_ps };
#endif

// Under the family's lock: the plane of surf on the driven head, and the record of what was queued.
static uint32_t ps_queue(NVGAccelerator *a, OSObject *surf, uint32_t plane, uint32_t vsync, struct ps_rec *rec)
{
    struct nvga *core;
    uint32_t id = 0, head = 0;
    IOLockLock(g_ps.lock);
    const int ok = g_ps.head_ok;
    head = g_ps.head.head;
    IOLockUnlock(g_ps.lock);
    if (!ok)
        return NVGA_ST_UNSUPPORTED;
    uint32_t st = nvgak::a4_plane_of(a, surf, plane, &id);
    if (st != NVGA_ST_OK)
        return st;
    core = nvgak::a4_core(a);   // a4_plane_of opens the RM on first use
    if (!core)
        return NVGA_ST_RM;
    st = nvga_present_submit(core, head, id, plane, (int) vsync);
    if (st != NVGA_ST_OK || !rec)
        return st;
    // the transaction just queued: the newest entry of that plane
    const struct nvga_head *h = &core->heads[head];
    rec->head = head, rec->surface = id, rec->plane = plane & 0xffffu, rec->t_commit = 0;
    for (unsigned k = 0; k < NVGA_PRESENT_Q; k++)
        if (h->q[k].state && h->q[k].surface == id && h->q[k].plane == rec->plane && h->q[k].t_commit >= rec->t_commit)
            rec->t_commit = h->q[k].t_commit;
    return NVGA_ST_OK;
}

// ---- NVGADisplayPipe ----

nvga_ret_t NVGAccelerator::newDisplayPipe()   // slot 329
{
    NVGA_SLOT("NVGAccelerator::newDisplayPipe");
    return (nvga_ret_t) (uintptr_t) OSTypeAlloc(NVGADisplayPipe);
}

static void ps_ask_table(struct nvga_pipe_state *s)   // without any lock (callPlatformFunction takes none)
{
    if (!s->fb)
        return;
    struct nvgfb_export_table t;
    const OSSymbol *fn = OSSymbol::withCString(NVGFB_EXPORT_PTRS_FN);
    IOReturn r = kIOReturnNoMemory;
    // 0.5.10: the table with cancel (PR #142) first; an NVGFramebuffer built before it answers only the abi 2 size
    static const uint32_t sizes[2] = { (uint32_t) sizeof(t), (uint32_t) NVGFB_EXPORT_TABLE_SIZE_V2 };
    for (unsigned i = 0; fn && i < 2; i++) {
        bzero(&t, sizeof(t));
        t.abi = NVGFB_EXPORT_TABLE_ABI;
        t.size = sizes[i];
        r = s->fb->callPlatformFunction(fn, false, &t, nullptr, nullptr, nullptr);
        if (r != kIOReturnUnsupported)
            break;
    }
    if (fn)
        fn->release();
    if (r == kIOReturnSuccess && t.size == NVGFB_EXPORT_TABLE_SIZE_V2)
        t.cancel = nullptr;   // not filled by that NVGFramebuffer
    if (r != kIOReturnSuccess || !t.kapi_device || !t.kapi_table || !t.set_invalidate || !t.flip || !t.forget ||
        !t.memory_rm || !t.head_info)
        return;   // not NVGFramebuffer (unsupported), or its device not open yet (not ready): asked again when armed
    s->nvgfb = true;
    IOLockLock(g_ps.lock);
    if (!g_ps.have_table) {
        g_ps.fbt = t;
        __atomic_store_n(&g_ps.have_table, true, __ATOMIC_RELEASE);
    }
    IOLockUnlock(g_ps.lock);
}

nvga_ret_t NVGADisplayPipe::init(IOGraphicsAccelerator2 *accel, IOAccelDisplayMachine *machine, IOFramebuffer *fb,
                                 unsigned int index)   // slot 266
{
    NVGA_SLOT("NVGADisplayPipe::init");
    ps = nullptr;
    const nvga_ret_t ok = IOAccelLegacyDisplayPipe::init(accel, machine, fb, index);
    if (!(ok & 0xff) || !ps_setup(OSDynamicCast(NVGAccelerator, (OSObject *) accel)))
        return ok;   // the family's answer; without NVGA's display side the pipe stays the family's
    struct nvga_pipe_state *s = (struct nvga_pipe_state *) IOMalloc(sizeof(*s));
    if (!s)
        return ok;
    bzero(s, sizeof(*s));
    s->pipe = this;
    s->fb = (IOService *) (void *) fb;   // IOFramebuffer is an IOService (single inheritance)
    ps_ask_table(s);
    IOLockLock(g_ps.lock);
    for (unsigned i = 0; !ps && i < PS_PIPES; i++)
        if (!g_ps.pipes[i]) {
            g_ps.pipes[i] = s;
            ps = s;
        }
    IOLockUnlock(g_ps.lock);
    if (!ps)
        IOFree(s, sizeof(*s));
    else
        ps_kick();
    return ok;
}

// The pipe's framebuffer resource (IOAccelDisplayPipe::init_framebuffer_resource, from displayModeDidChange). The pipe
// is active (+0x298), and takes transactions, only with video memory here that the family can wire and map. Its default
// (IOAccelDisplayMachine::initFramebufferResource) returns none, so every transaction answered kIOReturnNotReady and the
// GPU compositor's frames never reached the screen (K1 12-11). The memory stands for the framebuffer in the family's
// books only; NVGA's frames reach the screen by NVGFramebuffer's flips.
nvga_ret_t NVGADisplayPipe::initFramebufferResource(unsigned int index, IOAccelResource2 *res)   // slot 267
{
    NVGA_SLOT("NVGADisplayPipe::initFramebufferResource");
    struct nvga_pipe_state *s = ps;
    NVGAccelerator *a = g_ps.a;
    if (!s || !s->nvgfb || !g_ps.armed || !a || !res)
        return IOAccelLegacyDisplayPipe::initFramebufferResource(index, res);
    const uint64_t bytes = *(const uint64_t *) ((const uint8_t *) res + 0xc8);   // pitch x height, set by the family
    if (!bytes)
        return 0;
    OSObject *o = (OSObject *) (uintptr_t) a->createVidMemory(nullptr, res, bytes, nullptr);
    NVGAVidMemory *vm = OSDynamicCast(NVGAVidMemory, o);
    if (!vm) {
        NVGA_NOT_YET("NVGADisplayPipe::initFramebufferResource (no video memory object)");
        if (o)
            o->release();
        return 0;
    }
    vm->nv.fbres = 1;
    return (nvga_ret_t) (uintptr_t) vm;
}

static void ps_pipe_gone(NVGADisplayPipe *p)
{
    struct nvga_pipe_state *s = p->ps;
    if (!s)
        return;
    IOLockLock(g_ps.lock);   // after this, the work loop no longer signals the pipe
    for (unsigned i = 0; i < PS_PIPES; i++)
        if (g_ps.pipes[i] == s)
            g_ps.pipes[i] = nullptr;
    p->ps = nullptr;
    IOLockUnlock(g_ps.lock);
    for (unsigned j = 0; j < PS_RECS; j++)
        if (s->recs[j].state == REC_PENDING && s->recs[j].surf)
            s->recs[j].surf->release();
    IOFree(s, sizeof(*s));
}

nvga_ret_t NVGADisplayPipe::framebuffer_terminated()   // slot 305
{
    NVGA_SLOT("NVGADisplayPipe::framebuffer_terminated");
    ps_pipe_gone(this);
    return IOAccelLegacyDisplayPipe::framebuffer_terminated();
}

void NVGADisplayPipe::free()   // slot 18
{
    ps_pipe_gone(this);
    IOAccelLegacyDisplayPipe::free();
}

// The IOSurface a transaction puts on screen (24H241 IOAccelDisplayPipeTransaction2: two planes of 0x70 bytes at +0x38,
// each with two IOSurface slots at +0x20 and two resource slots at +0x30). A plane given as an IOSurface has the former;
// one given as an accelerator surface only its resources, and an IOSurface's resource (type 0xc0) leads back to it.
// 0.6.34: every IOSurface slot is looked at (*slots, bit p*2+j). g_ps.plane_pick ({"nvga-present": {"plane-pick": n}},
// root, at run time): 0 the first one (plane 0 before plane 1, as before), 1 the last one (plane 1 before plane 0).
static OSObject *ps_txn_find(const void *txn, uint32_t *plane, bool *by_resource, uint64_t *seen, uint32_t *slots)
{
    OSObject *first = nullptr, *last = nullptr;
    for (uint32_t p = 0; p < 2; p++)
        for (uint32_t j = 0; j < 2; j++)
            if (OSObject *surf = nvga_txn_surface(txn, p, j)) {
                *slots |= 1u << (p * 2 + j);
                if (!first)
                    first = surf;
                last = surf;
            }
    if (first) {
        *plane = 0;
        return __atomic_load_n(&g_plane_pick, __ATOMIC_RELAXED) == 1 ? last : first;
    }
    const uint8_t *planes = *(const uint8_t *const *) ((const uint8_t *) txn + 0x38);
    OSObject *found = nullptr;
    for (uint32_t p = 0; planes && p < 2; p++)
        for (uint32_t j = 0; j < 2; j++) {
            const uint8_t *r = *(const uint8_t *const *) (planes + p * 0x70 + 0x30 + j * 8);
            if (!r)
                continue;
            const uint8_t type = r[0x14];
            *seen |= (uint64_t) (0x100u | type) << (16 * (p * 2 + j));
            const uint8_t *cache = type == 0xc0 ? *(const uint8_t *const *) (r + 0xe0) : nullptr;
            OSObject *surf = cache ? *(OSObject *const *) (cache + 0x10) : nullptr;
            if (surf && !found) {
                found = surf;
                *plane = *(const uint32_t *) (cache + 0x54);
                *by_resource = true;
            }
        }
    return found;
}

// 0.6.42 (gamma by the pipe): with the AGDC route CoreDisplay sends the LUT in display-pipe transactions, never through
// IOFramebuffer::setGammaTable (K1 15-dic: gamma-commits 0 with nvgfbgamma=1). Where in IOAccelDisplayPipeTransaction2
// (0x1b8 bytes on 24H241, interop/iofam2-24H241.json; IOAccelDisplayPipeGammaTable2 is 0x20) the table hangs is not known:
// the first few transactions of each kind are logged raw, once per boot, so a K1 can find the field. Only the
// transaction's own bytes are read; nothing it points to.
#define PS_TXN_BYTES 0x1b8u
static void ps_txn_dump(const void *txn, bool with_surface)
{
    static uint32_t dumped[2];
    const uint32_t k = with_surface ? 1 : 0;
    const uint32_t n = __atomic_fetch_add(&dumped[k], 1u, __ATOMIC_RELAXED);
    if (n >= (with_surface ? 2u : 6u))
        return;
    const uint64_t *w = (const uint64_t *) txn;
    for (uint32_t i = 0; i < PS_TXN_BYTES / 8; i += 4) {
        uint64_t v[4] = { 0, 0, 0, 0 };
        for (uint32_t j = 0; j < 4 && i + j < PS_TXN_BYTES / 8; j++)
            v[j] = w[i + j];
        IOLog("NVGA: txn-dump %s #%u +0x%03x: %016llx %016llx %016llx %016llx\n", with_surface ? "surface" : "no-surface", n,
              i * 8, (unsigned long long) v[0], (unsigned long long) v[1], (unsigned long long) v[2], (unsigned long long) v[3]);
    }
}

// 0.6.46 (gamma by the pipe): AGDC now answers 0x711 type 2 (nvga_agdc.cpp), so CoreDisplay sends the pipe's post-gamma
// table in its transactions (bit 0x80 of txn+0x48 when it changed). performTransaction runs under the pipe's lock, where
// no NVGFramebuffer call may be made: the table is converted there (CPU only, into a static buffer) and a thread call,
// holding no lock of NVGA's or the family's, hands it to IOFramebuffer::setGammaTable (NVGFramebuffer -> NVKMS output
// LUT, as the reference driver's setGammaTable does). The newest table wins; one still pending is replaced.

static void ps_gamma_apply(thread_call_param_t, thread_call_param_t)
{
    const size_t bytes = sizeof g_gam.lut;   // a copy of its own: two runs of the call may overlap
    uint16_t *work = (uint16_t *) IOMalloc(bytes);
    if (!work)
        return;
    IOLockLock(g_gam.lock);
    const bool go = g_gam.pending;
    IOService *fb = g_gam.fb;
    if (go) {
        memcpy(work, g_gam.lut, bytes);
        g_gam.pending = false;
        if (fb)
            fb->retain();
    }
    IOLockUnlock(g_gam.lock);
    // IOFramebuffer is only forward-declared in the family layer this file builds on: the cast and the call live in
    // nvga_gamma_fb.cpp, which sees IOGraphics' own header. kIOReturnUnsupported: fb is not an IOFramebuffer.
    const IOReturn r = go && fb ? nvga_fb_set_gamma(fb, 3, NVGA_GAMMA_ENTRIES, 16, work) : kIOReturnNotReady;
    IOFree(work, bytes);
    if (go && fb)
        fb->release();
    if (!go || !fb || r == kIOReturnUnsupported)
        return;
    IOLockLock(g_gam.lock);
    g_gam.last_rc = r;
    if (r == kIOReturnSuccess)
        g_gam.applied++;
    else
        g_gam.failed++;
    const uint64_t n = g_gam.applied + g_gam.failed;
    IOLockUnlock(g_gam.lock);
    if (n <= 3 || r != kIOReturnSuccess)
        IOLog("NVGA: 0.6.46 gamma by the pipe: %u-entry table -> setGammaTable %#x (%llu applied)\n", g_gam.last_count, r,
              (unsigned long long) g_gam.applied);
}

// Under the pipe's lock (performTransaction): only the family's accessors and NVGA's own lock.
static void ps_gamma_take(struct nvga_pipe_state *s, const void *txn)
{
    if (!g_gam.lock || !g_gam.call || !s->fb || !(*(const uint32_t *) ((const uint8_t *) txn + 0x48) & 0x80u))
        return;
    const void *t = nvga_txn_postgamma(txn);
    if (!t)
        return;
    const uint32_t n = nvga_gamma_count(t);
    // the table's own copy (+0x10 buffer, +0x18 its size = 0x10 + count*16; data: count, -, min, max, entries), checked
    // against the count before any entry is read
    const uint8_t *buf = *(const uint8_t *const *) ((const uint8_t *) t + 0x10);
    const uint64_t size = *(const uint64_t *) ((const uint8_t *) t + 0x18);
    IOLockLock(g_gam.lock);
    g_gam.seen++;
    if (n < 2 || n > NVGA_GAMMA_MAX_IN || !buf || size != 0x10ull + (uint64_t) n * 16u || *(const uint32_t *) buf != n) {
        g_gam.bad++;
        IOLockUnlock(g_gam.lock);
        return;
    }
    const uint32_t m = n < PS_GAMMA_SAMPLES ? n : PS_GAMMA_SAMPLES;
    for (uint32_t i = 0; i < m; i++) {
        const uint32_t k = m == n ? i : (uint32_t) ((uint64_t) i * (n - 1) / (m - 1));
        nvga_gamma_entry(t, k, &g_gam.in[i][0], &g_gam.in[i][1], &g_gam.in[i][2]);
    }
    // min and max of the table's data are never written: IOPresentment's SetPipeGammaData mallocs the block and fills only
    // the count and the entries (K1 reinicio6: 14 of 15 tables with garbage there, one applied with a garbage range).
    // The range is the one AGDC advertises (nvga_gamma_agdc_entry): 0.0 to 1.0.
    const uint32_t lo = 0x00000000u, hi = 0x3f800000u;
    if (nvga_gamma_to_u16(&g_gam.in[0][0], m, lo, hi, g_gam.lut, NVGA_GAMMA_ENTRIES) != 0 ||
        nvga_gamma_peak(g_gam.lut, NVGA_GAMMA_ENTRIES) < NVGA_GAMMA_MIN_PEAK) {   // a dark table leaves the screen black

        g_gam.bad++;
        IOLockUnlock(g_gam.lock);
        return;
    }
    g_gam.fb = s->fb;
    g_gam.pending = true;
    g_gam.last_count = n;
    IOLockUnlock(g_gam.lock);
    thread_call_enter(g_gam.call);
}

// A transaction NVGA cannot show is completed at once: answered with an error, the family keeps it in flight and the
// pipe, and WindowServer behind it, waits on it for ever (K1 12-11: 8 transactions, then none).
static nvga_ret_t ps_complete_now(struct nvga_pipe_state *s, const void *txn)
{
    unsigned slot = PS_RECS;
    IOLockLock(g_ps.lock);
    for (unsigned j = 0; j < PS_RECS && slot == PS_RECS; j++)
        if (s->recs[j].state == REC_FREE)
            slot = j;
    if (slot != PS_RECS) {
        bzero(&s->recs[slot], sizeof(s->recs[slot]));
        s->recs[slot].txn = txn;
        s->recs[slot].state = REC_DONE;
        s->signal = true;
    }
    IOLockUnlock(g_ps.lock);
    if (slot == PS_RECS)
        return (nvga_ret_t) kIOReturnNotReady;
    ps_kick();
    return kIOReturnSuccess;
}

// On the pipe's work loop, without the family's lock (IOAccelDisplayPipe::event_interrupt_gated, 25G342).
nvga_ret_t NVGADisplayPipe::performTransaction(IOAccelDisplayPipeTransaction2 *txn)   // slot 277
{
    NVGA_SLOT("NVGADisplayPipe::performTransaction");
    struct nvga_pipe_state *s = ps;
    NVGAccelerator *a = g_ps.a;
    if (!s || !s->nvgfb || !g_ps.armed || !a || !txn) {
        if (s)
            s->base++;
        return IOAccelLegacyDisplayPipe::performTransaction(txn);   // the family's: unsupported
    }
    if (__atomic_load_n(&g_ps.mode_until, __ATOMIC_ACQUIRE) > ps_now()) {   // see displayModeWillChange
        s->refused++;
        return ps_complete_now(s, txn);
    }
    uint32_t plane = 0;
    bool by_resource = false;
    uint64_t seen = 0;
    uint32_t slots = 0;
    OSObject *surf = ps_txn_find(txn, &plane, &by_resource, &seen, &slots);
    if (slots & 0xcu)
        s->txn_p1++;
    if (slots & (slots - 1)) {
        const uint64_t n = ++s->txn_multi;
        if (!(n & (n - 1)) || !(n & 1023))
            IOLog("NVGA: 0.6.34 diag: transaction with IOSurfaces in slots 0x%x (plane*2+slot), plane-pick %u, %llu so far\n",
                  slots, (unsigned) g_plane_pick, (unsigned long long) n);
    }
    s->last_slots = slots;
    ps_txn_dump(txn, surf != nullptr);
    ps_gamma_take(s, txn);   // 0.6.46: with or without a surface (a gamma-only transaction has none)
    if (!surf) {   // nothing to scan out
        s->no_surface++;
        s->last_planes = seen;
        s->last_mask = *(const uint32_t *) ((const uint8_t *) txn + 0x48);
        return ps_complete_now(s, txn);
    }
    s->from_resource += by_resource ? 1 : 0;
    // No lock of the family's here (see REC_PENDING): the transaction is left for the work loop.
    unsigned slot = PS_RECS;
    IOLockLock(g_ps.lock);
    for (unsigned j = 0; j < PS_RECS && slot == PS_RECS; j++)
        if (s->recs[j].state == REC_FREE)
            slot = j;
    if (slot != PS_RECS) {
        bzero(&s->recs[slot], sizeof(s->recs[slot]));
        surf->retain();
        s->recs[slot].txn = txn;
        s->recs[slot].surf = surf;
        s->recs[slot].pplane = plane;
        s->recs[slot].state = REC_PENDING;
    }
    IOLockUnlock(g_ps.lock);
    if (slot == PS_RECS) {
        s->full++;
        return (nvga_ret_t) kIOReturnNotReady;
    }
    ps_kick();
    return kIOReturnSuccess;
}

nvga_ret_t NVGADisplayPipe::isTransactionComplete(IOAccelDisplayPipeTransaction2 *txn)   // slot 278
{
    NVGA_SLOT("NVGADisplayPipe::isTransactionComplete");
    struct nvga_pipe_state *s = ps;
    int found = -1;
    bool done = false;
    if (s && txn) {
        IOLockLock(g_ps.lock);
        for (unsigned j = 0; j < PS_RECS; j++)
            if (s->recs[j].state != REC_FREE && s->recs[j].txn == txn) {
                found = (int) j;
                done = s->recs[j].state == REC_DONE;
                if (done)
                    bzero(&s->recs[j], sizeof(s->recs[j]));
                break;
            }
        IOLockUnlock(g_ps.lock);
    }
    if (found < 0)
        return IOAccelLegacyDisplayPipe::isTransactionComplete(txn);
    return done ? 1 : 0;
}

// ---- the display machine (moved from NVGAccelerator.cpp, A5) ----

// A mode change (a refresh-rate change in Displays) runs display_change_handler -> IOAccelDisplayPipe::displayModeWillChange ->
// finishTransactionQueue -> transaction_queue_idle_gated, which sleeps with the family's lock held until every transaction of the
// pipe reports complete (K1 24H241 18:09, WindowServer's main thread; spin symbolised in the 24H241 KC). The ones NVGA queued
// complete in ps_run, which needs that same lock: ps_run (a thread call), the user client and the family sat for 120 s, and the
// userspace watchdog panicked the Mac. The reference driver never has the problem because performTransaction flips inside the call and
// isTransactionComplete is a plain "not busy". Here the pipe's pending and queued transactions are completed without waiting
// for their scan-out (the mode is about to change: the next frame carries newer content), so there is nothing left to wait for
// and the core's own queue finishes by itself afterwards.
nvga_ret_t NVGADisplayPipe::displayModeWillChange()   // slot 269
{
    NVGA_SLOT("NVGADisplayPipe::displayModeWillChange");
    struct nvga_pipe_state *s = ps;
    OSObject *drop[PS_RECS];
    unsigned n = 0, queued = 0;
    // K1 24H241 22:03 (0.6.28): the drain below was not enough: the family's wait (finishTransactionQueue, family lock held) hears
    // the next transaction too, WindowServer's own reconfiguration frame, which reached performTransaction after it, was left for
    // ps_run (needs that lock) and the wait ran into the 300 ms timeout and the 120 s watchdog. Until displayModeDidChange (5 s at
    // most) performTransaction completes inside the call, as the reference driver's always does.
    __atomic_store_n(&g_ps.mode_until, ps_now() + 5000000000ull, __ATOMIC_RELEASE);
    if (s) {
        IOLockLock(g_ps.lock);
        for (unsigned j = 0; j < PS_RECS; j++) {
            if (s->recs[j].state == REC_PENDING) {
                if (s->recs[j].surf)
                    drop[n++] = s->recs[j].surf;
                s->recs[j].surf = nullptr;
                s->recs[j].state = REC_DONE;
                s->refused++;
            } else if (s->recs[j].state == REC_QUEUED) {
                s->recs[j].state = REC_DONE;
                queued++;
            } else {
                continue;
            }
            s->signal = true;
        }
        IOLockUnlock(g_ps.lock);
        for (unsigned i = 0; i < n; i++)
            drop[i]->release();
        // ps_run sends this signal after it completes a record; nothing else wakes the family's queue, which sleeps
        // in finishTransactionQueue until it hears one (the base call below), so it is sent here. Always (22-dic 17:38):
        // ps_run may itself be waiting for the framebuffer's gate, which WindowServer holds through this call, and then
        // it sends nothing
        nvga_pipe_signal(this, nullptr);
        IOLockLock(g_ps.lock);
        s->signal = false;
        IOLockUnlock(g_ps.lock);
        if (n || queued)
            IOLog("NVGA: pipe: mode change, %u pending and %u queued transactions completed without waiting\n", n, queued);
    }
    return IOAccelLegacyDisplayPipe::displayModeWillChange();
}

nvga_ret_t NVGADisplayMachine::displayModeWillChange()   // slot 269
{
    NVGA_SLOT("NVGADisplayMachine::displayModeWillChange");
    return 1;
}

nvga_ret_t NVGADisplayMachine::displayModeDidChange()   // slot 270: the head's mode, the pool's sizes
{
    NVGA_SLOT("NVGADisplayMachine::displayModeDidChange");
    __atomic_store_n(&g_ps.mode_until, 0ull, __ATOMIC_RELEASE);
    ps_kick();
    nvgak::fbreg_enable("displayModeDidChange");   // A8 (spec 08 §3): enableAccelerator on every mode change
    return 1;
}

// ---- the accelerator's side ----

// NVGA's display side without the RM: locks and work loop, from the first pipe, the arming or the RM's open, whichever
// comes first (the family makes its pipes at start; NVGA's RM opens on the first grant). false: no display side.
static bool ps_setup(NVGAccelerator *a)
{
    // The callers come from the family, the RM's open and setProperties. One lock, made by whoever comes first
    // (the loser frees its own), and they sleep on it instead of polling with IOSleep(1) (PA10).
    static IOLock *volatile setup_lock;
    if (!a)
        return false;
    if (!__atomic_load_n(&setup_lock, __ATOMIC_ACQUIRE)) {
        IOLock *mine = IOLockAlloc();
        IOLock *none = nullptr;
        if (!mine)
            return false;
        if (!__atomic_compare_exchange_n(&setup_lock, &none, mine, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
            IOLockFree(mine);
    }
    IOLockLock(setup_lock);
    bool ok = true;
    if (!g_ps.lock) {
        g_ps.kapi_lock = IOLockAlloc();
        IOLock *l = IOLockAlloc();
        if (!g_ps.kapi_lock || !l) {
            if (g_ps.kapi_lock)
                IOLockFree(g_ps.kapi_lock);
            if (l)
                IOLockFree(l);
            g_ps.kapi_lock = nullptr;
            ok = false;
        } else {
            __atomic_store_n(&g_ps.lock, l, __ATOMIC_RELEASE);
        }
    }
    if (ok && !g_gam.lock) {   // 0.6.46: gamma by the pipe (never freed: NVGA stays loaded once started)
        g_gam.lock = IOLockAlloc();
        if (g_gam.lock)
            g_gam.call = thread_call_allocate(ps_gamma_apply, nullptr);
    }
    if (ok)
        ok = ps_setup_loop(a);
    IOLockUnlock(setup_lock);
    return ok;
}

static bool ps_setup_loop(NVGAccelerator *a)
{
    g_ps.a = a;
    if (g_ps.wl || g_ps.stopping)
        return true;
    {
        IOWorkLoop *wl = IOWorkLoop::workLoop();
        IOInterruptEventSource *k = wl ? IOInterruptEventSource::interruptEventSource(a, ps_work) : nullptr;
        IOTimerEventSource *t = wl ? IOTimerEventSource::timerEventSource(a, ps_timeout) : nullptr;
        if (k && t && wl->addEventSource(k) == kIOReturnSuccess) {
            if (wl->addEventSource(t) == kIOReturnSuccess) {
                g_ps.wl = wl, g_ps.timer = t;
                __atomic_store_n(&g_ps.kick, k, __ATOMIC_RELEASE);
                k = nullptr, t = nullptr, wl = nullptr;
            } else {
                g_ps.wl = nullptr;
                wl->removeEventSource(k);
            }
        }
        if (k)
            k->release();
        if (t)
            t->release();
        if (wl)
            wl->release();
    }
    return g_ps.wl != nullptr;
}

void nvgak::present_attach(NVGAccelerator *a, struct nvga_rm *rm, struct nvga_backend *be)
{
    g_ps.stopping = false;
    if (!ps_setup(a))
        return;   // the core keeps the RM's own backend: no scan-out, no flips
    g_ps.rm = rm;
    static const struct nvga_pres_ops ops = { &g_ps, op_head_info, op_kalloc, op_kfree, op_memory_rm, op_adopt,
                                              op_forget, op_flip, op_sem_free, op_kick };
    bzero(&g_ps.pres, sizeof(g_ps.pres));
    nvga_pres_attach(&g_ps.pres, &ops, be);
    if (g_ps.alive && g_ps.fbt.gpu_id != rm->gpu_id) {   // bound before the RM opened, to another GPU's device
        IOLockLock(g_ps.kapi_lock);
        g_ps.alive = false;
        IOLockUnlock(g_ps.kapi_lock);
        g_ps.st.last_bind_status = 1;
    }
    g_ps.pres.enabled = g_ps.alive;
    g_ps.attached = true;
    ps_kick();
#if NVGA_HAVE_WSURF
    static bool sink_set;
    if (!sink_set) {
        nvgak::wsurf_set_swap_sink(&g_sink);
        sink_set = true;
    }
#endif
    IOLog("NVGA: A5: pantalla %s\n", g_ps.wl ? "lista (sin armar)" : "sin bucle de trabajo");
}

static IOService *ps_root(void)
{
    if (g_ps.root)
        return g_ps.root;
    OSDictionary *m = IOService::serviceMatching("IOSurfaceRoot");
    if (!m)
        return nullptr;
    IOService *r = IOService::waitForMatchingService(m, 5ull * 1000 * 1000 * 1000);   // retained
    m->release();
    IOService *none = nullptr;
    if (r && !__atomic_compare_exchange_n(&g_ps.root, &none, r, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        r->release();
        r = none;
    }
    return r;
}

static bool ps_sizes(IOExternalMethodArguments *args, uint32_t n)
{
    return args->structureInputSize == n && args->structureOutputSize == n && !args->structureInputDescriptor &&
           !args->structureOutputDescriptor && args->structureInput && args->structureOutput;
}

IOReturn nvgak::present_call(NVGAccelerator *a, task *owner, uint32_t selector, IOExternalMethodArguments *args)
{
    if (selector == NVGA_SEL_PRESENT_STATS) {
        struct nvga_present_stats r;
        if (!ps_sizes(args, sizeof(r)))
            return kIOReturnBadArgument;
        bcopy(args->structureInput, &r, sizeof(r));
        const uint32_t head = r.head;
        bzero(&r, sizeof(r));
        r.head = head;
        r.status = NVGA_ST_NO_SURFACE;   // nothing presented on this boot yet
        if (head >= NVGA_MAX_HEADS) {
            r.status = NVGA_ST_INVALID;
        } else if (nvgak::fam_lock(a)) {
            struct nvga *core = nvgak::a4_core(a);
            if (core) {
                r = core->heads[head].stats;
                r.head = head;
                r.status = NVGA_ST_OK;
            }
            nvgak::fam_unlock(a);
        } else {
            r.status = NVGA_ST_BUSY;
        }
        bcopy(&r, args->structureOutput, sizeof(r));
        return kIOReturnSuccess;
    }
    if (selector != NVGA_SEL_PRESENT_SUBMIT)
        return kIOReturnUnsupported;
    struct nvga_present_submit r;
    if (!ps_sizes(args, sizeof(r)))
        return kIOReturnBadArgument;
    if (IOUserClient::clientHasPrivilege(current_task(), kIOClientPrivilegeAdministrator) != kIOReturnSuccess)
        return kIOReturnNotPrivileged;   // it takes the screen from WindowServer
    bcopy(args->structureInput, &r, sizeof(r));
    r.status = NVGA_ST_OK;
    g_ps.st.submits_root++;
    if (!g_ps.lock || !g_ps.attached) {
        r.status = NVGA_ST_RM;   // NVGA's RM side not open yet: a grant opens it
    } else if (r.head >= NVGA_MAX_HEADS || r.pad) {
        r.status = NVGA_ST_INVALID;
    } else if (!r.surface) {   // back to the framebuffer's own buffer, once no flip is in flight
        if (!nvgak::fam_lock(a)) {
            r.status = NVGA_ST_BUSY;
        } else {
            struct nvga *core = nvgak::a4_core(a);
            for (unsigned k = 0; core && k < NVGA_PRESENT_Q; k++)
                if (core->heads[r.head].q[k].state == NVGA_TX_FLIPPED)
                    r.status = NVGA_ST_BUSY;
            if (r.status == NVGA_ST_OK) {
                IOLockLock(g_ps.lock);
                struct ps_flip *f = &g_ps.flips[r.head];
                if (f->want || g_ps.home_pending[r.head] || !g_ps.alive) {
                    r.status = g_ps.alive ? NVGA_ST_BUSY : NVGA_ST_UNSUPPORTED;
                } else {
                    bzero(f, sizeof(*f));
                    f->want = 1, f->home = 1;
                }
                IOLockUnlock(g_ps.lock);
            }
            nvgak::fam_unlock(a);
            ps_kick();
        }
    } else {
        IOService *root = ps_root();
        OSObject *surf = root ? nvga_ios_lookup2(root, r.surface, owner) : nullptr;   // retained; the task holds it
        if (!surf) {
            r.status = NVGA_ST_NO_SURFACE;
        } else if (!g_ps.alive) {
            r.status = NVGA_ST_UNSUPPORTED;   // NVGFramebuffer's device not bound: `nvga_ctl present on` first
        } else if (!nvgak::fam_lock(a)) {
            r.status = NVGA_ST_BUSY;
        } else {
            uint32_t head = 0;
            IOLockLock(g_ps.lock);
            head = g_ps.head.head;
            IOLockUnlock(g_ps.lock);
            r.status = head == r.head ? ps_queue(a, surf, r.plane, r.vsync ? 1 : 0, nullptr) : NVGA_ST_INVALID;
            nvgak::fam_unlock(a);
            ps_kick();
        }
        if (surf)
            surf->release();
    }
    bcopy(&r, args->structureOutput, sizeof(r));
    return kIOReturnSuccess;
}

// P8: {"nvga-present": {"rgb10a2-fourcc": n, "armed": bool}}: the FourCC of RGB10A2 surfaces (0 forgets it), and
// optionally arming as with a bare bool. n is a number or a four-character string.
static IOReturn ps_set_dict(NVGAccelerator *a, OSDictionary *dict)
{
    OSObject *o = dict->getObject("rgb10a2-fourcc");
    if (o) {
        uint32_t fc = 0;
        if (OSNumber *n = OSDynamicCast(OSNumber, o))
            fc = n->unsigned32BitValue();
        else if (OSString *str = OSDynamicCast(OSString, o)) {
            if (str->getLength() != 4)
                return kIOReturnBadArgument;
            const char *c = str->getCStringNoCopy();
            fc = (uint32_t) (uint8_t) c[0] << 24 | (uint32_t) (uint8_t) c[1] << 16 | (uint32_t) (uint8_t) c[2] << 8 | (uint8_t) c[3];
        } else
            return kIOReturnBadArgument;
        if (nvga_pres_set_rgb10a2(fc) != NVGA_ST_OK)
            return kIOReturnBadArgument;
        IOLog("NVGA: P8: RGB10A2 = FourCC 0x%08x\n", fc);
    }
    if (OSNumber *pick = OSDynamicCast(OSNumber, dict->getObject("plane-pick"))) {   // 0.6.34
        if (pick->unsigned32BitValue() > 1)
            return kIOReturnBadArgument;
        __atomic_store_n(&g_plane_pick, pick->unsigned32BitValue(), __ATOMIC_RELAXED);
        IOLog("NVGA: 0.6.34 plane-pick = %u\n", (unsigned) g_plane_pick);
        g_ps.published_ns = 0;
        ps_kick();
        return kIOReturnSuccess;
    }
    if (OSObject *level = dict->getObject("fbreg"))   // A8 (spec 08 §2): arming level 1..4 (nvga_fam_fbreg.cpp)
        return nvgak::fbreg_set_property(a, level);
    OSBoolean *arm = OSDynamicCast(OSBoolean, dict->getObject("armed"));
    if (arm)
        return nvgak::present_set_property(a, arm);
    g_ps.published_ns = 0;   // the next pass publishes it
    ps_kick();
    return kIOReturnSuccess;
}

IOReturn nvgak::present_set_property(NVGAccelerator *a, OSObject *value)
{
    OSBoolean *arm = OSDynamicCast(OSBoolean, value);
    OSDictionary *dict = arm ? nullptr : OSDynamicCast(OSDictionary, value);
    if (!arm && !dict)
        return kIOReturnBadArgument;
    if (IOUserClient::clientHasPrivilege(current_task(), kIOClientPrivilegeAdministrator) != kIOReturnSuccess)
        return kIOReturnNotPrivileged;
    if (dict)
        return ps_set_dict(a, dict);
    return ps_arm(a, arm);
}

bool nvgak::present_table_ready(NVGAccelerator *a, void *fb)
{
    if (__atomic_load_n(&g_ps.have_table, __ATOMIC_ACQUIRE))
        return true;
    if (!fb || !ps_setup(a))
        return false;
    struct nvga_pipe_state *s = (struct nvga_pipe_state *) IOMalloc(sizeof(*s));   // big (recs): not on the stack
    if (!s)
        return false;
    bzero(s, sizeof(*s));
    s->fb = (IOService *) fb;
    ps_ask_table(s);
    IOFree(s, sizeof(*s));
    return __atomic_load_n(&g_ps.have_table, __ATOMIC_ACQUIRE);
}

// 0.6.4 (nvgadesk=1): armed from the kernel; NVGFramebuffer may open its device after its publication, so its table is
// asked again for up to 30 s (from a thread call: sleeping is allowed)
IOReturn nvgak::present_arm_kernel(NVGAccelerator *a)
{
    const IOReturn r = ps_arm(a, kOSBooleanTrue);
    for (unsigned t = 0; r == kIOReturnSuccess && t < 300 && !__atomic_load_n(&g_ps.have_table, __ATOMIC_ACQUIRE) &&
                         !g_ps.stopping; t++) {
        IOSleep(100);
        IOLockLock(g_ps.lock);
        struct nvga_pipe_state *ask[PS_PIPES];
        unsigned n = 0;
        for (unsigned i = 0; i < PS_PIPES; i++)
            if (g_ps.pipes[i] && !g_ps.pipes[i]->nvgfb)
                ask[n++] = g_ps.pipes[i];
        IOLockUnlock(g_ps.lock);
        for (unsigned i = 0; i < n; i++)
            ps_ask_table(ask[i]);
        if (__atomic_load_n(&g_ps.have_table, __ATOMIC_ACQUIRE)) {
            g_ps.published_ns = 0;
            ps_kick();
        }
    }
    IOLog("NVGA: 0.6.4 nvgadesk: pantalla armada desde el kernel (%#x), tabla de NVGFramebuffer: %s\n", r,
          g_ps.have_table ? "sí" : "no");
    return r;
}

static IOReturn ps_arm(NVGAccelerator *a, OSBoolean *arm)
{
    if (!ps_setup(a))
        return kIOReturnNoMemory;
    if (arm->isTrue()) {
        IOLockLock(g_ps.lock);
        struct nvga_pipe_state *ask[PS_PIPES];
        unsigned n = 0;
        for (unsigned i = 0; i < PS_PIPES; i++)
            if (g_ps.pipes[i] && !g_ps.pipes[i]->nvgfb)
                ask[n++] = g_ps.pipes[i];
        IOLockUnlock(g_ps.lock);
        for (unsigned i = 0; i < n; i++)   // NVGFramebuffer opens its device after the family made the pipes
            ps_ask_table(ask[i]);
        // NVGA's own flips (nvga_ctl flip) need only the table; WindowServer's need the pipes' capabilities, read when
        // WindowServer starts (log out and in after arming)
        OSDictionary *caps = OSDictionary::withCapacity(2);
        if (!caps)
            return kIOReturnNoMemory;
        caps->setObject("DisplayPipeSupported", kOSBooleanTrue);
        caps->setObject("TransactionsSupported", kOSBooleanTrue);
        a->setProperty("IOAccelDisplayPipeCapabilities", caps);
        caps->release();
    } else {
        a->removeProperty("IOAccelDisplayPipeCapabilities");
    }
    g_ps.armed = arm->isTrue();
    a->setProperty("nvga-present-armed", arm);
    // P8: it stays so until the next change or present_stop, whatever happens to the process that set it
    char who[32];
    proc_selfname(who, (int) sizeof(who));
    const int changed = nvga_pres_set_armed(&g_ps.arming, g_ps.armed, proc_selfpid(), who);
    IOLog("NVGA: A5: pantalla %s (tabla de NVGFramebuffer: %s) por %s (pid %d)%s\n", g_ps.armed ? "armada" : "desarmada",
          g_ps.have_table ? "sí" : "no", who, proc_selfpid(), changed ? "" : ", ya lo estaba");
    g_ps.published_ns = 0;   // the next pass publishes who
    ps_kick();
    if (g_ps.armed)   // A8 (spec 08 §2): NVGA's arming is level 3's scan-out gate; registration and mode change follow
        nvgak::fbreg_present_armed(a);
    return kIOReturnSuccess;
}

void nvgak::present_stop(NVGAccelerator *a)
{
    (void) a;
    if (!g_ps.lock)
        return;
    g_ps.armed = false;
    nvga_pres_set_armed(&g_ps.arming, 0, -1, "stop");
    // every head NVGA flipped goes back to the framebuffer's own buffer; done() within 100 ms or not at all
    if (g_ps.alive && g_ps.have_table) {
        uint32_t head = 0;
        int ok;
        IOLockLock(g_ps.lock);
        ok = g_ps.head_ok;
        head = g_ps.head.head;
        IOLockUnlock(g_ps.lock);
        g_ps.stopping = true;
        __atomic_store_n(&g_ps.stop_home_done, 0u, __ATOMIC_RELEASE);
        if (ok && !g_ps.fbt.flip(head, nullptr, 0, 0, 0, 0, NvKmsSurfaceMemoryLayoutPitch, nullptr, 0, 0,
                                 ps_fb_home_done, &g_ps))
            for (unsigned i = 0; i < 20 && !__atomic_load_n(&g_ps.stop_home_done, __ATOMIC_ACQUIRE); i++)
                IOSleep(5);
    }
    g_ps.stopping = true;
    IOInterruptEventSource *k = __atomic_exchange_n(&g_ps.kick, (IOInterruptEventSource *) nullptr, __ATOMIC_SEQ_CST);
    __atomic_store_n(&g_ps.on_gen, 0u, __ATOMIC_SEQ_CST);
    while (__atomic_load_n(&g_ps.wake_inflight, __ATOMIC_SEQ_CST))   // a present_wake that may still use k
        IODelay(10);
    if (g_ps.wl) {   // removeEventSource takes the work loop's gate: no pass runs after it returns
        if (g_ps.timer) {
            g_ps.timer->cancelTimeout();
            g_ps.wl->removeEventSource(g_ps.timer);
            g_ps.timer->release();
            g_ps.timer = nullptr;
        }
        if (k) {
            g_ps.wl->removeEventSource(k);
            k->release();
        }
        g_ps.wl->release();
        g_ps.wl = nullptr;
    }
    // a4_stop frees the planes next: their forget is then asked directly (op_forget waits for the work loop no more)
}

void nvgak::present_finish(NVGAccelerator *a)
{
    (void) a;
    if (!g_ps.lock)
        return;
    g_ps.attached = false;
    // what a4_stop's frees left waiting (op_forget said busy) and the pool: forget, then freeMemory
    for (unsigned i = 0; i < NVGA_PRES_SCANS; i++) {
        struct nvga_pres_scan *sc = &g_ps.pres.scans[i];
        if (sc->state == NVGA_PRES_FORGETTING && sc->kmem) {
            if (g_ps.alive && g_ps.fbt.forget((struct NvKmsKapiMemory *) sc->kmem))
                IOLog("NVGA: A5: una memoria de pantalla sigue en pantalla al parar; se deja a NVKMS\n");
            else
                op_kfree(nullptr, sc->kmem);
        }
        bzero(sc, sizeof(*sc));
    }
    for (unsigned i = 0; i < PS_KM; i++) {
        IOLockLock(g_ps.lock);
        struct ps_km k = g_ps.km[i];
        if (k.state == KM_POOL)
            bzero(&g_ps.km[i], sizeof(g_ps.km[i]));
        IOLockUnlock(g_ps.lock);
        if (k.state == KM_POOL)
            kapi_free_memory(k.mem);
    }
    if (g_ps.invalidate_set && g_ps.have_table) {
        g_ps.fbt.set_invalidate(nullptr, nullptr);
        g_ps.invalidate_set = false;
    }
    IOLockLock(g_ps.kapi_lock);
    g_ps.alive = false;
    g_ps.dev = nullptr;
    IOLockUnlock(g_ps.kapi_lock);
    if (g_ps.root) {
        g_ps.root->release();
        g_ps.root = nullptr;
    }
    g_ps.rm = nullptr;
    g_ps.a = nullptr;
}
