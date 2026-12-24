/* ---- DDC/CI (audit PB13) --------------------------------------------------------------------------------------
 * The bus macOS sees (MonitorControl, BetterDisplay, DDC/CI brightness and input). IOGraphics makes the
 * IOFramebufferI2CInterface from kIOFBI2CInterfaceInfoKey when it opens the framebuffer, so the property goes up
 * before IOFramebuffer::start. Publishing calls nothing; each request goes to XnuNvgRM, and the RM does the transfer
 * (DP AUX or its I2C engine). boot-arg nvgddc=0 turns it off here and in XnuNvgRM. */
void NVGFramebuffer::publishDdcBus()
{
    int on = 1;
    PE_parse_boot_argn(NVG_DDC_OFF_ARG, &on, sizeof on);
    fDdc = false;
    if (!on) return;
    OSArray *buses = OSArray::withCapacity(1);
    OSDictionary *bus = OSDictionary::withCapacity(4);
    OSNumber *id = OSNumber::withNumber(0ull, 32), *type = OSNumber::withNumber((unsigned long long)kIOI2CBusTypeI2C, 32);
    OSNumber *tx = OSNumber::withNumber((unsigned long long)((1u << kIOI2CNoTransactionType) | (1u << kIOI2CSimpleTransactionType) |
                                                             (1u << kIOI2CDDCciReplyTransactionType)), 32);
    OSNumber *flags = OSNumber::withNumber(0ull, 32);
    if (buses && bus && id && type && tx && flags) {
        bus->setObject(kIOI2CInterfaceIDKey, id);
        bus->setObject(kIOI2CBusTypeKey, type);
        bus->setObject(kIOI2CTransactionTypesKey, tx);
        bus->setObject(kIOI2CSupportedCommFlagsKey, flags);
        buses->setObject(bus);
        fDdc = setProperty(kIOFBI2CInterfaceInfoKey, buses);
    }
    FBLOG("DDC/CI bus %s", fDdc ? "published" : "not published");
    OSSafeReleaseNULL(flags); OSSafeReleaseNULL(tx); OSSafeReleaseNULL(type); OSSafeReleaseNULL(id);
    OSSafeReleaseNULL(bus); OSSafeReleaseNULL(buses);
}

/* Under the gate: which GPU and display the bus is on now (a hotplug rewrites disp[]). Built-in panels have no
 * DDC/CI. */
IOReturn NVGFramebuffer::gDdcTarget(OSObject *o, void *gpu, void *display, void *, void *)
{
    NVGFramebuffer *fb = (NVGFramebuffer *)o;
    const struct nvgfb_display *p = fb->activeDisplay();
    if (!p || !fb->fD || p->internal || !p->connected) return kIOReturnNoDevice;
    *(UInt32 *)gpu = fb->fD->gpu_id;
    *(UInt32 *)display = (UInt32)p->handle;
    return kIOReturnSuccess;
}

IOReturn NVGFramebuffer::ddcTransfer(unsigned op, unsigned addr7, UInt8 *data, unsigned len)
{
    UInt32 gpu = 0, display = 0;
    if (!fGate || fGate->runAction(gDdcTarget, &gpu, &display) != kIOReturnSuccess) return kIOReturnNoDevice;
    IOService *rm = getProvider();
    while (rm && strcmp(rm->getMetaClass()->getClassName(), "XnuNvgRM") != 0) rm = rm->getProvider();
    const OSSymbol *fn = OSSymbol::withCString(NVG_DDC_FUNCTION);
    struct nvg_ddc_req *q = (struct nvg_ddc_req *)IOMallocZero(sizeof *q);
    IOReturn r = (rm && fn && q) ? kIOReturnSuccess : kIOReturnNoMemory;
    if (r == kIOReturnSuccess) {
        q->abi = NVG_DDC_ABI; q->gpu_id = gpu; q->display_id = display; q->op = op; q->addr7 = addr7; q->len = len;
        if (op == NVG_DDC_WRITE) memcpy(q->data, data, len);
        r = rm->callPlatformFunction(fn, false, q, nullptr, nullptr, nullptr);
        if (r == kIOReturnSuccess && op == NVG_DDC_READ) memcpy(data, q->data, len);
        if (r != kIOReturnSuccess)
            FBLOG("DDC %s 0x%02x len %u: 0x%x, RM status 0x%x", op == NVG_DDC_WRITE ? "write" : "read", addr7, len, r, q->status);
    }
    if (q) IOFree(q, sizeof *q);
    if (fn) fn->release();
    return r;
}

IOReturn NVGFramebuffer::doI2CRequest(UInt32 bus, struct IOI2CBusTiming *, struct IOI2CRequest *rq)
{
    if (!rq) return kIOReturnBadArgument;
    IOReturn res = kIOReturnSuccess;
    const bool send = rq->sendTransactionType != kIOI2CNoTransactionType && rq->sendBytes;
    const bool reply = rq->replyTransactionType != kIOI2CNoTransactionType && rq->replyBytes;
    if (!fDdc || bus != 0 || fStopping) res = kIOReturnUnsupported;
    else if ((rq->commFlags & kIOI2CUseSubAddressCommFlag) || (!send && !reply) ||
             (send && rq->sendTransactionType != kIOI2CSimpleTransactionType) ||
             (reply && rq->replyTransactionType != kIOI2CSimpleTransactionType &&
                       rq->replyTransactionType != kIOI2CDDCciReplyTransactionType)) res = kIOReturnUnsupportedMode;
    else if ((send && (!rq->sendBuffer || rq->sendBytes > NVG_DDC_MAX)) || (reply && !rq->replyBuffer)) res = kIOReturnBadArgument;
    if (res == kIOReturnSuccess && send) {
        const unsigned a = nvg_ddc_addr7(rq->sendAddress, 0);
        res = nvg_ddc_allowed(a, NVG_DDC_WRITE, rq->sendBytes)
            ? ddcTransfer(NVG_DDC_WRITE, a, (UInt8 *)(uintptr_t)rq->sendBuffer, rq->sendBytes) : kIOReturnNotPermitted;
    }
    if (res == kIOReturnSuccess && reply) {
        const unsigned a = nvg_ddc_addr7(rq->replyAddress ? rq->replyAddress : (rq->sendAddress | 1u), 1);
        const unsigned want = rq->replyBytes > NVG_DDC_MAX ? NVG_DDC_MAX : rq->replyBytes;
        if (send) {
            uint64_t ns = 0;
            absolutetime_to_nanoseconds(rq->minReplyDelay, &ns);
            IOSleep(nvg_ddc_delay_ms(ns));
        }
        res = nvg_ddc_allowed(a, NVG_DDC_READ, want)
            ? ddcTransfer(NVG_DDC_READ, a, (UInt8 *)(uintptr_t)rq->replyBuffer, want) : kIOReturnNotPermitted;
        if (res == kIOReturnSuccess)
            rq->replyBytes = rq->replyTransactionType == kIOI2CDDCciReplyTransactionType
                ? nvg_ddc_reply_len((const unsigned char *)(uintptr_t)rq->replyBuffer, want) : want;
    }
    rq->result = res;
    if (rq->completion) (*rq->completion)(rq);
    return res;
}

/* Connection notification outside the display gate. Snapshot registration
 * under a small lock, hold the OSObject target during the callback, and
 * never invoke external code while holding the lock. An in-flight callback
 * may finish after unregister, as with the existing VBL path. */
void NVGFramebuffer::notifyConnection(bool changed)
{
    if (!fConnLock || fStopping) return;
    IOFBInterruptProc proc = nullptr; OSObject *target = nullptr; void *ref = nullptr;
    IOLockLock(fConnLock);
    if (changed) fConnOwed = true;
    if (fConnOwed && fConnOn && fConnProc && !fStopping) {
        proc = fConnProc; target = fConnTarget; ref = fConnRef;
        if (target) target->retain();
        fConnOwed = false;
    }
    IOLockUnlock(fConnLock);
    if (proc && !fStopping) proc(target, ref);
    if (target) target->release();
}

/* ---- interrupts ---------------------------------------------------------------------------------------------- */

IOReturn NVGFramebuffer::registerForInterruptType(IOSelect type, IOFBInterruptProc proc, OSObject *target, void *ref, void **iref)
{
    if (type == kIOFBVBLInterruptType) {
        if (!fTable.registerVblankIntrCallback) return kIOReturnUnsupported;   /* never a timer posing as vblank */
        if (!proc || !fConnLock || fStopping) return kIOReturnBadArgument;
        IOLockLock(fConnLock);
        if (fVblProc) { IOLockUnlock(fConnLock); return kIOReturnBusy; }
        fVblProc = proc; fVblTarget = target; fVblRef = ref;
        __atomic_store_n(&fVblReg, true, __ATOMIC_RELEASE);
        OSIncrementAtomic64(&fVblRegs);
        __atomic_store_n(&fVblOn, true, __ATOMIC_RELEASE);
        IOLockUnlock(fConnLock);
        if (iref) *iref = (void *)&fVblProc;
        return kIOReturnSuccess;
    }
    if (type == kIOFBConnectInterruptType) {
        if (!fConnLock || fStopping) return kIOReturnNotReady;
        IOLockLock(fConnLock);
        fConnProc = proc; fConnTarget = target; fConnRef = ref; fConnOn = true;
        bool owed = fConnOwed;
        IOLockUnlock(fConnLock);
        if (iref) *iref = (void *)&fConnProc;
        if (owed) kick(fHotplugCall);
        return kIOReturnSuccess;
    }
    return kIOReturnUnsupported;
}

IOReturn NVGFramebuffer::unregisterInterrupt(void *iref)
{
    if (iref == (void *)&fVblProc && fConnLock) {
        IOLockLock(fConnLock);
        __atomic_store_n(&fVblOn, false, __ATOMIC_RELEASE);
        __atomic_store_n(&fVblReg, false, __ATOMIC_RELEASE);
        fVblProc = nullptr; fVblTarget = nullptr; fVblRef = nullptr;
        IOLockUnlock(fConnLock); return kIOReturnSuccess;
    }
    if (iref == (void *)&fConnProc && fConnLock) {
        IOLockLock(fConnLock); fConnOn = false; fConnProc = nullptr; fConnTarget = nullptr; fConnRef = nullptr;
        IOLockUnlock(fConnLock); return kIOReturnSuccess;
    }
    return kIOReturnBadArgument;
}

IOReturn NVGFramebuffer::setInterruptState(void *iref, UInt32 state)
{
    if (iref == (void *)&fVblProc && fConnLock) {
        IOLockLock(fConnLock);
        if (!fVblProc) { IOLockUnlock(fConnLock); return kIOReturnNotReady; }
        __atomic_store_n(&fVblOn, state != 0, __ATOMIC_RELEASE);
        OSIncrementAtomic64(&fVblStates);
        IOLockUnlock(fConnLock); return kIOReturnSuccess;
    }
    if (iref == (void *)&fConnProc && fConnLock) {
        IOLockLock(fConnLock); fConnOn = state != 0; bool owed = fConnOn && fConnOwed; IOLockUnlock(fConnLock);
        if (owed) kick(fHotplugCall);
        return kIOReturnSuccess;
    }
    return kIOReturnBadArgument;
}
