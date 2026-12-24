/* ---- KAPI callbacks: count and schedule, nothing else ---------------------------------------------------------- */

void NVGFramebuffer::kapiEvent(const struct NvKmsKapiEvent *e)
{
    NVGFramebuffer *fb = (NVGFramebuffer *)e->privateData;
    if (!fb) return;
    switch (e->type) {
    case NVKMS_EVENT_TYPE_FLIP_OCCURRED:
        if ((SInt32)e->u.flipOccurred.head == fb->fHead && e->u.flipOccurred.layer == NVKMS_KAPI_LAYER_PRIMARY_IDX) {
            OSIncrementAtomic(&fb->fFlipEvents);
            fb->kickOnce(fb->fFlipCall, &fb->fFlipOnce);
        }
        break;
    case NVKMS_EVENT_TYPE_DPY_CHANGED:
    case NVKMS_EVENT_TYPE_DYNAMIC_DPY_CONNECTED:
        fb->kick(fb->fHotplugCall);
        break;
    default:
        break;
    }
}

void NVGFramebuffer::kapiVblank(NvU64 data, NvU64 timestamp)
{
    NVGFramebuffer *fb = (NVGFramebuffer *)(uintptr_t)data;   /* NVKMS lock held: no KAPI calls here */
    OSIncrementAtomic64(&fb->fVblCount);
    fb->fVblStampNs = timestamp;
    /* Delivered whenever a handler is registered, whatever setInterruptState said: the reference driver ignores that state too
     * (NVRMNVDAFramebuffer::setInterruptState returns success and the vblank always fires). Gating on it left the apps
     * without a display-link tick once IOGraphics had switched it off (K1 24H241 14:59: apps stopped refreshing, WindowServer
     * idle, until another event woke them). */
    if (__atomic_load_n(&fb->fVblReg, __ATOMIC_ACQUIRE)) {
        if (__atomic_exchange_n(&fb->fVblBusy, 1u, __ATOMIC_ACQUIRE)) OSIncrementAtomic64(&fb->fVblDropped);
        else fb->kick(fb->fVblCall);
    }
    if (fb->fD && fb->fD->flip.queued != NVGFB_NO_INDEX) {   /* a hint; gPoll decides */
        if (__atomic_exchange_n(&fb->fPollBusy, 1u, __ATOMIC_ACQUIRE)) OSIncrementAtomic64(&fb->fPollDropped);
        else fb->kick(fb->fPollCall);
    }
}

void NVGFramebuffer::pollFire(thread_call_param_t p, thread_call_param_t)
{
    NVGFramebuffer *fb = (NVGFramebuffer *)p;
    if (!fb->fStopping && fb->fGate) fb->fGate->runAction(gPoll);
    __atomic_store_n(&fb->fPollBusy, 0u, __ATOMIC_RELEASE);
    fb->release();
}

IOReturn NVGFramebuffer::gPoll(OSObject *o, void *, void *, void *, void *)
{
    NVGFramebuffer *fb = (NVGFramebuffer *)o;
    if (!fb->fOpened) return kIOReturnSuccess;
    const NvU64 by_notif = fb->fD->flip.by_notifier, hard = fb->fD->flip.hard_abandons;
    if (nvgfb_flip_vblank(fb->fD, fb->fVblStampNs)) {
        const struct nvgfb_flip *f = &fb->fD->flip;
        if (f->hard_abandons != hard)
            FBLOG("flip: cancelled flip had no witness after %u vblanks: dropped, its memory stays busy", NVGFB_CANCEL_VBLANKS);
        else if (f->by_notifier != by_notif && (f->by_notifier <= 8 || !(f->by_notifier & 63)))
            FBLOG("flip: latched by notifier (%llu by notifier, %llu by event, %llu events, %llu stale)",
                  f->by_notifier, f->by_event, f->events, f->stale_events);
        fb->publishFlipStats();
    } else if (fb->fD->flip.waited_vblanks && !(fb->fD->flip.waited_vblanks % 60)) {
        FBLOG("flip: pending for %u vblanks (queued %u, ext sem %u index %u released %u, producer callbacks %lld, cancelled %u)",
              fb->fD->flip.waited_vblanks, fb->fD->flip.queued, fb->fD->ext.sem_used, fb->fD->ext.sem_index,
              fb->fD->ext.sem_released, (long long)fb->fSemCallbacks, fb->fD->flip.cancelled);
        fb->publishFlipStats();
    }
    return kIOReturnSuccess;
}

/* ioreg "nvgfb-flips": what witnessed each flip (K1 boot 15 left one without a done). Gate only. */
void NVGFramebuffer::publishFlipStats()
{
    const struct nvgfb_flip *f = &fD->flip;
    OSDictionary *d = OSDictionary::withCapacity(16);
    if (!d) return;
    struct { const char *k; unsigned long long v; } kv[] = {
        { "submitted", f->submitted }, { "completed", f->completed }, { "events", f->events },
        { "by-event", f->by_event }, { "by-notifier", f->by_notifier }, { "stale-events", f->stale_events },
        { "event-only", f->event_only },
        { "producer-callbacks", (unsigned long long)fSemCallbacks }, { "sem-signals", f->sem_signals },
        { "sem-stale", f->sem_stale }, { "cancels", f->cancels }, { "hard-abandons", f->hard_abandons },
        { "pending", f->queued != NVGFB_NO_INDEX }, { "nocommits", f->nocommits }, { "waited-vblanks", f->waited_vblanks },
        { "notifier", fNotif != nullptr }, { "vblanks", (unsigned long long)fVblCount },
        { "vbl-delivered", (unsigned long long)fVblDelivered }, { "vbl-registers", (unsigned long long)fVblRegs }, { "vbl-dropped", (unsigned long long)fVblDropped }, { "poll-dropped", (unsigned long long)fPollDropped },
        { "vbl-state-changes", (unsigned long long)fVblStates }, { "vbl-on", __atomic_load_n(&fVblOn, __ATOMIC_ACQUIRE) ? 1ull : 0ull },
        /* gamma, hardware cursor and VRR (nvgfb_gc): what a K1 needs to see that they ran */
        { "gamma-commits", fGc ? fGc->gamma_commits : 0 }, { "gamma-fails", fGc ? fGc->gamma_fails : 0 },
        { "cursor-commits", fGc ? fGc->cursor_commits : 0 }, { "cursor-fails", fGc ? fGc->cursor_fails : 0 },
        { "vrr-on", fGc ? (unsigned long long)fGc->vrr_on : 0 },
    };
    for (unsigned i = 0; i < sizeof kv / sizeof kv[0]; i++) {
        OSNumber *n = OSNumber::withNumber(kv[i].v, 64);
        if (n) { d->setObject(kv[i].k, n); n->release(); }
    }
    setProperty("nvgfb-flips", d);
    d->release();
}

void NVGFramebuffer::vblFire(thread_call_param_t p, thread_call_param_t)
{
    NVGFramebuffer *fb = (NVGFramebuffer *)p;
    IOFBInterruptProc proc = nullptr; OSObject *target = nullptr; void *ref = nullptr;
    if (fb->fConnLock && !fb->fStopping) {
        IOLockLock(fb->fConnLock);
        if (fb->fVblProc) {
            proc = fb->fVblProc; target = fb->fVblTarget; ref = fb->fVblRef;
            if (target) target->retain();
        }
        IOLockUnlock(fb->fConnLock);
    }
    if (proc && !fb->fStopping) { OSIncrementAtomic64(&fb->fVblDelivered); proc(target, ref); }
    if (target) target->release();
    __atomic_store_n(&fb->fVblBusy, 0u, __ATOMIC_RELEASE);
    fb->release();   /* the retain kick() took */
}

void NVGFramebuffer::hotplugFire(thread_call_param_t p, thread_call_param_t)
{
    NVGFramebuffer *fb = (NVGFramebuffer *)p;
    if (fb->fWait && fb->fOpenWanted && !fb->fFbStarted) fb->publishDeferred();   /* debug.nvgfb_open=1 */
    else if (!fb->fStopping && fb->ensureGate()) {
        bool changed = false;
        fb->fGate->runAction(gHotplug, &changed);
        fb->notifyConnection(changed);  /* never under the framebuffer gate */
    }
    fb->release();
}

void NVGFramebuffer::flipFire(thread_call_param_t p, thread_call_param_t)
{
    NVGFramebuffer *fb = (NVGFramebuffer *)p;
    nvgfb_once_begin(&fb->fFlipOnce);
    if (!fb->fStopping && fb->fGate) fb->fGate->runAction(gFlipDone);
    fb->againOnce(fb->fFlipCall, &fb->fFlipOnce);
    fb->release();
}

IOReturn NVGFramebuffer::gFlipDone(OSObject *o, void *, void *, void *, void *)
{
    NVGFramebuffer *fb = (NVGFramebuffer *)o;
    SInt32 n = OSAddAtomic(0, &fb->fFlipEvents);
    while (n-- > 0) {
        OSDecrementAtomic(&fb->fFlipEvents);
        if (fb->fOpened && nvgfb_flip_event(fb->fD, fb->fVblStampNs) && fb->fD->flip.by_event <= 8)
            FBLOG("flip: latched by FLIP_OCCURRED event (%llu)", fb->fD->flip.by_event);
    }
    return kIOReturnSuccess;
}

IOReturn NVGFramebuffer::gHotplug(OSObject *o, void *notification, void *, void *, void *)
{
    NVGFramebuffer *fb = (NVGFramebuffer *)o;
    SnapOnExit snap_ = { fb };
    if (fb->fStopping) return kIOReturnNotReady;
    if (!fb->fOpened) {
        if (!fb->fOpenWanted) return kIOReturnNotReady;
        IOReturn r = gEnable(o, nullptr, nullptr, nullptr, nullptr);   /* debug.nvgfb_open=1, or early from start() */
        FBLOG("open %s: 0x%x, lit %d", fb->fWait ? "on request" : "early (start)", r, fb->fLit);
        if (notification) *static_cast<bool *>(notification) = true;
        return r;
    }
    NvU32 changed = 0;
    uint64_t now;
    clock_interval_to_deadline(0, kMillisecondScale, &now);
    const bool pending = fb->fHP.state != NVGFB_HP_READY;
    const bool confirm = fb->fHotplugDeadline && now >= fb->fHotplugDeadline;
    enum nvgfb_status s = nvgfb_enumerate_guarded(fb->fD, &changed, confirm ? NV_TRUE : NV_FALSE);
    FBLOG("hotplug: %s, changed 0x%x, displays %u", nvgfb_status_name(s), changed, fb->fD->ndisplays);
    if (s != NVGFB_OK) changed = NVGFB_CHANGED_PENDING;
    if ((changed & (NVGFB_CHANGED_PENDING | NVGFB_CHANGED_STALE)) && !fb->fHotplugDeadline)
        clock_interval_to_deadline(NVGFB_HP_DEBOUNCE_MS, kMillisecondScale, &fb->fHotplugDeadline);
    NvU32 delay = nvgfb_hp_step(&fb->fHP, changed, confirm ? NV_TRUE : NV_FALSE);
    if (changed & (NVGFB_CHANGED_PENDING | NVGFB_CHANGED_STALE)) {
        fb->setProperty("NVGFBHotplugPending", kOSBooleanTrue);
        fb->setProperty("NVGFBHotplugState", (unsigned long long)fb->fHP.state, 32);
        fb->setProperty("NVGFBHotplugRetries", (unsigned long long)fb->fHP.retries, 32);
        if (delay && fb->fHotplugCall && !fb->fStopping) {
            uint64_t next;
            if (fb->fHP.state == NVGFB_HP_DEBOUNCE) next = fb->fHotplugDeadline;
            else clock_interval_to_deadline(delay, kMillisecondScale, &next);
            fb->retain();
            if (thread_call_enter_delayed(fb->fHotplugCall, next)) fb->release();
        }
        FBLOG("hotplug: state %u retry %u delay %u ms (zero: event only)",
              (unsigned)fb->fHP.state, fb->fHP.retries, delay);
        return kIOReturnSuccess;
    }
    fb->fHotplugDeadline = 0;
    fb->setProperty("NVGFBHotplugPending", kOSBooleanFalse);
    fb->setProperty("NVGFBHotplugState", (unsigned long long)NVGFB_HP_READY, 32);
    fb->setProperty("NVGFBHotplugRetries", 0ull, 32);
    if (pending && !(changed & NVGFB_CHANGED_ACTIVE) && fb->fLit &&
        fb->fD->flip.front == 0 && fb->fD->flip.queued == NVGFB_NO_INDEX) {
        IOReturn r = fb->lightMode(fb->fD->active_disp, fb->fD->mode);
        FBLOG("hotplug: recovered, relight %#x", r);
        if (r != kIOReturnSuccess) return r;
        changed |= NVGFB_CHANGED_CONNECTION;
    }
    fb->publishAudio();
    if (changed & NVGFB_CHANGED_ACTIVE) {
        nvgfb_flip_abandon(fb->fD);              /* the head is gone: its pending flip will never latch */
        fb->setProperty("NVGFBScanoutReady", kOSBooleanFalse);
        fb->vblankUnregister(); fb->fLit = false; fb->fHead = -1;
    }
    if (!fb->fLit) {                             /* dark (unplugged, or nothing connected at enable): light what is there */
        NvU32 di = nvgfb_pick_display(fb->fD);
        if (di == NVGFB_NO_INDEX && fb->fBootLooks && !fb->fEverLit) fb->bootLookAgain();   /* F3: still nothing since boot */
        if (di != NVGFB_NO_INDEX && fb->lightMode(di, nvgfb_start_mode(&fb->fD->disp[di], nvgfbHz())) == kIOReturnSuccess) changed |= NVGFB_CHANGED_ACTIVE;
        else if (di != NVGFB_NO_INDEX && !fb->fEverLit) fb->bootLookAgain();   /* F18: the first mode set refused again */
    }
    fb->publishEdid();                           /* after a relight too: the EDID of the display now active */
    if (changed && notification) *static_cast<bool *>(notification) = true;
    return kIOReturnSuccess;
}
