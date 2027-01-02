// SPDX-License-Identifier: GPL-3.0-only
// NVGAccelerator (fases A2 y A3m): the classes NVGA puts under IOAcceleratorFamily2, on the generated family layer.
// Every slot still pure in a family base is declared by NVGA_IOFAM_PURE_<Base> and defined in NVGAccelerator.cpp; every
// slot whose family symbol is private is forwarded by NVGA_IOFAM_FORWARD_<Base>. check_vtable_obj.py --obj proves both
// on the compiled object. A2 wires no behaviour: the pure slots refuse (0/NULL/false) and start() never starts the
// family (nvga_gate.cpp); A3 connects them to the nvga core (../src/nvga_core.h) and to NVGRM/NVGFramebuffer.
// A3m (2508c38b:docs/historico/diseno/NVGA-A3m-metal.md): start() starts the family headless on NVGRM, so that Metal can make a device on it; the
// slots below do what that needs and refuse the rest. What touches IOKit objects beyond the family layer lives in
// nvga_gate.cpp (Mac SDK only); this file stays compilable on the cloud's host stubs (host_check.sh).
#pragma once
#include "nvga_env.h"
#include "nvga_cache.h"

struct nvga_rm;
struct nvga;
struct nvga_a4;
struct nvga_backend;
struct nvg_rm_ptrs;
class NVGAccelerator;

// nvga_gate.cpp
namespace nvgak {
// the family's stamp memory: a 16 KiB, physically contiguous kernel buffer (IOBufferMemoryDescriptor *), *count stamps
uint64_t stamp_memory(NVGAccelerator *a, unsigned int *count);
// a GPU task (IOAccelTask), initialised with the accelerator's GPU address ranges; NULL on failure
OSObject *new_task(NVGAccelerator *a);
// the started accelerator (one GPU); NULL before start() succeeds and after stop()
NVGAccelerator *accelerator();
// A4: count one user client call or open in "nvga-selectors" (nvga_selstat.h), under the calling process's name
void count_call(unsigned kind, uint32_t selector, IOReturn rc);

// nvga_surf.cpp (A4, 2508c38b:docs/historico/diseno/NVGA-A4-superficies.md): NVGA's own user client and IOSurface planes in video memory
// state of A4 at start (no RM call, no GPU open): NVGRM's table and the PCI function; false: no memory
bool a4_init(NVGAccelerator *a, const struct nvg_rm_ptrs *ptrs, uint32_t bus, uint32_t slot, uint32_t function);
void a4_publish_copy_stats(NVGAccelerator *a);   // ioreg "nvga-copy-stats": what the page-on/page-off copies cost
// before the family stops: every plane paged off if its video memory is the newest copy, then freed; RM closed
void a4_stop(NVGAccelerator *a);
// Publisher work loop: retire detached planes once outstanding work is complete.
void a4_reap_detached(NVGAccelerator *a);
/* A7: the family lock as NVGA takes it: acquisitions, contended ones, total and longest wait (ns), waits over 100 ms */
struct fam_wait_stats { uint64_t locks, waits, ns, max_ns, over100ms; };
const struct fam_wait_stats *fam_wait();
// an IOServiceOpen of a type 0x4e47xxxx (nvga_abi.h): NVGA_UC_CONTROL is served, the RMT types are not yet
IOReturn new_client(NVGAccelerator *a, task *owner, void *security, unsigned int type, IOUserClient **handler);
// The family's lock (IOGraphicsAccelerator2 +0x88), taken and given back as the family does it; false: no lock (the
// family is not started or is going away). Every call below that names it needs it held.
bool fam_lock(NVGAccelerator *a);
// The family's lock, given up after `ms` milliseconds: false then, nothing held. For a caller that already holds a lock the family
// takes the other way round (performTransaction runs under the display pipe's lock; the accelerator's paths take that one under
// the accelerator lock).
void fam_unlock(NVGAccelerator *a);
// Under the family's lock: the nvga core of the accelerator, NULL while NVGA's RM client is not open.
struct nvga *a4_core(NVGAccelerator *a);
bool a4_po_unlocked();   // A1: on unless boot-arg nvgapounlocked=0
// Under the family's lock: NVGA's RM client, whose video memory handles the core's planes hold; NULL while it is not
// open (P7: the legacy blits, nvga_wsurf.cpp).
struct nvga_rm *a4_rm(NVGAccelerator *a);
// Under the family's lock: the plane `plane` of an IOSurface object (not looked up for a task: the family handed it)
// registered in the core, NVGA's RM opened if needed. NVGA_ST_OK and *surface_id, or the refusal.
uint32_t a4_plane_of(NVGAccelerator *a, OSObject *surf, uint32_t plane, uint32_t *surface_id);

// P5: under the family's lock, NVGA's RM client (rm/nvga_rm.h), NULL while it is not open (nvga_surf.cpp)
struct nvga_rm *a4_rm(NVGAccelerator *a);
// P5: whether the current thread holds the family's lock (nvga_cache.cpp, nvga_lock_owner.h)
bool fam_held();

// nvga_event.cpp (P5, 2508c38b:docs/historico/diseno/NVGA-A4-superficies.md §12): the family's events over the writers' semaphores, and its GPU
// page tables over NVGA's video memory
// Under the family's lock, after NVGA_HOLD_ARM/ARM_FD armed a hold on plane `plane` of surface `id`: the plane's armed
// holds become pairs of mirror stamps in the gartEvent of res (the plane's device cache resource; NULL: none).
void ev_hold_armed(NVGAccelerator *a, uint32_t id, uint32_t plane, NVGAResource *res);
// stop(), before present_stop and a4_stop: the pump stopped, every mirror unbound, every family mapping gone
void ev_stop(NVGAccelerator *a);
// from the publisher timer: "nvga-events" (takes only the event lock)
void ev_publish(NVGAccelerator *a);
// nvga_cache.cpp, from the publisher timer: "nvga-aperture" (0.6.47), on change
void cache_publish(NVGAccelerator *a);

// nvga_present.cpp (A5, 2508c38b:docs/historico/diseno/NVGA-A5-pantalla.md): IOSurfaces on screen through NVGFramebuffer's flips
// From a4_open, under the family's lock, after nvga_rm_backend and before nvga_init: be then goes through NVGA's display
// side (scan-out memory, flips, semaphore imports); NVGA's work loop for the display is made here.
void present_attach(NVGAccelerator *a, struct nvga_rm *rm, struct nvga_backend *be);
// NVGA_SEL_PRESENT_STATS and NVGA_SEL_PRESENT_SUBMIT of NVGA's user client (without the family's lock)
IOReturn present_call(NVGAccelerator *a, task *owner, uint32_t selector, IOExternalMethodArguments *args);
// setProperties {"nvga-present": true/false} (root only): arms the display pipes and publishes their capabilities
IOReturn present_set_property(NVGAccelerator *a, OSObject *value);
// stop(): before a4_stop, every head back to the framebuffer's own buffer and the work loop stopped; after it, the NVKMS
// memory still waiting for its free is freed
void present_stop(NVGAccelerator *a);
void present_finish(NVGAccelerator *a);
// P8: nvga_surf.cpp's sys_wake (a hold's or the copy engine's RM wake-up): kicks the display's worker if it sleeps for it
void present_wake(void);
// 0.6.4, boot-arg nvgadesk=1 (nvga_fam_fbreg.cpp, at NVGFramebuffer's first publication): the same arming as
// {"nvga-present": true} and {"nvga-metal": true}, from the kernel, so that WindowServer finds the pipe and the
// capabilities when it builds its GPU at its own start (CoreDisplay maps the IOFramebuffer to its pipe only then;
// a relogin does not restart WindowServer, 23.º K1). The Metal half is nvga_gate.cpp's.
IOReturn present_arm_kernel(NVGAccelerator *a);
// 0.6.5: NVGFramebuffer's export table asked of fb (no pipe yet, nothing armed); true once it answered with its device
bool present_table_ready(NVGAccelerator *a, void *fb);
void metal_arm_kernel(NVGAccelerator *a);
}

// The externalMethod of every user client NVGA subclasses: the family's own, unchanged, counted by selector and result.
#define NVGA_COUNTED_EXTERNAL_METHOD \
    IOReturn externalMethod(unsigned int selector, IOExternalMethodArguments *args, IOExternalMethodDispatch *dispatch, \
                            OSObject *target, void *reference) override;

class NVGAccelerator final : public IOGraphicsAccelerator2 {
    OSDeclareDefaultStructors(NVGAccelerator)
public:
    IOService *probe(IOService *provider, SInt32 *score) override;
    bool start(IOService *provider) override;
    void stop(IOService *provider) override;
    IOReturn setProperties(OSObject *properties) override;   // root only: {"nvga-metal": true/false} (nvga_ctl metal)
    // A4: the family's own, counted per client type and result (nvga-selectors, kind "open")
    IOReturn newUserClient(task *owner, void *security, unsigned int type, IOUserClient **handler) override;
    // A4: the family's three user clients that NVGA subclasses only to count their selectors
    nvga_ret_t newDevice() override;
    nvga_ret_t newSharedUserClient() override;
    nvga_ret_t newCommandQueue() override;
    // A4 2b (nvga_cache.cpp): the family's own, and which thread holds the family's lock (nvga_lock_owner.h)
    nvga_ret_t acceleratorDidLock(char const *, int) override;
    nvga_ret_t acceleratorWillUnlock(char const *, int) override;
    nvga_ret_t newDisplayPipe() override;   // A5: NVGADisplayPipe (nvga_present.cpp)
    NVGA_IOFAM_PURE_IOGraphicsAccelerator2
    NVGA_IOFAM_FORWARD_IOGraphicsAccelerator2

    // A3m state (nvga_gate.cpp). Plain types only: the host check compiles this header without IOKit.
    struct nvga_rm *rm;              // NVGA's own RM client on NVGRM (rm/nvga_rm.h)
    uint32_t rm_status;              // nvga_rm_open's status
    void *stamps;                    // IOBufferMemoryDescriptor *, made on the family's first getStampMemory
    volatile uint32_t *stamp_base;   // its kernel address, stamp_count words
    uint32_t stamp_count;
    void *ranges[32];                // IORangeAllocator *: GPU address ranges shared by the tasks (as the reference driver)
    void *publisher;                 // IOTimerEventSource *: publishes nvga-slots
    void *publisher_loop;            // IOWorkLoop *: NVGA's own, for that timer
    uint64_t published_hits;
    uint64_t published_calls;        // nvga-selectors: g_selstat.total when last published
    struct nvga_a4 *a4;              // A4: NVGA's RM client, the nvga core and its planes (nvga_surf.cpp)
    bool metal_armed;
};

// P5 (nvga_event.cpp): init binds the family's stamp address table to NVGA's stamp memory; stamps from NVGA_EV_FIRST
// mirror the writers' semaphores, their waiters counted by enable/disableStampInterrupt.
class NVGAEventMachine final : public IOAccelEventMachineFast2 {
    OSDeclareDefaultStructors(NVGAEventMachine)
public:
    void free() override;                                                       // slot 18
    nvga_ret_t init(IOGraphicsAccelerator2 *, unsigned int, int) override;      // slot 35
    nvga_ret_t enableStampInterrupt(int) override;                              // slot 72
    nvga_ret_t disableStampInterrupt(int) override;                             // slot 73
    NVGA_IOFAM_PURE_IOAccelEventMachineFast2
    NVGA_IOFAM_FORWARD_IOAccelEventMachineFast2
};

class NVGADisplayMachine final : public IOAccelLegacyDisplayMachine {
    OSDeclareDefaultStructors(NVGADisplayMachine)
public:
    NVGA_IOFAM_PURE_IOAccelLegacyDisplayMachine
    NVGA_IOFAM_FORWARD_IOAccelLegacyDisplayMachine
};

// A5 (nvga_present.cpp): the display pipe of each framebuffer the family finds. On NVGFramebuffer, once armed
// ({"nvga-present": true}), WindowServer's transactions put IOSurfaces on screen with NVGFramebuffer's flips; on any
// other framebuffer, and until then, it is the family's own pipe.
struct nvga_pipe_state;
class NVGADisplayPipe final : public IOAccelLegacyDisplayPipe {
    OSDeclareDefaultStructors(NVGADisplayPipe)
public:
    void free() override;
    nvga_ret_t init(IOGraphicsAccelerator2 *, IOAccelDisplayMachine *, IOFramebuffer *, unsigned int) override;
    nvga_ret_t performTransaction(IOAccelDisplayPipeTransaction2 *) override;
    nvga_ret_t isTransactionComplete(IOAccelDisplayPipeTransaction2 *) override;
    nvga_ret_t displayModeWillChange() override;   // slot 269: complete the pipe's transactions before the family waits for them
    nvga_ret_t framebuffer_terminated() override;
    nvga_ret_t initFramebufferResource(unsigned int, IOAccelResource2 *) override;   // slot 267
    NVGA_IOFAM_PURE_IOAccelLegacyDisplayPipe
    NVGA_IOFAM_FORWARD_IOAccelLegacyDisplayPipe

    struct nvga_pipe_state *ps;   // nvga_present.cpp
};

class NVGASurface final : public IOAccelLegacySurface {
    OSDeclareDefaultStructors(NVGASurface)
public:
    NVGA_COUNTED_EXTERNAL_METHOD
    NVGA_IOFAM_PURE_IOAccelLegacySurface
    NVGA_IOFAM_FORWARD_IOAccelLegacySurface
    nvga_ret_t set_id_mode(unsigned int, unsigned int) override;   // slot 321: recorded, the family's answer (nvga_wsurf.cpp)
};

class NVGA2DContext final : public IOAccel2DContext2 {
    OSDeclareDefaultStructors(NVGA2DContext)
public:
    NVGA_COUNTED_EXTERNAL_METHOD
    NVGA_IOFAM_PURE_IOAccel2DContext2
    NVGA_IOFAM_FORWARD_IOAccel2DContext2
};

// A4 2b (nvga_cache.cpp): an IOSurface's device cache resource is NVGA's page-off and page-on of a core plane, so
// slots 54 to 57 are NVGA's own, not NVGA_IOFAM_FORWARD_IOAccelResource2's forwards (its other two are kept below).
class NVGAResource final : public IOAccelResource2 {
    OSDeclareDefaultStructors(NVGAResource)
public:
    NVGA_IOFAM_PURE_IOAccelResource2
    int getRetainCount() const override { return IOAccelResource2::getRetainCount(); } /* slot 3 */
    nvga_ret_t getMemoryAllocParameter() override { return IOAccelResource2::getMemoryAllocParameter(); } /* slot 59 */
    void free() override;                                                                       // slot 18
    nvga_ret_t pageon(IOAccelEvent *, bool) override;                                           // slot 54
    nvga_ret_t pageon(IOAccelEvent *, bool, unsigned long long) override;                       // slot 55
    nvga_ret_t pageoff(IOAccelEvent *, bool, bool *) override;                                  // slot 56
    nvga_ret_t pageoff(IOAccelEvent *, bool, bool *, unsigned long long) override;              // slot 57
    struct nvga_cache_res nv = {};
};

class NVGAVidMemory final : public IOAccelVidMemory {
    OSDeclareDefaultStructors(NVGAVidMemory)
public:
    NVGA_IOFAM_PURE_IOAccelVidMemory
    NVGA_IOFAM_FORWARD_IOAccelVidMemory
    nvga_ret_t init(IOGraphicsAccelerator2 *, IOAccelShared2 *, IOAccelResource2 *, unsigned long long, void *) override;   // slot 60
    void free() override;                                                                       // slot 18
    struct nvga_cache_vid nv = {};
};

class NVGASysMemory final : public IOAccelSysMemory {
    OSDeclareDefaultStructors(NVGASysMemory)
public:
    NVGA_IOFAM_PURE_IOAccelSysMemory
    NVGA_IOFAM_FORWARD_IOAccelSysMemory
};

// P5 (nvga_event.cpp): what commitIntoGPUPageTable mapped in NVGA's RM VA space (rm/nvga_vamap.c)
struct nvga_map_state {
    uint32_t h_memory;              // the plane's RM video memory mapped, while committed
    uint32_t committed;
    uint64_t va, bytes;
};

class NVGAMemoryMap final : public IOAccelMemoryMap {
    OSDeclareDefaultStructors(NVGAMemoryMap)
public:
    void free() override;           // slot 18
    NVGA_IOFAM_PURE_IOAccelMemoryMap
    NVGA_IOFAM_FORWARD_IOAccelMemoryMap
    struct nvga_map_state nv = {};
};

class NVGATask final : public IOAccelTask {
    OSDeclareDefaultStructors(NVGATask)
public:
    NVGA_IOFAM_PURE_IOAccelTask
    NVGA_IOFAM_FORWARD_IOAccelTask
};

// A4: the family's own user clients, unchanged but for externalMethod, which counts each call (nvga-selectors). Same
// size as the family class: the factories above allocate them in its place.
class NVGADevice final : public IOAccelDevice2 {
    OSDeclareDefaultStructors(NVGADevice)
public:
    NVGA_COUNTED_EXTERNAL_METHOD
    NVGA_IOFAM_PURE_IOAccelDevice2
    NVGA_IOFAM_FORWARD_IOAccelDevice2
};

class NVGASharedUserClient final : public IOAccelSharedUserClient2 {
    OSDeclareDefaultStructors(NVGASharedUserClient)
public:
    NVGA_COUNTED_EXTERNAL_METHOD
    NVGA_IOFAM_PURE_IOAccelSharedUserClient2
    NVGA_IOFAM_FORWARD_IOAccelSharedUserClient2
};

class NVGACommandQueue final : public IOAccelCommandQueue {
    OSDeclareDefaultStructors(NVGACommandQueue)
public:
    NVGA_COUNTED_EXTERNAL_METHOD
    NVGA_IOFAM_PURE_IOAccelCommandQueue
    NVGA_IOFAM_FORWARD_IOAccelCommandQueue
};

// class name = family base, for check_vtable_obj.py --obj and build_kext.sh
#define NVGA_KEXT_CLASSES \
    "NVGAccelerator=IOGraphicsAccelerator2 NVGAEventMachine=IOAccelEventMachineFast2 " \
    "NVGADisplayMachine=IOAccelLegacyDisplayMachine NVGADisplayPipe=IOAccelLegacyDisplayPipe " \
    "NVGASurface=IOAccelLegacySurface NVGA2DContext=IOAccel2DContext2 " \
    "NVGAResource=IOAccelResource2 NVGAVidMemory=IOAccelVidMemory NVGASysMemory=IOAccelSysMemory " \
    "NVGAMemoryMap=IOAccelMemoryMap NVGATask=IOAccelTask NVGADevice=IOAccelDevice2 " \
    "NVGASharedUserClient=IOAccelSharedUserClient2 NVGACommandQueue=IOAccelCommandQueue"
