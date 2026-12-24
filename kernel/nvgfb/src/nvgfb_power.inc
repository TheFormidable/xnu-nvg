/* ---- memory ---------------------------------------------------------------------------------------------------- */

IODeviceMemory *NVGFramebuffer::getApertureRange(IOPixelAperture ap)
{
    IODeviceMemory *range = nullptr;
    readGated([&]() -> IOReturn {
        if (ap == kIOFBSystemAperture && fAperture) { range = fAperture; range->retain(); }
        return kIOReturnSuccess;
    });
    return range;
}

IODeviceMemory *NVGFramebuffer::getVRAMRange() { return getApertureRange(kIOFBSystemAperture); }

/* ---- attributes ---------------------------------------------------------------------------------------------- */

/* ---- power management (IONDRVFramebuffer's three states: sleep, doze, wake) ------------------------------------
 * Without a power driver IOFramebuffer never becomes usable (isUsable) and its IODisplay stays at power state 0
 * (K1 boot 10: CurrentPowerState 0, AppleDisplay 0 of 3). IOFramebuffer drives the transitions and calls
 * setAttribute(kIOPowerAttribute, state) (gPower: head on for wake, off for doze and sleep). System sleep is
 * refused in every state: the K1 RM/GSP has no suspend/resume path yet, so sleeping would lose the GPU. */
enum { kNVGFBSleep = 0, kNVGFBDoze = 1, kNVGFBWake = 2, kNVGFBPowerStates = 3 };

/* System sleep: XnuNvgRM tells its clients before its RM standby and after its RM resume; NVGDisplay passes it to us
 * (kernel/display/xnu/kpi/nvgd_service.cpp). Same values in the three kexts. */
#define kNVGMessageGPUWillSleep iokit_vendor_specific_msg(0x4e01)
#define kNVGMessageGPUDidWake   iokit_vendor_specific_msg(0x4e02)   /* argument: 1 the GPU is back, 0 lost */

void NVGFramebuffer::initForPM()
{
    if (fPMInit) return;
    fPMInit = true;
    static IOPMPowerState st[kNVGFBPowerStates] = {
        { 1, kIOPMPreventSystemSleep, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
        { 1, kIOPMPreventSystemSleep, 0, IOPMPowerOn, 0, 0, 0, 0, 0, 0, 0, 0 },
        { 1, IOPMDeviceUsable | kIOPMPreventSystemSleep, IOPMPowerOn, IOPMPowerOn, 0, 0, 0, 0, 0, 0, 0, 0 },
    };
    /* With NVGRM's power management (on by default since the K1 of 13-dic; xnvgpm=0 turns it off) the RM saves the GPU
     * over system sleep and tells us before and after (message below): sleep is no longer refused. */
    int pm = 1;
    PE_parse_boot_argn("xnvgpm", &pm, sizeof pm);
    if (pm != 0)
        for (unsigned i = 0; i < kNVGFBPowerStates; i++) st[i].capabilityFlags &= ~kIOPMPreventSystemSleep;
    IOReturn r = registerPowerDriver(this, st, kNVGFBPowerStates);
    FBLOG("power driver: 0x%x", r);
    temporaryPowerClampOn();
    changePowerStateTo(kNVGFBDoze);
}

unsigned long NVGFramebuffer::maxCapabilityForDomainState(IOPMPowerFlags domainState)
{
    return (domainState & IOPMPowerOn) ? kNVGFBWake : kNVGFBSleep;
}

unsigned long NVGFramebuffer::initialPowerStateForDomainState(IOPMPowerFlags domainState)
{
    return (domainState & IOPMPowerOn) ? kNVGFBWake : kNVGFBSleep;
}

unsigned long NVGFramebuffer::powerStateForDomainState(IOPMPowerFlags domainState)
{
    return (domainState & IOPMPowerOn) ? getPowerState() : kNVGFBSleep;
}

IOReturn NVGFramebuffer::getAttribute(IOSelect a, uintptr_t *v)
{
    switch (a) {
    case kIOHardwareCursorAttribute: {   /* 1 only when the device can show a premultiplied A8R8G8B8 cursor */
        bool cap = false;
        readGated([&]() -> IOReturn { cap = cursorCapable(); return kIOReturnSuccess; });
        if (v) *v = cap ? 1 : 0;
        return kIOReturnSuccess;
    }
    case kIORedGammaScaleAttribute_NVGFB:
    case kIOGreenGammaScaleAttribute_NVGFB:
    case kIOBlueGammaScaleAttribute_NVGFB:
        /* CoreDisplay asks for the per-channel scale at the login window and, unanswered, skips the display's calibration
         * profile until a session sets one. 1.0 in 16.16 fixed point unless WindowServer set another. */
        if (v) *v = fGammaScale[a == kIOGreenGammaScaleAttribute_NVGFB ? 1 : a == kIOBlueGammaScaleAttribute_NVGFB ? 2 : 0];
        return kIOReturnSuccess;
    case kIOFBVariableRefreshRate: {
        IOReturn r = kIOReturnUnsupported;
        if (!fVrrArg) return r;
        readGated([&]() -> IOReturn {
            const struct nvgfb_display *p = activeDisplay();
            if (p && p->vrr && fGc && fD->gc == fGc) { if (v) *v = fGc->vrr_on ? 1 : 0; r = kIOReturnSuccess; }
            return kIOReturnSuccess;
        });
        return r;
    }
    case kIOPowerAttribute:
        if (v) { *v = 0; readGated([&]() -> IOReturn { *v = (fLit && fD->head_on) ? 2 : 0; return kIOReturnSuccess; }); }
        return kIOReturnSuccess;
    default: return IOFramebuffer::getAttribute(a, v);
    }
}
