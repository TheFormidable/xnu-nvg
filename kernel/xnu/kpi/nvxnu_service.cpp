/*
 * XNU layer for NVIDIA's RM (K0f, second slice): the kext's own entry points and the IOService that matches the GPU.
 * XNU side of D-K17/D-K19: Kernel.framework and nvxnu_glue.h only, never an NVIDIA header. Compiles only on the Mac.
 *
 * Order, as Linux's module and PCI driver: the module (rm_init_rm) starts before the first device is probed; each
 * matched IOPCIDevice is probed and removed in stop(); the kext's stop routine stops the module after every device is
 * gone. Since the first K1 boot both module start and probe run on the service's own worker thread, never on the
 * kext system's lock nor on IOKit's matching thread (see nvxnu_kext_start). K1 (authorised by Isaac on 2026-12-04, separate USB boot only) adds the
 * boot-arg gate and the breadcrumbs below; kernel/docs/K1-primer-arranque.md.
 */
#include <IOKit/IOLib.h>
#include <IOKit/IOService.h>
#include <IOKit/pci/IOPCIDevice.h>
#include <IOKit/IOKitKeys.h>
#include <IOKit/IODeviceTreeSupport.h>
#include <libkern/OSAtomic.h>
#include <kern/thread_call.h>
#include <mach/kmod.h>
#include <pexpert/pexpert.h>
#include "nvxnu_service.h"
#include "nvxnu_uvm_service.h"
#include "nvxnu_rmt_new.h"

extern "C" {
#include "nvxnu_kpi.h"
#include "nvxnu_pat.h"
#include "nvxnu_pcie.h"
#include "nvxnu_glue.h"
#include "nvg_rm_ptrs.h"
}

#pragma clang diagnostic ignored "-Wdeprecated-declarations"  /* IOPCIDevice, as in nvxnu_kpi_iokit.cpp */

OSDefineMetaClassAndStructors(XnuNvgRM, IOService)

static bool module_started;

#ifndef kIONVRAMSyncNowPropertyKey
#define kIONVRAMSyncNowPropertyKey "IONVRAM-SYNCNOW-PROPERTY"  /* IOKitKeys.h; the key the nvram tool sets */
#endif

/* --- K1 (D-K21): the gate and the breadcrumbs ------------------------------------------------------------------
 *
 * The kext does nothing unless the boot asks for it: xnvg=1 in boot-args, set only by the independent K1 profile of
 * the separate OpenCore stick. Without that explicit gate, the kext starts no module and matches nothing. */
static const char *k1_gate_refusal(void)
{
    if (nvxnu_kpi_k1_level() < 1)
        return "xnvg absent or 0: inert";
    if (nvxnu_kpi_k1_level() > 1)
        return "xnvg above 1 is not defined yet";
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

/* K-UVM §10: the layer's log ring (src/nvxnu_log.c: every message of the RM, ukc and nvidia-uvm), refreshed on every read
 * of the registry, so `ioreg -r -c XnuNvgRM -d 1 -a` gives the whole tail of the boot even when the unified log shows
 * none of the kernel's lines (the U4 boot). One more byte than the ring for the NUL. */
bool XnuNvgRM::serializeProperties(OSSerialize *s) const
{
    XnuNvgRM *self = const_cast<XnuNvgRM *>(this);
    char *buf = (char *)IOMalloc(NVXNU_LOG_RING + 1);

    if (buf != nullptr) {
        nvxnu_log_ring_copy(buf, NVXNU_LOG_RING + 1);
        self->setProperty("xnvg-log", buf);
        IOFree(buf, NVXNU_LOG_RING + 1);
    }
    return IOService::serializeProperties(s);
}

/* The personality already matches vendor 0x10de and class 0x03 (display); probe only rechecks the function is a
 * display controller, so an NVIDIA audio or USB function on the same card is never taken. */
IOService *XnuNvgRM::probe(IOService *provider, SInt32 *score)
{
    IOPCIDevice *d = OSDynamicCast(IOPCIDevice, provider);
    const char *refusal = k1_gate_refusal();

    if (refusal != nullptr || d == nullptr)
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
    {   /* is a write-combined mapping write-combined here? (nvxnu_pat.h) */
        unsigned long long found = 0, now = 0;
        int changed = 0, ok = nvxnu_kpi_pat(&found, &now, &changed);
        struct nvxnu_pat_verdict v;
        char text[200];

        nvxnu_pat_decode(now, ok, &v);
        nvxnu_pat_text(text, sizeof text, found, now, ok, &v);
        IOLog("XnuNvgRM: page attribute table %s%s\n", text, changed ? " (entry 6 put back to WC; nvgpatwc=0 leaves it)" : "");
        setProperty("xnvg-pat", text);
        setProperty("xnvg-pat-wc", (unsigned long long)(v.wc < 0 ? 0xffffffffu : (unsigned)v.wc), 32);
    }
    {   /* what link did the card train to (nvxnu_pcie.h)? read only: config space is never written here */
        UInt8 cap = 0;   /* findPCICapability takes a UInt8 offset: the build of #183 never compiled on the 26.2 SDK */

        if (d->findPCICapability(0x10, &cap) != 0 && cap != 0) {
            struct nvxnu_pcie_link l;
            char text[120];

            nvxnu_pcie_link_decode(d->configRead32((IOByteCount)(cap + 0x0c)),
                                   (UInt32)d->configRead16((IOByteCount)(cap + 0x12)), &l);
            nvxnu_pcie_link_text(text, sizeof text, &l);
            IOLog("XnuNvgRM: PCIe link %s\n", text);
            setProperty("xnvg-pcie", text);
            setProperty("xnvg-pcie-narrow", (unsigned long long)nvxnu_pcie_link_narrow(&l), 32);
        }
    }
    setProperty("xnvg-state", "starting");
    workerDone = IOLockAlloc();
    if (workerDone == nullptr)
        goto fail;
    holdBoot();
    retain();  /* held by the worker until it ends */
    if (nvxnu_kpi_thread_start(worker, this) != 0) {
        release();
        releaseBoot("no worker");
        goto fail;
    }
    return true;  /* the boot goes on; the worker publishes the service when the RM has the GPU */

fail:
    dropHoldCap();
    if (workerDone != nullptr) {
        IOLockFree(workerDone);
        workerDone = nullptr;
    }
    k1_service = nullptr;
    pci->close(this);
    pci = nullptr;
    IOService::stop(provider);
    return false;
}

/* D-K43, as the reference driver's NVRM boot hold: the service stays busy from start until the worker ends, so WindowServer's
 * IOKitWaitQuiet returns only once the RM has the GPU (BAR1 moved and settled, RM initialised) and never builds its
 * GPU while the card is being moved underneath it. A cap (xnvgholdcap=<s>, 20..600, default 60) lets go of a stuck
 * worker; xnvghold=0 turns the hold off. Released once, whichever comes first. */
void XnuNvgRM::holdBoot()
{
    int off = 1;
    if (PE_parse_boot_argn("xnvghold", &off, sizeof off) && off == 0)
        return;
    unsigned cap = 60;
    if (PE_parse_boot_argn("xnvgholdcap", &cap, sizeof cap) && (cap < 20 || cap > 600))
        cap = 60;
    holdCap = thread_call_allocate(&XnuNvgRM::holdCapFired, this);
    if (holdCap == nullptr)
        return;
    adjustBusy(1);
    holding = 1;
    setProperty("xnvg-boot-hold", "holding");
    uint64_t dl;
    clock_interval_to_deadline(cap, kSecondScale, &dl);
    retain();  /* for the cap call */
    if (thread_call_enter_delayed(holdCap, dl))
        release();
    nvxnu_kpi_crumb("boot-hold", cap);
}

void XnuNvgRM::releaseBoot(const char *why)
{
    if (!OSCompareAndSwap(1, 0, &holding))
        return;
    adjustBusy(-1);
    setProperty("xnvg-boot-hold", why);
    IOLog("XnuNvgRM: boot hold released (%s)\n", why);
}  /* the cap still fires once and finds nothing held */

/* thread_call_cancel_wait is private KPI: a cap still pending is cancelled and freed; one that has fired is left to
 * end on its own (it holds its own reference), and its call is not freed. */
void XnuNvgRM::dropHoldCap()
{
    if (holdCap != nullptr && thread_call_cancel(holdCap)) {
        release();
        thread_call_free(holdCap);
    }
    holdCap = nullptr;
}

void XnuNvgRM::holdCapFired(thread_call_param_t p0, thread_call_param_t)
{
    XnuNvgRM *self = static_cast<XnuNvgRM *>(p0);
    if (OSCompareAndSwap(1, 0, &self->holding)) {
        self->adjustBusy(-1);
        self->setProperty("xnvg-boot-hold", "cap: the GPU was not ready in time");
        IOLog("XnuNvgRM: boot hold released by its cap; the probe is still running\n");
        nvxnu_kpi_crumb("boot-hold-cap", 0);
    }
    self->release();
}

/* The module and the device, as Linux's module init and PCI probe, on a thread of their own. Crumbs before and after
 * each step, so a stall shows which one. registerService only when both succeeded: the RMT user client appears then. */
void XnuNvgRM::worker(void *arg)
{
    XnuNvgRM *self = static_cast<XnuNvgRM *>(arg);
    void *dev = nullptr;

    nvxnu_kpi_crumb("module-begin", 0);
    if (!module_started) {
        if (nvxnu_module_start() != 0) {
            nvxnu_kpi_crumb("module-failed", 0);
            self->setProperty("xnvg-state", "module failed");
            goto out;
        }
        module_started = true;
    }
    nvxnu_kpi_crumb("module", nvxnu_kpi_k1_level());
    if (self->stopping) {
        self->setProperty("xnvg-state", "stopped before probe");
        goto out;
    }
    nvxnu_kpi_crumb("probe", (long long)self->pci->configRead16(kIOPCIConfigDeviceID));
    dev = nvxnu_device_probe(self->pci);
    nvxnu_kpi_crumb(dev != nullptr ? "probe-ok" : "probe-failed", 0);
    if (dev == nullptr) {
        self->setProperty("xnvg-state", "probe failed");
        goto out;
    }
    IOLockLock(self->workerDone);
    self->device = dev;
    IOLockUnlock(self->workerDone);
    self->setProperty("xnvg-state", "ready");
    self->registerService();  /* the RMT user client is reached through this service */
    nvxnu_uvm_publish(self);  /* K-UVM: /dev/nvidia-uvm, only if the UVM backend starts (absent before U2) */
out:
    self->releaseBoot(dev != nullptr ? "GPU ready" : "probe ended without the GPU");
    IOLockLock(self->workerDone);
    self->workerRunning = false;
    IOLockWakeup(self->workerDone, (void *)&self->workerRunning, false);  /* the event is the address: drop volatile */
    IOLockUnlock(self->workerDone);
    self->release();
}

void XnuNvgRM::stop(IOService *provider)
{
    stopping = true;
    if (workerDone != nullptr) {
        IOLockLock(workerDone);
        while (workerRunning)
            IOLockSleep(workerDone, (void *)&workerRunning, THREAD_UNINT);
        IOLockUnlock(workerDone);
    }
    nvxnu_uvm_withdraw(this);  /* K-UVM: UVM lets go of the GPU before the RM removes it */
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
    if (workerDone != nullptr) {
        IOLockFree(workerDone);
        workerDone = nullptr;
    }
    releaseBoot("stopped");
    dropHoldCap();
    IOService::stop(provider);
}

/* D-K42: power-off or restart. As the reference driver's NVRM and NVIDIA's nv_pci_shutdown: the card stops mastering the bus and
 * the firmware finds BAR1, BAR3 and the bridge window where it put them (the warm restarts after a K1 session of
 * 2026-12-10 stalled at shutdown, and the next boots hung or reset). The worker is waited for, as stop() does. */
void XnuNvgRM::systemWillShutdown(IOOptionBits specifier)
{
    if (!shutdownDone && pci != nullptr) {
        shutdownDone = true;
        stopping = true;
        bool idle = true;
        if (workerDone != nullptr) {  /* at most 8 s, as the reference driver's quiesce: a stuck worker must not stall the shutdown */
            uint64_t deadline;
            clock_interval_to_deadline(8, kSecondScale, &deadline);
            IOLockLock(workerDone);
            while (workerRunning &&
                   IOLockSleepDeadline(workerDone, (void *)&workerRunning, deadline, THREAD_UNINT) != THREAD_TIMED_OUT) {
            }
            idle = !workerRunning;
            IOLockUnlock(workerDone);
        }
        IOLog("XnuNvgRM: shutdown (%s)%s\n", specifier == kIOMessageSystemWillRestart ? "restart" : "power off",
              idle ? "" : ": the probe worker is still running, going on");
        nvxnu_device_shutdown(pci, idle ? device : nullptr);
    }
    IOService::systemWillShutdown(specifier);
}

/* NVGAccelerator lives in the auxiliary collection and cannot link against this kext: it asks the service for the
 * RM's entry points (include/nvg_rm_ptrs.h), as NVGFramebuffer asks NVGDisplay's nub (D-D12). Only while the GPU is
 * probed and not stopping. */
IOReturn XnuNvgRM::callPlatformFunction(const OSSymbol *functionName, bool waitForFunction, void *param1,
                                        void *param2, void *param3, void *param4)
{
    if (functionName != nullptr && functionName->isEqualTo(NVG_RM_PTRS_FUNCTION)) {
        int rc;

        if (param1 == nullptr)
            return kIOReturnBadArgument;
        if (device == nullptr || stopping)
            return kIOReturnNotReady;
        rc = nvxnu_rmt_ptrs_fill((struct nvg_rm_ptrs *)param1);
        if (rc == -NVXNU_EINVAL)
            return kIOReturnUnsupported;
        if (rc == -NVXNU_ERANGE)
            return kIOReturnBadArgument;
        return rc == 0 ? kIOReturnSuccess : kIOReturnNoMemory;
    }
    /* NVGA A8 §8.1 (include/nvxnu_rmt_new.h): an XnuNvgRMT for NVGAccelerator to attach under its carrier and start.
     * param1 task, param2 kind, param3 IOUserClient **out, param4 securityID. The reference in *out is the caller's. */
    if (functionName != nullptr && functionName->isEqualTo(NVG_RM_NEW_CLIENT_FUNCTION)) {
        IOUserClient **out = (IOUserClient **)param3;
        XnuNvgRMT *c;

        switch (nvxnu_rmt_new_decide(out, param1, (unsigned long)(uintptr_t)param2, stopping, device != nullptr)) {
        case NVXNU_RMT_NEW_BAD_ARGUMENT:
            return kIOReturnBadArgument;
        case NVXNU_RMT_NEW_NOT_READY:
            return kIOReturnNotReady;
        case NVXNU_RMT_NEW_CREATE:
            break;
        }
        *out = nullptr;
        c = OSTypeAlloc(XnuNvgRMT);
        if (c == nullptr)
            return kIOReturnNoMemory;
        if (!c->initWithTask((task_t)param1, param4, (UInt32)(uintptr_t)param2, nullptr)) {
            c->release();      /* the kind was checked above: only its lock allocation can fail here */
            return kIOReturnNoMemory;
        }
        c->setCreator(this);
        *out = c;
        return kIOReturnSuccess;
    }
    return IOService::callPlatformFunction(functionName, waitForFunction, param1, param2, param3, param4);
}

/* The kext's start and stop routines (OSBundleExecutable's kmod_info, set by the bundle build in K1). */
extern "C" kern_return_t nvxnu_kext_start(kmod_info_t *ki, void *data)
{
    const char *refusal = k1_gate_refusal();

    (void)ki;
    (void)data;
    /* K1, first physical boot (2026-12-04): with the RM started here the boot never found its root disk. The kext's
     * start routine runs while the kext system holds its lock, so any wait in rm_init_rm stops every later kext load,
     * the storage drivers included. Nothing heavy runs here any more: the module starts on the GPU service's own
     * thread (XnuNvgRM::start), where a stall costs the GPU and nothing else. */
    if (refusal != nullptr)
        IOLog("XnuNvgRM: K1 gate closed (%s)\n", refusal);
    else
        IOLog("XnuNvgRM: K1 gate open; the RM starts with the GPU service, off the boot path\n");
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
