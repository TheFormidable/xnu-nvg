// SPDX-License-Identifier: GPL-3.0-only
// NVGAccelerator A5 (2508c38b:docs/historico/diseno/NVGA-A5-pantalla.md): IOSurfaces on screen through NVGFramebuffer's flips. Mac SDK only.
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
#include "nvga_present_internal.h"

namespace nvga_present_shared {
volatile uint32_t g_plane_pick;
struct nvga_ps g_ps;
struct ps_gam g_gam;
}
static IOReturn ps_arm(NVGAccelerator *a, OSBoolean *arm);
static bool ps_setup_loop(NVGAccelerator *a);

uint64_t ps_now(void)
{
    uint64_t ns = 0;
    absolutetime_to_nanoseconds(mach_absolute_time(), &ns);
    return ns;
}

// kick_inflight keeps the event source alive for a kick running while present_stop takes it away (any caller's thread)
void ps_kick(void)
{
    __atomic_add_fetch(&g_ps.kick_inflight, 1u, __ATOMIC_SEQ_CST);
    IOInterruptEventSource *k = __atomic_load_n(&g_ps.kick, __ATOMIC_SEQ_CST);
    if (k && !g_ps.stopping) {
        g_ps.st.kicks++;
        k->interruptOccurred(nullptr, nullptr, 0);
    }
    __atomic_sub_fetch(&g_ps.kick_inflight, 1u, __ATOMIC_SEQ_CST);
}

static struct ps_km *km_of(struct NvKmsKapiMemory *mem)   // under g_ps.lock
{
    for (unsigned i = 0; mem && i < PS_KM; i++)
        if (g_ps.km[i].state != KM_FREE && g_ps.km[i].mem == mem)
            return &g_ps.km[i];
    return nullptr;
}

#include "nvga_present_ops.inc"   // what nvga_present_core.c calls (the core's ops)
#include "nvga_present_fb.inc"   // NVGFramebuffer's callbacks and the start of the work loop
#include "nvga_present_pool.inc"   // the scan-out pool
#include "nvga_present_run.inc"   // the work loop's run, wake and timeout
#include "nvga_present_sink.inc"   // WindowServer's legacy swap and ps_queue
#include "nvga_present_accel.inc"   // the accelerator's side
