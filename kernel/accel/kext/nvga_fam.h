// SPDX-License-Identifier: Apache-2.0
// Provenance: NVGA A8 (docs/NVGA-A8-sala-limpia.md), written from the clean-room specification and NVGA's own code only.
//
// NVGA A8: the family objects and entry points the clean-room pieces add, for NVGAccelerator.cpp and nvga_gate.cpp.
// Plain types only, as NVGAccelerator.h: the host check compiles this header without IOKit.
//   - the GL, CL and video contexts the accelerator's factories make instead of NULL (nvga_fam_ctx.cpp, spec 03 §8);
//   - RM clients opened through the accelerator under its carriers (nvga_fam_rmc_kext.cpp over nvga_fam_rmc.c, spec 02).
//   - late registration of framebuffers, arming and enableAccelerator (nvga_fam_fbreg.cpp over nvga_fam_fbreg_core.c,
//     spec 08 §1-§3).
//   - PerformanceStatistics from RM controls (nvga_fam_perf.cpp over nvga_fam_perf_core.c and rm/nvga_fam_perf_rm.c,
//     spec 09 §2).
// NVGAEventMachine (spec 03 §4) is P5's (nvga_event.cpp): not here.
#pragma once
#include "nvga_env.h"

class NVGAccelerator;
struct nvg_rm_ptrs;

// Spec 03 §8 and D-A10: contexts with no work. Nobody has been seen to open them on 25G342 (NVGA-0 §2.6), and no GPU
// work ever goes through a family context in NVGA (Metal's goes through Vulkan over RMT). They exist so that an app
// that opens one gets the family's own object instead of a failed open; the family's slots stay the family's, and the
// GL context's pure slots (360, 361, 362, 365) do nothing and say so: counted in nvga-slots and logged the first time.
class NVGAGLContext final : public IOAccelGLContext2 {
    OSDeclareDefaultStructors(NVGAGLContext)
public:
    NVGA_IOFAM_PURE_IOAccelGLContext2
    NVGA_IOFAM_FORWARD_IOAccelGLContext2
};

class NVGACLContext final : public IOAccelCLContext2 {
    OSDeclareDefaultStructors(NVGACLContext)
public:
    NVGA_IOFAM_PURE_IOAccelCLContext2
    NVGA_IOFAM_FORWARD_IOAccelCLContext2
};

class NVGAVideoContext final : public IOAccelVideoContext2 {
    OSDeclareDefaultStructors(NVGAVideoContext)
public:
    NVGA_IOFAM_PURE_IOAccelVideoContext2
    NVGA_IOFAM_FORWARD_IOAccelVideoContext2
};

// class name = family base, for check_vtable_obj.py --obj on nvga_fam_ctx.o (host_check.sh, build_kext.sh)
#define NVGA_FAM_CTX_CLASSES \
    "NVGAGLContext=IOAccelGLContext2 NVGACLContext=IOAccelCLContext2 NVGAVideoContext=IOAccelVideoContext2"

namespace nvgak {
// nvga_fam_rmc_kext.cpp (spec 02). Whether newUserClient's `type` is an RMT one (NVGA_UC_RMT_CTL, NVGA_UC_RMT_GPU and the
// rest of their block, nvga_fam_rmc.h); NVGA's other own types stay nvga_surf.cpp's new_client.
bool rmc_type(unsigned int type);
// An RMT client for `owner`, made by NVGRM and attached under one of the accelerator's carriers: spec 02 §2's IOReturn.
IOReturn rmc_new_client(NVGAccelerator *a, task *owner, void *security, unsigned int type, IOUserClient **handler);
// From start(), once the family has started and before registerService: up to 32 carriers (spec 02 §3).
void rmc_start(NVGAccelerator *a);
// From stop(), first: no RMT open enters any more, those in flight finish, and the carriers are let go.
void rmc_stop(NVGAccelerator *a);
// Whether RMT opens can succeed: carriers exist and NVGRM answered the probe of its nvgRmNewClient at start (for
// NVGA_CAP_RMT in NVGA_SEL_CAPS, nvga_surf.cpp's owner). Advisory: each open still asks NVGRM.
bool rmc_available();

// nvga_fam_perf.cpp (spec 09 §2): NVGA's keys of PerformanceStatistics, from RM controls only.
// From start(), once the family has started: the sampler (private work loop) and the merge (the accelerator's work
// loop), both first 5 s later. No RM call here; the telemetry's RM client opens only after NVGA's own is open.
void perf_start(NVGAccelerator *a, const struct nvg_rm_ptrs *ptrs, uint32_t bus, uint32_t slot, uint32_t function);
// From stop(), before a4_stop: the timers stopped (a read in flight finishes first), the client closed, the keys gone.
void perf_stop(NVGAccelerator *a);

// nvga_fam_fbreg.cpp over nvga_fam_fbreg_core.c (spec 08 §1-§3): late registration of NVGFramebuffer's framebuffers in
// the family's display machine, arming, and enableAccelerator. None may be called with the family's lock held.
// From newDisplayMachine (NVGAccelerator.cpp): the machine the family will use (retained until fbreg_stop).
void fbreg_machine(NVGAccelerator *a, IOAccelDisplayMachine *machine);
// From start(), after registerService: enableAccelerator ("start"), the registration lock, the first-publish
// notification of NVGFramebuffer (spec 01 §3 steps 7.10, 7.12, 7.13).
void fbreg_start(NVGAccelerator *a);
// From stop(), before present_stop: no notification any more; the framebuffers and the machine are let go.
void fbreg_stop(NVGAccelerator *a);
// enableAccelerator from `from` (a static string), counted in nvga-enabled-from / nvga-enable-count (spec 08 §3).
void fbreg_enable(const char *from);
// nvga_present.cpp, once {"nvga-present": true} armed NVGA (its scan-out gate): arming level 3 (spec 08 §2).
void fbreg_present_armed(NVGAccelerator *a);
// nvga_present.cpp, {"nvga-present": {"fbreg": 1..4}} (root): that arming level; 3 and 4 arm NVGA first.
IOReturn fbreg_set_property(NVGAccelerator *a, OSObject *value);
}
