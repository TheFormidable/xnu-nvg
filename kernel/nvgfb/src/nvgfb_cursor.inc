/* ---- gamma and hardware cursor (nvgfb_gc) --------------------------------------------------------------------- */

bool NVGFramebuffer::cursorCapable() const   /* gate held, or from readGated */
{
    return !fNoCursor && fGc && fD && fD->gc == fGc && fOpened && nvgfb_cursor_dim(fD->caps.max_cursor) &&
           (fD->caps.cursor_comp_modes & (1u << NVKMS_COMPOSITION_BLENDING_MODE_PREMULT_ALPHA)) &&
           (fD->caps.cursor_formats & (1ull << NvKmsSurfaceMemoryFormatA8R8G8B8));
}

struct nvgfb_gamma_args { UInt32 channels, count, width; const void *data; bool applied; IOReturn rc; };

/* WindowServer's CLUT, committed on its own: no mode change, no flip wait, so Night Shift's gradual changes cannot
 * blank or stall the screen. A table that does not commit keeps the previous LUT in hardware. */
IOReturn NVGFramebuffer::gGamma(OSObject *o, void *args, void *, void *, void *)
{
    NVGFramebuffer *fb = (NVGFramebuffer *)o;
    struct nvgfb_gamma_args *a = (struct nvgfb_gamma_args *)args;
    static UInt32 logs;
    if (!fb->fOpened || !fb->fGc || fb->fD->gc != fb->fGc) { a->rc = kIOReturnSuccess; return a->rc; }
    NvU32 applied = 0;
    enum nvgfb_status s = nvgfb_gc_set_gamma(fb->fD, a->channels, a->count, a->width, a->data, &applied);
    a->applied = applied != 0;
    if (s == NVGFB_ERR_ARGS) { FBLOG("gamma: refused a table (%u channels, %u entries, %u bits)", a->channels, a->count, a->width); a->rc = kIOReturnBadArgument; }
    else {
        if (s != NVGFB_OK && logs++ < 8) FBLOG("gamma: %s at %s; previous LUT kept", nvgfb_status_name(s), fb->fD->last_step);
        else if (applied && logs++ < 3) FBLOG("gamma: %u-channel %u x %u-bit table applied", a->channels, a->count, a->width);
        a->rc = kIOReturnSuccess;
    }
    return a->rc;
}

IOReturn NVGFramebuffer::applyGamma(UInt32 channels, UInt32 count, UInt32 width, void *data)
{
    if (fNoGamma) return kIOReturnSuccess;
    if (!data || (channels != 1 && channels != 3) || count < 2 || count > 4096 || width < 1 || width > 16) return kIOReturnBadArgument;
    if (!fGate || fStopping) return kIOReturnSuccess;
    /* macOS sends an all-black table when a display is added again and never follows it with the normal one: the
     * picture never comes back (K1 14-dic: HDMI replugged, the first table of the boot was that one, so the guard that
     * needed an earlier table let it through). Never commit one: the previous LUT, or none (identity), stays. */
    if (nvgfb_gamma_all_zero(channels, count, width, data)) {
        FBLOG("gamma: all-black table ignored (%s kept)", fGc && fGc->gamma_on ? "previous LUT" : "identity");
        return kIOReturnSuccess;
    }
    struct nvgfb_gamma_args a = { channels, count, width, data, false, kIOReturnSuccess };
    fGate->runAction(gGamma, &a);
    return a.rc;
}

struct nvgfb_curimg_args { void *image; IOFramebuffer *fb; IOReturn rc; };

IOReturn NVGFramebuffer::gCursorImage(OSObject *o, void *args, void *, void *, void *)
{
    NVGFramebuffer *fb = (NVGFramebuffer *)o;
    struct nvgfb_curimg_args *a = (struct nvgfb_curimg_args *)args;
    a->rc = kIOReturnUnsupported;
    if (!fb->cursorCapable()) return a->rc;
    const size_t bytes = (size_t)NVGFB_CURSOR_MAX_DIM * NVGFB_CURSOR_MAX_DIM * sizeof(UInt32);
    UInt32 *staging = (UInt32 *)IOMallocZero(bytes);
    if (!staging) { a->rc = kIOReturnNoMemory; return a->rc; }
    IOHardwareCursorDescriptor d; bzero(&d, sizeof d);
    d.majorVersion = kHardwareCursorDescriptorMajorVersion;
    d.minorVersion = kHardwareCursorDescriptorMinorVersion;
    d.width = NVGFB_CURSOR_MAX_DIM; d.height = NVGFB_CURSOR_MAX_DIM;
    d.bitDepth = 32;
    d.supportedSpecialEncodings = kTransparentEncodedPixel;
    IOHardwareCursorInfo ci; bzero(&ci, sizeof ci);
    ci.majorVersion = kHardwareCursorInfoMajorVersion;
    ci.minorVersion = kHardwareCursorInfoMinorVersion;
    ci.hardwareCursorData = (UInt8 *)staging;
    const bool converted = fb->convertCursorImage(a->image, &d, &ci);
    /* the converted image is packed at its own width; the core wants it tightly packed w x h */
    if (converted && ci.cursorWidth && ci.cursorHeight && ci.cursorWidth <= NVGFB_CURSOR_MAX_DIM && ci.cursorHeight <= NVGFB_CURSOR_MAX_DIM) {
        enum nvgfb_status s = nvgfb_gc_cursor_image(fb->fD, staging, ci.cursorWidth, ci.cursorHeight,
                                                      ci.cursorHotSpotX, ci.cursorHotSpotY);
        a->rc = s == NVGFB_OK ? kIOReturnSuccess : kIOReturnUnsupported;
        static UInt32 n;
        if (n++ < 3) FBLOG("cursor image %ux%u hot %u,%u: %s", (unsigned)ci.cursorWidth, (unsigned)ci.cursorHeight,
                           (unsigned)ci.cursorHotSpotX, (unsigned)ci.cursorHotSpotY, nvgfb_status_name(s));
    } else {
        nvgfb_gc_cursor_drop_image(fb->fD);
        static UInt32 refused;
        if (refused++ < 4) FBLOG("cursor conversion declined (%u)", refused);
    }
    IOFree(staging, bytes);
    return a->rc;
}

IOReturn NVGFramebuffer::setCursorImage(void *cursorImage)
{
    if (!fGate || fStopping || fNoCursor) return kIOReturnUnsupported;
    struct nvgfb_curimg_args a = { cursorImage, this, kIOReturnUnsupported };
    fGate->runAction(gCursorImage, &a);
    return a.rc;
}

/* A move only records the position (any context, no gate) and has the work loop send it. */
IOReturn NVGFramebuffer::setCursorState(SInt32 x, SInt32 y, bool visible)
{
    if (!fCurLock || !fCurCall || fStopping || fNoCursor) return kIOReturnUnsupported;
    IOInterruptState st = IOSimpleLockLockDisableInterrupt(fCurLock);
    const bool same = x == fCurX && y == fCurY && visible == fCurVis && fCurSent;
    fCurX = x; fCurY = y; fCurVis = visible; fCurSent = false;
    IOSimpleLockUnlockEnableInterrupt(fCurLock, st);
    if (!same) kickOnce(fCurCall, &fCurOnce);
    return kIOReturnSuccess;
}

IOReturn NVGFramebuffer::gCursor(OSObject *o, void *, void *, void *, void *)
{
    NVGFramebuffer *fb = (NVGFramebuffer *)o;
    if (!fb->cursorCapable() || !fb->fD->gc) return kIOReturnUnsupported;
    SInt32 x, y; bool vis;
    IOInterruptState st = IOSimpleLockLockDisableInterrupt(fb->fCurLock);
    x = fb->fCurX; y = fb->fCurY; vis = fb->fCurVis;
    IOSimpleLockUnlockEnableInterrupt(fb->fCurLock, st);
    enum nvgfb_status s = nvgfb_gc_cursor_state(fb->fD, x, y, vis ? NV_TRUE : NV_FALSE);
    if (s == NVGFB_OK) {
        st = IOSimpleLockLockDisableInterrupt(fb->fCurLock);
        if (x == fb->fCurX && y == fb->fCurY && vis == fb->fCurVis) fb->fCurSent = true;
        IOSimpleLockUnlockEnableInterrupt(fb->fCurLock, st);
    }
    return s == NVGFB_OK ? kIOReturnSuccess : kIOReturnError;
}

void NVGFramebuffer::curFire(thread_call_param_t p, thread_call_param_t)
{
    NVGFramebuffer *me = (NVGFramebuffer *)p;
    nvgfb_once_begin(&me->fCurOnce);
    if (!me->fStopping && me->fGate) me->fGate->runAction(gCursor);
    me->againOnce(me->fCurCall, &me->fCurOnce);
    me->release();   /* the retain kick() took */
}

IOReturn NVGFramebuffer::gVrr(OSObject *o, void *on, void *, void *, void *)
{
    NVGFramebuffer *fb = (NVGFramebuffer *)o;
    if (!fb->fOpened || !fb->fGc || fb->fD->gc != fb->fGc) return kIOReturnUnsupported;
    enum nvgfb_status s = nvgfb_gc_set_vrr(fb->fD, on ? NV_TRUE : NV_FALSE);
    FBLOG("variable refresh %s: %s", on ? "on" : "off", nvgfb_status_name(s));
    return s == NVGFB_OK ? kIOReturnSuccess : kIOReturnUnsupported;
}

IOReturn NVGFramebuffer::gHdr(OSObject *o, void *md, void *, void *, void *)
{
    NVGFramebuffer *fb = (NVGFramebuffer *)o;
    const struct nvgfb_display *p = fb->activeDisplay();
    if (!p || fb->fD->mode == NVGFB_NO_INDEX) return kIOReturnNotReady;
    if (md) {
        struct nvgfb_hdr_caps hc = {};
        if (!nvgfb_hdr_parse(p->edid, p->edid_len, &hc) || !nvgfb_hdr_pick(&hc, "pq")) return kIOReturnUnsupported;   /* sink without ST 2084 */
        const IOFBHDRMetaDataV1 *v = &((const IOFBHDRMetaData *)md)->v1;
        struct NvKmsHDRStaticMetadata m = {};
        m.displayPrimaries[0].x = v->displayPrimary_X0; m.displayPrimaries[0].y = v->displayPrimary_Y0;
        m.displayPrimaries[1].x = v->displayPrimary_X1; m.displayPrimaries[1].y = v->displayPrimary_Y1;
        m.displayPrimaries[2].x = v->displayPrimary_X2; m.displayPrimaries[2].y = v->displayPrimary_Y2;
        m.whitePoint.x = v->displayPrimary_X; m.whitePoint.y = v->displayPrimary_Y;
        m.maxDisplayMasteringLuminance = v->desiredLuminance_Max;
        m.minDisplayMasteringLuminance = v->desiredLuminance_Min;
        m.maxCLL = v->desiredLightLevel_Max;
        m.maxFALL = v->desiredLightLevel_Avg;
        if (nvgfb_set_hdr(fb->fD, &m) != NVGFB_OK) return kIOReturnError;
    } else if (nvgfb_set_hdr(fb->fD, NULL) != NVGFB_OK) return kIOReturnError;
    FBLOG("HDR %s", md ? "on (ST 2084, BT.2100)" : "off");
    return fb->fLit ? fb->lightMode(fb->fD->active_disp, fb->fD->mode) : kIOReturnSuccess;
}

IOReturn NVGFramebuffer::setAttribute(IOSelect a, uintptr_t v)
{
    if (a == kIORedGammaScaleAttribute_NVGFB || a == kIOGreenGammaScaleAttribute_NVGFB || a == kIOBlueGammaScaleAttribute_NVGFB) {
        fGammaScale[a == kIOGreenGammaScaleAttribute_NVGFB ? 1 : a == kIOBlueGammaScaleAttribute_NVGFB ? 2 : 0] = (UInt32)v;
        return kIOReturnSuccess;
    }
    if (a == kIOFBVariableRefreshRate) {
        if (!fVrrArg || !fGate || fStopping) return kIOReturnUnsupported;
        return fGate->runAction(gVrr, (void *)(uintptr_t)(v ? 1 : 0));
    }
    if (a == kIOFBHDRMetaDataAttribute) {   /* v: IOFBHDRMetaData (CTA-861.3 units, the same as NVKMS); 0 back to SDR */
        if (!fHdrArg || !fGate || fStopping) return kIOReturnUnsupported;
        return fGate->runAction(gHdr, (void *)v);
    }
    if (a == kIOPowerAttribute) {   /* IOFramebuffer's power state: 0 sleep, 1 doze, 2 wake (head on for 2 only) */
        FBLOG("power state %lu", (unsigned long)v);
        if (!fGate) return kIOReturnNotReady;
        /* head on only when usable (wake); doze is display sleep (IONDRVFramebuffer blanks the display there).
         * K1 boot 13: displaysleepnow sent 1 and caffeinate -u sent 2, with no other state in between.
         * initForPM asks for doze from enableController and the head is lit right after, so a 1 can arrive before
         * the first 2: only a doze after wake turns the head off, never the boot console or the login screen. */
        /* IOFramebuffer's wake work is the driver's to start, as IONDRVFramebuffer::ndrvSetPowerState does: at system
         * sleep (state 0) handleEvent(WillSleep, true), and on leaving 0 handleEvent(DidWake, true), which sets
         * pagingState and wakes WindowServer. Without it WindowServer slept in _extEntry on fServerConnect for good
         * after the first system sleep (K1 13-dic: spin in IOGraphics under IOConnectCall, watchdog panic 128 s after
         * wake). DidWake only after a WillSleep: at start pagingState is set by the family itself. */
        const unsigned long was = fPowerState;
        fPowerState = v;
        IOIndex post = 0;
        if (was == kNVGFBWake && v < kNVGFBWake) { handleEvent(kIOFBNotifyWillPowerOff); post = kIOFBNotifyDidPowerOff; }
        else if (v == kNVGFBWake && was < kNVGFBWake) { handleEvent(kIOFBNotifyWillPowerOn); post = kIOFBNotifyDidPowerOn; }
        if (v == kNVGFBSleep && was != kNVGFBSleep) { handleEvent(kIOFBNotifyWillSleep, (void *)true); fSysSlept = true; }
        const IOReturn r = fGate->runAction(gPower, (void *)v);
        if (was == kNVGFBSleep && v != kNVGFBSleep && fSysSlept) {
            fSysSlept = false;
            const IOReturn w = handleEvent(kIOFBNotifyDidWake, (void *)true);
            FBLOG("system wake: family wake work (DidWake) 0x%x, paging %d", w, (int)pagingState);
        }
        if (post) handleEvent(post);
        return r;
    }
    return IOFramebuffer::setAttribute(a, v);
}

IOReturn NVGFramebuffer::message(UInt32 type, IOService *provider, void *argument)
{
    if (type == kNVGMessageGPUWillSleep || type == kNVGMessageGPUDidWake) {
        if (!fGate || fStopping) return kIOReturnSuccess;
        return fGate->runAction(gSysSleep, (void *)(uintptr_t)(type == kNVGMessageGPUDidWake), argument);
    }
    return IOFramebuffer::message(type, provider, argument);
}

/* Before the RM's standby the head goes dark and nothing more is committed (nvgfb_sleep); after its resume the mode
 * is committed again on buffer 0 with gamma and cursor (nvgfb_wake). A GPU lost at wake leaves the head dark. */
IOReturn NVGFramebuffer::gSysSleep(OSObject *o, void *wake, void *ok, void *, void *)
{
    NVGFramebuffer *fb = (NVGFramebuffer *)o;
    if (!fb->fD || !fb->fOpened) return kIOReturnSuccess;
    if (!wake) {
        enum nvgfb_status s = nvgfb_sleep(fb->fD);
        FBLOG("system sleep: head dark (%s)", nvgfb_status_name(s));
        return kIOReturnSuccess;
    }
    if (!ok) { FBLOG("system wake: the GPU did not come back; head left dark"); return kIOReturnSuccess; }
    enum nvgfb_status s = nvgfb_wake(fb->fD);
    FBLOG("system wake: %s", nvgfb_status_name(s));
    fb->fWakeTries = 0;
    if (s != NVGFB_OK) fb->wakeRetryArm();   /* the display stack may still be resuming: try again shortly */
    return s == NVGFB_OK ? kIOReturnSuccess : kIOReturnError;
}

/* F2: up to 8 more tries, 250 ms then doubling to 2 s, while the GPU is awake and the head is still dark */
void NVGFramebuffer::wakeRetryArm()
{
    if (!fWakeCall || fStopping || fWakeTries >= 8) {
        if (fWakeTries >= 8) FBLOG("system wake: the head stayed dark after %u tries", fWakeTries);
        return;
    }
    const UInt32 ms = fWakeTries < 3 ? 250u << fWakeTries : 2000u;
    fWakeTries++;
    uint64_t dl; clock_interval_to_deadline(ms, kMillisecondScale, &dl);
    retain(); if (thread_call_enter_delayed(fWakeCall, dl)) release();
}

void NVGFramebuffer::wakeFire(thread_call_param_t p, thread_call_param_t)
{
    NVGFramebuffer *fb = (NVGFramebuffer *)p;
    if (!fb->fStopping && fb->fGate) fb->fGate->runAction(gWakeRetry);
    fb->release();
}

IOReturn NVGFramebuffer::gWakeRetry(OSObject *o, void *, void *, void *, void *)
{
    NVGFramebuffer *fb = (NVGFramebuffer *)o;
    if (!fb->fD || !fb->fOpened || fb->fStopping) return kIOReturnSuccess;
    if (!fb->fD->asleep && fb->fD->head_on) return kIOReturnSuccess;   /* lit meanwhile (a hotplug, a mode set) */
    enum nvgfb_status s = nvgfb_wake(fb->fD);
    FBLOG("system wake: retry %u: %s", fb->fWakeTries, nvgfb_status_name(s));
    if (s != NVGFB_OK) fb->wakeRetryArm();
    return kIOReturnSuccess;
}

IOReturn NVGFramebuffer::gPower(OSObject *o, void *st, void *, void *, void *)
{
    NVGFramebuffer *fb = (NVGFramebuffer *)o;
    uintptr_t state = (uintptr_t)st;
    if (fb->fD && fb->fD->asleep) return kIOReturnSuccess;   /* the GPU sleeps: nvgfb_wake decides the head */
    if (state >= kNVGFBWake) fb->fPMWoken = true;
    else if (!fb->fPMWoken) { FBLOG("power state %lu before first wake: head left on", (unsigned long)state); return kIOReturnSuccess; }
    if (!fb->fLit) return kIOReturnSuccess;
    bool want = state >= kNVGFBWake;
    if ((bool)fb->fD->head_on == want) return kIOReturnSuccess;
    enum nvgfb_status s = nvgfb_head_power(fb->fD, want ? NV_TRUE : NV_FALSE);
    FBLOG("DPMS %s: %s", want ? "on" : "off", nvgfb_status_name(s));
    return s == NVGFB_OK ? kIOReturnSuccess : kIOReturnError;
}

IOReturn NVGFramebuffer::getAttributeForConnection(IOIndex c, IOSelect a, uintptr_t *v)
{
    /* "Supports" queries come with v == NULL (IODisplay::readFramebufferEDID asks kConnectionSupportsHLDDCSense that
     * way): refusing a NULL v made IODisplay skip the EDID (K1 boot 11: vendor 'unkn', Unknown Display, 800x600). */
    if (c != 0) return kIOReturnBadArgument;
    switch (a) {
    case kConnectionEnable:
    case kConnectionCheckEnable:
        if (!v) return kIOReturnBadArgument;
        return readGated([&]() -> IOReturn {
            const struct nvgfb_display *p = activeDisplay();
            if (!p) logNotReady("kConnectionEnable");
            *v = p ? 1 : 0; return kIOReturnSuccess;
        });
    case kConnectionSupportsHLDDCSense:
        return hasDDCConnect(c) ? kIOReturnSuccess : kIOReturnUnsupported;
    case kConnectionFlags:
        if (!v) return kIOReturnBadArgument;
        *v = 0; return kIOReturnSuccess;
    case kConnectionDisplayParameterCount:
        if (!v) return kIOReturnBadArgument;
        *v = 0; return kIOReturnSuccess;
    /* Colour attributes (PB14), answered as the reference does: RGB only, 8 bits per component on the connection and
     * the controller (the scanout is 32 bpp X8R8G8B8). WAS: unsupported, so IODisplay/WindowServer had no answer. */
    case kConnectionColorModesSupported:
    case kConnectionColorMode:
        if (v) *v = 0x00000001;   /* kIODisplayColorModeRGB (its enum is #if 0 in the SDK) */
        return kIOReturnSuccess;
    case kConnectionColorDepthsSupported:
    case kConnectionControllerColorDepth:
    case kConnectionControllerDepthsSupported:
        if (v) *v = kIODisplayRGBColorComponentBits8;
        return kIOReturnSuccess;
    case kConnectionDisplayFlags:
        if (v) *v = 0;
        return kIOReturnSuccess;
    case kConnectionDisplayParameters:
        return kIOReturnSuccess;
    default:
        return v ? IOFramebuffer::getAttributeForConnection(c, a, v) : kIOReturnUnsupported;   /* its cases write *v */
    }
}

IOReturn NVGFramebuffer::setAttributeForConnection(IOIndex c, IOSelect a, uintptr_t v)
{
    if (c != 0) return kIOReturnBadArgument;
    if (a == kConnectionProbe || a == kConnectionChanged) {
        kick(fHotplugCall);
        return kIOReturnSuccess;
    }
    switch (a) {   /* PB14: the colour settings IODisplay pushes back are the ones answered above; accept them */
    case kConnectionColorModesSupported:
    case kConnectionColorDepthsSupported:
    case kConnectionControllerColorDepth:
    case kConnectionControllerDepthsSupported:
    case kConnectionColorMode:
    case kConnectionDisplayFlags:
    case kConnectionFlags:
        return kIOReturnSuccess;
    default:
        return IOFramebuffer::setAttributeForConnection(c, a, v);
    }
}

/* IODisplay reads the EDID from its own start, outside IOGraphics' controller gate, while a hotplug may be
 * re-enumerating (nvgfb_enumerate rewrites disp[] in place): both readers go through the gate. */
struct nvgfb_edid_args { UInt32 block; UInt8 *data; IOByteCount *len; bool probe; };

IOReturn NVGFramebuffer::gEdid(OSObject *o, void *args, void *, void *, void *)
{
    NVGFramebuffer *fb = (NVGFramebuffer *)o;
    struct nvgfb_edid_args *a = (struct nvgfb_edid_args *)args;
    const struct nvgfb_display *p = fb->activeDisplay();
    if (!p || p->edid_len < 128) return kIOReturnNotFound;
    if (a->probe) return kIOReturnSuccess;
    NvU32 n = nvgfb_edid_block(p, a->block, a->data, (NvU32)*a->len);   /* the EDID NVKMS read over AUX/DDC */
    if (!n) return kIOReturnNotFound;
    *a->len = n;
    return kIOReturnSuccess;
}

bool NVGFramebuffer::hasDDCConnect(IOIndex c)
{
    struct nvgfb_edid_args a = { 0, nullptr, nullptr, true };
    return c == 0 && fGate && fGate->runAction(gEdid, &a) == kIOReturnSuccess;
}

IOReturn NVGFramebuffer::getDDCBlock(IOIndex c, UInt32 block, IOSelect type, IOOptionBits, UInt8 *data, IOByteCount *len)
{
    if (c != 0 || type != kIODDCBlockTypeEDID || !data || !len || *len < 128) return kIOReturnBadArgument;
    if (!fGate) return kIOReturnNotReady;
    struct nvgfb_edid_args a = { block, data, len, false };
    return fGate->runAction(gEdid, &a);
}
