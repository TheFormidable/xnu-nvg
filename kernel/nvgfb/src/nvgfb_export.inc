/* ---- nvgfbwait=1: open the GPU on request (K1 ladder) ------------------------------------------------------------
 * debug.nvgfb_open reads 0 (waiting, or published and not yet opened by WindowServer), 1 (opened, dark) or 2 (lit);
 * writing 1 publishes the framebuffer, and WindowServer's open then opens the device and lights the native mode, as
 * on a boot without wait. Registered only on a boot with nvgfb&2, writable without root so
 * the ladder needs no new sudo rule: all it can do is what the boot would have done by itself. */
static NVGFramebuffer *volatile gWaitFB = nullptr;

int NVGFramebuffer::sysctlOpen(struct sysctl_oid *oidp, void *, int, struct sysctl_req *req)
{
    NVGFramebuffer *fb = gWaitFB;
    int v = fb ? (fb->fLit ? 2 : (fb->fOpened ? 1 : 0)) : -1;   /* 0 also while published, before WindowServer opens */
    int err = sysctl_handle_int(oidp, &v, 0, req);
    if (err || !req->newptr) return err;
    if (v != 1 || !fb) return EINVAL;
    fb->fOpenWanted = true;
    fb->kick(fb->fHotplugCall);
    return 0;
}

SYSCTL_PROC(_debug, OID_AUTO, nvgfb_open, CTLTYPE_INT | CTLFLAG_RW | CTLFLAG_ANYBODY | CTLFLAG_LOCKED, nullptr, 0,
            NVGFramebuffer::sysctlOpen, "I", "NVGFramebuffer (nvgfbwait=1): 1 opens the GPU and lights the display");

static void nvgfbWaitRegister(NVGFramebuffer *fb)
{
    if (!OSCompareAndSwapPtr(nullptr, fb, (void *volatile *)&gWaitFB)) return;
    sysctl_register_oid(&sysctl__debug_nvgfb_open);
}

static void nvgfbWaitUnregister(NVGFramebuffer *fb)
{
    if (!OSCompareAndSwapPtr(fb, nullptr, (void *volatile *)&gWaitFB)) return;
    sysctl_unregister_oid(&sysctl__debug_nvgfb_open);
}

/* ---- F3: exports for NVGAccelerator ---------------------------------------------------------------------------- */
/* One framebuffer per GPU drives KAPI in F1-F3; the registry holds the first one (RTX 5050 first). */

static NVGFramebuffer *volatile gFB = nullptr;
static void (*gInvalidate)(void *, uint32_t) = nullptr;
static void *gInvalidateCtx = nullptr;

static void nvgfbRegister(NVGFramebuffer *fb) { OSCompareAndSwapPtr(nullptr, fb, (void *volatile *)&gFB); }

void NVGFramebuffer::closeDevice()
{
    SnapOnExit snap_ = { this };
    setProperty("NVGFBScanoutReady", kOSBooleanFalse);
    fHotplugDeadline = 0; fHP = {};
    setProperty("NVGFBHotplugPending", kOSBooleanFalse);
    vblankUnregister();
    if (!fOpened) return;
    if (gFB == this) {
        if (gInvalidate) gInvalidate(gInvalidateCtx, fD->gpu_id);   /* NVGAccelerator lets go of the device first */
        OSCompareAndSwapPtr(this, nullptr, (void *volatile *)&gFB);
    }
    releaseAperture();   /* the last BAR1 put comes before nvgfb_close frees the memory */
    IOLockLock(fMemLock);   /* no nvgfb_memory_rm on the device while it closes */
    nvgfb_close(fD);   /* abandons a pending external flip: done(status -1) */
    fOpened = false; fLit = false; fHead = -1;
    IOLockUnlock(fMemLock);
}

void NVGFramebuffer::semDefer(void *ctx, NvU32 sem_index)
{
    NVGFramebuffer *fb = (NVGFramebuffer *)ctx;   /* NVKMS semaphore-surface callback context: no KAPI here */
    OSIncrementAtomic64(&fb->fSemCallbacks);
    if (sem_index < 32) OSBitOrAtomic(1u << sem_index, &fb->fSemPending);
    fb->kickOnce(fb->fSemCall, &fb->fSemOnce);
}

void NVGFramebuffer::semFire(thread_call_param_t p, thread_call_param_t)
{
    NVGFramebuffer *fb = (NVGFramebuffer *)p;
    nvgfb_once_begin(&fb->fSemOnce);
    if (!fb->fStopping && fb->fGate) fb->fGate->runAction(gSem);
    fb->againOnce(fb->fSemCall, &fb->fSemOnce);
    fb->release();
}

IOReturn NVGFramebuffer::gSem(OSObject *o, void *, void *, void *, void *)
{
    NVGFramebuffer *fb = (NVGFramebuffer *)o;
    UInt32 bits = OSBitAndAtomic(0, &fb->fSemPending);
    for (NvU32 i = 0; i < 32; i++) if ((bits & (1u << i)) && fb->fOpened) nvgfb_sem_deferred(fb->fD, i);
    return kIOReturnSuccess;
}

struct nvgfb_flip_args {
    uint32_t head; struct NvKmsKapiMemory *mem; uint32_t w, h, pitch, format, layout;
    struct NvKmsKapiSemaphoreSurface *sem; uint64_t sem_index, value; nvgfb_export_done_fn done; void *ctx;
    int result;
};

IOReturn NVGFramebuffer::gFlipExt(OSObject *o, void *args, void *, void *, void *)
{
    NVGFramebuffer *fb = (NVGFramebuffer *)o;
    struct nvgfb_flip_args *a = (struct nvgfb_flip_args *)args;
    if (!fb->fOpened || !fb->fLit || !fb->fAperture || !nvgfb_hp_can_flip(&fb->fHP)) {
        a->result = NVGFB_ERR_ARGS; return kIOReturnSuccess;
    }
    if (a->head != fb->fD->head) { a->result = NVGFB_ERR_ARGS; return kIOReturnSuccess; }
    if (!a->mem) {   /* NVGAccelerator stops presenting: back to buffer 0, in whatever mode is current now */
        a->result = (int)nvgfb_flip_home(fb->fD, a->done, a->ctx, NV_FALSE);
        return kIOReturnSuccess;
    }
    a->result = (int)nvgfb_flip_ext(fb->fD, a->mem, a->w, a->h, a->pitch, (enum NvKmsSurfaceMemoryFormat)a->format,
                                    (enum NvKmsSurfaceMemoryLayout)a->layout, a->sem, a->sem_index, a->value,
                                    a->done, a->ctx, NV_FALSE);
    static uint32_t logged;   /* K1 boot 17: external flips accepted but never latched; what was asked and answered */
    if (logged < 8 || !(logged & 63))
        FBLOG("flip_ext #%u: head %u mem %p %ux%u pitch %u format %u layout %u sem %p/%llu/%llu -> %d (%s), flipResult %u, "
              "surface %p, mode %ux%u", logged, a->head, a->mem, a->w, a->h, a->pitch, a->format, a->layout, a->sem,
              (unsigned long long)a->sem_index, (unsigned long long)a->value, a->result,
              nvgfb_status_name((enum nvgfb_status)a->result), fb->fD->flip.last_flip_result, fb->fD->ext.surf,
              fb->fD->disp[fb->fD->active_disp].modes[fb->fD->mode].width,
              fb->fD->disp[fb->fD->active_disp].modes[fb->fD->mode].height);
    logged++;
    return kIOReturnSuccess;
}

IOReturn NVGFramebuffer::gForget(OSObject *o, void *mem, void *, void *, void *)
{
    NVGFramebuffer *fb = (NVGFramebuffer *)o;
    if (!fb->fOpened) return kIOReturnSuccess;   /* device closed: nothing cached any more */
    return nvgfb_forget_memory(fb->fD, (struct NvKmsKapiMemory *)mem) == NVGFB_OK ? kIOReturnSuccess : kIOReturnBusy;
}

struct nvgfb_mem_rm_args { struct NvKmsKapiMemory *mem; uint32_t h_client, h_memory; int result; };

IOReturn NVGFramebuffer::gMemRM(OSObject *o, void *args, void *, void *, void *)
{
    NVGFramebuffer *fb = (NVGFramebuffer *)o;
    struct nvgfb_mem_rm_args *a = (struct nvgfb_mem_rm_args *)args;
    if (!fb->fOpened || !a->mem) { a->result = NVGFB_ERR_ARGS; return kIOReturnSuccess; }
    struct nvgfb_display_mem_rm m = {};
    m.device = fb->fD->dev; m.memory = a->mem;
    const OSSymbol *fn = OSSymbol::withCString(NVGFB_DISPLAY_MEMRM_FN);
    IOService *prov = fb->getProvider();
    IOReturn r = (fn && prov) ? prov->callPlatformFunction(fn, false, &m, nullptr, nullptr, nullptr) : kIOReturnNoMemory;
    if (fn) fn->release();
    if (r == kIOReturnSuccess && m.h_client && m.h_memory) {
        a->h_client = m.h_client; a->h_memory = m.h_memory; a->result = 0;
    } else {
        FBLOG(NVGFB_DISPLAY_MEMRM_FN " 0x%x", r);
        a->result = (r == kIOReturnBadArgument) ? NVGFB_ERR_ARGS : NVGFB_ERR_UNSUPPORTED;
    }
    return kIOReturnSuccess;
}

struct nvgfb_head_info_args { uint32_t head, w, h, pitch_align; uint64_t formats; int result; };

void NVGFramebuffer::snapHead()
{
    nvgfb_head_info_args a = {};
    gHeadInfo(this, &a, nullptr, nullptr, nullptr);
    __atomic_add_fetch(&fSnap.gen, 1, __ATOMIC_SEQ_CST);   /* odd: being written */
    fSnap.head = a.head; fSnap.w = a.w; fSnap.h = a.h; fSnap.pitch_align = a.pitch_align; fSnap.formats = a.formats;
    fSnap.result = a.result;
    __atomic_add_fetch(&fSnap.gen, 1, __ATOMIC_SEQ_CST);
}

IOReturn NVGFramebuffer::gHeadInfo(OSObject *o, void *args, void *, void *, void *)
{
    NVGFramebuffer *fb = (NVGFramebuffer *)o;
    struct nvgfb_head_info_args *a = (struct nvgfb_head_info_args *)args;
    const struct nvgfb_dev *d = fb->fD;
    if (!fb->fOpened || !fb->fLit || d->active_disp == NVGFB_NO_INDEX || d->mode == NVGFB_NO_INDEX ||
        d->mode >= d->disp[d->active_disp].nmodes) { a->result = NVGFB_ERR_ARGS; return kIOReturnSuccess; }
    const struct nvgfb_mode *m = &d->disp[d->active_disp].modes[d->mode];
    a->head = d->head; nvgfb_desk_dims(d, m, &a->w, &a->h);
    a->pitch_align = d->caps.pitch_align; a->formats = d->caps.primary_formats;
    a->result = 0;
    return kIOReturnSuccess;
}

IOReturn NVGFramebuffer::gCancel(OSObject *o, void *head, void *, void *, void *)
{
    NVGFramebuffer *fb = (NVGFramebuffer *)o;
    if (!fb->fOpened || (uint32_t)(uintptr_t)head != fb->fD->head) return kIOReturnBadArgument;
    const bool pending = fb->fD->flip.queued != NVGFB_NO_INDEX;
    const unsigned waited = fb->fD->flip.waited_vblanks;   /* the cancel restarts the count */
    nvgfb_flip_cancel(fb->fD);
    if (pending) {
        FBLOG("flip: cancel on head %u after %u vblanks (queued %u, ext sem %u released %u, producer callbacks %lld)",
              fb->fD->head, waited, fb->fD->flip.queued, fb->fD->ext.sem_used,
              fb->fD->ext.sem_released, (long long)fb->fSemCallbacks);
        fb->publishFlipStats();
    }
    return kIOReturnSuccess;
}

extern "C" struct NvKmsKapiDevice *nvgfb_kapi_device(uint32_t gpu_id)
{
    NVGFramebuffer *fb = gFB;
    return (fb && fb->opened() && fb->core()->gpu_id == gpu_id) ? fb->core()->dev : nullptr;
}

extern "C" const struct NvKmsKapiFunctionsTable *nvgfb_kapi_table(void)
{
    NVGFramebuffer *fb = gFB;
    return fb ? fb->table() : nullptr;
}

extern "C" int nvgfb_set_invalidate(void (*invalidate)(void *ctx, uint32_t gpu_id), void *ctx)
{
    if (gInvalidate && invalidate) return NVGFB_ERR_ARGS;   /* one client */
    gInvalidateCtx = ctx; gInvalidate = invalidate;
    return 0;
}

extern "C" int nvgfb_flip(uint32_t head, struct NvKmsKapiMemory *mem, uint32_t width, uint32_t height, uint32_t pitch,
                          uint32_t format, uint32_t layout, struct NvKmsKapiSemaphoreSurface *sem, uint64_t sem_index,
                          uint64_t value, nvgfb_export_done_fn done, void *ctx)
{
    NVGFramebuffer *fb = gFB;
    if (!fb || !fb->gate()) return NVGFB_ERR_ARGS;
    struct nvgfb_flip_args a = { head, mem, width, height, pitch, format, layout, sem, sem_index, value, done, ctx, 0 };
    fb->gate()->runAction(NVGFramebuffer::gFlipExt, &a);
    return a.result;
}

extern "C" int nvgfb_forget(struct NvKmsKapiMemory *mem)
{
    NVGFramebuffer *fb = gFB;
    if (!fb || !fb->gate()) return 0;
    return fb->gate()->runAction(NVGFramebuffer::gForget, mem) == kIOReturnSuccess ? 0 : NVGFB_ERR_SURFACE_BUSY;
}

extern "C" int nvgfb_cancel(uint32_t head)
{
    NVGFramebuffer *fb = gFB;
    if (!fb || !fb->gate()) return NVGFB_ERR_ARGS;
    return fb->gate()->runAction(NVGFramebuffer::gCancel, (void *)(uintptr_t)head) == kIOReturnSuccess ? 0 : NVGFB_ERR_ARGS;
}

extern "C" int nvgfb_memory_rm(struct NvKmsKapiMemory *mem, uint32_t *h_client, uint32_t *h_memory)
{
    /* Not on the gate. NVGAccelerator asks from ps_run, the thread that completes the display pipe's transactions; on
     * a hotplug mode change WindowServer holds the framebuffer's gate in IOGraphics and waits in
     * IOAccelDisplayPipe::displayModeWillChange for those transactions: ps_run waiting for the gate there was a deadlock
     * (22-dic 17:38, the userspace watchdog panicked the Mac). The NVKMS handles of a memory need only the device to
     * stay open, which fMemLock gives (close takes it). */
    NVGFramebuffer *fb = gFB;
    if (!fb || !fb->memLock() || !h_client || !h_memory) return NVGFB_ERR_ARGS;
    struct nvgfb_mem_rm_args a = { mem, 0, 0, NVGFB_ERR_ARGS };
    IOLockLock(fb->memLock());
    NVGFramebuffer::gMemRM(fb, &a, nullptr, nullptr, nullptr);
    IOLockUnlock(fb->memLock());
    if (a.result == 0) { *h_client = a.h_client; *h_memory = a.h_memory; }
    return a.result;
}

extern "C" int nvgfb_head_info(uint32_t *head, uint32_t *width, uint32_t *height, uint32_t *pitch_align,
                               uint64_t *primary_formats)
{
    NVGFramebuffer *fb = gFB;
    if (!fb || !fb->gate()) return NVGFB_ERR_ARGS;
    struct nvgfb_head_info_args a = {};
    a.result = NVGFB_ERR_ARGS;
    for (int tries = 0; tries < 16; tries++) {   /* the last complete snapshot: no gate */
        const uint32_t g = __atomic_load_n(&fb->fSnap.gen, __ATOMIC_SEQ_CST);
        if (g & 1) continue;
        const NVGFramebuffer::HeadSnap c = { g, fb->fSnap.head, fb->fSnap.w, fb->fSnap.h, fb->fSnap.pitch_align,
                                             fb->fSnap.formats, fb->fSnap.result };
        if (__atomic_load_n(&fb->fSnap.gen, __ATOMIC_SEQ_CST) != g) continue;
        a.head = c.head; a.w = c.w; a.h = c.h; a.pitch_align = c.pitch_align; a.formats = c.formats; a.result = c.result;
        break;
    }
    if (a.result != 0) return a.result;
    if (head) *head = a.head;
    if (width) *width = a.w;
    if (height) *height = a.h;
    if (pitch_align) *pitch_align = a.pitch_align;
    if (primary_formats) *primary_formats = a.formats;
    return 0;
}

/* The table answers only for the framebuffer the exports drive (gFB): one per system in F1-F3. */
IOReturn NVGFramebuffer::callPlatformFunction(const OSSymbol *functionName, bool waitForFunction,
                                              void *p1, void *p2, void *p3, void *p4)
{
    if (functionName && functionName->isEqualTo(NVGFB_EXPORT_PTRS_FN)) {
        struct nvgfb_export_table *t = (struct nvgfb_export_table *)p1;
        if (!t || t->abi != NVGFB_EXPORT_TABLE_ABI || (t->size != sizeof *t && t->size != NVGFB_EXPORT_TABLE_SIZE_V2))
            return kIOReturnUnsupported;
        if (gFB != this) return kIOReturnNotReady;   /* not opened yet, or another GPU's framebuffer */
        t->gpu_id = fD->gpu_id;
        t->kapi_device = nvgfb_kapi_device;
        t->kapi_table = nvgfb_kapi_table;
        t->set_invalidate = nvgfb_set_invalidate;
        t->flip = nvgfb_flip;
        t->forget = nvgfb_forget;
        t->memory_rm = nvgfb_memory_rm;
        t->head_info = nvgfb_head_info;
        if (t->size >= sizeof *t) t->cancel = nvgfb_cancel;   /* a caller built before cancel passes the shorter size */
        return kIOReturnSuccess;
    }
    return IOFramebuffer::callPlatformFunction(functionName, waitForFunction, p1, p2, p3, p4);
}
