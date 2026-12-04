/*
 * XNU layer for NVIDIA's RM (K0f, second slice): the kext's own entry points and the IOService that matches the GPU.
 * XNU side of D-K17/D-K19: Kernel.framework and nvxnu_glue.h only, never an NVIDIA header. Compiles only on the Mac.
 *
 * Order, as Linux's module and PCI driver: the kext's start routine starts the module (rm_init_rm) before IOKit
 * matches any device; each matched IOPCIDevice is probed in start() and removed in stop(); the kext's stop routine
 * stops the module after every device is gone. K1 (authorised by Isaac on 2026-12-04, separate USB boot only) adds the
 * boot-arg gate and the breadcrumbs below; kernel/docs/K1-primer-arranque.md.
 */
#include <IOKit/IOLib.h>
#include <IOKit/IOService.h>
#include <IOKit/pci/IOPCIDevice.h>
#include <IOKit/IOKitKeys.h>
#include <IOKit/IODeviceTreeSupport.h>
#include <libkern/OSAtomic.h>
#include <mach/kmod.h>
#include <pexpert/pexpert.h>
#include "nvxnu_service.h"

extern "C" {
#include "nvxnu_kpi.h"
#include "nvxnu_glue.h"
}

#pragma clang diagnostic ignored "-Wdeprecated-declarations"  /* IOPCIDevice, as in nvxnu_kpi_iokit.cpp */

OSDefineMetaClassAndStructors(XnuNvgRM, IOService)

static bool module_started;

#ifndef kIONVRAMSyncNowPropertyKey
#define kIONVRAMSyncNowPropertyKey "IONVRAM-SYNCNOW-PROPERTY"  /* IOKitKeys.h; the key the nvram tool sets */
#endif

/* --- K1 (D-K21): the gate and the breadcrumbs ------------------------------------------------------------------
 *
 * The kext does nothing unless the boot asks for it: xnvg=1 in boot-args, set only by the K1 profile of the separate
 * OpenCore stick. And it never competes with the fork's driver for the card: it claims the GPU only when the same
 * boot-args carry -nvoff, with which NVRM, NVRMFB, NVAccel and NVRMAGDC leave the card alone. Without both, the kext
 * starts no module and matches nothing, so a copy that reaches the normal boot by mistake is inert. */
static const char *k1_gate_refusal(void)
{
    char flag[8];

    if (nvxnu_kpi_k1_level() < 1)
        return "xnvg absent or 0: inert";
    if (nvxnu_kpi_k1_level() > 1)
        return "xnvg above 1 is not defined yet";
    if (!PE_parse_boot_argn("-nvoff", flag, sizeof(flag)))
        return "-nvoff absent: the fork's driver would claim the card too";
    return nullptr;
}

static XnuNvgRM *volatile k1_service;   /* the one GPU service, for the crumb property */
static volatile SInt32 k1_crumb_seq;

/* NVRAM writes stay in the kernel's copy until macOS syncs it, normally at shutdown; a reset loses them. The sync key
 * (the same one the nvram tool sets) writes them through at once, so the last crumb survives a hang. Only with
 * xnvgcrumb=1, and only at the few steps that call this (module, probe, GPU init, firmware, stop). */
static void k1_crumb_nvram(const char *text)
{
    int on = 0;
    IORegistryEntry *options;
    OSData *d;

    if (!PE_parse_boot_argn("xnvgcrumb", &on, sizeof(on)) || on != 1)
        return;
    options = IORegistryEntry::fromPath("/options", gIODTPlane);
    if (options == nullptr)
        return;
    d = OSData::withBytes(text, (unsigned int)strlen(text));
    if (d != nullptr) {
        options->setProperty("xnvg-crumb", d);
        options->setProperty(kIONVRAMSyncNowPropertyKey, kOSBooleanTrue);
        d->release();
    }
    options->release();
}

extern "C" void nvxnu_kpi_crumb(const char *stage, long long value)
{
    char text[96];
    XnuNvgRM *svc = k1_service;
    unsigned long long ms = nvxnu_kpi_uptime_ns() / 1000000ull;

    snprintf(text, sizeof(text), "%d %s %lld t=%llums", (int)OSIncrementAtomic(&k1_crumb_seq) + 1, stage, value, ms);
    IOLog("XnuNvgRM: K1 crumb %s\n", text);
    if (svc != nullptr)
        svc->setProperty("xnvg-crumb", text);
    k1_crumb_nvram(text);
}

/* The personality already matches vendor 0x10de and class 0x03 (display); probe only rechecks the function is a
 * display controller, so an NVIDIA audio or USB function on the same card is never taken. */
IOService *XnuNvgRM::probe(IOService *provider, SInt32 *score)
{
    IOPCIDevice *d = OSDynamicCast(IOPCIDevice, provider);
    const char *refusal = k1_gate_refusal();

    if (refusal != nullptr || d == nullptr || !module_started)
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
        IOLog("XnuNvgRM: K1 the PCI function is open by another driver; not claiming it\n");
        nvxnu_kpi_crumb("probe-busy", 0);
        IOService::stop(provider);
        return false;
    }
    pci = d;
    k1_service = this;
    setProperty("xnvg-level", (unsigned long long)nvxnu_kpi_k1_level(), 32);
    nvxnu_kpi_crumb("probe", (long long)d->configRead16(kIOPCIConfigDeviceID));
    device = nvxnu_device_probe(d);
    nvxnu_kpi_crumb(device != nullptr ? "probe-ok" : "probe-failed", 0);
    if (device == nullptr) {
        k1_service = nullptr;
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
    if (k1_service == this)
        k1_service = nullptr;
    if (pci != nullptr) {
        pci->close(this);
        pci = nullptr;
    }
    IOService::stop(provider);
}

/* The kext's start and stop routines (OSBundleExecutable's kmod_info, set by the bundle build in K1). */
extern "C" kern_return_t nvxnu_kext_start(kmod_info_t *ki, void *data)
{
    const char *refusal = k1_gate_refusal();

    (void)ki;
    (void)data;
    if (refusal != nullptr) {  /* loaded and inert: no RM, no match (D-K21) */
        IOLog("XnuNvgRM: K1 gate closed (%s)\n", refusal);
        return KERN_SUCCESS;
    }
    if (nvxnu_module_start() != 0) {
        IOLog("NVRM-xnu: module start failed\n");
        nvxnu_kpi_crumb("module-failed", 0);
        return KERN_FAILURE;
    }
    module_started = true;
    nvxnu_kpi_crumb("module", nvxnu_kpi_k1_level());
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
