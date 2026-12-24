// ---- the accelerator's side ----

// NVGA's display side without the RM: locks and work loop, from the first pipe, the arming or the RM's open, whichever
// comes first (the family makes its pipes at start; NVGA's RM opens on the first grant). false: no display side.
bool ps_setup(NVGAccelerator *a)
{
    // The callers come from the family, the RM's open and setProperties. One lock, made by whoever comes first
    // (the loser frees its own), and they sleep on it instead of polling with IOSleep(1) (PA10).
    static IOLock *volatile setup_lock;
    if (!a)
        return false;
    if (!__atomic_load_n(&setup_lock, __ATOMIC_ACQUIRE)) {
        IOLock *mine = IOLockAlloc();
        IOLock *none = nullptr;
        if (!mine)
            return false;
        if (!__atomic_compare_exchange_n(&setup_lock, &none, mine, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
            IOLockFree(mine);
    }
    IOLockLock(setup_lock);
    bool ok = true;
    if (!g_ps.lock) {
        g_ps.kapi_lock = IOLockAlloc();
        IOLock *l = IOLockAlloc();
        if (!g_ps.kapi_lock || !l) {
            if (g_ps.kapi_lock)
                IOLockFree(g_ps.kapi_lock);
            if (l)
                IOLockFree(l);
            g_ps.kapi_lock = nullptr;
            ok = false;
        } else {
            __atomic_store_n(&g_ps.lock, l, __ATOMIC_RELEASE);
        }
    }
    if (ok && !g_gam.lock) {   // 0.6.46: gamma by the pipe (never freed: NVGA stays loaded once started)
        g_gam.lock = IOLockAlloc();
        if (g_gam.lock)
            g_gam.call = thread_call_allocate(ps_gamma_apply, nullptr);
    }
    if (ok)
        ok = ps_setup_loop(a);
    IOLockUnlock(setup_lock);
    return ok;
}

static bool ps_setup_loop(NVGAccelerator *a)
{
    g_ps.a = a;
    if (g_ps.wl || g_ps.stopping)
        return true;
    {
        IOWorkLoop *wl = IOWorkLoop::workLoop();
        IOInterruptEventSource *k = wl ? IOInterruptEventSource::interruptEventSource(a, ps_work) : nullptr;
        IOTimerEventSource *t = wl ? IOTimerEventSource::timerEventSource(a, ps_timeout) : nullptr;
        if (k && t && wl->addEventSource(k) == kIOReturnSuccess) {
            if (wl->addEventSource(t) == kIOReturnSuccess) {
                g_ps.wl = wl, g_ps.timer = t;
                __atomic_store_n(&g_ps.kick, k, __ATOMIC_RELEASE);
                k = nullptr, t = nullptr, wl = nullptr;
            } else {
                g_ps.wl = nullptr;
                wl->removeEventSource(k);
            }
        }
        if (k)
            k->release();
        if (t)
            t->release();
        if (wl)
            wl->release();
    }
    return g_ps.wl != nullptr;
}

void nvgak::present_attach(NVGAccelerator *a, struct nvga_rm *rm, struct nvga_backend *be)
{
    g_ps.stopping = false;
    if (!ps_setup(a))
        return;   // the core keeps the RM's own backend: no scan-out, no flips
    g_ps.rm = rm;
    static const struct nvga_pres_ops ops = { &g_ps, op_head_info, op_kalloc, op_kfree, op_memory_rm, op_adopt,
                                              op_forget, op_flip, op_sem_free, op_kick };
    bzero(&g_ps.pres, sizeof(g_ps.pres));
    nvga_pres_attach(&g_ps.pres, &ops, be);
    if (g_ps.alive && g_ps.fbt.gpu_id != rm->gpu_id) {   // bound before the RM opened, to another GPU's device
        IOLockLock(g_ps.kapi_lock);
        g_ps.alive = false;
        IOLockUnlock(g_ps.kapi_lock);
        g_ps.st.last_bind_status = 1;
    }
    g_ps.pres.enabled = g_ps.alive;
    g_ps.attached = true;
    ps_kick();
#if NVGA_HAVE_WSURF
    static bool sink_set;
    if (!sink_set) {
        nvgak::wsurf_set_swap_sink(&g_sink);
        sink_set = true;
    }
#endif
    IOLog("NVGA: A5: pantalla %s\n", g_ps.wl ? "lista (sin armar)" : "sin bucle de trabajo");
}

static IOService *ps_root(void)
{
    if (g_ps.root)
        return g_ps.root;
    OSDictionary *m = IOService::serviceMatching("IOSurfaceRoot");
    if (!m)
        return nullptr;
    IOService *r = IOService::waitForMatchingService(m, 5ull * 1000 * 1000 * 1000);   // retained
    m->release();
    IOService *none = nullptr;
    if (r && !__atomic_compare_exchange_n(&g_ps.root, &none, r, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        r->release();
        r = none;
    }
    return r;
}

static bool ps_sizes(IOExternalMethodArguments *args, uint32_t n)
{
    return args->structureInputSize == n && args->structureOutputSize == n && !args->structureInputDescriptor &&
           !args->structureOutputDescriptor && args->structureInput && args->structureOutput;
}

IOReturn nvgak::present_call(NVGAccelerator *a, task *owner, uint32_t selector, IOExternalMethodArguments *args)
{
    if (selector == NVGA_SEL_PRESENT_STATS) {
        struct nvga_present_stats r;
        if (!ps_sizes(args, sizeof(r)))
            return kIOReturnBadArgument;
        bcopy(args->structureInput, &r, sizeof(r));
        const uint32_t head = r.head;
        bzero(&r, sizeof(r));
        r.head = head;
        r.status = NVGA_ST_NO_SURFACE;   // nothing presented on this boot yet
        if (head >= NVGA_MAX_HEADS) {
            r.status = NVGA_ST_INVALID;
        } else if (nvgak::fam_lock(a)) {
            struct nvga *core = nvgak::a4_core(a);
            if (core) {
                r = core->heads[head].stats;
                r.head = head;
                r.status = NVGA_ST_OK;
            }
            nvgak::fam_unlock(a);
        } else {
            r.status = NVGA_ST_BUSY;
        }
        bcopy(&r, args->structureOutput, sizeof(r));
        return kIOReturnSuccess;
    }
    if (selector != NVGA_SEL_PRESENT_SUBMIT)
        return kIOReturnUnsupported;
    struct nvga_present_submit r;
    if (!ps_sizes(args, sizeof(r)))
        return kIOReturnBadArgument;
    if (IOUserClient::clientHasPrivilege(current_task(), kIOClientPrivilegeAdministrator) != kIOReturnSuccess)
        return kIOReturnNotPrivileged;   // it takes the screen from WindowServer
    bcopy(args->structureInput, &r, sizeof(r));
    r.status = NVGA_ST_OK;
    g_ps.st.submits_root++;
    if (!g_ps.lock || !g_ps.attached) {
        r.status = NVGA_ST_RM;   // NVGA's RM side not open yet: a grant opens it
    } else if (r.head >= NVGA_MAX_HEADS || r.pad) {
        r.status = NVGA_ST_INVALID;
    } else if (!r.surface) {   // back to the framebuffer's own buffer, once no flip is in flight
        if (!nvgak::fam_lock(a)) {
            r.status = NVGA_ST_BUSY;
        } else {
            struct nvga *core = nvgak::a4_core(a);
            for (unsigned k = 0; core && k < NVGA_PRESENT_Q; k++)
                if (core->heads[r.head].q[k].state == NVGA_TX_FLIPPED)
                    r.status = NVGA_ST_BUSY;
            if (r.status == NVGA_ST_OK) {
                IOLockLock(g_ps.lock);
                struct ps_flip *f = &g_ps.flips[r.head];
                if (f->want || g_ps.home_pending[r.head] || !g_ps.alive) {
                    r.status = g_ps.alive ? NVGA_ST_BUSY : NVGA_ST_UNSUPPORTED;
                } else {
                    bzero(f, sizeof(*f));
                    f->want = 1, f->home = 1;
                }
                IOLockUnlock(g_ps.lock);
            }
            nvgak::fam_unlock(a);
            ps_kick();
        }
    } else {
        IOService *root = ps_root();
        OSObject *surf = root ? nvga_ios_lookup2(root, r.surface, owner) : nullptr;   // retained; the task holds it
        if (!surf) {
            r.status = NVGA_ST_NO_SURFACE;
        } else if (!g_ps.alive) {
            r.status = NVGA_ST_UNSUPPORTED;   // NVGFramebuffer's device not bound: `nvga_ctl present on` first
        } else if (!nvgak::fam_lock(a)) {
            r.status = NVGA_ST_BUSY;
        } else {
            uint32_t head = 0;
            IOLockLock(g_ps.lock);
            head = g_ps.head.head;
            IOLockUnlock(g_ps.lock);
            r.status = head == r.head ? ps_queue(a, surf, r.plane, r.vsync ? 1 : 0, nullptr) : NVGA_ST_INVALID;
            nvgak::fam_unlock(a);
            ps_kick();
        }
        if (surf)
            surf->release();
    }
    bcopy(&r, args->structureOutput, sizeof(r));
    return kIOReturnSuccess;
}

// P8: {"nvga-present": {"rgb10a2-fourcc": n, "armed": bool}}: the FourCC of RGB10A2 surfaces (0 forgets it), and
// optionally arming as with a bare bool. n is a number or a four-character string.
static IOReturn ps_set_dict(NVGAccelerator *a, OSDictionary *dict)
{
    OSObject *o = dict->getObject("rgb10a2-fourcc");
    if (o) {
        uint32_t fc = 0;
        if (OSNumber *n = OSDynamicCast(OSNumber, o))
            fc = n->unsigned32BitValue();
        else if (OSString *str = OSDynamicCast(OSString, o)) {
            if (str->getLength() != 4)
                return kIOReturnBadArgument;
            const char *c = str->getCStringNoCopy();
            fc = (uint32_t) (uint8_t) c[0] << 24 | (uint32_t) (uint8_t) c[1] << 16 | (uint32_t) (uint8_t) c[2] << 8 | (uint8_t) c[3];
        } else
            return kIOReturnBadArgument;
        if (nvga_pres_set_rgb10a2(fc) != NVGA_ST_OK)
            return kIOReturnBadArgument;
        IOLog("NVGA: P8: RGB10A2 = FourCC 0x%08x\n", fc);
    }
    if (OSNumber *pick = OSDynamicCast(OSNumber, dict->getObject("plane-pick"))) {   // 0.6.34
        if (pick->unsigned32BitValue() > 1)
            return kIOReturnBadArgument;
        __atomic_store_n(&g_plane_pick, pick->unsigned32BitValue(), __ATOMIC_RELAXED);
        IOLog("NVGA: 0.6.34 plane-pick = %u\n", (unsigned) g_plane_pick);
        g_ps.published_ns = 0;
        ps_kick();
        return kIOReturnSuccess;
    }
    if (OSObject *level = dict->getObject("fbreg"))   // A8 (spec 08 §2): arming level 1..4 (nvga_fam_fbreg.cpp)
        return nvgak::fbreg_set_property(a, level);
    OSBoolean *arm = OSDynamicCast(OSBoolean, dict->getObject("armed"));
    if (arm)
        return nvgak::present_set_property(a, arm);
    g_ps.published_ns = 0;   // the next pass publishes it
    ps_kick();
    return kIOReturnSuccess;
}

IOReturn nvgak::present_set_property(NVGAccelerator *a, OSObject *value)
{
    OSBoolean *arm = OSDynamicCast(OSBoolean, value);
    OSDictionary *dict = arm ? nullptr : OSDynamicCast(OSDictionary, value);
    if (!arm && !dict)
        return kIOReturnBadArgument;
    if (IOUserClient::clientHasPrivilege(current_task(), kIOClientPrivilegeAdministrator) != kIOReturnSuccess)
        return kIOReturnNotPrivileged;
    if (dict)
        return ps_set_dict(a, dict);
    return ps_arm(a, arm);
}

bool nvgak::present_table_ready(NVGAccelerator *a, void *fb)
{
    if (__atomic_load_n(&g_ps.have_table, __ATOMIC_ACQUIRE))
        return true;
    if (!fb || !ps_setup(a))
        return false;
    struct nvga_pipe_state *s = (struct nvga_pipe_state *) IOMalloc(sizeof(*s));   // big (recs): not on the stack
    if (!s)
        return false;
    bzero(s, sizeof(*s));
    s->fb = (IOService *) fb;
    ps_ask_table(s);
    IOFree(s, sizeof(*s));
    return __atomic_load_n(&g_ps.have_table, __ATOMIC_ACQUIRE);
}

// 0.6.4 (nvgadesk=1): armed from the kernel; NVGFramebuffer may open its device after its publication, so its table is
// asked again for up to 30 s (from a thread call: sleeping is allowed)
IOReturn nvgak::present_arm_kernel(NVGAccelerator *a)
{
    const IOReturn r = ps_arm(a, kOSBooleanTrue);
    for (unsigned t = 0; r == kIOReturnSuccess && t < 300 && !__atomic_load_n(&g_ps.have_table, __ATOMIC_ACQUIRE) &&
                         !g_ps.stopping; t++) {
        IOSleep(100);
        IOLockLock(g_ps.lock);
        struct nvga_pipe_state *ask[PS_PIPES];
        unsigned n = 0;
        for (unsigned i = 0; i < PS_PIPES; i++)
            if (g_ps.pipes[i] && !g_ps.pipes[i]->nvgfb)
                ask[n++] = g_ps.pipes[i];
        IOLockUnlock(g_ps.lock);
        for (unsigned i = 0; i < n; i++)
            ps_ask_table(ask[i]);
        if (__atomic_load_n(&g_ps.have_table, __ATOMIC_ACQUIRE)) {
            g_ps.published_ns = 0;
            ps_kick();
        }
    }
    IOLog("NVGA: 0.6.4 nvgadesk: pantalla armada desde el kernel (%#x), tabla de NVGFramebuffer: %s\n", r,
          g_ps.have_table ? "sí" : "no");
    return r;
}

static IOReturn ps_arm(NVGAccelerator *a, OSBoolean *arm)
{
    if (!ps_setup(a))
        return kIOReturnNoMemory;
    if (arm->isTrue()) {
        IOLockLock(g_ps.lock);
        struct nvga_pipe_state *ask[PS_PIPES];
        unsigned n = 0;
        for (unsigned i = 0; i < PS_PIPES; i++)
            if (g_ps.pipes[i] && !g_ps.pipes[i]->nvgfb)
                ask[n++] = g_ps.pipes[i];
        IOLockUnlock(g_ps.lock);
        for (unsigned i = 0; i < n; i++)   // NVGFramebuffer opens its device after the family made the pipes
            ps_ask_table(ask[i]);
        // NVGA's own flips (nvga_ctl flip) need only the table; WindowServer's need the pipes' capabilities, read when
        // WindowServer starts (log out and in after arming)
        OSDictionary *caps = OSDictionary::withCapacity(2);
        if (!caps)
            return kIOReturnNoMemory;
        caps->setObject("DisplayPipeSupported", kOSBooleanTrue);
        caps->setObject("TransactionsSupported", kOSBooleanTrue);
        a->setProperty("IOAccelDisplayPipeCapabilities", caps);
        caps->release();
    } else {
        a->removeProperty("IOAccelDisplayPipeCapabilities");
    }
    g_ps.armed = arm->isTrue();
    a->setProperty("nvga-present-armed", arm);
    // P8: it stays so until the next change or present_stop, whatever happens to the process that set it
    char who[32];
    proc_selfname(who, (int) sizeof(who));
    const int changed = nvga_pres_set_armed(&g_ps.arming, g_ps.armed, proc_selfpid(), who);
    IOLog("NVGA: A5: pantalla %s (tabla de NVGFramebuffer: %s) por %s (pid %d)%s\n", g_ps.armed ? "armada" : "desarmada",
          g_ps.have_table ? "sí" : "no", who, proc_selfpid(), changed ? "" : ", ya lo estaba");
    g_ps.published_ns = 0;   // the next pass publishes who
    ps_kick();
    if (g_ps.armed)   // A8 (spec 08 §2): NVGA's arming is level 3's scan-out gate; registration and mode change follow
        nvgak::fbreg_present_armed(a);
    return kIOReturnSuccess;
}

void nvgak::present_stop(NVGAccelerator *a)
{
    (void) a;
    if (!g_ps.lock)
        return;
    g_ps.armed = false;
    nvga_pres_set_armed(&g_ps.arming, 0, -1, "stop");
    // every head NVGA flipped goes back to the framebuffer's own buffer; done() within 100 ms or not at all
    if (g_ps.alive && g_ps.have_table) {
        uint32_t head = 0;
        int ok;
        IOLockLock(g_ps.lock);
        ok = g_ps.head_ok;
        head = g_ps.head.head;
        IOLockUnlock(g_ps.lock);
        g_ps.stopping = true;
        __atomic_store_n(&g_ps.stop_home_done, 0u, __ATOMIC_RELEASE);
        if (ok && !g_ps.fbt.flip(head, nullptr, 0, 0, 0, 0, NvKmsSurfaceMemoryLayoutPitch, nullptr, 0, 0,
                                 ps_fb_home_done, &g_ps))
            for (unsigned i = 0; i < 20 && !__atomic_load_n(&g_ps.stop_home_done, __ATOMIC_ACQUIRE); i++)
                IOSleep(5);
    }
    g_ps.stopping = true;
    IOInterruptEventSource *k = __atomic_exchange_n(&g_ps.kick, (IOInterruptEventSource *) nullptr, __ATOMIC_SEQ_CST);
    __atomic_store_n(&g_ps.on_gen, 0u, __ATOMIC_SEQ_CST);
    while (__atomic_load_n(&g_ps.kick_inflight, __ATOMIC_SEQ_CST))   // a ps_kick that may still use k
        IODelay(10);
    if (g_ps.wl) {   // removeEventSource takes the work loop's gate: no pass runs after it returns
        if (g_ps.timer) {
            g_ps.timer->cancelTimeout();
            g_ps.wl->removeEventSource(g_ps.timer);
            g_ps.timer->release();
            g_ps.timer = nullptr;
        }
        if (k) {
            g_ps.wl->removeEventSource(k);
            k->release();
        }
        g_ps.wl->release();
        g_ps.wl = nullptr;
    }
    // a4_stop frees the planes next: their forget is then asked directly (op_forget waits for the work loop no more)
}

void nvgak::present_finish(NVGAccelerator *a)
{
    (void) a;
    if (!g_ps.lock)
        return;
    g_ps.attached = false;
    nvga_pres_release_all(&g_ps.pres);   // NVKMS semaphore imports; present_attach would wipe them unfreed
    // what a4_stop's frees left waiting (op_forget said busy) and the pool: forget, then freeMemory
    for (unsigned i = 0; i < NVGA_PRES_SCANS; i++) {
        struct nvga_pres_scan *sc = &g_ps.pres.scans[i];
        if (sc->state == NVGA_PRES_FORGETTING && sc->kmem) {
            if (g_ps.alive && g_ps.fbt.forget((struct NvKmsKapiMemory *) sc->kmem))
                IOLog("NVGA: A5: una memoria de pantalla sigue en pantalla al parar; se deja a NVKMS\n");
            else
                op_kfree(nullptr, sc->kmem);
        }
        bzero(sc, sizeof(*sc));
    }
    for (unsigned i = 0; i < PS_KM; i++) {
        IOLockLock(g_ps.lock);
        struct ps_km k = g_ps.km[i];
        if (k.state == KM_POOL)
            bzero(&g_ps.km[i], sizeof(g_ps.km[i]));
        IOLockUnlock(g_ps.lock);
        if (k.state == KM_POOL)
            kapi_free_memory(k.mem);
    }
    if (g_ps.invalidate_set && g_ps.have_table) {
        g_ps.fbt.set_invalidate(nullptr, nullptr);
        g_ps.invalidate_set = false;
    }
    IOLockLock(g_ps.kapi_lock);
    g_ps.alive = false;
    g_ps.dev = nullptr;
    IOLockUnlock(g_ps.kapi_lock);
    if (g_ps.root) {
        g_ps.root->release();
        g_ps.root = nullptr;
    }
    g_ps.rm = nullptr;
    g_ps.a = nullptr;
}
