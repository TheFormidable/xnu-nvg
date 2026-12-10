// GPU selection diagnostics, see nvga_gpusel.h. Public IOKit only: IOPCIDevice census, IORegistryIterator, boot-arg nvg_gpu.
#pragma clang diagnostic ignored "-Wdeprecated-declarations"   // IOPCIDevice accessors, as nvga_gate.cpp and NVGRM use them
#include "nvga_gpusel.h"
#include "nvgsel_core.h"

#include <IOKit/IOLib.h>
#include <IOKit/IORegistryEntry.h>
#include <libkern/c++/OSBoolean.h>
#include <libkern/c++/OSNumber.h>
#include <pexpert/pexpert.h>
#include <string.h>

namespace {

// Framebuffers under a PCI function (ours sit three levels down: XnuNvgRM > NVGDisplayDevice > NVGFramebuffer). A
// framebuffer of this stack counts as a monitor once it says its scan-out is ready; a foreign one counts when published
// (its drivers' own monitor state is not read: the census says "a framebuffer exists", nothing more).
unsigned heads_under(IOPCIDevice *d)
{
    unsigned n = 0;
    IORegistryIterator *it = IORegistryIterator::iterateOver(d, gIOServicePlane, kIORegistryIterateRecursively);

    if (it == nullptr)
        return 0;
    while (IORegistryEntry *e = it->getNextObjectRecursive()) {
        if (e->metaCast("IOFramebuffer") == nullptr)
            continue;
        OSObject *ready = e->getProperty("NVGFBScanoutReady");
        n += (ready == nullptr || ready == kOSBooleanTrue) ? 1u : 0u;
    }
    it->release();
    return n > 255 ? 255 : n;
}

void fill(struct nvgsel_gpu *g, IOPCIDevice *d, uint64_t id, bool ours)
{
    uint16_t ven = d->configRead16(kIOPCIConfigVendorID);
    unsigned bus = d->getBusNumber();

    memset(g, 0, sizeof(*g));
    g->id = id;
    g->pci_loc = (bus << 8) | ((unsigned)d->getDeviceNumber() << 3) | (unsigned)d->getFunctionNumber();
    g->vendor = ven;
    g->ours = ours ? 1 : 0;
    // integrated: firmware says built-in (OpenCore DeviceProperties), or an Intel GPU on the root bus
    g->integrated = (d->getProperty("built-in") != nullptr || (ven == 0x8086 && bus == 0)) ? 1 : 0;
    g->boot_display = d->getProperty("AAPL,boot-display") != nullptr ? 1 : 0;
    g->heads_connected = (uint8_t)heads_under(d);
    g->online = 1;
}

}  // namespace

void nvgak::gpusel_publish(IOService *accel, IOPCIDevice *pci)
{
    struct nvgsel_gpu census[NVGSEL_MAX_GPUS];
    struct nvgsel_result res;
    struct nvgsel_policy pol;
    unsigned n = 0;
    int self = -1;
    char arg[32] = "", line[320];

    if (accel == nullptr || pci == nullptr)
        return;
    fill(&census[n], pci, accel->getRegistryEntryID(), true);
    self = (int)n++;
    if (OSDictionary *match = IOService::serviceMatching("IOPCIDevice")) {
        if (OSIterator *it = IOService::getMatchingServices(match)) {
            while (OSObject *o = it->getNextObject()) {
                IOPCIDevice *d = OSDynamicCast(IOPCIDevice, o);

                if (d == nullptr || d == pci || n >= NVGSEL_MAX_GPUS)
                    continue;
                if ((d->configRead32(kIOPCIConfigRevisionID) >> 24) != 0x03)   // display controllers only
                    continue;
                if (d->configRead16(kIOPCIConfigVendorID) == 0xffff)
                    continue;
                fill(&census[n++], d, d->getRegistryEntryID(), false);
            }
            it->release();
        }
        match->release();
    }
    if (!PE_parse_boot_argn("nvg_gpu", arg, sizeof(arg)) || nvgsel_policy_parse(arg, &pol) != 0) {
        if (arg[0])
            accel->setProperty("nvga-gpusel-arg", "bad nvg_gpu (auto|discrete|integrated|pci=BB:DD.F)");
        nvgsel_policy_parse(nullptr, &pol);
    }
    nvgsel_evaluate(nullptr, census, n, &pol, &res);
    nvgsel_describe(census, &res, line, sizeof(line));
    accel->setProperty("nvga-gpusel", line);
    accel->setProperty("nvga-gpu-primary", res.primary == self ? kOSBooleanTrue : kOSBooleanFalse);
    accel->setProperty("nvga-gpu-why", nvgsel_why_name(res.why));
    accel->setProperty("nvga-gpu-count", (unsigned long long)n, 32);
    IOLog("NVGA: gpusel: %s\n", line);
}
