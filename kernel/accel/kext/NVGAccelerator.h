// SPDX-License-Identifier: Apache-2.0
// NVGAccelerator (fases A2 y A3m): the classes NVGA puts under IOAcceleratorFamily2, on the generated family layer.
// Every slot still pure in a family base is declared by NVGA_IOFAM_PURE_<Base> and defined in NVGAccelerator.cpp; every
// slot whose family symbol is private is forwarded by NVGA_IOFAM_FORWARD_<Base>. check_vtable_obj.py --obj proves both
// on the compiled object. A2 wires no behaviour: the pure slots refuse (0/NULL/false) and start() never starts the
// family (nvga_gate.cpp); A3 connects them to the nvga core (../src/nvga_core.h) and to NVGRM/NVGFramebuffer.
// A3m (docs/NVGA-A3m-metal.md): start() starts the family headless on NVGRM, so that Metal can make a device on it; the
// slots below do what that needs and refuse the rest. What touches IOKit objects beyond the family layer lives in
// nvga_gate.cpp (Mac SDK only); this file stays compilable on the cloud's host stubs (host_check.sh).
#pragma once
#include "nvga_env.h"

struct nvga_rm;
class NVGAccelerator;

// nvga_gate.cpp
namespace nvgak {
// the family's stamp memory: a 16 KiB, physically contiguous kernel buffer (IOBufferMemoryDescriptor *), *count stamps
uint64_t stamp_memory(NVGAccelerator *a, unsigned int *count);
// a GPU task (IOAccelTask), initialised with the accelerator's GPU address ranges; NULL on failure
OSObject *new_task(NVGAccelerator *a);
// the started accelerator (one GPU); NULL before start() succeeds and after stop()
NVGAccelerator *accelerator();
}

class NVGAccelerator final : public IOGraphicsAccelerator2 {
    OSDeclareDefaultStructors(NVGAccelerator)
public:
    IOService *probe(IOService *provider, SInt32 *score) override;
    bool start(IOService *provider) override;
    void stop(IOService *provider) override;
    IOReturn setProperties(OSObject *properties) override;   // root only: {"nvga-metal": true/false} (nvga_ctl metal)
    NVGA_IOFAM_PURE_IOGraphicsAccelerator2
    NVGA_IOFAM_FORWARD_IOGraphicsAccelerator2

    // A3m state (nvga_gate.cpp). Plain types only: the host check compiles this header without IOKit.
    struct nvga_rm *rm;              // NVGA's own RM client on NVGRM (rm/nvga_rm.h)
    uint32_t rm_status;              // nvga_rm_open's status
    void *stamps;                    // IOBufferMemoryDescriptor *, made on the family's first getStampMemory
    volatile uint32_t *stamp_base;   // its kernel address, stamp_count words
    uint32_t stamp_count;
    void *ranges[32];                // IORangeAllocator *: GPU address ranges shared by the tasks (as the fork)
    void *publisher;                 // IOTimerEventSource *: publishes nvga-slots
    void *publisher_loop;            // IOWorkLoop *: NVGA's own, for that timer
    uint64_t published_hits;
    bool metal_armed;
};

class NVGAEventMachine final : public IOAccelEventMachineFast2 {
    OSDeclareDefaultStructors(NVGAEventMachine)
public:
    NVGA_IOFAM_PURE_IOAccelEventMachineFast2
    NVGA_IOFAM_FORWARD_IOAccelEventMachineFast2
};

class NVGADisplayMachine final : public IOAccelLegacyDisplayMachine {
    OSDeclareDefaultStructors(NVGADisplayMachine)
public:
    NVGA_IOFAM_PURE_IOAccelLegacyDisplayMachine
    NVGA_IOFAM_FORWARD_IOAccelLegacyDisplayMachine
};

class NVGASurface final : public IOAccelLegacySurface {
    OSDeclareDefaultStructors(NVGASurface)
public:
    NVGA_IOFAM_PURE_IOAccelLegacySurface
    NVGA_IOFAM_FORWARD_IOAccelLegacySurface
};

class NVGA2DContext final : public IOAccel2DContext2 {
    OSDeclareDefaultStructors(NVGA2DContext)
public:
    NVGA_IOFAM_PURE_IOAccel2DContext2
    NVGA_IOFAM_FORWARD_IOAccel2DContext2
};

class NVGAResource final : public IOAccelResource2 {
    OSDeclareDefaultStructors(NVGAResource)
public:
    NVGA_IOFAM_PURE_IOAccelResource2
    NVGA_IOFAM_FORWARD_IOAccelResource2
};

class NVGAVidMemory final : public IOAccelVidMemory {
    OSDeclareDefaultStructors(NVGAVidMemory)
public:
    NVGA_IOFAM_PURE_IOAccelVidMemory
    NVGA_IOFAM_FORWARD_IOAccelVidMemory
};

class NVGASysMemory final : public IOAccelSysMemory {
    OSDeclareDefaultStructors(NVGASysMemory)
public:
    NVGA_IOFAM_PURE_IOAccelSysMemory
    NVGA_IOFAM_FORWARD_IOAccelSysMemory
};

class NVGAMemoryMap final : public IOAccelMemoryMap {
    OSDeclareDefaultStructors(NVGAMemoryMap)
public:
    NVGA_IOFAM_PURE_IOAccelMemoryMap
    NVGA_IOFAM_FORWARD_IOAccelMemoryMap
};

class NVGATask final : public IOAccelTask {
    OSDeclareDefaultStructors(NVGATask)
public:
    NVGA_IOFAM_PURE_IOAccelTask
    NVGA_IOFAM_FORWARD_IOAccelTask
};

// class name = family base, for check_vtable_obj.py --obj and build_kext.sh
#define NVGA_KEXT_CLASSES \
    "NVGAccelerator=IOGraphicsAccelerator2 NVGAEventMachine=IOAccelEventMachineFast2 " \
    "NVGADisplayMachine=IOAccelLegacyDisplayMachine NVGASurface=IOAccelLegacySurface NVGA2DContext=IOAccel2DContext2 " \
    "NVGAResource=IOAccelResource2 NVGAVidMemory=IOAccelVidMemory NVGASysMemory=IOAccelSysMemory " \
    "NVGAMemoryMap=IOAccelMemoryMap NVGATask=IOAccelTask"
