/* Display audio association (framebuffer <-> HDA pin), adapted from nullmoth/nvidia-macos-driver
 * kexts/NVRMFB/fb/{nvrm-fb.cpp,nvrm-audio-auto.inc}. Copyright (c) 2026 NullMoth Systems.
 * SPDX-License-Identifier: GPL-3.0-only
 * Does nothing unless NMHDA (kernel/audio/nmhda) is loaded and publishes its topology service. */

/* The NMHDA service whose HD Audio function shares slot and parent with our GPU. No IOPCIFamily symbols needed. */
static IOService *nvgfbTopologyService(IORegistryEntry *entry)
{
    while (entry && !entry->metaCast("IOPCIDevice")) entry = entry->getParentEntry(gIOServicePlane);
    if (!entry || !entry->getLocation(gIOServicePlane)) return nullptr;
    OSDictionary *match = IOService::serviceMatching(NMHDA_TOPOLOGY_SERVICE);
    if (!match) return nullptr;
    OSIterator *it = IOService::getMatchingServices(match);
    match->release();
    if (!it) return nullptr;
    const unsigned long slot = strtoul(entry->getLocation(gIOServicePlane), nullptr, 16);
    IOService *found = nullptr;
    while (auto object = it->getNextObject()) {
        auto service = OSDynamicCast(IOService, object);
        auto controller = service ? service->getProvider() : nullptr;
        auto hda = controller ? controller->getProvider() : nullptr;
        const char *loc = hda ? hda->getLocation(gIOServicePlane) : nullptr;
        if (loc && strtoul(loc, nullptr, 16) == slot &&
            hda->getParentEntry(gIOServicePlane) == entry->getParentEntry(gIOServicePlane)) {
            service->retain(); found = service; break;
        }
    }
    it->release();
    return found;
}

void NVGFramebuffer::audioRetry(uint32_t ms)
{
    if (!fAudCall || fStopping) return;
    uint64_t dl; clock_interval_to_deadline(ms, kMillisecondScale, &dl);
    retain(); if (thread_call_enter_delayed(fAudCall, dl)) release();
}

void NVGFramebuffer::audioFire(thread_call_param_t p, thread_call_param_t)
{
    NVGFramebuffer *fb = (NVGFramebuffer *)p;
    OSData *data = nullptr;
    bool changed = false;
    IOService *service = fb->fStopping ? nullptr : nvgfbTopologyService(fb->getProvider());
    if (service) {   /* HDA may wait for its work loop: never hold our gate across this call */
        uint64_t generation = 1;
        const OSSymbol *name = OSSymbol::withCString(NMHDA_TOPOLOGY_READ);
        if (name) { service->callPlatformFunction(name, false, &generation, &data, nullptr, nullptr); name->release(); }
        service->release();
        if (!fb->fStopping && fb->fGate)
            fb->fGate->runAction([](OSObject *o, void *d, void *c, void *, void *) -> IOReturn {
                *(bool *)c = static_cast<NVGFramebuffer *>(o)->associateAudio(static_cast<OSData *>(d));
                return kIOReturnSuccess;
            }, data, &changed);
    }
    OSSafeReleaseNULL(data);
    if (changed) fb->notifyConnection(true);
    /* NMHDA publishes its service only when the user activates it, long after boot: keep looking, slowly. */
    if (!service) { fb->fAudTries = 0; if (!fb->fStopping) fb->audioRetry(10000); }
    else if (fb->fAudValid && !fb->fAudExact && fb->fAudTries++ < 6) fb->audioRetry(300);
    fb->release();
}

/* Gate held. Returns true when the published association changed. */
bool NVGFramebuffer::associateAudio(OSData *data)
{
    static const char *const keys[] = { "nvda-eld", "hda-gfx", "connector-type", "port-number", "av-signal-type",
                                        "audio-codec-info", "IODisplayEDID" };
    if (!fD || !fAudio || fStopping) return false;
    NvU32 di = fD->active_disp != NVGFB_NO_INDEX ? fD->active_disp : nvgfb_pick_display(fD);
    const struct nvgfb_display *d = di < fD->ndisplays ? &fD->disp[di] : nullptr;
    const struct nvgau_port *port = nullptr;
    unsigned external = 0;
    for (NvU32 i = 0; i < fD->ndisplays; i++) if (fD->disp[i].connected && !fD->disp[i].internal) external++;
    for (unsigned k = 0; d && d->connected && !d->internal && k < NVGAU_MAX_PORTS; k++)
        if (fAudio->p[k].used && fAudio->p[k].id == d->connector && fAudio->p[k].audio_on) port = &fAudio->p[k];
    const NMHDATopology *t = data && data->getLength() == sizeof(NMHDATopology) ?
        static_cast<const NMHDATopology *>(data->getBytesNoCopy()) : nullptr;
    if (t && !nvrm_audio_snapshot_current(t->version, t->generation, 1, t->unavailable, t->truncated, t->count)) t = nullptr;

    uint8_t codec[4] = {};
    bool valid = false, exact = false;
    if (port && t && !d->mst) {
        nvrm_audio_identity me = {};
        nvrm_audio_identity_parse(port->eld, port->eld_len, &me);
        int match = -1; unsigned matches = 0;
        for (unsigned i = 0; me.sad_count && i < t->count && i < NMHDA_MAX_PINS; i++) {
            const NMHDAPin &pin = t->pins[i];
            nvrm_audio_identity id = {};
            if ((pin.sense & 0xc0000000u) != 0xc0000000u || pin.eldSize > NMHDA_ELD_BYTES) continue;
            nvrm_audio_identity_parse(pin.eld, pin.eldSize, &id);
            if (id.sad_count && nvrm_audio_identity_equal(&me, &id)) { match = (int)i; matches++; }
        }
        if (matches == 1) exact = true;
        else match = -1;
        if (match < 0 && external == 1) {   /* one display: the pin that reports presence */
            uint32_t sense[NMHDA_MAX_PINS] = {};
            for (unsigned i = 0; i < t->count && i < NMHDA_MAX_PINS; i++) sense[i] = t->pins[i].sense;
            match = nvrm_audio_presence_pin(sense, t->count);
        }
        if (match >= 0) { codec[0] = t->pins[match].codec; codec[1] = t->pins[match].function; codec[2] = t->pins[match].pin; valid = true; }
    }
    if (!valid && port && nvrm_audio_fallback_allowed(external, d->mst, 0)) { codec[1] = 1; codec[2] = 4; valid = true; }
    uint8_t number[4] = {};
    if (valid && !nvrm_audio_port_number(codec[2], external, &number[0])) valid = false;
    fAudExact = exact;
    const bool changed = valid != fAudValid || (valid && memcmp(fAudCodec, codec, 4) != 0);
    if (!changed) return false;
    fAudValid = valid; memcpy(fAudCodec, codec, 4);
    for (const char *key : keys) removeProperty(key);
    if (!valid) return true;

    const NvU32 type = d->connector_type == NVKMS_CONNECTOR_TYPE_HDMI ? 0x800 : 0x400;
    OSObject *pairing = nullptr;
    for (IORegistryEntry *e = getProvider(); e && !pairing; e = e->getParentEntry(gIOServicePlane))
        if (e->metaCast("IOPCIDevice")) { pairing = e->copyProperty("hda-gfx"); break; }
    if (pairing) { setProperty("hda-gfx", pairing); pairing->release(); }
    else setProperty("hda-gfx", "onboard-1");
    NvU8 connector[4] = { (NvU8)type, (NvU8)(type >> 8), 0, 0 }, signal[4] = { 8, 0, 0, 0 };
    setProperty("nvda-eld", const_cast<uint8_t *>(port->eld), port->eld_len);
    setProperty("connector-type", connector, 4);
    setProperty("port-number", number, 4);
    setProperty("av-signal-type", signal, 4);
    setProperty("audio-codec-info", codec, 4);
    setProperty("IODisplayEDID", const_cast<uint8_t *>(d->edid), d->edid_len);
    FBLOG("audio: connector 0x%x %s codec %u fg %u pin 0x%x (%s)", d->connector, type == 0x800 ? "HDMI" : "DP",
          codec[0], codec[1], codec[2], exact ? "ELD match" : "presence/fallback");
    return true;
}
