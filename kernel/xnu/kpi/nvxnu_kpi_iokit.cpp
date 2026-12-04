/*
 * XNU layer for NVIDIA's RM (K0e), D-K17: the parts of nvxnu_kpi.h that need IOKit's C++ classes (PCI devices,
 * the platform's model). Includes Kernel.framework only, never an NVIDIA header. Compiles only on the Mac:
 *   xcrun clang++ -arch x86_64 -mkernel -std=gnu++17 -fno-rtti -fno-exceptions -fapple-kext -I kernel/xnu/include ...
 */
#include <IOKit/IOLib.h>
#include <IOKit/IOLocks.h>
#include <IOKit/IOService.h>
#include <IOKit/IOPlatformExpert.h>
#include <IOKit/pci/IOPCIDevice.h>
#include <libkern/c++/OSData.h>
#include <libkern/c++/OSIterator.h>

extern "C" {
#include "nvxnu_kpi.h"
}

/* The SDK marks the in-kernel IOPCIDevice "deprecated: use PCIDriverKit". PCIDriverKit is for user-space drivers; a
 * kernel extension that owns a GPU has only this class, so the warning is silenced for this file alone. */
#pragma clang diagnostic ignored "-Wdeprecated-declarations"

/* Every IOPCIDevice handed to the RM stays retained until nvxnu_kpi_pci_release_all (kext stop): the RM keeps the
 * handle for the life of the device and never says when it is done with it. */
#define NVXNU_PCI_MAX 32
static IOPCIDevice *pci_held[NVXNU_PCI_MAX];
static IOLock *pci_lock;

static IOLock *pci_table_lock(void)
{
    if (pci_lock == NULL) {
        IOLock *l = IOLockAlloc();
        if (l != NULL && !OSCompareAndSwapPtr(NULL, l, (void * volatile *)&pci_lock))
            IOLockFree(l);
    }
    return pci_lock;
}

/* macOS on x86 has one PCI segment; the domain must be 0. */
extern "C" void *nvxnu_kpi_pci_find(unsigned int domain, unsigned int bus, unsigned int slot, unsigned int function,
                                    unsigned short *vendor, unsigned short *device)
{
    IOPCIDevice *found = NULL;
    OSIterator *it;
    IOLock *l = pci_table_lock();
    OSObject *o;
    int i, free_slot = -1;

    if (domain != 0 || l == NULL)
        return NULL;
    it = IOService::getMatchingServices(IOService::serviceMatching("IOPCIDevice"));
    if (it == NULL)
        return NULL;
    while ((o = it->getNextObject()) != NULL) {
        IOPCIDevice *d = OSDynamicCast(IOPCIDevice, o);
        if (d != NULL && d->getBusNumber() == bus && d->getDeviceNumber() == slot &&
            d->getFunctionNumber() == function) {
            found = d;
            break;
        }
    }
    if (found == NULL) {
        it->release();
        return NULL;
    }
    IOLockLock(l);
    for (i = 0; i < NVXNU_PCI_MAX; i++) {
        if (pci_held[i] == found)
            break;
        if (pci_held[i] == NULL && free_slot < 0)
            free_slot = i;
    }
    if (i == NVXNU_PCI_MAX) {
        if (free_slot < 0) {
            IOLockUnlock(l);
            it->release();
            return NULL;
        }
        found->retain();
        pci_held[free_slot] = found;
    }
    IOLockUnlock(l);
    it->release();  /* the table's retain keeps the device */
    *vendor = found->configRead16(kIOPCIConfigVendorID);
    *device = found->configRead16(kIOPCIConfigDeviceID);
    return found;
}

/* The whole 4 KiB of PCIe configuration space goes through the extended accessors. */
extern "C" int nvxnu_kpi_pci_cfg_read(void *dev, unsigned int offset, unsigned int size, unsigned int *value)
{
    IOPCIDevice *d = (IOPCIDevice *)dev;

    if (d == NULL || offset + size > 0x1000 || (offset & (size - 1)) != 0)
        return -1;
    switch (size) {
    case 1: *value = d->extendedConfigRead8(offset); return 0;
    case 2: *value = d->extendedConfigRead16(offset); return 0;
    case 4: *value = d->extendedConfigRead32(offset); return 0;
    default: return -1;
    }
}

extern "C" int nvxnu_kpi_pci_cfg_write(void *dev, unsigned int offset, unsigned int size, unsigned int value)
{
    IOPCIDevice *d = (IOPCIDevice *)dev;

    if (d == NULL || offset + size > 0x1000 || (offset & (size - 1)) != 0)
        return -1;
    switch (size) {
    case 1: d->extendedConfigWrite8(offset, (UInt8)value); return 0;
    case 2: d->extendedConfigWrite16(offset, (UInt16)value); return 0;
    case 4: d->extendedConfigWrite32(offset, (UInt32)value); return 0;
    default: return -1;
    }
}

extern "C" void nvxnu_kpi_pci_release_all(void)
{
    IOLock *l = pci_lock;
    int i;

    if (l == NULL)
        return;
    IOLockLock(l);
    for (i = 0; i < NVXNU_PCI_MAX; i++) {
        if (pci_held[i] != NULL)
            pci_held[i]->release();
        pci_held[i] = NULL;
    }
    IOLockUnlock(l);
}

/* A notebook is a machine whose model the platform reports as a "...Book..." (MacBook, MacBookPro, MacBookAir). On a
 * Hackintosh this is the SMBIOS model OpenCore sets. */
extern "C" int nvxnu_kpi_is_notebook(void)
{
    IORegistryEntry *root = IORegistryEntry::getRegistryRoot();
    IORegistryEntry *platform;
    OSData *model;
    int r = 0;

    if (root == NULL)
        return 0;
    platform = root->getChildEntry(gIOServicePlane);  /* IOPlatformExpertDevice */
    if (platform == NULL)
        return 0;
    model = OSDynamicCast(OSData, platform->getProperty("model"));
    if (model != NULL) {
        const char *p = (const char *)model->getBytesNoCopy();
        unsigned int n = model->getLength(), i;
        for (i = 0; i + 4 <= n; i++) {
            if (p[i] == 'B' && p[i + 1] == 'o' && p[i + 2] == 'o' && p[i + 3] == 'k') {
                r = 1;
                break;
            }
        }
    }
    return r;
}

/* The boot console: IOPlatformExpert::getConsoleInfo, the KPI form of the platform's video information (on x86, the
 * EFI GOP framebuffer the booter handed over; PE_current_console itself is not exported to third-party kexts). */
extern "C" int nvxnu_kpi_boot_console(unsigned long long *phys, unsigned int *width, unsigned int *height,
                                      unsigned int *depth, unsigned int *pitch)
{
    IOPlatformExpert *pe = IOService::getPlatform();
    PE_Video v;

    if (pe == NULL)
        return 0;
    bzero(&v, sizeof(v));
    if (pe->getConsoleInfo(&v) != kIOReturnSuccess || v.v_baseAddr == 0 || v.v_width == 0)
        return 0;
    /* On x86 v_baseAddr is the physical address from the boot arguments (to verify on the Mac, K1). */
    *phys = (unsigned long long)v.v_baseAddr;
    *width = (unsigned int)v.v_width;
    *height = (unsigned int)v.v_height;
    *depth = (unsigned int)v.v_depth;
    *pitch = (unsigned int)v.v_rowBytes;
    return 1;
}
