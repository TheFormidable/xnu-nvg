/* ---- modes ----------------------------------------------------------------------------------------------------- */
/* Mode IDs are 1 + index in the active display's list (sorted; stable for a given EDID). */
enum { NVGFB_HDR_ID = 0x1000 };   /* above any index, below macOS's own ids (0x80000000) */
static_assert(NVGFB_MAX_MODES < NVGFB_HDR_ID, "HDR mode ids collide with plain ones");

bool NVGFramebuffer::hdrListed(const struct nvgfb_display *p, NvU32 i) const
{
    return fHdrArg && fHdrSink && p && i < p->nmodes && p->native < p->nmodes && !p->modes[i].scaled &&
           p->modes[i].width == p->modes[p->native].width && p->modes[i].height == p->modes[p->native].height;
}

NvU32 NVGFramebuffer::hdrModeBase(IODisplayModeID id) const
{
    const NvU32 u = (NvU32)id;
    if (u < NVGFB_HDR_ID || !hdrListed(activeDisplay(), u - NVGFB_HDR_ID)) return NVGFB_NO_INDEX;
    return u - NVGFB_HDR_ID;
}

const struct nvgfb_display *NVGFramebuffer::activeDisplay() const
{
    if (!fD || !fOpened || fD->active_disp >= fD->ndisplays || fD->active_disp >= NVGFB_MAX_DISPLAYS) return nullptr;
    return &fD->disp[fD->active_disp];
}

NvU32 NVGFramebuffer::modeIndex(IODisplayModeID id) const
{
    const struct nvgfb_display *p = activeDisplay();
    if (!p) return NVGFB_NO_INDEX;
    if (id >= 1 && (NvU32)id <= p->nmodes) return (NvU32)id - 1;
    if (hdrModeBase(id) != NVGFB_NO_INDEX) return hdrModeBase(id);
    const int s = dtSlot(id);
    return s < 0 ? NVGFB_NO_INDEX : dtBase(fDt[s], nullptr);
}

int NVGFramebuffer::dtSlot(IODisplayModeID id) const
{
    if (!fXformArg) return -1;
    for (NvU32 i = 0; i < fNDt; i++) if ((IODisplayModeID)dtModeId(fDt[i]) == id) return (int)i;
    return -1;
}

static void dtReq(const IODetailedTimingInformationV2 &t, struct nvgfb_dtrot_req *r)
{
    r->pixel_clock = t.pixelClock; r->h_active = t.horizontalActive; r->v_active = t.verticalActive;
    r->h_scaled = t.horizontalScaled; r->v_scaled = t.verticalScaled; r->scaler_flags = t.scalerFlags;
    r->h_inset = t.horizontalScaledInset; r->v_inset = t.verticalScaledInset;
    r->borders = t.horizontalBorderLeft | t.horizontalBorderRight | t.verticalBorderTop | t.verticalBorderBottom;
}

NvU32 NVGFramebuffer::dtBase(const IODetailedTimingInformationV2 &t, const char **why) const
{
    const struct nvgfb_display *p = activeDisplay();
    if (why) *why = "no display";
    if (!p) return NVGFB_NO_INDEX;
    struct nvgfb_dtrot_raster ras[NVGFB_MAX_MODES];
    NvU32 map[NVGFB_MAX_MODES], n = 0;
    for (NvU32 i = 0; i < p->nmodes && n < NVGFB_MAX_MODES; i++) {
        if (p->modes[i].scaled) continue;
        ras[n].w = p->modes[i].width; ras[n].h = p->modes[i].height; ras[n].pixel_clock = p->modes[i].kmode.timings.pixelClockHz;
        map[n++] = i;
    }
    struct nvgfb_dtrot_req r;
    dtReq(t, &r);
    const bool hi = hidpiOn(p) && p->native < p->nmodes;
    const int k = nvgfb_dtrot_verdict(&r, ras, n, hi ? p->modes[p->native].width : 0, hi ? p->modes[p->native].height : 0, why);
    return k < 0 ? NVGFB_NO_INDEX : map[k];
}

/* CoreDisplay asks about each timing it builds; with kIOScaleCanRotate those include the rotated ones. */
/* The native (EDID preferred) mode's timing; all zero without one. */
static struct nvgfb_dt_totals dtNativeTotals(const struct nvgfb_display *p)
{
    for (NvU32 m = 0; p && m < p->nmodes; m++) {
        if (!p->modes[m].native) continue;
        const auto &k = p->modes[m].kmode.timings;
        return { k.pixelClockHz, p->modes[m].width, p->modes[m].height, k.hTotal, k.vTotal };
    }
    return {};
}

IOReturn NVGFramebuffer::validateDetailedTiming(void *description, IOByteCount size)
{
    IODetailedTimingInformationV2 *t = nullptr;
    if (size == sizeof(IOFBDisplayModeDescription)) t = &((IOFBDisplayModeDescription *)description)->timingInfo.detailedInfo.v2;
    else if (size == sizeof(IODetailedTimingInformationV2)) t = (IODetailedTimingInformationV2 *)description;
    if (!fXformArg || !t) return kIOReturnUnsupported;
    const char *why = nullptr;
    NvU32 base = NVGFB_NO_INDEX;
    readGated([&]() -> IOReturn { base = dtBase(*t, &why); return kIOReturnSuccess; });
    if (fDtLogs < 24 || base != NVGFB_NO_INDEX) {
        fDtLogs++;
        FBLOG("validateDetailedTiming %ux%u desktop %ux%u flags 0x%x dr 0x%x pclk %llu -> %s", (unsigned)t->horizontalActive,
              (unsigned)t->verticalActive, (unsigned)t->horizontalScaled, (unsigned)t->verticalScaled, (unsigned)t->scalerFlags,
              (unsigned)t->dynamicRange, (unsigned long long)t->pixelClock, base != NVGFB_NO_INDEX ? "OK" : why);
    }
    if (base == NVGFB_NO_INDEX) return kIOReturnUnsupportedMode;
    if (!t->minPixelClock) t->minPixelClock = t->pixelClock;
    if (!t->maxPixelClock) t->maxPixelClock = t->pixelClock;
    if (size == sizeof(IOFBDisplayModeDescription)) {
        IODisplayModeInformation *info = &((IOFBDisplayModeDescription *)description)->info;
        const UInt64 tot = (UInt64)(t->horizontalActive + t->horizontalBlanking) * (t->verticalActive + t->verticalBlanking);
        info->nominalWidth = t->horizontalScaled ? t->horizontalScaled : t->horizontalActive;
        info->nominalHeight = t->verticalScaled ? t->verticalScaled : t->verticalActive;
        info->refreshRate = tot ? (IOFixed1616)((t->pixelClock << 16) / tot) : 0;
        info->maxDepthIndex = 0;
        info->flags |= kDisplayModeAcceleratorBackedFlag;
    }
    return kIOReturnSuccess;
}

IOReturn NVGFramebuffer::setDetailedTimings(OSArray *array)
{
    if (!fXformArg) return kIOReturnUnsupported;
    if (!array) {
        readGated([&]() -> IOReturn { fNDt = 0; return kIOReturnSuccess; });
        removeProperty(kIOFBDetailedTimingsKey);
        return kIOReturnSuccess;
    }
    NvU32 kept = 0, offered = array->getCount();
    readGated([&]() -> IOReturn {
        const struct nvgfb_display *p = activeDisplay();
        fNDt = 0;
        bool twinKept = false;
        for (NvU32 i = 0; i < offered && fNDt < kNVGFBMaxDt; i++) {
            OSData *od = OSDynamicCast(OSData, array->getObject(i));
            if (!od || od->getLength() < sizeof(IODetailedTimingInformationV2)) continue;
            IODetailedTimingInformationV2 t;
            bcopy(od->getBytesNoCopy(), &t, sizeof t);
            const IODisplayModeID id = (IODisplayModeID)dtModeId(t);
            if (p && id >= 1 && (NvU32)id <= p->nmodes) continue;   /* would shadow a plain mode id */
            if (dtBase(t, nullptr) == NVGFB_NO_INDEX) continue;      /* not one of our rasters */
            struct nvgfb_dtrot_req r;
            dtReq(t, &r);
            const struct nvgfb_dt_totals nat = dtNativeTotals(p);
            const uint32_t ht = t.horizontalActive + t.horizontalBlanking, vt = t.verticalActive + t.verticalBlanking;
            if (nvgfb_dt_twins_native(&r, ht, vt, &nat)) {   /* a copy of the native mode: only one HDR10 one stays */
                if (twinKept || !nvgfb_dt_hdr_twin(t.dynamicRange == kIODynamicRangeHDR10, &r, ht, vt, &nat)) continue;
                twinKept = true;
            }
            FBLOG("setDetailedTimings: kept 0x%x raster %ux%u desktop %ux%u flags 0x%x dr 0x%x pclk %llu", (unsigned)id,
                  (unsigned)t.horizontalActive, (unsigned)t.verticalActive, (unsigned)t.horizontalScaled, (unsigned)t.verticalScaled,
                  (unsigned)t.scalerFlags, (unsigned)t.dynamicRange, (unsigned long long)t.pixelClock);
            fDt[fNDt++] = t;
        }
        kept = fNDt;
        if (fCurDtId && dtSlot(fCurDtId) < 0 && hdrModeBase(fCurDtId) == NVGFB_NO_INDEX) fCurDtId = 0;
        return kIOReturnSuccess;
    });
    setProperty(kIOFBDetailedTimingsKey, array);
    if (fXform & 1u) publishRotatedSizes();   /* WindowServer may have replaced the display's attributes since */
    FBLOG("setDetailedTimings: %u timings from macOS, %u kept", (unsigned)offered, (unsigned)kept);
    return kIOReturnSuccess;
}

/* CoreDisplay only builds rotated timings for the desktop sizes the display offers: with the axes swapped, give the
 * display nub (IODisplayConnect's child) the native raster as a scale resolution, which CoreDisplay turns; take back
 * only what this driver put there, so a display override's own HiDPI sizes stay. */
void NVGFramebuffer::rotFire(thread_call_param_t p, thread_call_param_t)
{
    NVGFramebuffer *me = (NVGFramebuffer *)p;
    if (!me->fStopping) {
        if (me->publishRotatedSizes()) {
            /* CoreDisplay built the mode list before the sizes were there: ask it to look again, once per rotation,
             * then look once more after 1 s in case WindowServer replaced the attributes. Not a connection change:
             * K1 14-dic (0642) WindowServer stopped presenting (black) after one, until the rotation was undone. */
            if (!me->fRotProbed && me->fRotSizesOurs) {
                me->fRotProbed = true;
                const IOReturn r = me->requestProbe(kIOFBUserRequestProbe);
                FBLOG("rotation 0x%x: sizes in place after %u tries, probe 0x%x", (unsigned)me->fXform, me->fRotTries, r);
                me->fRotTries = 0;
                uint64_t dl; clock_interval_to_deadline(1000, kMillisecondScale, &dl);
                me->retain(); if (thread_call_enter_delayed(me->fRotCall, dl)) me->release();
            }
        } else if (++me->fRotTries < 40) {
            uint64_t dl; clock_interval_to_deadline(250, kMillisecondScale, &dl);
            me->retain(); if (thread_call_enter_delayed(me->fRotCall, dl)) me->release();
        } else FBLOG("rotation 0x%x: the display never came back with its attributes (10 s)", (unsigned)me->fXform);
    }
    me->release();
}

bool NVGFramebuffer::publishRotatedSizes()
{
    NvU32 w = 0, h = 0;
    readGated([&]() -> IOReturn {
        const struct nvgfb_display *p = activeDisplay();
        if (p && p->native < p->nmodes) { w = p->modes[p->native].width; h = p->modes[p->native].height; }
        return kIOReturnSuccess;
    });
    /* the entry that holds WindowServer's IODisplayAttributes: the display under IODisplayConnect, searched through the
     * whole subtree (K1 14-dic: the direct child of IODisplayConnect was not it, "no display nub") */
    IORegistryEntry *disp = nullptr;
    if (IORegistryIterator *it = IORegistryIterator::iterateOver(this, gIOServicePlane, kIORegistryIterateRecursively)) {
        while (IORegistryEntry *e = it->getNextObject()) {
            OSObject *o = e->copyProperty("IODisplayAttributes");
            const bool hit = OSDynamicCast(OSDictionary, o) != nullptr;
            if (o) o->release();
            if (hit) { disp = e; disp->retain(); break; }
        }
        it->release();
    }
    if (!disp && fRotTries + 1 >= 40) {   /* say what the subtree and the IODisplayConnects hold, to find where the attributes live */
        char line[512]; size_t n = 0; line[0] = 0;
        if (IORegistryIterator *it = IORegistryIterator::iterateOver(this, gIOServicePlane, kIORegistryIterateRecursively)) {
            while (IORegistryEntry *e = it->getNextObject())
                n += (size_t)snprintf(line + n, n < sizeof line ? sizeof line - n : 0, " %s", e->getMetaClass()->getClassName());
            it->release();
        }
        FBLOG("rotation: subtree of %s:%s", getName(), line);
        if (OSIterator *gi = IOService::getMatchingServices(IOService::serviceMatching("IODisplayConnect"))) {
            while (IOService *c = OSDynamicCast(IOService, gi->getNextObject())) {
                IOService *par = c->getProvider();
                FBLOG("rotation: IODisplayConnect under %s (%s)", par ? par->getName() : "-", par == this ? "this" : "other");
                if (disp) continue;
                /* the attributes on the connect itself or below it */
                if (IORegistryIterator *ci = IORegistryIterator::iterateOver(c, gIOServicePlane, kIORegistryIterateRecursively)) {
                    for (IORegistryEntry *e = c; e && !disp; e = ci->getNextObject()) {
                        OSObject *o = e->copyProperty("IODisplayAttributes");
                        if (OSDynamicCast(OSDictionary, o) && par == this) { disp = e; disp->retain(); }
                        if (o) o->release();
                    }
                    ci->release();
                }
            }
            gi->release();
        }
    }
    if (!disp) { if (fRotTries == 0) FBLOG("rotation 0x%x: no entry with IODisplayAttributes yet", (unsigned)fXform); return false; }
    /* The scale-resolutions update below is adapted from the driver of reference (kexts/NVRMFB/fb/nvrm-fb.cpp).
     * Copyright (C) 2026 NullMoth Systems and contributors. SPDX-License-Identifier: GPL-3.0-only */
    const bool want = (fXform & 1u) && w && h;   /* kIOFBSwapAxes */
    OSObject *ao = disp->copyProperty("IODisplayAttributes");
    OSDictionary *attrs = OSDynamicCast(OSDictionary, ao);
    if (!attrs) { if (ao) ao->release(); disp->release(); return false; }
    const bool have = attrs->getObject("scale-resolutions") != nullptr;
    if (!want && (!have || !fRotSizesOurs)) { attrs->release(); disp->release(); return true; }
    OSDictionary *d = OSDictionary::withDictionary(attrs);
    attrs->release();
    if (!d) { disp->release(); return false; }
    if (!want) d->removeObject("scale-resolutions");
    else {
        /* entry: width, height, flags, 0, mode flags, big endian (the layout of a display override's scale-resolutions) */
        const UInt32 e[5] = { OSSwapHostToBigInt32(w), OSSwapHostToBigInt32(h), OSSwapHostToBigInt32(0x3), 0,
                              OSSwapHostToBigInt32(kDisplayModeValidForMirroringFlag) };
        OSData *od = OSData::withBytes(e, sizeof e);
        OSArray *a = od ? OSArray::withObjects((const OSObject **)&od, 1) : nullptr;
        if (od) od->release();
        if (!a) { d->release(); disp->release(); return false; }
        d->setObject("scale-resolutions", a);
        a->release();
    }
    fRotSizesOurs = want;
    disp->setProperty("IODisplayAttributes", d);
    d->release();
    FBLOG("rotation 0x%x: scale-resolutions %s (%ux%u) on %s", (unsigned)fXform, want ? "offered" : "withdrawn", w, h, disp->getName());
    disp->release();
    return true;
}

const char *NVGFramebuffer::getPixelFormats() { static const char f[] = IO32BitDirectPixels "\0"; return f; }

void NVGFramebuffer::logNotReady(const char *who)
{
    if (fNotReadyLogs >= 8) return;
    fNotReadyLogs++;
    FBLOG("%s: no display yet (opened %d, lit %d, active dpy %d, mode %d)", who, fOpened, fLit,
          fD ? (int)fD->active_disp : -2, fD ? (int)fD->mode : -2);
}

IOItemCount NVGFramebuffer::getDisplayModeCount()
{
    IOItemCount count = 0;
    readGated([&]() -> IOReturn {
        const struct nvgfb_display *p = activeDisplay();
        count = p ? p->nmodes + (fXformArg ? fNDt : 0) : 0;
        for (NvU32 i = 0; p && i < p->nmodes; i++) if (hdrListed(p, i)) count++;
        return kIOReturnSuccess;
    });
    return count;
}

IOReturn NVGFramebuffer::getDisplayModes(IODisplayModeID *all)
{
    return readGated([&]() -> IOReturn {
    const struct nvgfb_display *p = activeDisplay();
    if (!p || !all) return kIOReturnNotReady;
    NvU32 k = 0;
    for (NvU32 i = 0; i < p->nmodes; i++) all[k++] = (IODisplayModeID)(i + 1);
    for (NvU32 i = 0; i < p->nmodes; i++) if (hdrListed(p, i)) all[k++] = (IODisplayModeID)(NVGFB_HDR_ID + i);
    if (fXformArg) for (NvU32 i = 0; i < fNDt; i++) all[k++] = (IODisplayModeID)dtModeId(fDt[i]);
    return kIOReturnSuccess;
    });
}

IOReturn NVGFramebuffer::getInformationForDisplayMode(IODisplayModeID mode, IODisplayModeInformation *info)
{
    return readGated([&]() -> IOReturn {
    NvU32 mi = modeIndex(mode);
    if (mi == NVGFB_NO_INDEX || !info) return kIOReturnBadArgument;
    const struct nvgfb_mode *m = &activeDisplay()->modes[mi];
    bzero(info, sizeof *info);
    info->nominalWidth = m->width;
    info->nominalHeight = m->height;
    info->refreshRate = (IOFixed1616)(((UInt64)m->refresh_mhz << 16) / 1000u);
    info->maxDepthIndex = 0;
    info->flags = kDisplayModeValidFlag | kDisplayModeSafeFlag |
                  (m->native ? (kDisplayModeDefaultFlag | kDisplayModeNativeFlag) : 0);   /* native = EDID preferred */
    /* As the reference: every mode of the native raster is a default one. With HDR, CoreDisplay takes the mark off the
     * EDID-preferred mode and CoreGraphics lists no HDR10 timing, so one mark alone leaves Settings > Displays without a
     * default mode ("_defaultMode is nil", reinicio27); the other refresh rates keep theirs. */
    const struct nvgfb_display *ad = activeDisplay();
    if (!m->scaled && ad->native < ad->nmodes && m->width == ad->modes[ad->native].width && m->height == ad->modes[ad->native].height)
        info->flags |= kDisplayModeDefaultFlag;
    info->imageWidth = (UInt16)(m->kmode.timings.widthMM > 0xffff ? 0xffff : m->kmode.timings.widthMM);
    info->imageHeight = (UInt16)(m->kmode.timings.heightMM > 0xffff ? 0xffff : m->kmode.timings.heightMM);
    if (hdrModeBase(mode) != NVGFB_NO_INDEX) info->flags = kDisplayModeValidFlag | kDisplayModeSafeFlag;   /* never default */
    const int ds = dtSlot(mode);
    if (ds >= 0) {   /* a rotated or scaled timing: WindowServer draws the desktop and the head fits it into the raster */
        info->nominalWidth = fDt[ds].horizontalScaled ? fDt[ds].horizontalScaled : fDt[ds].horizontalActive;
        info->nominalHeight = fDt[ds].verticalScaled ? fDt[ds].verticalScaled : fDt[ds].verticalActive;
        info->flags = kDisplayModeValidFlag | kDisplayModeSafeFlag | kDisplayModeAcceleratorBackedFlag;
        /* a desktop of another size than the raster (turned when the axes are swapped) stays out of macOS's mode list,
         * and no HiDPI size shows, without ValidForHiRes (as the reference; K1 23-dic: 2560x1440 on 1080p validated,
         * no HiDPI mode offered) */
        const bool turned = (fDt[ds].scalerFlags & NVGFB_SCALE_SWAP_AXES) != 0;
        if (fDt[ds].horizontalScaled && fDt[ds].verticalScaled &&
            (fDt[ds].horizontalScaled != (turned ? fDt[ds].verticalActive : fDt[ds].horizontalActive) ||
             fDt[ds].verticalScaled != (turned ? fDt[ds].horizontalActive : fDt[ds].verticalActive)))
            info->flags |= kDisplayModeNotPresetFlag | kDisplayModeValidForHiResFlag;
    }
    return kIOReturnSuccess;
    });
}

IOReturn NVGFramebuffer::getPixelInformation(IODisplayModeID mode, IOIndex depth, IOPixelAperture ap, IOPixelInformation *pi)
{
    return readGated([&]() -> IOReturn {
    /* The family's initial mode-0 query means current here, but only if a
     * real mode has already been programmed. Never allow mode 0 to set one. */
    NvU32 mi = mode == 0 && activeDisplay() && fD->mode < activeDisplay()->nmodes
             ? fD->mode : modeIndex(mode);
    if (mi == NVGFB_NO_INDEX || depth != 0 || ap != kIOFBSystemAperture || !pi) {
        if (__atomic_fetch_add(&fPixelRejectLogs, 1u, __ATOMIC_RELAXED) < 16)
            FBLOG("getPixelInformation refused: mode 0x%x depth %u aperture %u info %s opened %d lit %d active %d current %d",
                  (unsigned)mode, (unsigned)depth, (unsigned)ap, pi ? "yes" : "no", fOpened, fLit,
                  fD ? (int)fD->active_disp : -2, fD ? (int)fD->mode : -2);
        return kIOReturnBadArgument;
    }
    const struct nvgfb_mode *m = &activeDisplay()->modes[mi];
    bzero(pi, sizeof *pi);
    NvU32 sw = 0;
    nvgfb_scanout_dims_rot(fD, activeDisplay(), &sw, nullptr);
    pi->bytesPerRow = nvgfb_pitch(sw, 4, fD->caps.pitch_align);   /* the shared scanout buffer's pitch (largest mode) */
    pi->bitsPerPixel = 32;
    pi->pixelType = kIORGBDirectPixels;
    pi->componentCount = 3;
    pi->bitsPerComponent = 8;
    pi->componentMasks[0] = 0x00ff0000; pi->componentMasks[1] = 0x0000ff00; pi->componentMasks[2] = 0x000000ff;
    strlcpy(pi->pixelFormat, IO32BitDirectPixels, sizeof pi->pixelFormat);
    NvU32 aw = 0, ah = 0;
    nvgfb_src_dims(fD, m, &aw, &ah);   /* the size WindowServer draws: sides swapped at 90/270 */
    if (fD->desk_w && mode && dtSlot(mode) < 0) { aw = m->width; ah = m->height; }   /* a plain mode asked while a HiDPI one is on */
    {   /* a rotated timing (mode 0 = current): the turned desktop */
        const int ds = dtSlot(mode ? mode : fCurDtId);
        if (ds >= 0 && (mode || fCurDtId)) {
            nvgfb_dtrot_desktop(m->width, m->height, fDt[ds].scalerFlags, &aw, &ah);
            const bool hi = hidpiOn(activeDisplay()) && !(fDt[ds].scalerFlags & NVGFB_SCALE_ROTATE_MASK) &&
                            fDt[ds].horizontalScaled > m->width;
            if (hi) { aw = fDt[ds].horizontalScaled; ah = fDt[ds].verticalScaled; }
            pi->bytesPerRow = nvgfb_pitch(hi && sw > aw ? sw : aw, 4, fD->caps.pitch_align);
        }
    }
    pi->activeWidth = aw;
    pi->activeHeight = ah;
    return kIOReturnSuccess;
    });
}

IOReturn NVGFramebuffer::getCurrentDisplayMode(IODisplayModeID *mode, IOIndex *depth)
{
    return readGated([&]() -> IOReturn {
    /* the last mode set, also while a hotplug relights it: CoreDisplay otherwise asks for mode 0 */
    const struct nvgfb_display *p = activeDisplay();
    if (!p || fD->mode == NVGFB_NO_INDEX || fD->mode >= p->nmodes) { logNotReady("getCurrentDisplayMode"); return kIOReturnNotReady; }
    if (mode) *mode = fCurDtId && (dtSlot(fCurDtId) >= 0 || hdrModeBase(fCurDtId) != NVGFB_NO_INDEX) && modeIndex(fCurDtId) == fD->mode
                      ? fCurDtId : (IODisplayModeID)(fD->mode + 1);
    if (depth) *depth = 0;
    return kIOReturnSuccess;
    });
}

/* The mode IOFramebuffer starts in: the EDID-preferred timing (K1 boot 12 came up at 1920x1080 @ 84.9 Hz) */
IOReturn NVGFramebuffer::getStartupDisplayMode(IODisplayModeID *mode, IOIndex *depth)
{
    return readGated([&]() -> IOReturn {
    const struct nvgfb_display *p = activeDisplay();
    if (!p || p->native == NVGFB_NO_INDEX) return kIOReturnUnsupported;
    if (mode) *mode = (IODisplayModeID)(p->native + 1);
    if (depth) *depth = 0;
    return kIOReturnSuccess;
    });
}

IOReturn NVGFramebuffer::setDisplayMode(IODisplayModeID mode, IOIndex depth)
{
    if (depth != 0) return kIOReturnUnsupported;
    return fGate ? fGate->runAction(gSetMode, (void *)(uintptr_t)mode) : kIOReturnNotReady;
}

/* HDR10 chosen as a mode (an HDR10 timing): the sink's own luminance until IOGraphics sends content metadata. Turns off
 * only what a mode turned on. */
void NVGFramebuffer::hdrFromMode(bool on)
{
    const struct nvgfb_display *p = activeDisplay();
    struct nvgfb_hdr_caps hc = {};
    if (on && p && nvgfb_hdr_parse(p->edid, p->edid_len, &hc)) {
        struct nvgfb_hdr_meta m;
        nvgfb_hdr_meta(&hc, &m);
        struct NvKmsHDRStaticMetadata md = {};
        for (int i = 0; i < 3; i++) { md.displayPrimaries[i].x = m.prim_x[i]; md.displayPrimaries[i].y = m.prim_y[i]; }
        md.whitePoint.x = m.white_x; md.whitePoint.y = m.white_y;
        md.maxDisplayMasteringLuminance = m.max_lum; md.minDisplayMasteringLuminance = m.min_lum;
        md.maxCLL = m.max_cll; md.maxFALL = m.max_fall;
        fHdrByMode = nvgfb_set_hdr(fD, &md) == NVGFB_OK;
    } else if (!on && fHdrByMode) {
        nvgfb_set_hdr(fD, nullptr);
        fHdrByMode = false;
    }
}

IOReturn NVGFramebuffer::gSetMode(OSObject *o, void *mode, void *, void *, void *)
{
    NVGFramebuffer *fb = (NVGFramebuffer *)o;
    SnapOnExit snap_ = { fb };
    NvU32 mi = fb->modeIndex((IODisplayModeID)(uintptr_t)mode);
    if (mi == NVGFB_NO_INDEX) return kIOReturnBadArgument;
    if (!nvgfb_hp_can_flip(&fb->fHP)) return kIOReturnNotReady;
    /* the head never turns the frame: a rotated timing (nvgfb_dtrot.h) is composited by WindowServer into the raster
     * of its base mode, so the mode set is that plain mode */
    bool rotChanged = false;
    if (fb->fD->rot != NVKMS_ROTATION_0 && nvgfb_set_rotation(fb->fD, NVKMS_ROTATION_0) == NVGFB_OK) rotChanged = true;
    const IODisplayModeID want = (IODisplayModeID)(uintptr_t)mode;
    const bool hdrId = fb->hdrModeBase(want) != NVGFB_NO_INDEX;
    const IODisplayModeID dtId = fb->dtSlot(want) >= 0 || hdrId ? want : 0;
    const NvU32 wasW = fb->fD->desk_w, wasH = fb->fD->desk_h;
    NvU32 deskW = 0, deskH = 0;
    const int slot = dtId ? fb->dtSlot(dtId) : -1;
    if (fb->hidpiOn(fb->activeDisplay()) && slot >= 0 && !(fb->fDt[slot].scalerFlags & NVGFB_SCALE_ROTATE_MASK) &&
        (fb->fDt[slot].horizontalScaled > fb->fDt[slot].horizontalActive || fb->fDt[slot].verticalScaled > fb->fDt[slot].verticalActive)) {
        deskW = fb->fDt[slot].horizontalScaled; deskH = fb->fDt[slot].verticalScaled;
    }
    /* the cursor turns with the timing on the head, unless the family already turns it */
    const NvU32 turn = slot >= 0 && !fb->fFamilyTurns ? (fb->fDt[slot].scalerFlags & NVGFB_SCALE_ROTATE_MASK) >> 4 : 0;
    const bool wasHdr = fb->fHdrByMode;
    const bool hdr = hdrId || (fb->fHdrArg && fb->fHdrSink && slot >= 0 && fb->fDt[slot].dynamicRange == kIODynamicRangeHDR10);
    if (fb->fLit && mi == fb->fD->mode && !rotChanged && deskW == wasW && deskH == wasH && hdr == wasHdr) { nvgfb_gc_set_turn(fb->fD, turn); fb->fCurDtId = dtId; return kIOReturnSuccess; }
    if (fb->fHP.state == NVGFB_HP_STALE) return kIOReturnNotReady;
    fb->fD->desk_w = deskW; fb->fD->desk_h = deskH;
    if (hdr != wasHdr) fb->hdrFromMode(hdr);
    const IOReturn r = fb->lightMode(fb->fD->active_disp, mi);
    if (r == kIOReturnSuccess) { fb->fCurDtId = dtId; nvgfb_gc_set_turn(fb->fD, turn); }
    else {
        fb->fD->desk_w = wasW; fb->fD->desk_h = wasH;
        if (hdr != wasHdr) fb->hdrFromMode(wasHdr);
    }
    if (dtId) FBLOG("rotated timing 0x%x on raster mode %u -> 0x%x", (unsigned)dtId, (unsigned)mi, (unsigned)r);
    return r;
}

IOReturn NVGFramebuffer::getTimingInfoForDisplayMode(IODisplayModeID mode, IOTimingInformation *info)
{
    return readGated([&]() -> IOReturn {
    NvU32 mi = modeIndex(mode);
    if (mi == NVGFB_NO_INDEX || !info) return kIOReturnBadArgument;
    struct nvgfb_dt dt;
    nvgfb_dt_from_kapi(&activeDisplay()->modes[mi].kmode.timings, &dt);
    bzero(info, sizeof *info);
    info->appleTimingID = kIOTimingIDInvalid;
    info->flags = kIODetailedTimingValid;
    IODetailedTimingInformationV2 *v = &info->detailedInfo.v2;
    v->pixelClock = dt.pixel_clock_hz; v->minPixelClock = dt.pixel_clock_hz; v->maxPixelClock = dt.pixel_clock_hz;
    v->horizontalActive = dt.h_active; v->horizontalBlanking = dt.h_blank;
    v->horizontalSyncOffset = dt.h_sync_offset; v->horizontalSyncPulseWidth = dt.h_sync_width;
    v->verticalActive = dt.v_active; v->verticalBlanking = dt.v_blank;
    v->verticalSyncOffset = dt.v_sync_offset; v->verticalSyncPulseWidth = dt.v_sync_width;
    v->horizontalSyncConfig = dt.h_sync_positive ? kIOSyncPositivePolarity : 0;
    v->verticalSyncConfig = dt.v_sync_positive ? kIOSyncPositivePolarity : 0;
    v->numLinks = 1;
    if (hdrModeBase(mode) != NVGFB_NO_INDEX) v->dynamicRange = kIODynamicRangeHDR10;
    const int ds = dtSlot(mode);
    if (ds >= 0) *v = fDt[ds];   /* a rotated timing answers with itself: same raster, its desktop and flags */
    return kIOReturnSuccess;
    });
}
