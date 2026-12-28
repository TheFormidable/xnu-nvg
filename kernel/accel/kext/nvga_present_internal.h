// NVGA A5: what nvga_present.cpp (scan-out memory, flips, the work loop) and nvga_present_pipe.cpp (the family's
// display pipe and display machine) share. Private to those two.
#pragma once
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
#include "nvga_ps_slot.h"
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
    uint64_t seq;                          // order the record was taken in (nvga_ps_slot.h)
};

struct nvga_pipe_state {
    NVGADisplayPipe *pipe;
    IOService *fb;                         // the IOFramebuffer (the family holds it)
    bool nvgfb;                            // it answered nvgfbExportPointers
    bool signal;                           // a record completed: wake the pipe
    struct ps_rec recs[PS_RECS];
    uint64_t ours, base, refused, no_surface, full, lock_timeouts, seq;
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
    volatile uint32_t on_gen, kick_inflight;   // kick_inflight: see ps_kick
    // 0.6.29: until when (ps_now) the display is changing its mode; performTransaction completes at once meanwhile
    volatile uint64_t mode_until;
};

// 0.6.46: gamma by the pipe (see ps_gamma_take)
#define PS_GAMMA_SAMPLES 4096u   // a longer table is sampled down to this many entries before resampling to the LUT
struct ps_gam {
    IOLock *lock;
    thread_call_t call;
    IOService *fb;               // the pipe's framebuffer (NVGFramebuffer), set with the table
    bool pending;
    uint16_t lut[3 * NVGA_GAMMA_ENTRIES];
    uint32_t in[PS_GAMMA_SAMPLES][3];        // under lock: the transaction's floats
    uint64_t seen, applied, failed, bad;
    uint32_t last_count;
    IOReturn last_rc;
};
// Shared by the two files. In a namespace so their symbols are C++ ones (build_kext.sh, D-K23: no other globals).
namespace nvga_present_shared {
extern volatile uint32_t g_plane_pick;     // 0.6.34: see ps_txn_find
extern struct nvga_ps g_ps;   // one accelerator; NVGA stays loaded once started, so this lives as long as the kext
extern struct ps_gam g_gam;
}
using nvga_present_shared::g_plane_pick;
using nvga_present_shared::g_ps;
using nvga_present_shared::g_gam;

bool ps_setup(NVGAccelerator *a);
void ps_kick(void);
uint64_t ps_now(void);
void ps_ask_table(struct nvga_pipe_state *s);
void ps_gamma_apply(thread_call_param_t, thread_call_param_t);
void ps_run(void);
