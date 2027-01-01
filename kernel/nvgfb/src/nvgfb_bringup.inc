/* ---- bring-up -------------------------------------------------------------------------------------------------- */

IOReturn NVGFramebuffer::enableController()
{
    if (!ensureGate()) return kIOReturnNotReady;
    initForPM();   /* as IONDRVFramebuffer does, from enableController (inside IOFramebuffer::open) */
    if (fWait && !fOpenWanted) {   /* K1 ladder: the GPU is first opened by the ladder's own rung, with SSH up */
        FBLOG("nvgfbwait=1: GPU not opened; dark until sysctl debug.nvgfb_open=1");
        return kIOReturnSuccess;
    }
    return fGate->runAction(gEnable);
}

IOReturn NVGFramebuffer::gEnable(OSObject *o, void *, void *, void *, void *)
{
    NVGFramebuffer *fb = (NVGFramebuffer *)o;
    if (fb->fOpened) {   /* opened early from start(): IOFramebuffer::open finds it ready */
        FBLOG("enable: GPU already open, lit %d", fb->fLit);
        return kIOReturnSuccess;
    }
    IOService *prov = fb->getProvider();
    OSNumber *gid = OSDynamicCast(OSNumber, prov->getProperty(NVGFB_GPU_ID_KEY));
    if (!gid) { FBLOG("provider has no gpu id"); return kIOReturnNoDevice; }
    enum nvgfb_status s = nvgfb_open(fb->fD, &fb->fTable, gid->unsigned32BitValue(), fb, kapiEvent);
    if (s != NVGFB_OK) { FBLOG("open: %s at %s", nvgfb_status_name(s), fb->fD->last_step); return kIOReturnNoDevice; }
    fb->fD->pending_disp = fb->fPending; /* nvgfb_open zeroes the core */
    {   /* F13, as the reference's nvfbbpc/format/vib; range needs a patched KAPI and is not offered */
        uint32_t v = 0;
        fb->fD->color_bpc = 10;   /* asked by default: a link that refuses it is lit without (nvgfb_light); nvgfbbpc=0 asks nothing */
        if (PE_parse_boot_argn("nvgfbbpc", &v, sizeof v) && (v == 0 || v == 6 || v == 8 || v == 10 || v == 12)) fb->fD->color_bpc = (NvU8)v;
        v = 0;
        if (PE_parse_boot_argn("nvgfbformat", &v, sizeof v) && v <= 2) fb->fD->color_format = (NvU8)(v + 1);
        if (PE_parse_boot_argn("nvgfbvib", &v, sizeof v) && v <= 200) fb->fD->vibrance = (int)v - 100;
    }
    if (!fb->fNoGamma || !fb->fNoCursor) {
        if (!fb->fGc) fb->fGc = (struct nvgfb_gc *)IOMallocZero(sizeof *fb->fGc);
        if (fb->fGc) nvgfb_gc_attach(fb->fD, fb->fGc);   /* the LUT and the cursor now survive every modeset */
        else FBLOG("gamma/cursor: no memory, both stay off");
    }
    fb->fD->no_kernel_map = NV_TRUE;
    fb->fOpened = true;
    fb->fD->defer = semDefer; fb->fD->defer_ctx = fb;
    fb->fD->notif = fb->fNotif; fb->fD->notif_ctx = nullptr;
    FBLOG("flip witnesses: FLIP_OCCURRED events%s", fb->fNotif ? " + completion notifier (NVGDisplay)" : " only (NVGDisplay has no notifier reader)");
    nvgfbRegister(fb);
    const struct nvgfb_caps *c = &fb->fD->caps;
    FBLOG("device: heads %u connectors %u pitch %u max %ux%u vidmem %u primary formats 0x%llx vtfb 0x%llx+%llu",
          c->num_heads, c->num_connectors, c->pitch_align, c->max_w, c->max_h, c->has_vidmem,
          c->primary_formats, c->vtfb_base, c->vtfb_size);
    NvU32 changed = 0;
    s = nvgfb_enumerate(fb->fD, &changed);
    if (s != NVGFB_OK) { FBLOG("enumerate: %s", nvgfb_status_name(s)); return kIOReturnNoDevice; }
    for (NvU32 i = 0; i < fb->fD->ndisplays; i++) {
        const struct nvgfb_display *p = &fb->fD->disp[i];
        FBLOG("dpy %u handle 0x%x connected %u connector %u type %u signal %u phys %u heads 0x%x edid %u B modes %u native %d",
              i, p->handle, p->connected, p->connector, p->connector_type, p->signal, p->physical_index,
              p->head_mask, p->edid_len, p->nmodes, p->native == NVGFB_NO_INDEX ? -1 : (int)p->native);
        for (NvU32 k = 0; k < p->nmodes; k++) {   /* the IOKit mode list (ID = k + 1) as WindowServer will see it */
            const struct nvgfb_mode *md = &p->modes[k];
            const struct NvKmsKapiDisplayModeTimings *t = &md->kmode.timings;
            FBLOG("dpy %u mode id %u: %ux%u @ %u.%03u Hz, clock %u kHz, htotal %u vtotal %u, flags hs%c vs%c%s%s%s",
                  i, k + 1, md->width, md->height, md->refresh_mhz / 1000, md->refresh_mhz % 1000,
                  (unsigned)(t->pixelClockHz / 1000), t->hTotal, t->vTotal,
                  t->flags.hSyncPos ? '+' : '-', t->flags.vSyncPos ? '+' : '-',
                  t->flags.interlaced ? " interlaced" : "", md->preferred ? " EDID-preferred" : "",
                  md->native ? " native(default)" : "");
        }
    }
    fb->publishAudio();
    NvU32 di = nvgfb_pick_display(fb->fD);
    if (di == NVGFB_NO_INDEX) {
        /* F3: a monitor NVKMS had not finished identifying at enable sends no hotplug event of its own: look again
         * 6 times, 3 s apart (the hotplug path lights whatever is there once it shows up) */
        fb->bootLookAgain();
        FBLOG("no connected display with a mode: staying dark, looking again in 3 s (%u of 6) and on hotplug", fb->fBootLooks);
        return kIOReturnSuccess;
    }
    /* F18: a refused first mode set leaves the framebuffer up and dark, not failed: the rescans and the hotplug path
     * light it later (IOFramebuffer would otherwise never open, and nothing relights a framebuffer that failed) */
    IOReturn r = fb->lightMode(di, nvgfb_start_mode(&fb->fD->disp[di], nvgfbHz()));
    if (r != kIOReturnSuccess) {
        FBLOG("first mode set refused (0x%x): dark for now, trying again in 3 s", r);
        fb->bootLookAgain();
    }
    fb->publishEdid();
    return kIOReturnSuccess;
}

/* As the reference driver before it allocates the first scanout: the kernel console stops drawing before NVKMS takes
 * the screen (a verbose boot would keep writing into the firmware console, whose VRAM stays reserved: C-161). Once per boot, on the first light of any head. Given back when that light fails, unless the
 * RM had already silenced the console for its BAR1 move (xnvgbar1: D-K41). */
static volatile UInt32 g_console_quiet;

static bool console_quiet_first(IOService *s)
{
    if (!OSCompareAndSwap(0, 1, &g_console_quiet) || !s->getPlatform())
        return false;
    s->getPlatform()->setConsoleInfo(nullptr, kPEDisableScreen);
    IOLog("NVGFramebuffer: kernel console silenced before the first scanout\n");
    return true;
}

static void console_quiet_undo(IOService *s)
{
    UInt64 bar1 = 0;
    if (PE_parse_boot_argn("xnvgbar1", &bar1, sizeof bar1) && bar1 != 0)
        return;   /* the RM's silence (BAR1 moved), not ours to undo */
    if (OSCompareAndSwap(1, 0, &g_console_quiet) && s->getPlatform()) {
        s->getPlatform()->setConsoleInfo(nullptr, kPEEnableScreen);
        IOLog("NVGFramebuffer: first scanout failed; kernel console given back\n");
    }
}

IOReturn NVGFramebuffer::lightMode(NvU32 di, NvU32 mi)
{
    SnapOnExit snap_ = { this };
    const bool wasLit = fLit;
    const bool hadAperture = fAperture != nullptr;
    /* A flip still on its way (WindowServer presents at the display's rate) completes BEFORE the mode changes, as in
     * nvidia-drm, where a modeset commit first waits for the previous commit's flip_done. Done here while the vblank
     * callback is still registered: a FLIP_OCCURRED that arrives before the first vblank poll after its commit is only
     * a hint (nvgfb_flip_event) and the next vblank completes it (nvgfb_flip_vblank). The gate is held, so WindowServer
     * cannot queue another flip meanwhile; the KAPI callbacks run outside it and are taken here as gFlipDone and gPoll
     * would. K1 reinicio8 (18-dic): the former wait ran after vblankUnregister, saw only events, never a vblank, and
     * every Hz change was refused with "flip pending at light". Up to ~500 ms (30 vblanks at 60 Hz). */
    if (fOpened && nvgfb_flip_pending(fD)) {
        SInt64 seen = OSAddAtomic64(0, &fVblCount);
        int t = 0;
        for (; nvgfb_flip_pending(fD) && t < 250 && !fStopping; t++) {
            IOSleep(2);
            for (SInt32 n = OSAddAtomic(0, &fFlipEvents); n > 0; n--) {
                OSDecrementAtomic(&fFlipEvents);
                nvgfb_flip_event(fD, fVblStampNs);
            }
            const SInt64 v = OSAddAtomic64(0, &fVblCount);
            if (v != seen) { seen = v; nvgfb_flip_vblank(fD, fVblStampNs); }
        }
        FBLOG("light: waited %d ms for the pending flip (%s)", t * 2, nvgfb_flip_pending(fD) ? "still pending" : "done");
        publishFlipStats();
    }
    setProperty("NVGFBScanoutReady", kOSBooleanFalse);
    vblankUnregister();
    fLit = false;
    /* Same buffer (relight after a hotplug bounce, same size): keep the BAR1 range WindowServer already mapped and
     * its contents. A new size reallocates: nvgfb_light frees the old memory, so its BAR1 mapping goes first. */
    const bool realloc = nvgfb_light_reallocates(fD, di, mi) || fD->flip.front != 0;
    if (realloc) releaseAperture();
    const bool quieted = !wasLit && console_quiet_first(this);
    enum nvgfb_status s = nvgfb_light(fD, di, mi);
    if (s != NVGFB_OK) {
        if (quieted) console_quiet_undo(this);
        FBLOG("light dpy %u mode %u: %s at %s", di, mi, nvgfb_status_name(s), fD->last_step);
        /* The core retained the former allocation and the head kept its configuration on failure: put back exactly
         * what was there. The aperture is always the home buffer's BAR1 range (also while WindowServer flips its own
         * surfaces), so it is republished whatever the front is; and the vblank goes back in any case while the head
         * is on, or WindowServer waits for vblanks that never come (K1 13-dic: a refused DSR mode left the screen black
         * until a hotplug relit it). */
        if (wasLit && fD->head_on) {
            vblankRegister();
            if (!hadAperture || fAperture || publishAperture()) {
                fLit = true;
                setProperty("NVGFBScanoutReady", kOSBooleanTrue);
            }
            FBLOG("light refused: former mode %u kept (lit %d, aperture %d)", fD->mode, fLit, fAperture != nullptr);
        }
        return kIOReturnError;
    }
    mi = fD->mode;   /* a first light that was refused may have taken another timing of the same raster */
    const struct nvgfb_mode *m = &fD->disp[di].modes[mi];
    fEverLit = true;
    FBLOG("lit: dpy %u head %u %ux%u @ %u.%03u Hz, pitch %u, %llu bytes",
          di, fD->head, m->width, m->height, m->refresh_mhz / 1000, m->refresh_mhz % 1000, fD->buf[0].pitch, fD->buf[0].size);
    if (PE_parse_boot_argn("nvgfbbpc", nullptr, 0) || fD->color_bpc || fD->color_format || fD->vibrance)   /* all 0 = refused */
        FBLOG("color: asked and accepted bpc %u format %u vibrance %d", fD->color_bpc, fD->color_format, fD->vibrance);
    setProperty("NVGFBColorBpc", (unsigned long long)fD->color_bpc, 32);   /* readable without root (ioreg): 10 accepted, 0 refused or not asked */
    fHead = (SInt32)fD->head;
    {
        NvBool pending = NV_FALSE;
        const NvBool ok = fTable.getFlipPendingStatus ?
            fTable.getFlipPendingStatus(fD->dev, fD->head, NVKMS_KAPI_LAYER_PRIMARY_IDX, &pending) : NV_FALSE;
        FBLOG("modeset reply: flipResult %d, primary surface %p (%ux%u in a %ux%u buffer, pitch %u), flip pending %d (query %d)",
              (int)fD->reply.flipResult, fD->buf[0].surf, m->width, m->height, fD->buf[0].width, fD->buf[0].height,
              fD->buf[0].pitch, (int)pending, (int)ok);
    }
    fDiagVbl0 = fVblCount;
    if (!fAperture && !publishAperture()) { fLit = false; FBLOG("no BAR1 range for the scanout: WindowServer cannot draw"); return kIOReturnNoResources; }
    fLit = true;
    if (realloc) clearFront();   /* new memory only: through the KAPI kernel mapping (bridge) or the aperture (target) */
    else FBLOG("same scanout buffer: aperture and contents kept");
    /* C-161: the firmware console's VRAM stays reserved (no framebufferConsoleDisabled). Given back, the RM hands it to
     * the next allocation while the platform console can still write through its old address (black, only the cursor);
     * nvidia-drm gives it back only when its fbdev has removed the firmware framebuffer, which macOS never does. */
    vblankRegister();
    /* Device exports exist before EDID enumeration/modeset. Only signal
     * readiness after a successful mode and the real BAR1 aperture exist. */
    setProperty("NVGFBScanoutReady", kOSBooleanTrue);
    if (fDiagCall && !fStopping) {   /* the same probe again 500 ms later: vblanks counted, flip state, readback */
        uint64_t dl;
        clock_interval_to_deadline(500, kMillisecondScale, &dl);
        retain();
        if (thread_call_enter_delayed(fDiagCall, dl)) release();
    }
    return kIOReturnSuccess;
}

/* The first scanout of the boot shows the firmware's picture (the Apple logo and its progress bar as they were when the
 * RM started), centred on its background colour, instead of black: XnuNvgRM copied it before it booted the GPU
 * ("nvgBootScreen"). Once per boot; a picture of one flat value (an unreadable window) is not shown. */
bool NVGFramebuffer::paintBootScreen(void *va, NvU32 pitch, NvU32 w, NvU32 h, NvU32 rows)
{
    static volatile UInt32 once;
    if (!OSCompareAndSwap(0, 1, &once)) return false;
    IOService *rm = getProvider();
    while (rm && strcmp(rm->getMetaClass()->getClassName(), "XnuNvgRM") != 0) rm = rm->getProvider();
    if (!rm) return false;
    const OSSymbol *take = OSSymbol::withCString("nvgBootScreen"), *done = OSSymbol::withCString("nvgBootScreenDone");
    void *img = nullptr; UInt32 dims[3] = { 0, 0, 0 };
    const IOReturn r = take ? rm->callPlatformFunction(take, false, &img, dims, nullptr, nullptr) : kIOReturnNoMemory;
    bool painted = false;
    if (r == kIOReturnSuccess && img && dims[0] && dims[1] && dims[2] >= dims[0] * 4 && rows >= h && pitch >= w * 4) {
        const UInt32 *im = (const UInt32 *)img, pp = dims[2] / 4, iw = dims[0], ih = dims[1], v0 = im[0];
        const bool flat = im[(size_t)(ih / 2) * pp + iw / 2] == v0 && im[(size_t)(ih / 3) * pp + iw / 3] == v0 &&
                          im[(size_t)(2 * ih / 3) * pp + 2 * iw / 3] == v0 && im[(size_t)(ih - 1) * pp + iw - 1] == v0;
        if (!flat) {
            const UInt32 cw = iw < w ? iw : w, ch = ih < h ? ih : h;
            const UInt32 dx = (w - cw) / 2, dy = (h - ch) / 2, sx = (iw - cw) / 2, sy = (ih - ch) / 2, ppx = pitch / 4;
            for (UInt32 y = 0; y < rows; y++) {
                UInt32 *row = (UInt32 *)((uint8_t *)va + (size_t)y * pitch);
                if (y < dy || y >= dy + ch) { for (UInt32 x = 0; x < ppx; x++) row[x] = v0; continue; }
                const UInt32 *src = im + (size_t)(sy + y - dy) * pp + sx;
                for (UInt32 x = 0; x < dx; x++) row[x] = v0;
                bcopy(src, row + dx, (size_t)cw * 4);
                for (UInt32 x = dx + cw; x < ppx; x++) row[x] = v0;
            }
            painted = true;
            FBLOG("boot screen: the firmware's %ux%u picture shown on the first scanout (%ux%u)", iw, ih, w, h);
        } else FBLOG("boot screen: the copy is one flat value 0x%08x, black instead", v0);
    } else FBLOG("boot screen: none from the RM (0x%x)", r);
    if (done) rm->callPlatformFunction(done, false, nullptr, nullptr, nullptr, nullptr);
    if (take) take->release();
    if (done) done->release();
    return painted;
}

void NVGFramebuffer::clearFront()
{
    if (fD->flip.front >= NVGFB_NUM_BUFFERS) return;
    struct nvgfb_buffer *b = &fD->buf[fD->flip.front];
    void *va = b->kva;
    IOMemoryMap *map = nullptr;
    if (!va && fAperture) {   /* target: a CPU mapping of the BAR1 range already published, no second BAR1 mapping */
        map = fAperture->createMappingInTask(kernel_task, 0, kIOMapAnywhere | kIOMapWriteCombineCache);
        va = map ? (void *)map->getVirtualAddress() : nullptr;
    }
    if (!va || !nvgfb_scanout_span(b->pitch, b->width, b->height, b->size,
                                   map ? map->getLength() : b->size)) {
        if (map) map->release();
        FBLOG("scanout not cleared: missing or invalid CPU mapping");
        return;
    }
    int pattern = 0;
    pattern = (nvgfbArgs() & NVGFB_ARG_PATTERN) != 0;
    const struct nvgfb_display *p = activeDisplay();
    NvU32 vw = 0, vh = 0;
    if (p && fD->mode < p->nmodes) nvgfb_desk_dims(fD, &p->modes[fD->mode], &vw, &vh);
    const bool modeOk = vw && vw <= b->width && vh <= b->height;
    if (pattern && modeOk) {
        bzero(va, (size_t)b->pitch * b->height);
        nvgfb_pattern(va, b->pitch, vw, vh);   /* the visible rectangle */
        FBLOG("test pattern drawn on the scanout (nvgfbpattern=1)");
    } else if (!(modeOk && paintBootScreen(va, b->pitch, vw, vh, b->height))) {
        bzero(va, (size_t)b->pitch * b->height);
    }
    if (map) map->release();
    scanoutProbe("after draw");
}

/* Read-only diagnostic: never modify a live compositor surface. */
void NVGFramebuffer::scanoutProbe(const char *when)
{
    struct nvgfb_buffer *b = &fD->buf[0];
    const struct nvgfb_display *p = activeDisplay();
    if (!fAperture || !p || fD->mode >= p->nmodes || fD->flip.front != 0 ||
        fD->flip.queued != NVGFB_NO_INDEX) { FBLOG("probe %s: no stable local scanout", when); return; }
    IOMemoryMap *map = fAperture->createMappingInTask(kernel_task, 0, kIOMapAnywhere | kIOMapWriteCombineCache);
    if (!map) { FBLOG("probe %s: no CPU mapping of the aperture", when); return; }
    volatile UInt32 *va = (volatile UInt32 *)map->getVirtualAddress();
    const NvU32 w = p->modes[fD->mode].width, h = p->modes[fD->mode].height;
    if (!va || w > b->width || h > b->height || !nvgfb_scanout_span(b->pitch, w, h, b->size, map->getLength())) {
        map->release(); FBLOG("probe %s: invalid scanout span", when); return;
    }
    const bool pat = (nvgfbArgs() & NVGFB_ARG_PATTERN) != 0;
    const NvU32 px[3][2] = { { w / 16, h / 6 }, { w / 2, h / 3 }, { w / 2, (h * 5) / 6 } };
    UInt32 got[3], want[3];
    for (int i = 0; i < 3; i++) {
        got[i] = va[((NvU64)px[i][1] * b->pitch) / 4 + px[i][0]];
        want[i] = pat ? nvgfb_pattern_pixel(px[i][0], px[i][1], w, h) : 0;
    }
    FBLOG("probe %s: vblanks +%lld, (%u,%u) 0x%08x/0x%08x, (%u,%u) 0x%08x/0x%08x, (%u,%u) 0x%08x/0x%08x",
          when, (long long)(fVblCount - fDiagVbl0),
          px[0][0], px[0][1], got[0], want[0], px[1][0], px[1][1], got[1], want[1], px[2][0], px[2][1], got[2], want[2]);
    map->release();
}

void NVGFramebuffer::diagFire(thread_call_param_t p, thread_call_param_t)
{
    NVGFramebuffer *fb = (NVGFramebuffer *)p;
    if (!fb->fStopping && fb->fGate) fb->fGate->runAction(gDiag);
    fb->release();
}

IOReturn NVGFramebuffer::gDiag(OSObject *o, void *, void *, void *, void *)
{
    NVGFramebuffer *fb = (NVGFramebuffer *)o;
    if (fb->fStopping || !fb->fLit) return kIOReturnSuccess;
    NvBool pending = NV_FALSE;
    const NvBool ok = fb->fTable.getFlipPendingStatus ?
        fb->fTable.getFlipPendingStatus(fb->fD->dev, fb->fD->head, NVKMS_KAPI_LAYER_PRIMARY_IDX, &pending) : NV_FALSE;
    FBLOG("500 ms after modeset: head %u flip pending %d (query %d), flips completed %llu", fb->fD->head, (int)pending,
          (int)ok, (unsigned long long)fb->fD->flip.completed);
    fb->scanoutProbe("+500 ms");
    fb->publishFlipStats();   /* ioreg nvgfb-flips exists from the first modeset on */
    return kIOReturnSuccess;
}

bool NVGFramebuffer::publishAperture()
{
    /* The aperture is always a home buffer: while WindowServer flips its own surfaces (front == NVGFB_EXT_BUF) that is
     * buf[0], as nvgfb_head_power wakes on (K1 13-dic: a refused DSR mode could not put the aperture back, lit 0, black) */
    const NvU32 bi = fD->flip.front == NVGFB_EXT_BUF ? 0 : fD->flip.front;
    if (bi >= NVGFB_NUM_BUFFERS) return false;
    struct nvgfb_buffer *b = &fD->buf[bi];
    if (!b->mem || !b->size || !nvgfb_scanout_span(b->pitch, b->width, b->height, b->size, b->size)) return false;
    NvU64 phys = 0;
    NvU64 len = 0;
    /* NVGDisplay maps the memory through BAR1 (mapMemory USER, GC6 held) until the matching put. */
    if (!fDisp.mem_bar1(fD->dev, b->mem, &phys, &len)) return false;
    fApertureMem = b->mem;
    if (len < b->size) { FBLOG("BAR1 range %llu < scanout %llu", len, b->size); releaseAperture(); return false; }
    if (!phys || b->size - 1 > ~(NvU64)0 - phys) { releaseAperture(); return false; }
    fAperture = IODeviceMemory::withRange((IOPhysicalAddress)phys, (IOPhysicalLength)b->size);
    if (!fAperture) { releaseAperture(); return false; }
    FBLOG("aperture: BAR1 0x%llx + %llu", phys, b->size);
    return true;
}

/* Gate or stop path only. WindowServer's mapping of the old range dies with it; IOFramebuffer re-reads the
 * aperture after the mode change it is told about. */
void NVGFramebuffer::releaseAperture()
{
    if (fAperture) { fAperture->release(); fAperture = nullptr; }
    if (fApertureMem) {
        if (fD && fOpened) fDisp.mem_bar1_put(fD->dev, fApertureMem);
        fApertureMem = nullptr;
    }
}

void NVGFramebuffer::vblankRegister()
{
    if (!fTable.registerVblankIntrCallback || fHead < 0) { FBLOG("no hardware vblank callback in this KAPI"); return; }
    fVblCb = fTable.registerVblankIntrCallback(fD->dev, (NvU32)fHead, kapiVblank, (NvU64)(uintptr_t)this);
    FBLOG("vblank callback on head %d: %s", fHead, fVblCb ? "registered" : "REFUSED");
}

void NVGFramebuffer::vblankUnregister()
{
    if (fVblCb && fTable.unregisterVblankIntrCallback && fHead >= 0)
        fTable.unregisterVblankIntrCallback(fD->dev, (NvU32)fHead, fVblCb);
    fVblCb = nullptr;
}
