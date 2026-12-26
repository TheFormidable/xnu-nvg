/* ---- provider ------------------------------------------------------------------------------------------------ */

bool NVGFramebuffer::getTable(IOService *provider)
{
    OSNumber *abi = OSDynamicCast(OSNumber, provider->getProperty("nvg-display-abi"));
    if (!abi || abi->unsigned32BitValue() != NVGFB_DISPLAY_ABI) { FBLOG("NVGDisplayDevice ABI mismatch"); return false; }
    struct nvgfb_display_ptrs p = {};
    p.abi = NVGFB_DISPLAY_ABI;
    const OSSymbol *fn = OSSymbol::withCString(NVGFB_DISPLAY_PTRS_FN);
    IOReturn r = fn ? provider->callPlatformFunction(fn, false, &p, nullptr, nullptr, nullptr) : kIOReturnNoMemory;
    if (fn) fn->release();
    if (r != kIOReturnSuccess || !p.get_functions_table || !p.mem_bar1 || !p.mem_bar1_put) {
        FBLOG(NVGFB_DISPLAY_PTRS_FN " 0x%x", r); return false;
    }
    fDisp = p;
    {   /* optional (NVGDisplay with nvgDisplayFlipNotifier): the flip's completion notifier as a second witness */
        struct nvgfb_display_flip_notifier n = {};
        n.abi = NVGFB_DISPLAY_FLIP_NOTIFIER_ABI;
        const OSSymbol *nf = OSSymbol::withCString(NVGFB_DISPLAY_FLIP_NOTIFIER_FN);
        IOReturn nr = nf ? provider->callPlatformFunction(nf, false, &n, nullptr, nullptr, nullptr) : kIOReturnNoMemory;
        if (nf) nf->release();
        fNotif = (nr == kIOReturnSuccess && n.fn) ? (nvgfb_notif_fn)n.fn : nullptr;
    }
    fTable.versionString = NVGFB_KAPI_VERSION;
    if (!fDisp.get_functions_table(&fTable)) {
        FBLOG("nvKmsKapiGetFunctionsTable refused: NVGDisplay is %s, NVGFramebuffer wants " NVGFB_KAPI_VERSION,
              fTable.versionString ? fTable.versionString : "?");
        return false;
    }
    return true;
}

/* The gate lives on the controller work loop IOGraphics already serialises us on (runAction nests on it).
 * IOFramebuffer::getWorkLoop() is NULL until IOFramebuffer::open() creates the IOFBController, i.e. always during
 * start(): the gate is created lazily, from enableController (open) or from the first request that needs it. Two
 * racing creators (open vs. the sysctl's thread call) agree on one gate: the loser takes its copy off again. */
bool NVGFramebuffer::ensureGate()
{
    if (fGate) return true;
    IOWorkLoop *wl = getWorkLoop();
    if (!wl) return false;
    IOCommandGate *g = IOCommandGate::commandGate(this);
    if (!g) return false;
    if (wl->addEventSource(g) != kIOReturnSuccess) { g->release(); return false; }
    if (!OSCompareAndSwapPtr(nullptr, g, (void *volatile *)&fGate)) { wl->removeEventSource(g); g->release(); }
    return true;
}

/* ---- life cycle ---------------------------------------------------------------------------------------------- */

bool NVGFramebuffer::start(IOService *provider)
{
    const unsigned args = nvgfbArgs();
    if (!(args & NVGFB_ARG_ON)) {
        IOLog("NVGFB: boot-arg nvgfb (1|2|4) absent: not starting\n");   /* the normal boot never sets it */
        return false;
    }
    fD = (struct nvgfb_dev *)IOMallocZero(sizeof *fD);
    if (!fD) return false;
    /* DSR (nvgfb_add_dsr) is not offered: NVKMS refused both 1.5x and 2x at validation (K1 13-dic, RTX 5050); the
     * window's downscale through KAPI is not enough, real DSR scales in the head's viewport, which KAPI does not expose */
    if (nvgfbArgIs1("nvgfbdsr")) FBLOG("nvgfbdsr=1 ignored: NVKMS refuses the scaled modes through KAPI");
    fPending = (struct nvgfb_display *)IOMallocZero(sizeof *fPending * NVGFB_MAX_DISPLAYS);
    fConnLock = IOLockAlloc();
    fMemLock = IOLockAlloc();
    if (!fPending || !fConnLock || !fMemLock) return false;
    FBLOG("storage: device %llu bytes, display scratch %llu bytes",
          (unsigned long long)sizeof *fD, (unsigned long long)(sizeof *fPending * NVGFB_MAX_DISPLAYS));
    if (!getTable(provider)) return false;
    enum nvgfb_status s = nvgfb_check_table(&fTable);
    if (s != NVGFB_OK) { FBLOG("KAPI table: %s", nvgfb_status_name(s)); return false; }
    fHotplugCall = thread_call_allocate(hotplugFire, this);
    fFlipCall = thread_call_allocate(flipFire, this);
    fVblCall = thread_call_allocate(vblFire, this);
    fSemCall = thread_call_allocate(semFire, this);
    fDiagCall = thread_call_allocate(diagFire, this);
    fPollCall = thread_call_allocate(pollFire, this);
    if (!fHotplugCall || !fFlipCall || !fVblCall || !fSemCall || !fDiagCall || !fPollCall) return false;
    fStartLock = IOLockAlloc();
    if (!fStartLock) return false;
    /* gamma is opt-in until a K1 has run it: boot-arg nvgfbgamma=1. The hardware cursor is on (nvgfbcursor=0 turns it
     * off): the software cursor is drawn into the boot surface, which the screen no longer scans out once the display
     * pipe flips its own surfaces (K1 12-11 03:14: no pointer). */
    fNoGamma = !nvgfbArgNot0("nvgfbgamma");   /* on since the K1s of 15-17 dic; nvgfbgamma=0 turns it off */
    int cursorArg = 1;
    fNoCursor = PE_parse_boot_argn("nvgfbcursor", &cursorArg, sizeof cursorArg) && cursorArg == 0;
    fVrrArg = nvgfbArgIs1("nvgfbvrr");
    fXformArg = nvgfbArgNot0("nvgfbxform");
    { int v = -1; fHidpiArg = fXformArg ? (PE_parse_boot_argn("nvgfbhidpi", &v, sizeof v) ? (v == 1 ? 1 : 0) : -1) : 0; }
    fHdrArg = nvgfbArgIs1("nvgfbhdr");   /* off until it has been seen on a screen */
    fCurLock = IOSimpleLockAlloc();
    fCurCall = thread_call_allocate(curFire, this);
    fRotCall = thread_call_allocate(rotFire, this);
    fWakeCall = thread_call_allocate(wakeFire, this);
    fAudCall = thread_call_allocate(audioFire, this);
    if (!fCurLock || !fCurCall) fNoCursor = true;   /* no cursor thread: the software cursor does the work */
    fWait = (args & NVGFB_ARG_WAIT) != 0;
    FBLOG("boot-arg nvgfb=%u (wait %d, pattern %d)", args, fWait, (args & NVGFB_ARG_PATTERN) != 0);
    OSNumber *gid = OSDynamicCast(OSNumber, provider->getProperty(NVGFB_GPU_ID_KEY));
    if (fWait) {
        /* Wait mode publishes no framebuffer at all until the sysctl: a registered IOFramebuffer without an aperture
         * makes WindowServer fail MemoryMapFramebuffer (0xe00002c2) and abort in CGXMappedDisplayStart (K1 boot 9).
         * IOService::start only (IOFramebuffer::start runs later, from publishDeferred). */
        if (!IOService::start(provider)) return false;
        nvgfbWaitRegister(this);
        FBLOG("attached to %s (gpu 0x%x): no framebuffer until sysctl debug.nvgfb_open=1",
              provider->getName(), gid ? gid->unsigned32BitValue() : 0u);
        return true;
    }
    /* IOFramebuffer::start registers us and puts us on IOGraphics' started-framebuffer list, which only
     * IOFramebuffer::stop takes us off: nothing after it may fail. (K1 boot 6: a failing ensureGate here made start
     * return false after registration; IOKit detached us without stop, WindowServer then opened the provider-less
     * framebuffer and IOFramebuffer::open panicked on getProvider()->setProperty.) Everything fallible is above. */
    /* K1 boot 23 (Metal): WindowServer runs before this kext (auxKC) starts and the GPU open takes ~14 s, so CoreDisplay
     * met a registered framebuffer with no display ("Setting mode 0x0 ... displayID 0x0", "Failed to obtain mode
     * info") and never made the accelerator's display pipe. With nvgfbearly=1 the GPU is opened and the native mode
     * lit here, before registration: nothing can reach us yet (no gate exists until IOGraphics' controller opens us,
     * so thread calls and NVGAccelerator's exports drop out), and WindowServer's first look finds a lit display with
     * its modes. enableController then finds it open. 8e72a56's thread call could not do this: without a controller
     * there is no work loop, so it never ran before WindowServer's own open. */
    if (nvgfbDefaultOn("nvgfbearly")) {   /* validated (K1 11-dic: the desktop on the screen); nvgfbearly=0 turns it off */
        IOReturn r = gEnable(this, nullptr, nullptr, nullptr, nullptr);
        FBLOG("nvgfbearly: GPU opened before registering: 0x%x, lit %d", r, fLit);
    }
    publishDdcBus();   /* IOFramebuffer::open builds its I2C interface from the property: before registering */
    if (!IOFramebuffer::start(provider)) { closeDevice(); return false; }   /* registers; IOFBController opens us later */
    fFbStarted = true;
    FBLOG("started on %s (gpu 0x%x)", provider->getName(), gid ? gid->unsigned32BitValue() : 0u);
    return true;
}

/* Wait mode: the sysctl's thread call registers the framebuffer now. WindowServer then opens it through the normal
 * path (newUserClient -> open -> enableController -> gEnable), which opens the GPU and lights the native mode, so
 * the aperture exists before WindowServer maps it. The lock keeps this from racing stop(). */
void NVGFramebuffer::publishDeferred()
{
    IOLockLock(fStartLock);
    if (!fStopping && !fFbStarted) {
        IOService *prov = getProvider();
        publishDdcBus();
        fFbStarted = prov && IOFramebuffer::start(prov);
        FBLOG("framebuffer published on request: %d", fFbStarted);
    }
    IOLockUnlock(fStartLock);
}

void NVGFramebuffer::stop(IOService *provider)
{
    if (fWait) nvgfbWaitUnregister(this);
    fStopping = true;   /* from here no call is scheduled and running ones return at once */
    bool started = true;
    if (fStartLock) { IOLockLock(fStartLock); started = fFbStarted; IOLockUnlock(fStartLock); }
    if (fGate) {
        fGate->runAction([](OSObject *o, void *, void *, void *, void *) -> IOReturn {
            NVGFramebuffer *fb = (NVGFramebuffer *)o;
            fb->closeDevice();
            return kIOReturnSuccess;
        });
    }
    fHead = -1;
    uncall(fHotplugCall); uncall(fFlipCall); uncall(fVblCall); uncall(fSemCall); uncall(fDiagCall); uncall(fPollCall); uncall(fCurCall); uncall(fRotCall); uncall(fWakeCall); uncall(fAudCall);
    fDisp = {};   /* NVGDisplay's pointers are valid only while we are attached to its nub */
    if (started) IOFramebuffer::stop(provider);
    else IOService::stop(provider);   /* wait mode, never published: IOFramebuffer has nothing to undo */
}

/* Display audio, F5 of kernel/audio/docs: from the EDID NVKMS read, decide per HDMI/DP connector whether the sink takes
 * audio and which ELD the HDA pin must show, and publish it (property "nvg-audio") for the audio side and for K1
 * checks. Nothing is written to the hardware here: the RM programs the ELD itself. Needs no KAPI call. */
/* 22-dic: a plug read mid-insertion left a malformed EDID, fallback modes only and a black monitor; nothing showed
 * which bytes NVKMS had. The EDID is published as read (NVGFBEDID, NVGFBEDIDValid), and while it is malformed the
 * hotplug path asks again, 2 s apart, a bounded number of times: NVKMS reads the sink again on each query, and the
 * core takes a good EDID that replaces a malformed one and lights the head again with its native mode. */
enum { NVGFB_EDID_REREADS = 15, NVGFB_EDID_REREAD_MS = 2000 };
void NVGFramebuffer::publishEdid()
{
    const NvU32 a = fD->active_disp;
    if (a == NVGFB_NO_INDEX || a >= fD->ndisplays || !fD->disp[a].connected) {
        removeProperty("NVGFBEDID"); removeProperty("NVGFBEDIDValid"); fEdidRereads = 0;
        return;
    }
    const struct nvgfb_display *p = &fD->disp[a];
    OSData *e = OSData::withBytes(p->edid, p->edid_len);
    if (e) { setProperty("NVGFBEDID", e); e->release(); }
    const bool ok = nvgfb_edid_valid(p->edid, p->edid_len);
    setProperty("NVGFBEDIDValid", ok ? kOSBooleanTrue : kOSBooleanFalse);
    if (ok) { fEdidRereads = 0; return; }
    if (fEdidRereads >= NVGFB_EDID_REREADS || !fHotplugCall || fStopping) return;
    fEdidRereads++;
    NvU8 sum = 0;
    for (NvU32 i = 0; i < 128 && i < p->edid_len; i++) sum = (NvU8)(sum + p->edid[i]);
    FBLOG("EDID malformed (%u B, bytes %02x %02x, block 0 sum %02x, ext %u): re-read %u/%u in %u ms",
          (unsigned)p->edid_len, p->edid_len > 1 ? p->edid[0] : 0u, p->edid_len > 1 ? p->edid[1] : 0u, (unsigned)sum,
          p->edid_len >= 128 ? (unsigned)p->edid[126] : 0u, (unsigned)fEdidRereads, (unsigned)NVGFB_EDID_REREADS,
          (unsigned)NVGFB_EDID_REREAD_MS);
    uint64_t next;
    clock_interval_to_deadline(NVGFB_EDID_REREAD_MS, kMillisecondScale, &next);
    retain();
    if (thread_call_enter_delayed(fHotplugCall, next)) release();
}

void NVGFramebuffer::publishAudio()
{
    if (!fD) return;
    if (!fAudio) {
        fAudio = (struct nvgau_ports *)IOMallocZero(sizeof *fAudio);
        if (!fAudio) return;
        nvgau_ports_init(fAudio);
    }
    for (NvU32 k = 0; k < NVGAU_MAX_PORTS; k++) {   /* connectors NVKMS no longer lists */
        if (!fAudio->p[k].used) continue;
        bool still = false;
        for (NvU32 i = 0; i < fD->ndisplays; i++) if (fD->disp[i].connector == fAudio->p[k].id) still = true;
        if (!still) { nvgau_port_remove(fAudio, fAudio->p[k].id); FBLOG("audio: connector %u gone", fAudio->p[k].id); }
    }
    for (NvU32 i = 0; i < fD->ndisplays; i++) {
        const struct nvgfb_display *p = &fD->disp[i];
        enum nvgau_conn ct;
        if (p->connector_type == NVKMS_CONNECTOR_TYPE_HDMI) ct = NVGAU_CONN_HDMI;
        else if (p->connector_type == NVKMS_CONNECTOR_TYPE_DP) ct = NVGAU_CONN_DP;
        else continue;                               /* VGA, DVI, panels: no audio path */
        enum nvgau_status err = NVGAU_OK;
        unsigned ch = nvgau_port_update(fAudio, p->connector, ct, p->connected, p->connected ? p->edid : nullptr,
                                        p->edid_len, &err);
        if (ch || err) FBLOG("audio: connector %u %s connected %u changes 0x%x (%s)", p->connector,
                             ct == NVGAU_CONN_DP ? "DP" : "HDMI", p->connected, ch, nvgau_status_name(err));
    }
    {   /* what HDR the first connected sink offers (nvgfb_hdr.h); read only, the head is not touched */
        char hdr[160];
        struct nvgfb_hdr_caps hc = {};
        nvgfb_hdr_text(hdr, sizeof hdr, &hc);   /* "none" until a sink is found below */
        for (NvU32 i = 0; i < fD->ndisplays; i++) {
            const struct nvgfb_display *p = &fD->disp[i];
            if (!p->connected || !nvgfb_hdr_parse(p->edid, p->edid_len, &hc)) continue;
            nvgfb_hdr_text(hdr, sizeof hdr, &hc);
            break;
        }
        setProperty("nvg-hdr", hdr);
        fHdrSink = nvgfb_hdr_pick(&hc, "pq") != 0;
    }
    if (fXformArg) {   /* rotation by WindowServer: CoreDisplay proposes rotated timings (validateDetailedTiming) */
        IODisplayScalerInformation si = {};
        /* a turned desktop (1080x1920 on a 1920x1080 raster) is smaller on one axis and larger on the other: CoreDisplay
         * only builds it when the scaler claims both up- and down-sampling besides rotation, as the reference publishes
         * (K1 14-dic: every timing it proposed had flags 0x0). Scaled desktops without rotation stay refused in
         * validateDetailedTiming (nvgfb_dtrot_verdict), so the head scaler is never used. */
        si.scalerFeatures = kIOScaleCanUpSamplePixels | kIOScaleCanDownSamplePixels | kIOScaleCanRotate;
        const NvU32 mx = fD->caps.max_w > fD->caps.max_h ? fD->caps.max_w : fD->caps.max_h;   /* a turned raster fits too */
        si.maxHorizontalPixels = mx; si.maxVerticalPixels = mx;
        setProperty(kIOFBScalerInfoKey, &si, sizeof si);
        /* CoreDisplay only routes a rotation through IOFBSetTransform when the probe options say so (K1 14-dic: sizes
         * offered and probed, yet no rotated timing was ever validated) */
        setProperty(kIOFBProbeOptionsKey, (unsigned long long)0x400 /* kIOFBSetTransform */, 32);
    }
    {   /* C-047: the timing range, always and after every enumeration. Without one macOS checks our modes against a
         * default range and leaves the panel black above 60 Hz; it covers every mode NVKMS validated on the connected
         * displays (nvgfb_timing_limits), and CoreDisplay only generates detailed timings (the rotated ones among them)
         * for a framebuffer that publishes it. validateDetailedTiming still refuses what the head does not scan. */
        NvU64 maxClk = 0; NvU32 maxHz = 0;
        nvgfb_timing_limits(fD, &maxClk, &maxHz);
        IODisplayTimingRangeV1 r;
        bzero(&r, sizeof r);
        /* Timing range values adapted from the driver of reference (kexts/NVRMFB/fb/nvrm-fb.cpp).
         * Copyright (C) 2026 NullMoth Systems and contributors. SPDX-License-Identifier: GPL-3.0-only */
        r.minPixelClock = 25000000ull; r.maxPixelClock = maxClk ? maxClk : 600000000ull;
        r.supportedSyncFlags = kIORangeSupportsSeparateSyncs; r.supportedSignalConfigs = kIODigitalSignal;
        r.minFrameRate = 23; r.maxFrameRate = maxHz ? maxHz : 240; r.minLineRate = 10000; r.maxLineRate = 1000000;
        r.maxHorizontalTotal = r.maxVerticalTotal = 16384;
        r.charSizeHorizontalActive = r.charSizeHorizontalBlanking = r.charSizeHorizontalSyncOffset = r.charSizeHorizontalSyncPulse = 1;
        r.charSizeVerticalActive = r.charSizeVerticalBlanking = r.charSizeVerticalSyncOffset = r.charSizeVerticalSyncPulse = 1;
        r.charSizeHorizontalBorderLeft = r.charSizeHorizontalBorderRight = r.charSizeVerticalBorderTop = r.charSizeVerticalBorderBottom = 1;
        r.charSizeHorizontalTotal = r.charSizeVerticalTotal = 1;
        r.minHorizontalActiveClocks = 320; r.maxHorizontalActiveClocks = 8192;
        r.maxHorizontalBlankingClocks = r.maxHorizontalSyncOffsetClocks = 8192;
        r.minHorizontalPulseWidthClocks = 1; r.maxHorizontalPulseWidthClocks = 8192;
        r.minVerticalActiveClocks = 200; r.maxVerticalActiveClocks = 8192;
        r.maxVerticalBlankingClocks = r.maxVerticalSyncOffsetClocks = 8192;
        r.minVerticalPulseWidthClocks = 1; r.maxVerticalPulseWidthClocks = 8192;
        r.maxNumLinks = 1; r.minLink0PixelClock = 25000; r.maxLink0PixelClock = (UInt32)(r.maxPixelClock / 1000);
        r.supportedPixelEncoding = kIORangePixelEncodingRGB444; r.supportedBitsPerColorComponent = kIORangeBitsPerColorComponent8;
        r.supportedColorimetryModes = kIORangeColorimetryNativeRGB | kIORangeColorimetrysRGB;
        r.supportedDynamicRangeModes = kIORangeDynamicRangeSDR;
        /* CoreDisplay only offers HDR with HDR10 in this list. It would also add its own HDR10 copy of the native mode, which
         * takes the only default mark and is not listed (Settings > Displays never loaded): the display override that
         * tools/install/nvg-hdr-override.sh writes (hdr-policy) stops that, and the HDR10 modes are ours (hdrModeBase). */
        if (fHdrArg && fHdrSink) {
            r.supportedBitsPerColorComponent |= kIORangeBitsPerColorComponent10;
            r.supportedColorimetryModes |= kIORangeColorimetryBT2020 | kIORangeColorimetryBT2100;
            r.supportedDynamicRangeModes |= kIORangeDynamicRangeHDR10;
        }
        setProperty(kIOFBTimingRangeKey, &r, sizeof r);
    }
    char line[256];
    nvgau_ports_describe(fAudio, line, sizeof line);
    setProperty("nvg-audio", line);
    setProperty("nvg-audio-ports", (unsigned long long)nvgau_ports_audio_count(fAudio), 32);
    fAudTries = 0;
    audioRetry(100);
}

#include "nvgfb_audio.inc"

void NVGFramebuffer::free()
{
    if (fAudio) { IOFree(fAudio, sizeof *fAudio); fAudio = nullptr; }
    if (fAudCall) { thread_call_free(fAudCall); fAudCall = nullptr; }
    if (fCurCall) { thread_call_free(fCurCall); fCurCall = nullptr; }
    if (fRotCall) { thread_call_free(fRotCall); fRotCall = nullptr; }
    if (fWakeCall) { thread_call_free(fWakeCall); fWakeCall = nullptr; }
    if (fGc) { IOFree(fGc, sizeof *fGc); fGc = nullptr; }
    if (fCurLock) { IOSimpleLockFree(fCurLock); fCurLock = nullptr; }
    if (fGate) { if (getWorkLoop()) getWorkLoop()->removeEventSource(fGate); fGate->release(); fGate = nullptr; }
    if (fHotplugCall) { thread_call_free(fHotplugCall); fHotplugCall = nullptr; }
    if (fFlipCall) { thread_call_free(fFlipCall); fFlipCall = nullptr; }
    if (fVblCall) { thread_call_free(fVblCall); fVblCall = nullptr; }
    if (fSemCall) { thread_call_free(fSemCall); fSemCall = nullptr; }
    if (fDiagCall) { thread_call_free(fDiagCall); fDiagCall = nullptr; }
    if (fPollCall) { thread_call_free(fPollCall); fPollCall = nullptr; }
    if (fAperture) { fAperture->release(); fAperture = nullptr; }
    if (fD) { IOFree(fD, sizeof *fD); fD = nullptr; }
    if (fPending) { IOFree(fPending, sizeof *fPending * NVGFB_MAX_DISPLAYS); fPending = nullptr; }
    if (fConnLock) { IOLockFree(fConnLock); fConnLock = nullptr; }
    if (fMemLock) { IOLockFree(fMemLock); fMemLock = nullptr; }
    if (fStartLock) { IOLockFree(fStartLock); fStartLock = nullptr; }
    IOFramebuffer::free();
}
