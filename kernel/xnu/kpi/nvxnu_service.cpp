/*
 * XNU layer for NVIDIA's RM (K0f, second slice): the kext's own entry points and the IOService that matches the GPU.
 * XNU side of D-K17/D-K19: Kernel.framework and nvxnu_glue.h only, never an NVIDIA header. Compiles only on the Mac.
 *
 * Order, as Linux's module and PCI driver: the module (rm_init_rm) starts before the first device is probed; each
 * matched IOPCIDevice is probed and removed in stop(); the kext's stop routine stops the module after every device is
 * gone. Since the first K1 boot both module start and probe run on the service's own worker thread, never on the
 * kext system's lock nor on IOKit's matching thread (see nvxnu_kext_start). K1 (authorised by Isaac on 2026-12-04, separate USB boot only) adds the
 * boot-arg gate and the breadcrumbs below; 2508c38b:docs/historico/diseno/K1-primer-arranque.md.
 */
#include <IOKit/IOLib.h>
#include <IOKit/IOService.h>
#include <IOKit/pci/IOPCIDevice.h>
#include <IOKit/IOKitKeys.h>
#include <IOKit/IOPlatformExpert.h>
#include <IOKit/IODeviceTreeSupport.h>
#include <libkern/OSAtomic.h>
#include <kern/thread_call.h>
#include <mach/kmod.h>
#include <pexpert/pexpert.h>
#include "nvxnu_service.h"
#include "nvxnu_uvm_service.h"
#include "nvxnu_rmt_new.h"
#include "nvg_ddc.h"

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
/* B4, the boot guard (xnvgguard=1, set by the internal-disk installer with its bootguard job, tools/install/): NVRAM
 * xnvg-starts counts starts that did not reach a stable desktop. Each start with the gate open adds one, written through at
 * once; the job (xnvg-bootguard.sh) deletes it once WindowServer has stayed up. Two such starts in a row and the driver
 * stays inert, so the Mac comes up on the firmware's framebuffer: `sudo nvram -d xnvg-starts` (or a good boot of the
 * previous driver, which the job restores) opens it again. -xnvgoff closes the gate for one boot. Without xnvgguard=1
 * (the K1 stick) nothing is counted. The decision is taken once per boot: kext start and probe both ask.
 * xnvg-guard-on (an IOResources resource) is published when the gate is open: NVGAccelerator and NVGFramebuffer match
 * only once it exists (IOResourceMatch), so a closed gate leaves all of them inert. */
#define K1_GUARD_LIMIT 2
static volatile SInt32 k1_guard_state;   /* 0 not decided, 1 open, 2 closed */
static const char *k1_guard_refusal(void)
{
    int on = 0;
    if (PE_parse_boot_argn("-xnvgoff", &on, sizeof(on)))
        return "-xnvgoff: inert for this boot";
    if (!PE_parse_boot_argn("xnvgguard", &on, sizeof(on)) || on != 1)
        return nullptr;
    if (k1_guard_state == 0 && OSCompareAndSwap(0, 3, &k1_guard_state)) {
        unsigned n = 0;
        IORegistryEntry *options = IORegistryEntry::fromPath("/options", gIODTPlane);
        if (options != nullptr) {
            OSData *d = OSDynamicCast(OSData, options->getProperty("xnvg-starts"));
            if (d != nullptr && d->getLength() >= 1)
                n = *(const uint8_t *)d->getBytesNoCopy();
            if (n < K1_GUARD_LIMIT) {
                uint8_t v = (uint8_t)(n + 1);
                OSData *nd = OSData::withBytes(&v, 1);
                if (nd != nullptr) {
                    options->setProperty("xnvg-starts", nd);
                    options->setProperty(kIONVRAMSyncNowPropertyKey, kOSBooleanTrue);
                    nd->release();
                }
            }
            options->release();
        }
        IOLog("XnuNvgRM: boot guard: %u start(s) without a stable desktop before this one%s\n", n,
              n >= K1_GUARD_LIMIT ? ": the driver stays off (sudo nvram -d xnvg-starts)" : "");
        k1_guard_state = n >= K1_GUARD_LIMIT ? 2 : 1;
    }
    while (k1_guard_state == 3)
        IOSleep(1);
    return k1_guard_state == 2 ? "boot guard: two starts without a stable desktop (sudo nvram -d xnvg-starts)" : nullptr;
}
static const char *k1_gate_refusal(void)
{
    if (nvxnu_kpi_k1_level() < 1)
        return "xnvg absent or 0: inert";
    if (nvxnu_kpi_k1_level() > 1)
        return "xnvg above 1 is not defined yet";
    return k1_guard_refusal();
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
    {   /* audit 15-dic R3: the Xids the RM reported, without reading the log */
        unsigned long long total = 0, last_ns = 0, dropped = 0;
        unsigned int last = 0;
        nvxnu_log_xid(&total, &last, &last_ns, &dropped);
        OSDictionary *d = OSDictionary::withCapacity(4);
        if (d != nullptr) {
            OSNumber *a = OSNumber::withNumber(total, 64), *b = OSNumber::withNumber(last, 32),
                     *c = OSNumber::withNumber(last_ns, 64), *e = OSNumber::withNumber(dropped, 64);
            if (a) { d->setObject("count", a); a->release(); }
            if (b) { d->setObject("last", b); b->release(); }
            if (c) { d->setObject("last-uptime-ns", c); c->release(); }
            if (e) { d->setObject("log-lines-not-printed", e); e->release(); }
            self->setProperty("xnvg-xid", d);
            d->release();
        }
    }
    {   /* RAM audit 23-dic: how much of the wired memory is the RM's system pages, and whose */
        unsigned long long bytes = 0, peak = 0, b = 0;
        unsigned int pid = 0;
        nvxnu_vm_usage(&bytes, &peak);
        OSDictionary *d = OSDictionary::withCapacity(8);
        if (d != nullptr) {
            OSNumber *a = OSNumber::withNumber(bytes, 64), *c = OSNumber::withNumber(peak, 64);
            if (a) { d->setObject("bytes", a); a->release(); }
            if (c) { d->setObject("peak", c); c->release(); }
            for (unsigned int i = 0; nvxnu_vm_owner(i, &pid, &b); i++) {
                char key[24];
                OSNumber *n = b != 0 ? OSNumber::withNumber(b, 64) : nullptr;
                if (n == nullptr)
                    continue;
                snprintf(key, sizeof(key), "pid-%u", pid);
                d->setObject(key, n);
                n->release();
            }
            self->setProperty("xnvg-sysmem", d);
            d->release();
        }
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
    /* R7: the firmware leaves bus mastering on for the card it used as console. Off until the probe (nvxnu_device.c,
     * as nv_pci_probe's pci_set_master) turns it on: nothing the card might still write reaches memory the kernel
     * is handing out meanwhile. */
    (void)d->setBusMasterEnable(false);
    k1_service = this;
    setProperty("xnvg-level", (unsigned long long)nvxnu_kpi_k1_level(), 32);
    snapshotBootScreen();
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
    aspmApply();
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
    aspmUndo();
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

/* The firmware's console (GOP) picture, read once from this card's window before the RM boots the GPU and the
 * display engine is reprogrammed. Only a 32-bit console that lies inside one of this function's BARs is read, so
 * another GPU's console is never touched. Opt-in: nvgbootshot=1. */
void XnuNvgRM::snapshotBootScreen()
{
    int on = 0;   /* opt-in (nvgbootshot=1) until a K1 boots with it: the 0647 K1 with it on did not boot */
    if (!PE_parse_boot_argn("nvgbootshot", &on, sizeof on) || on != 1) return;
    PE_Video v;
    bzero(&v, sizeof v);
    if (getPlatform() == nullptr || getPlatform()->getConsoleInfo(&v) != kIOReturnSuccess || v.v_baseAddr == 0 ||
        v.v_depth != 32 || v.v_width == 0 || v.v_height == 0 || v.v_rowBytes < v.v_width * 4) {
        IOLog("XnuNvgRM: boot screen: no 32-bit console to keep\n");
        return;
    }
    const UInt64 phys = (UInt64)v.v_baseAddr & ~3ull, bytes = (UInt64)v.v_rowBytes * v.v_height;
    if (bytes > (64ull << 20)) return;
    bool ours = false;
    for (IOItemCount i = 0; i < pci->getDeviceMemoryCount() && !ours; i++) {
        IODeviceMemory *m = pci->getDeviceMemoryWithIndex(i);
        const UInt64 b = m ? (UInt64)m->getPhysicalAddress() : 0, l = m ? (UInt64)m->getLength() : 0;
        ours = l && phys >= b && phys + bytes <= b + l;
    }
    if (!ours) {
        IOLog("XnuNvgRM: boot screen: the console is not in this card's windows, not read\n");
        return;
    }
    IOMemoryDescriptor *src = IOMemoryDescriptor::withPhysicalAddress((IOPhysicalAddress)phys, (IOByteCount)bytes, kIODirectionIn);   /* physical: with a task the address would be taken as virtual (0647 did not boot) */
    IOMemoryMap *map = src ? src->map(kIOMapInhibitCache) : nullptr;
    IOBufferMemoryDescriptor *dst = IOBufferMemoryDescriptor::inTaskWithOptions(kernel_task, kIODirectionInOut, bytes, page_size);
    if (map != nullptr && dst != nullptr) {
        const volatile UInt64 *in = (const volatile UInt64 *)map->getVirtualAddress();
        UInt64 *out = (UInt64 *)dst->getBytesNoCopy();
        for (UInt64 i = 0; i < bytes / 8; i++)
            out[i] = in[i];
        bootShot = dst;
        dst = nullptr;
        bootW = (UInt32)v.v_width; bootH = (UInt32)v.v_height; bootPitch = (UInt32)v.v_rowBytes;
        IOLog("XnuNvgRM: boot screen: kept %ux%u (pitch %u) for the first scanout\n", bootW, bootH, bootPitch);
    }
    if (map) map->release();
    if (src) src->release();
    if (dst) dst->release();
}

/* ASPM L1 (nvgaspm=1; off by default, as in the reference driver, where it is also asked for by a boot-arg). The
 * plan is nvxnu_aspm_plan (capabilities of both ends, L1 exit latency against what the card accepts). As the PCIe
 * base specification asks (5.4.1.3, ASPM "should be enabled in the upstream component first, and disabled in the
 * downstream component first"), the upstream port is written first, then every function of the card (the GPU and its
 * HDMI audio share the link and must agree). Undone in reverse order at stop and at shutdown. */
void XnuNvgRM::aspmApply()
{
    int on = 1;   /* validated in K1 (since 14-dic): L1 by default, nvgaspm=0 leaves the firmware's setting */
    if (PE_parse_boot_argn("nvgaspm", &on, sizeof on) && on == 0) {
        setProperty("xnvg-aspm", "as the firmware set it (nvgaspm=0)");
        return;
    }
    IOPCIDevice *up = OSDynamicCast(IOPCIDevice, (IOService *)nvxnu_kpi_pci_upstream_bridge(pci));
    UInt8 upCap = 0, epCap = 0;
    struct nvxnu_aspm_end ep = {}, upe = {};
    uint32_t epCtl = 0, upCtl = 0;

    if (up != nullptr && up->findPCICapability(0x10, &upCap) != 0 && upCap != 0) {
        upe.present = 1;
        upe.devcap = up->configRead32((IOByteCount)(upCap + 0x04));
        upe.lnkcap = up->configRead32((IOByteCount)(upCap + 0x0c));
        upe.lnkctl = up->configRead16((IOByteCount)(upCap + 0x10));
    }
    if (pci->findPCICapability(0x10, &epCap) != 0 && epCap != 0) {
        ep.present = 1;
        ep.devcap = pci->configRead32((IOByteCount)(epCap + 0x04));
        ep.lnkcap = pci->configRead32((IOByteCount)(epCap + 0x0c));
        ep.lnkctl = pci->configRead16((IOByteCount)(epCap + 0x10));
    }
    enum nvxnu_aspm_why why = nvxnu_aspm_plan(&ep, &upe, &epCtl, &upCtl);
    if (why != NVXNU_ASPM_ENABLE) {
        IOLog("XnuNvgRM: ASPM L1 not changed: %s\n", nvxnu_aspm_why_text(why));
        setProperty("xnvg-aspm", nvxnu_aspm_why_text(why));
        return;
    }
    aspmDev[0] = up; aspmCap[0] = upCap; aspmOld[0] = (UInt16)upe.lnkctl; aspmCount = 1;
    up->configWrite16((IOByteCount)(upCap + 0x10), (UInt16)upCtl);
    /* every function of the card: the children of the bridge driver the GPU hangs from */
    IORegistryEntry *parent = pci->getParentEntry(gIOServicePlane);
    OSIterator *it = parent != nullptr ? parent->getChildIterator(gIOServicePlane) : nullptr;
    if (it != nullptr) {
        while (OSObject *o = it->getNextObject()) {
            IOPCIDevice *f = OSDynamicCast(IOPCIDevice, o);
            UInt8 c = 0;
            if (f == nullptr || f->getBusNumber() != pci->getBusNumber() || f->getDeviceNumber() != pci->getDeviceNumber() ||
                aspmCount >= kAspmMax || f->findPCICapability(0x10, &c) == 0 || c == 0)
                continue;
            UInt16 old = f->configRead16((IOByteCount)(c + 0x10));
            aspmDev[aspmCount] = f; aspmCap[aspmCount] = c; aspmOld[aspmCount] = old; aspmCount++;
            f->retain();
            f->configWrite16((IOByteCount)(c + 0x10), (UInt16)(old | 2u));
        }
        it->release();
    }
    up->retain();
    IOLog("XnuNvgRM: ASPM L1 on (upstream port and %u function(s) of the card)\n", aspmCount - 1);
    setProperty("xnvg-aspm", "L1 on (nvgaspm=1)");
}

void XnuNvgRM::aspmUndo()
{
    while (aspmCount > 0) {  /* the card's functions first, the upstream port (index 0) last */
        unsigned i = --aspmCount;
        aspmDev[i]->configWrite16((IOByteCount)(aspmCap[i] + 0x10), aspmOld[i]);
        aspmDev[i]->release();
        aspmDev[i] = nullptr;
    }
}

/* System sleep, as the reference driver's NVRM and Linux's PCI power hooks: two states, off = RM standby with every
 * VRAM allocation kept (nvxnu_device_suspend), on = the wake (nvxnu_device_resume). Without this driver in the power
 * tree the slot loses power under a GPU nobody saved, and the desktop never comes back from sleep. xnvgpm=0 keeps the
 * driver out of the tree (and the RM's VRAM preservation off). */
void XnuNvgRM::joinPower()
{
    static IOPMPowerState states[2] = {
        { kIOPMPowerStateVersion1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
        { kIOPMPowerStateVersion1, kIOPMPowerOn | kIOPMDeviceUsable, kIOPMPowerOn, kIOPMPowerOn, 0, 0, 0, 0, 0, 0, 0, 0 },
    };
    if (pmJoined || !nvxnu_kpi_pm_enabled()) {
        setProperty("xnvg-pm", "off (xnvgpm=0)");
        return;
    }
    PMinit();
    pci->joinPMtree(this);
    if (registerPowerDriver(this, states, 2) != kIOReturnSuccess) {
        PMstop();
        setProperty("xnvg-pm", "refused by the power manager");
        return;
    }
    changePowerStateTo(1);
    pmJoined = true;
    setProperty("xnvg-pm", "running");
    IOLog("XnuNvgRM: power management on: sleep = RM standby (VRAM kept), wake = RM resume\n");
}

/* Same values in NVGDisplay and NVGFramebuffer: before the standby the framebuffers go dark, after the resume they
 * light again (argument 1, or 0 when the GPU is lost). */
#define kNVGMessageGPUWillSleep iokit_vendor_specific_msg(0x4e01)
#define kNVGMessageGPUDidWake   iokit_vendor_specific_msg(0x4e02)

IOReturn XnuNvgRM::setPowerState(unsigned long ordinal, IOService *)
{
    if (device == nullptr || stopping)
        return kIOPMAckImplied;
    if (ordinal == 0 && !asleep) {
        asleep = true;
        setProperty("xnvg-pm", "suspending");
        messageClients(kNVGMessageGPUWillSleep, nullptr);
        int rc = nvxnu_device_suspend(device);
        setProperty("xnvg-pm", rc == 0 ? "suspended" : "suspended (standby failed)");
    } else if (ordinal != 0 && asleep) {
        asleep = false;
        {   /* the CPUs come back with the firmware's page attribute table: entry 6 to WC again (nvgpatwc=1) */
            unsigned long long found = 0, now = 0;
            int changed = 0;
            (void)nvxnu_kpi_pat(&found, &now, &changed);
        }
        int rc = nvxnu_device_resume(device);
        setProperty("xnvg-pm", rc == 0 ? "running" : "lost (resume failed)");
        messageClients(kNVGMessageGPUDidWake, (void *)(uintptr_t)(rc == 0 ? 1 : 0));
    }
    return kIOPMAckImplied;
}

/* D-K43, as the reference driver's NVRM boot hold: the service stays busy from start until the worker ends, so WindowServer's
 * IOKitWaitQuiet returns only once the RM has the GPU (BAR1 moved and settled, RM initialised) and never builds its
 * GPU while the card is being moved underneath it. A cap (xnvgholdcap=<s>, 20..600, default 70: Turing settles for 10 s) lets go of a stuck
 * worker; xnvghold=0 turns the hold off. Released once, whichever comes first. */
void XnuNvgRM::holdBoot()
{
    int off = 1;
    if (PE_parse_boot_argn("xnvghold", &off, sizeof off) && off == 0)
        return;
    unsigned cap = 70;
    if (PE_parse_boot_argn("xnvgholdcap", &cap, sizeof cap) && (cap < 20 || cap > 600))
        cap = 70;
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
    self->joinPower();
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
    if (bootShot != nullptr) {
        bootShot->release();
        bootShot = nullptr;
    }
    if (workerDone != nullptr) {
        IOLockLock(workerDone);
        while (workerRunning)
            IOLockSleep(workerDone, (void *)&workerRunning, THREAD_UNINT);
        IOLockUnlock(workerDone);
    }
    if (pmJoined) {
        PMstop();
        pmJoined = false;
    }
    nvxnu_uvm_withdraw(this);  /* K-UVM: UVM lets go of the GPU before the RM removes it */
    if (device != nullptr) {
        nvxnu_device_remove(device);  /* waits for the last RMT connection to close */
        device = nullptr;
    }
    if (k1_service == this)
        k1_service = nullptr;
    aspmUndo();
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
        aspmUndo();  /* the firmware finds the link as it left it */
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
    /* NVGFramebuffer's first scanout: param1 void **picture, param2 UInt32 dims[3] (width, height, pitch) */
    if (functionName != nullptr && functionName->isEqualTo("nvgBootScreen")) {
        if (param1 == nullptr || param2 == nullptr)
            return kIOReturnBadArgument;
        if (bootShot == nullptr)
            return kIOReturnNotFound;
        *(void **)param1 = bootShot->getBytesNoCopy();
        ((UInt32 *)param2)[0] = bootW; ((UInt32 *)param2)[1] = bootH; ((UInt32 *)param2)[2] = bootPitch;
        return kIOReturnSuccess;
    }
    if (functionName != nullptr && functionName->isEqualTo("nvgBootScreenDone")) {
        if (bootShot != nullptr) {
            bootShot->release();
            bootShot = nullptr;
        }
        return kIOReturnSuccess;
    }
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
    /* DDC/CI for NVGFramebuffer (include/nvg_ddc.h, audit PB13): param1 struct nvg_ddc_req *. The RM does the
     * transfer; its status comes back in req->status. */
    if (functionName != nullptr && functionName->isEqualTo(NVG_DDC_FUNCTION)) {
        if (param1 == nullptr)
            return kIOReturnBadArgument;
        if (device == nullptr || stopping)
            return kIOReturnNotReady;
        return nvxnu_ddc_transfer((struct nvg_ddc_req *)param1) == 0 ? kIOReturnSuccess : kIOReturnIOError;
    }
    /* NVGA A8 §8.1 (include/nvxnu_rmt_new.h): an XnuNvgRMT, or UVM's XnuNvgUVMC, for NVGAccelerator to attach under its
     * carrier and start.
     * param1 task, param2 kind, param3 IOUserClient **out, param4 securityID. The reference in *out is the caller's. */
    if (functionName != nullptr && functionName->isEqualTo(NVG_RM_NEW_CLIENT_FUNCTION)) {
        IOUserClient **out = (IOUserClient **)param3;
        XnuNvgRMT *c;

        switch (nvxnu_rmt_new_decide(out, param1, (unsigned long)(uintptr_t)param2, stopping, device != nullptr)) {
        case NVXNU_RMT_NEW_BAD_ARGUMENT:
            return kIOReturnBadArgument;
        case NVXNU_RMT_NEW_NOT_READY:
            return kIOReturnNotReady;
        case NVXNU_RMT_NEW_CREATE_UVM:
            return nvxnu_uvm_new_client(this, (task_t)param1, param4, out);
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
    else {
        IOLog("XnuNvgRM: K1 gate open; the RM starts with the GPU service, off the boot path\n");
        IOService::publishResource("xnvg-guard-on");   /* NVGAccelerator and NVGFramebuffer wait for it (B4) */
    }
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
