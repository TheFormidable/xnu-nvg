// SPDX-License-Identifier: Apache-2.0
// NVGAccelerator (fase A2): the classes NVGA puts under IOAcceleratorFamily2, on the generated family layer.
// Every slot still pure in a family base is declared by NVGA_IOFAM_PURE_<Base> and defined in NVGAccelerator.cpp; every
// slot whose family symbol is private is forwarded by NVGA_IOFAM_FORWARD_<Base>. check_vtable_obj.py --obj proves both
// on the compiled object. A2 wires no behaviour: the pure slots refuse (0/NULL/false) and start() never starts the
// family (nvga_gate.cpp); A3 connects them to the nvga core (../src/nvga_core.h) and to NVGRM/NVGFramebuffer.
#pragma once
#include "nvga_env.h"

class NVGAccelerator final : public IOGraphicsAccelerator2 {
    OSDeclareDefaultStructors(NVGAccelerator)
public:
    IOService *probe(IOService *provider, SInt32 *score) override;
    bool start(IOService *provider) override;
    void stop(IOService *provider) override;
    NVGA_IOFAM_PURE_IOGraphicsAccelerator2
    NVGA_IOFAM_FORWARD_IOGraphicsAccelerator2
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
