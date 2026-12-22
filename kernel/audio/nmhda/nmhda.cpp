// NMHDA: HDMI and DisplayPort audio from NVIDIA cards.
//
// NMHDA adds NVIDIA HD Audio device IDs to AppleHDAController's table. When
// AppleALC applies its shared Intel device-ID spoof, AppleHDA's native
// HwFactoryPrefixTranslation restores the NVIDIA ID before codec probing.
//
// Copyright (c) 2026 NullMoth Systems. SPDX-License-Identifier: GPL-3.0-only
// Modified 2026-12-21 (TheFormidable, xnu-nvg): inert at boot. NVIDIA audio functions are refused and not rematched
// until root writes `sysctl debug.nmhda_on=1` with the desktop up (a boot with NMHDA active stayed black).
// Modified 2026-12-22: activation in four steps (debug.nmhda_on=1..4), one per write, each step written to NVRAM
// ("nmhda-crumb") before and after, because activating everything at once hung the machine and left nothing behind.
// Modified 2026-12-22: the NVIDIA function uses the legacy interrupt line, not MSI.

// Lilu's bundled headers trigger these warnings; NMHDA source remains checked.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wsign-conversion"
#pragma clang diagnostic ignored "-Wshadow"
#include <Headers/plugin_start.hpp>
#include <Headers/kern_api.hpp>
#include <Headers/kern_util.hpp>
#pragma clang diagnostic pop
#include <IOKit/IOService.h>
#include <IOKit/IOLib.h>
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Woverloaded-virtual"
#include <IOKit/pci/IOPCIDevice.h>
#pragma clang diagnostic pop
#include <IOKit/IONVRAM.h>
#include <libkern/c++/OSBoolean.h>
#include <libkern/c++/OSData.h>
#include <libkern/c++/OSArray.h>
#include <libkern/c++/OSNumber.h>
#include <mach/kmod.h>
#include <stdarg.h>
#include <sys/sysctl.h>

#include "nmhda_topology.inc"
#include "nmhda_volume.h"

static const char *kHdaPath[] {
    "/System/Library/Extensions/AppleHDA.kext/Contents/PlugIns/AppleHDAController.kext/Contents/MacOS/AppleHDAController"
};
static KernelPatcher::KextInfo kHda { "com.apple.driver.AppleHDAController", kHdaPath, arrsize(kHdaPath), {true}, {},
                                       KernelPatcher::KextInfo::Unloaded };

// Volume and mute for display audio (nmhdavol=1): AppleHDA's engine class and IOAudioFamily's control constructors.
static const char *kAppleHdaPath[] { "/System/Library/Extensions/AppleHDA.kext/Contents/MacOS/AppleHDA" };
static KernelPatcher::KextInfo kAppleHda { "com.apple.driver.AppleHDA", kAppleHdaPath, arrsize(kAppleHdaPath), {true}, {},
                                            KernelPatcher::KextInfo::Unloaded };
static const char *kAudioFamilyPath[] { "/System/Library/Extensions/IOAudioFamily.kext/Contents/MacOS/IOAudioFamily" };
static KernelPatcher::KextInfo kAudioFamily { "com.apple.iokit.IOAudioFamily", kAudioFamilyPath, arrsize(kAudioFamilyPath),
                                               {true}, {}, KernelPatcher::KextInfo::Unloaded };
static bool gClipRouted;
static NMHDAVolumeApi gVolumeApi;
static mach_vm_address_t orgClipOutputSamples;

// Kepler entries replaced in this order, one per NVIDIA audio function found.
static const uint16_t kKepler[] { 0x0E0A, 0x0E0B, 0x0E1B, 0x0E1A, 0x0E08 };

static uint32_t readU32(IORegistryEntry *e, const char *key) {
    auto d = OSDynamicCast(OSData, e->getProperty(key));
    if (!d || d->getLength() < 2) return 0xFFFFFFFF;
    uint32_t v = 0;
    memcpy(&v, d->getBytesNoCopy(), d->getLength() < 4 ? d->getLength() : 4);
    return v;
}

// NVIDIA audio functions: vendor 0x10DE, class code 0x0403xx (HD Audio). At most arrsize(kKepler) are returned.
static size_t nvidiaAudioIds(uint16_t *ids, size_t max) {
    size_t n = 0;
    OSDictionary *match = IOService::serviceMatching("IOPCIDevice");
    if (!match) return 0;
    OSIterator *it = IOService::getMatchingServices(match);
    match->release();
    if (!it) return 0;
    while (auto o = it->getNextObject()) {
        auto pci = OSDynamicCast(IOPCIDevice, o);
        if (!pci) continue;
        if ((readU32(pci, "vendor-id") & 0xFFFF) != 0x10DE) continue;
        if ((readU32(pci, "class-code") & 0xFFFF00) != 0x040300) continue;
        uint16_t dev = (uint16_t)(readU32(pci, "device-id") & 0xFFFF);
        bool seen = false;
        for (size_t i = 0; i < n; i++) seen |= ids[i] == dev;
        if (!seen && n < max) ids[n++] = dev;
    }
    it->release();
    return n;
}

// Lilu keeps its log in its own buffer, so the outcome is also kept in a read-only sysctl, debug.nmhda (the newest
// lines, oldest first), which Send logs and a user can read at any time after boot.
static char gReport[512];
SYSCTL_STRING(_debug, OID_AUTO, nmhda, CTLFLAG_RD | CTLFLAG_KERN, gReport, sizeof(gReport), "NVIDIA HD Audio table patch");
static void report(const char *, const char *fmt, ...) {
    char line[160]; va_list ap; va_start(ap, fmt); vsnprintf(line, sizeof line, fmt, ap); va_end(ap);
    SYSLOG("nmhda", "%s", line);
    size_t used = strlen(gReport), need = strlen(line) + 2;
    if (used + need > sizeof(gReport)) { gReport[0] = 0; used = 0; }   // keep the newest lines
    snprintf(gReport + used, sizeof(gReport) - used, "%s%s", used ? " | " : "", line);
}

// probe/start results for NVIDIA audio functions, so a refusal says which step refused
static mach_vm_address_t orgProbe, orgStart;
static bool isNvidiaAudio(IOService *p) {
    auto pci = OSDynamicCast(IOPCIDevice, p);
    return pci && (readU32(pci, "vendor-id") & 0xFFFF) == 0x10DE && (readU32(pci, "class-code") & 0xFFFF00) == 0x040300;
}
static bool setNumber(OSDictionary *dict, const char *key, uint32_t value) {
    auto number = OSNumber::withNumber(value, 32);
    if (!number) return false;
    bool ok = dict->setObject(key, number);
    number->release();
    return ok;
}
static uint32_t numberValue(OSDictionary *dict, const char *key) {
    auto number = OSDynamicCast(OSNumber, dict->getObject(key));
    return number ? number->unsigned32BitValue() : 0xFFFFFFFF;
}
static bool restoreNvidiaDeviceId(IOService *self, IOService *provider) {
    uint32_t layout = readU32(provider, "layout-id");
    uint32_t device = readU32(provider, "device-id");
    // Without a layout, the native translation key cannot be built; keep the normal probe path.
    if (layout == 0xFFFFFFFF) return true;
    if (device == 0xFFFFFFFF) return false;
    auto existing = OSDynamicCast(OSArray, self->getProperty("HwFactoryPrefixTranslation"));
    if (existing) {
        for (unsigned i = 0; i < existing->getCount(); i++) {
            auto entry = OSDynamicCast(OSDictionary, existing->getObject(i));
            if (entry && numberValue(entry, "LayoutID") == layout && numberValue(entry, "VID") == 0x10DE &&
                numberValue(entry, "SourceDID") == 0x9D70 && numberValue(entry, "StandInDID") == (device & 0xFFFF))
                return true;
        }
    }
    auto entries = existing ? OSArray::withArray(existing) : OSArray::withCapacity(1);
    auto entry = OSDictionary::withCapacity(4);
    bool ok = entries && entry && setNumber(entry, "LayoutID", layout) &&
        setNumber(entry, "VID", 0x10DE) && setNumber(entry, "SourceDID", 0x9D70) &&
        setNumber(entry, "StandInDID", device & 0xFFFF) && entries->setObject(entry) &&
        self->setProperty("HwFactoryPrefixTranslation", entries);
    if (entry) entry->release();
    if (entries) entries->release();
    return ok;
}
// Steps, each one reached by one write of debug.nmhda_on and never skipped. Nothing here goes back: a reboot does.
//   1  AppleHDAController probes the NVIDIA function and is then refused (table patch and probe only)
//   2  the controller starts; the codec link stays down
//   3  the graphics link is announced; the codec appears
//   4  the topology service is published for NVGFramebuffer
enum { kStepOff = 0, kStepProbe = 1, kStepStart = 2, kStepLink = 3, kStepTopology = 4 };
static int gStep;               // 0 through boot; only the sysctl writes it
static bool gReady;             // probe/start wrapped and the table accepts the NVIDIA function
static IOService *gController;  // the started NVIDIA controller, retained

// The last step reached survives a hang: NVRAM is synced at once. Never written before the first write of the sysctl.
static void crumb(const char *text) {
    report("step", "%s", text);
    auto options = IORegistryEntry::fromPath("/options", gIODTPlane);
    if (!options) return;
    auto data = OSData::withBytes(text, (unsigned)strlen(text));
    if (data) {
        options->setProperty("nmhda-crumb", data);
        options->setProperty(kIONVRAMSyncNowPropertyKey, kOSBooleanTrue);
        data->release();
    }
    options->release();
}
static IOService *wrapProbe(IOService *self, IOService *provider, SInt32 *score) {
    if (!isNvidiaAudio(provider)) return FunctionCast(wrapProbe, orgProbe)(self, provider, score);
    if (gStep == kStepOff) {
        report("probe", "probe %s held until debug.nmhda_on=1", provider->getName());
        return nullptr;
    }
    if (!restoreNvidiaDeviceId(self, provider)) {
        report("probe", "cannot prepare NVIDIA native device-id translation");
        return nullptr;
    }
    crumb("1 probe: antes");
    auto r = FunctionCast(wrapProbe, orgProbe)(self, provider, score);
    crumb(r ? "1 probe: aceptado" : "1 probe: rechazado por AppleHDAController");
    return gStep >= kStepStart ? r : nullptr;
}
// NVIDIA HD Audio does not snoop the CPU caches until these config bits are set; Linux sets them on every NVIDIA
// controller (sound/pci/hda, NVIDIA_HDA_TRANSREG_ADDR / _ISTRM_COH / _OSTRM_COH). Without them the CORB/RIRB the
// controller reads over DMA may be stale. Returns the three bytes as they were, high to low: 0x4e, 0x4d, 0x4c.
static uint32_t enableSnoop(IOPCIDevice *pci) {
    const uint8_t trans = pci->configRead8(0x4e), in = pci->configRead8(0x4d), out = pci->configRead8(0x4c);
    pci->configWrite8(0x4e, (uint8_t)(trans | 0x0f));
    pci->configWrite8(0x4d, (uint8_t)(in | 0x01));
    pci->configWrite8(0x4c, (uint8_t)(out | 0x01));
    return (uint32_t)trans << 16 | (uint32_t)in << 8 | out;
}

// NVIDIA audio must run on the legacy line (Linux: AZX_DCAPS_NO_MSI). With MSI the machine hung on 22-dic with
// "Local APIC error, ESR: 8". onHdaLoaded makes the controller use interrupt source 0; this refuses to start unless
// source 0 really is a line interrupt. It also notes in NVRAM what the function looked like just before the start.
static bool prepareStart(IOPCIDevice *pci) {
    if (!pci) return false;
    int type0 = -1, type1 = -1;
    const bool line0 = pci->getInterruptType(0, &type0) == kIOReturnSuccess && !(type0 & kIOInterruptTypePCIMessaged);
    if (pci->getInterruptType(1, &type1) != kIOReturnSuccess) type1 = -1;
    uint8_t pm = 0, msi = 0;
    const uint16_t pmcsr = pci->findPCICapability(0x01, &pm) ? pci->configRead16((uint8_t)(pm + 4)) : 0xFFFF;
    uint16_t control = 0xFFFF, data = 0;
    uint32_t low = 0, high = 0;
    if (pci->findPCICapability(0x05, &msi)) {
        control = pci->configRead16((uint8_t)(msi + 2));
        low = pci->configRead32((uint8_t)(msi + 4));
        const bool wide = control & 0x80;
        if (wide) high = pci->configRead32((uint8_t)(msi + 8));
        data = pci->configRead16((uint8_t)(msi + (wide ? 12 : 8)));
    }
    if (line0) pci->configWrite16(0x04, (uint16_t)(pci->configRead16(0x04) & ~0x0400));  // INTx enabled
    const uint16_t command = pci->configRead16(0x04);
    const uint32_t bar0 = pci->configRead32(0x10);
    const uint8_t line = pci->configRead8(0x3c);
    const uint32_t snoop = enableSnoop(pci);
    char text[192];
    snprintf(text, sizeof text, "2 start: %s cmd=%04x pm=%04x bar0=%08x irq=%u snoop=%06x int0=%x int1=%x msi=%04x:%08x%08x/%04x",
             line0 ? "antes INTx" : "sin INTx, no se arranca", command, pmcsr, bar0, line, snoop,
             (unsigned)type0, (unsigned)type1, control, high, low, data);
    crumb(text);
    return line0;
}

static bool wrapStart(IOService *self, IOService *provider) {
    if (!isNvidiaAudio(provider)) return FunctionCast(wrapStart, orgStart)(self, provider);
    if (!prepareStart(OSDynamicCast(IOPCIDevice, provider))) return false;
    bool r = FunctionCast(wrapStart, orgStart)(self, provider);
    crumb(r ? "2 start: ok" : "2 start: fallo");
    if (r && !gController) { self->retain(); gController = self; }
    return r;
}

// On a GPU audio link (hda-gfx) the controller keeps the codec link down until the GPU's audio driver announces itself
// with iokit_vendor_specific_msg(0) (0xE3FF8000, sender = that driver); AppleGFXHDA does this for AMD and Intel, and
// nothing does it for NVIDIA. The GPU function (function 0 of the same slot) stands in as the sender.
static IOReturn announceLink(IOService *controller) {
    IOService *gpu = nullptr;
    auto provider = controller->getProvider();
    if (auto parent = provider ? provider->getParentEntry(gIOServicePlane) : nullptr)
        if (auto it = parent->getChildIterator(gIOServicePlane)) {
            while (auto o = it->getNextObject()) {
                auto pci = OSDynamicCast(IOPCIDevice, o);
                if (pci && (readU32(pci, "vendor-id") & 0xFFFF) == 0x10DE && (readU32(pci, "class-code") & 0xFF0000) == 0x030000) { gpu = pci; break; }
            }
            it->release();
        }
    crumb("3 anuncio: antes");
    IOReturn m = gpu ? controller->message(0xE3FF8000, gpu, nullptr) : kIOReturnNotFound;
    crumb("3 anuncio: hecho");
    report("link", "graphics link announce via %s -> 0x%x", gpu ? gpu->getName() : "(no GPU found)", m);
    return m;
}

static void rematchNvidiaAudio() {
    OSDictionary *match = IOService::serviceMatching("IOPCIDevice");
    if (!match) return;
    OSIterator *it = IOService::getMatchingServices(match);
    match->release();
    if (!it) return;
    size_t n = 0;
    while (auto o = it->getNextObject()) {
        auto pci = OSDynamicCast(IOPCIDevice, o);
        if (!pci || (readU32(pci, "vendor-id") & 0xFFFF) != 0x10DE || (readU32(pci, "class-code") & 0xFFFF00) != 0x040300) continue;
        pci->registerService(kIOServiceAsynchronous);
        n++;
    }
    it->release();
    report("nmhda-rematch", "matching restarted on %lu NVIDIA audio function(s)", (unsigned long)n);
}

static int sysctlEnable SYSCTL_HANDLER_ARGS {
    int value = gStep;
    int err = sysctl_handle_int(oidp, &value, 0, req);
    if (err || !req->newptr) return err;
    // one step per write; the same step again only repeats a start that did not happen
    const bool retry = value == gStep && value == kStepStart && !gController;
    if (!retry && (value != gStep + 1 || value > kStepTopology)) return EINVAL;
    if (!gReady) return ENXIO;                          // hooks not in place, see debug.nmhda
    if (value > kStepStart && !gController) return EAGAIN;  // step 2 has not started a controller yet
    gStep = value;
    if (value <= kStepStart) {
        rematchNvidiaAudio();
    } else if (value == kStepLink) {
        announceLink(gController);
    } else {
        crumb("4 topologia: antes");
        startTopologyService(gController);
        crumb("4 topologia: publicada");
    }
    return 0;
}
SYSCTL_PROC(_debug, OID_AUTO, nmhda_on, CTLTYPE_INT | CTLFLAG_RW | CTLFLAG_KERN, nullptr, 0, sysctlEnable, "I",
            "write 1, 2, 3, 4 in turn (root) to attach NVIDIA HDMI/DP audio step by step");

static void onHdaLoaded(void *, KernelPatcher &patcher, size_t index, mach_vm_address_t address, size_t size) {
    if (orgProbe) return;
    auto probe = patcher.solveSymbol(index, "__ZN18AppleHDAController5probeEP9IOServicePi", address, size);
    patcher.clearError();
    if (!probe) {
        report("nmhda-controller", "could not find AppleHDAController probe in runtime image %lu", (unsigned long)index);
        return;
    }
    report("nmhda-controller", "AppleHDAController runtime image %lu (registered %lu)",
           (unsigned long)index, (unsigned long)kHda.loadIndex);
    kHda.loadIndex = index;
    KernelPatcher::RouteRequest routes[] {
        { "__ZN18AppleHDAController5probeEP9IOServicePi", wrapProbe, orgProbe },
        { "__ZN18AppleHDAController5startEP9IOService", wrapStart, orgStart },
    };
    if (!patcher.routeMultiple(index, routes, arrsize(routes))) {
        report("route", "could not wrap probe/start (patcher error %d)", patcher.getError());
        patcher.clearError();
        return;
    }
    patcher.clearError();
    uint16_t ids[arrsize(kKepler)] {};
    size_t n = nvidiaAudioIds(ids, arrsize(ids));
    if (n == 0) { report("nmhda-result", "no NVIDIA HD Audio function found - nothing to do"); return; }
    for (size_t i = 0; i < n; i++) {
        bool kepler = false;
        for (auto k : kKepler) kepler |= ids[i] == k;
        const uint16_t old = kepler ? ids[i] : kKepler[i];
        // entry prefix: vendor (LE), device (LE), flags 0x00000001 as the Kepler entries carry, then the interrupt source
        // index the controller registers: 1 (MSI) in those entries, 0 (the legacy line) after this patch.
        const uint8_t find[10] { 0xDE, 0x10, (uint8_t)(old & 0xFF), (uint8_t)(old >> 8), 0x01, 0x00, 0x00, 0x00, 0x01, 0x00 };
        const uint8_t repl[10] { 0xDE, 0x10, (uint8_t)(ids[i] & 0xFF), (uint8_t)(ids[i] >> 8), 0x01, 0x00, 0x00, 0x00, 0x00, 0x00 };
        KernelPatcher::LookupPatch p { &kHda, find, repl, sizeof(find), 1 };
        patcher.clearError();
        patcher.applyLookupPatch(&p);
        if (patcher.getError() == KernelPatcher::Error::NoError) {
            report("nmhda-result", "HD Audio table: 10DE:%04X now accepted on INTx (entry of 10DE:%04X)", ids[i], old);
            gReady = true;
        } else
            report("nmhda-result", "HD Audio table: could not add 10DE:%04X (patcher error %d)", ids[i], patcher.getError());
    }
    // AppleHDAController is usually loaded before Lilu reaches it, so the NVIDIA function is not probed again by itself:
    // debug.nmhda_on runs matching again once the desktop is up.
}

static const char *topologyFamilyPaths[] = {
    "/System/Library/Extensions/AppleHDA.kext/Contents/PlugIns/IOHDAFamily.kext/Contents/MacOS/IOHDAFamily"
};
static KernelPatcher::KextInfo topologyFamily {
    "com.apple.iokit.IOHDAFamily", topologyFamilyPaths, 1, {true}, {}, KernelPatcher::KextInfo::Unloaded
};
static void topologyFamilyLoaded(void *, KernelPatcher &patcher, size_t index,
                                 mach_vm_address_t address, size_t size) {
    // Lilu broadcasts all requested images; a later unrelated image must not erase this entry.
    if (gTopologyVerb) return;
    auto execute = patcher.solveSymbol(index,
        "__ZN16IOHDACodecDevice11executeVerbEtttPjb", address, size);
    patcher.clearError();
    if (!execute) return;
    gTopologyVerb = reinterpret_cast<NMHDAExecuteVerb>(execute);
    report("topology-verb", "topology GET ready in runtime image %lu (registered %lu)",
           (unsigned long)index, (unsigned long)topologyFamily.loadIndex);
}
// AppleHDAEngine::clipOutputSamples is IOAudioEngine's public virtual: it converts the mixed samples into the engine's
// ring. After it returns, a display sink's window of the ring is scaled by the volume and mute set in Sound settings.
static IOReturn wrapClipOutputSamples(void *self, const void *mixBuf, void *sampleBuf, uint32_t firstFrame,
                                      uint32_t numFrames, const void *format, void *stream) {
    IOReturn r = FunctionCast(wrapClipOutputSamples, orgClipOutputSamples)(self, mixBuf, sampleBuf, firstFrame, numFrames,
                                                                         format, stream);
    if (r == kIOReturnSuccess)
        nmhdaVolumeClip(self, sampleBuf, firstFrame, numFrames, format);
    return r;
}
static void startVolumeWhenReady() {
    // controls are added only once the samples can be scaled, and only when both constructors were found
    if (gClipRouted && gVolumeApi.createVolumeControl && gVolumeApi.createMuteControl)
        report("vol", nmhdaVolumeStart(gVolumeApi, report) ? "watching for display audio engines" : "could not start");
}
static void onAppleHdaLoaded(void *, KernelPatcher &patcher, size_t index, mach_vm_address_t address, size_t size) {
    if (gClipRouted) return;
    if (!patcher.solveSymbol(index, "__ZN14AppleHDAEngine17clipOutputSamplesEPKvPvjjPK20_IOAudioStreamFormatP13IOAudioStream",
                             address, size)) { patcher.clearError(); return; }
    KernelPatcher::RouteRequest route { "__ZN14AppleHDAEngine17clipOutputSamplesEPKvPvjjPK20_IOAudioStreamFormatP13IOAudioStream",
                                         wrapClipOutputSamples, orgClipOutputSamples };
    gClipRouted = patcher.routeMultiple(index, &route, 1);
    patcher.clearError();
    report("vol", gClipRouted ? "sample hook installed" : "could not hook clipOutputSamples");
    startVolumeWhenReady();
}
static void onAudioFamilyLoaded(void *, KernelPatcher &patcher, size_t index, mach_vm_address_t address, size_t size) {
    if (gVolumeApi.createVolumeControl) return;
    auto vol = patcher.solveSymbol(index, "__ZN19IOAudioLevelControl19createVolumeControlEiiiiijPKcjj", address, size);
    patcher.clearError();
    auto mute = patcher.solveSymbol(index, "__ZN19IOAudioToggleControl17createMuteControlEbjPKcjj", address, size);
    patcher.clearError();
    if (!vol || !mute) return;
    gVolumeApi.createVolumeControl = reinterpret_cast<void *>(vol);
    gVolumeApi.createMuteControl = reinterpret_cast<void *>(mute);
    startVolumeWhenReady();
}
static void pluginStart() {
    sysctl_register_oid(&sysctl__debug_nmhda);
    sysctl_register_oid(&sysctl__debug_nmhda_on);
    report("nmhda-started", "waiting for AppleHDAController");
    lilu.onKextLoadForce(&topologyFamily, 1, topologyFamilyLoaded);
    lilu.onKextLoadForce(&kHda, 1, onHdaLoaded);
    if (nmhdaVolumeRequested()) {
        report("vol", "nmhdavol=1: display audio volume and mute requested");
        lilu.onKextLoadForce(&kAppleHda, 1, onAppleHdaLoaded);
        lilu.onKextLoadForce(&kAudioFamily, 1, onAudioFamilyLoaded);
    }
}

static const char *bootargOff[] { "-nmhdaoff" };
static const char *bootargDebug[] { "-nmhdadbg" };
static const char *bootargBeta[] { "-nmhdabeta" };

PluginConfiguration ADDPR(config) {
    xStringify(PRODUCT_NAME),
    parseModuleVersion(xStringify(MODULE_VERSION)),
    LiluAPI::AllowNormal | LiluAPI::AllowInstallerRecovery | LiluAPI::AllowSafeMode,
    bootargOff, arrsize(bootargOff),
    bootargDebug, arrsize(bootargDebug),
    bootargBeta, arrsize(bootargBeta),
    KernelVersion::Sequoia, KernelVersion::Tahoe,
    pluginStart
};

// kmutil places a kext in a kernel collection only when it has a _kmod_info symbol
extern "C" kern_return_t NMHDA_kern_start(kmod_info_t *, void *);
extern "C" kern_return_t NMHDA_kern_stop(kmod_info_t *, void *);
extern "C" { KMOD_EXPLICIT_DECL(com.nullmoth.NMHDA, "1.0.0", NMHDA_kern_start, NMHDA_kern_stop) }
