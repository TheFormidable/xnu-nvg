// SPDX-License-Identifier: GPL-3.0-only
// NVGA fase A3a: NVGAControl, the RM half of NVGAccelerator on its own, for the K1 boots.
//
// It attaches to XnuNvgRM (IOProviderClass), which registers only once NVIDIA's RM runs on the card, so it exists only
// where NVGRM runs: never on the normal boot. Gate: boot-arg nvga=1. It depends on kernel KPIs and IOPCIFamily only
// (no IOAcceleratorFamily2, no IOGraphicsFamily), so OpenCore can inject it from the K1 stick next to XnuNvgRM: the
// auxiliary KC of the internal disk is not touched (the full NVGAccelerator needs the auxKC, D-A11; this does not).
//
// start(): nvgRmPointers from XnuNvgRM (D-K24) only; nothing touches the GPU while the system boots (the K1 ladder and
// NVGDisplay open it first). The first SELFTEST opens NVGA's side (nvga_rm_open: its own kernel RM client, device and
// subdevice on the GPU of the PCI function under XnuNvgRM) and the nvga core on that backend; a failed open is
// reported and retried at the next SELFTEST, never hidden. It never registers as, or
// behaves like, an IOAccelerator: WindowServer, IOSurface and Metal do not see it. Its user client (NVGA_UC_CONTROL)
// serves NVGA_SEL_CAPS and the A3a test selectors (nvga_selftest.h). Nothing is declared working until nvga_ctl ran
// on the card.
#ifndef NVGA_CONTROL_H
#define NVGA_CONTROL_H

#include <IOKit/IOService.h>
#include <IOKit/IOUserClient.h>
#include <IOKit/IOLocks.h>
#include <IOKit/IOBufferMemoryDescriptor.h>

extern "C" {
#include "nvga_rm.h"
}

class NVGAControl : public IOService {
    OSDeclareDefaultStructors(NVGAControl)
    friend class NVGAControlUserClient;

public:
    IOService *probe(IOService *provider, SInt32 *score) override;
    bool start(IOService *provider) override;
    void stop(IOService *provider) override;
    void free() override;
    IOReturn newUserClient(task_t owningTask, void *securityID, UInt32 type, OSDictionary *properties,
                           IOUserClient **handler) override;

private:
    IOLock *lock = nullptr;            // every RM and core call holds it (RM calls may sleep: a mutex, not a spinlock)
    struct nvga_rm *rm = nullptr;      // large (the memory table): allocated
    struct nvga *core = nullptr;
    struct nvga_plane *planes = nullptr;
    struct nvga_backend be;
    struct nvg_rm_ptrs ptrs;
    uint32_t pci_bus = 0, pci_slot = 0, pci_function = 0;
    uint32_t open_status = 0xffffffffu;   // not tried yet
    bool rm_open = false;
    uint16_t pci_vendor = 0, pci_device = 0;
    // the SELFTEST plane (one at a time)
    IOBufferMemoryDescriptor *st_sys = nullptr;
    task_t st_task = nullptr;

    void openRM(void);
    void selftest(task_t task, struct nvga_selftest *t);
    void selftestCE(struct nvga_selftest_ce *t);   // A4: the copy engine against BAR1
    void selftestEnd(void);
    void taskGone(task_t task);
};

class NVGAControlUserClient : public IOUserClient {
    OSDeclareDefaultStructors(NVGAControlUserClient)

public:
    bool initWithTask(task_t owningTask, void *securityID, UInt32 type, OSDictionary *properties) override;
    bool start(IOService *provider) override;
    IOReturn clientClose(void) override;
    IOReturn clientDied(void) override;
    IOReturn externalMethod(uint32_t selector, IOExternalMethodArguments *args, IOExternalMethodDispatch *dispatch,
                            OSObject *target, void *reference) override;

private:
    task_t task = nullptr;
    NVGAControl *owner = nullptr;
};

#endif
