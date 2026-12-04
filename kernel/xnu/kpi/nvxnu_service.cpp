/*
 * XNU layer for NVIDIA's RM (K0f, second slice): the kext's own entry points and the IOService that matches the GPU.
 * XNU side of D-K17/D-K19: Kernel.framework and nvxnu_glue.h only, never an NVIDIA header. Compiles only on the Mac.
 *
 * Order, as Linux's module and PCI driver: the kext's start routine starts the module (rm_init_rm) before IOKit
 * matches any device; each matched IOPCIDevice is probed in start() and removed in stop(); the kext's stop routine
 * stops the module after every device is gone. K0f only compiles this: building it into a bundle and loading it is K1,
 * which is not authorised.
 */
#include <IOKit/IOLib.h>
#include <IOKit/IOService.h>
#include <IOKit/pci/IOPCIDevice.h>
#include <mach/kmod.h>

extern "C" {
#include "nvxnu_kpi.h"
#include "nvxnu_glue.h"
}

#pragma clang diagnostic ignored "-Wdeprecated-declarations"  /* IOPCIDevice, as in nvxnu_kpi_iokit.cpp */

/* The class name is the kext's own; the Info.plist personality (kernel/xnu/kext/Info.plist.in) names it. */
class XnuNvgRM : public IOService {
    OSDeclareDefaultStructors(XnuNvgRM)

public:
    IOService *probe(IOService *provider, SInt32 *score) override;
    bool start(IOService *provider) override;
    void stop(IOService *provider) override;

private:
    IOPCIDevice *pci = nullptr;
    void        *device = nullptr;  /* nvxnu_device_probe's handle */
};

OSDefineMetaClassAndStructors(XnuNvgRM, IOService)

static bool module_started;

/* The personality already matches vendor 0x10de and class 0x03 (display); probe only rechecks the function is a
 * display controller, so an NVIDIA audio or USB function on the same card is never taken. */
IOService *XnuNvgRM::probe(IOService *provider, SInt32 *score)
{
    IOPCIDevice *d = OSDynamicCast(IOPCIDevice, provider);

    if (d == nullptr || !module_started)
        return nullptr;
    if (d->configRead16(kIOPCIConfigVendorID) != 0x10de || (d->configRead32(kIOPCIConfigRevisionID) >> 24) != 0x03)
        return nullptr;
    return IOService::probe(provider, score);
}

bool XnuNvgRM::start(IOService *provider)
{
    IOPCIDevice *d = OSDynamicCast(IOPCIDevice, provider);

    if (d == nullptr || !IOService::start(provider))
        return false;
    if (!d->open(this)) {  /* exclusive: no other driver uses the function while the RM owns it */
        IOService::stop(provider);
        return false;
    }
    pci = d;
    device = nvxnu_device_probe(d);
    if (device == nullptr) {
        pci->close(this);
        pci = nullptr;
        IOService::stop(provider);
        return false;
    }
    registerService();  /* the RMT user client (third slice) is reached through this service */
    return true;
}

void XnuNvgRM::stop(IOService *provider)
{
    if (device != nullptr) {
        nvxnu_device_remove(device);  /* waits for the last RMT connection to close */
        device = nullptr;
    }
    if (pci != nullptr) {
        pci->close(this);
        pci = nullptr;
    }
    IOService::stop(provider);
}

/* The kext's start and stop routines (OSBundleExecutable's kmod_info, set by the bundle build in K1). */
extern "C" kern_return_t nvxnu_kext_start(kmod_info_t *ki, void *data)
{
    (void)ki;
    (void)data;
    if (nvxnu_module_start() != 0) {
        IOLog("NVRM-xnu: module start failed\n");
        return KERN_FAILURE;
    }
    module_started = true;
    return KERN_SUCCESS;
}

extern "C" kern_return_t nvxnu_kext_stop(kmod_info_t *ki, void *data)
{
    (void)ki;
    (void)data;
    if (module_started) {
        module_started = false;
        nvxnu_module_stop();       /* IOKit has stopped every XnuNvgRM before the kext can unload */
        nvxnu_kpi_pci_release_all();
    }
    return KERN_SUCCESS;
}
