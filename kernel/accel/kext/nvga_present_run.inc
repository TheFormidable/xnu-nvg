static uint32_t ps_queue(NVGAccelerator *a, OSObject *surf, uint32_t plane, uint32_t vsync, struct ps_rec *rec);

// Pending transactions that cannot be queued (no core, no lock path): completed without a scan-out, never left for good.
static void ps_drop_pending(void)
{
    OSObject *drop[PS_PIPES * PS_RECS];
    unsigned n = 0;
    IOLockLock(g_ps.lock);
    for (unsigned i = 0; i < PS_PIPES; i++) {
        struct nvga_pipe_state *s = g_ps.pipes[i];
        for (unsigned j = 0; s && j < PS_RECS; j++)
            if (s->recs[j].state == REC_PENDING) {
                if (s->recs[j].surf)
                    drop[n++] = s->recs[j].surf;
                const void *txn = s->recs[j].txn;
                const uint64_t seq = s->recs[j].seq;
                bzero(&s->recs[j], sizeof(s->recs[j]));
                s->recs[j].txn = txn, s->recs[j].seq = seq;
                s->recs[j].state = REC_DONE;
                s->refused++;
                s->signal = true;
            }
    }
    IOLockUnlock(g_ps.lock);
    for (unsigned i = 0; i < n; i++)
        drop[i]->release();
}

void ps_run(void)
{
    NVGAccelerator *a = g_ps.a;
    if (!a || g_ps.stopping)
        return;
    bool waiting = false, woken = false;
    // a wake-up after this read moves rm->gen: looked at once on_gen is set, so none is lost (see the end)
    const uint32_t gen0 = g_ps.rm ? __atomic_load_n(&g_ps.rm->gen, __ATOMIC_ACQUIRE) : 0;
    __atomic_store_n(&g_ps.on_gen, 0u, __ATOMIC_RELEASE);
    struct nvga_pres_stats &snap = g_run.snap;
    bzero(&snap, sizeof(snap));
    for (unsigned pass = 0; pass < 4; pass++) {
        g_ps.st.passes++;
        bool more = false;
        // the device: the core's side of an invalidate first, then (armed) a new bind
        if (g_ps.need_invalidate && g_ps.attached && nvgak::fam_lock(a)) {
            nvga_pres_invalidate(&g_ps.pres);
            IOLockLock(g_ps.lock);
            bzero(g_ps.km, sizeof(g_ps.km));   // NVKMS freed them with the device
            bzero(g_ps.flight_ns, sizeof(g_ps.flight_ns));   // 0.5.10: and the flips in flight with it
            IOLockUnlock(g_ps.lock);
            g_ps.need_invalidate = false;
            nvgak::fam_unlock(a);
        }
        if (g_ps.armed)
            ps_bind();
        ps_refresh_head();

        // under the family's lock: NVGFramebuffer's answers, retried frees, the queues, finished transactions
        struct ps_done *const dones = g_run.dones;
        unsigned nd = 0;
        IOLockLock(g_ps.lock);
        while (g_ps.ring_r != g_ps.ring_w)
            dones[nd++] = g_ps.ring[g_ps.ring_r++ % PS_RING];
        IOLockUnlock(g_ps.lock);
        struct ps_import *const imp = g_run.imp;
        unsigned ni = 0;
        if (g_ps.attached && nvgak::fam_lock(a)) {
            struct nvga *core = nvgak::a4_core(a);
            if (core) {
                g_ps.pres.enabled = g_ps.alive;
                for (unsigned i = 0; i < nd; i++) {
                    const uint32_t h = dones[i].head;
                    if (h >= NVGA_MAX_HEADS)
                        continue;
                    if (dones[i].home) {
                        g_ps.st.home_dones++;
                        g_ps.flight_ns[h] = 0, g_ps.flight_cancelled[h] = 0;   // 0.5.11: the return home is watched too
                        IOLockLock(g_ps.lock);
                        g_ps.home_pending[h] = 0;
                        IOLockUnlock(g_ps.lock);
                        if (dones[i].status == 0)
                            nvga_present_off(core, h);
                        continue;
                    }
                    g_ps.st.dones++;
                    g_ps.flight_ns[h] = 0, g_ps.flight_cancelled[h] = 0;   // 0.5.10: on screen, refused or cancelled
                    if (nvga_pres_done(&g_ps.pres, h, dones[i].status))
                        nvga_present_vblank(core, h);
                    else
                        nvga_present_flip_failed(core, h);
                }
                nvga_pres_reap(&g_ps.pres);
                for (uint32_t h = 0; h < NVGA_MAX_HEADS; h++)
                    nvga_present_tick(core, h);
                uint32_t *const refs = g_run.refs, *const idx = g_run.idx;
                const uint32_t n = g_ps.alive ? nvga_pres_imports_to_do(&g_ps.pres, refs, idx, PS_IMPORTS) : 0;
                for (uint32_t i = 0; i < n; i++) {
                    const uint32_t slot = refs[i] - 1;   // nvga_rm: sem_ref = slot + 1
                    if (slot >= NVGA_RM_MAX_SEM || !g_ps.rm->sem[slot].h_surface || !g_ps.rm->sem_stride) {
                        nvga_pres_imported(&g_ps.pres, refs[i], nullptr);
                        continue;
                    }
                    struct ps_import *m = &imp[ni++];
                    m->ref = refs[i], m->index = idx[i];
                    m->h_client = g_ps.rm->h_client, m->h_surface = g_ps.rm->sem[slot].h_surface;
                    m->size = ps_round(((uint64_t) idx[i] + 1) * g_ps.rm->sem_stride, 4096);
                    m->ss = nullptr;
                }
                // the transactions performTransaction left (REC_PENDING), queued in the core now, under the family's lock
                for (unsigned i = 0; i < PS_PIPES; i++) {
                    for (unsigned j = 0; j < PS_RECS; j++) {
                        IOLockLock(g_ps.lock);
                        struct nvga_pipe_state *s = g_ps.pipes[i];
                        if (!s || s->recs[j].state != REC_PENDING) {
                            IOLockUnlock(g_ps.lock);
                            continue;
                        }
                        OSObject *surf = s->recs[j].surf;
                        const uint32_t pl = s->recs[j].pplane, tries = s->recs[j].tries;
                        const void *txn = s->recs[j].txn;
                        if (surf)
                            surf->retain();   // this pass's own: displayModeWillChange and ps_pipe_gone release the record's
                        IOLockUnlock(g_ps.lock);
                        struct ps_rec r;
                        bzero(&r, sizeof(r));
                        const uint32_t st = ps_queue(a, surf, pl, 1, &r);
                        bool give_up = false;
                        IOLockLock(g_ps.lock);
                        s = g_ps.pipes[i];   // the pipe may have gone meanwhile (its record with it, the surface released there)
                        if (s && s->recs[j].state == REC_PENDING && s->recs[j].txn == txn && s->recs[j].surf == surf) {
                            if (st == NVGA_ST_OK) {
                                r.txn = txn;
                                r.seq = s->recs[j].seq;
                                r.state = REC_QUEUED;
                                s->recs[j] = r;
                                s->ours++;
                                give_up = true;   // the surface is released below: the core holds what it needs
                            } else if (st == NVGA_ST_LIMIT && tries < 200) {
                                s->recs[j].tries = tries + 1;   // the next pass or tick asks again
                                more = true;
                            } else {
                                s->refused++;
                                s->last_refusal = st;
                                const uint64_t seq = s->recs[j].seq;
                                bzero(&s->recs[j], sizeof(s->recs[j]));
                                s->recs[j].txn = txn, s->recs[j].seq = seq;
                                s->recs[j].state = REC_DONE;   // completed without a scan-out: the next one carries newer content
                                s->signal = true;
                                give_up = true;
                            }
                        }
                        IOLockUnlock(g_ps.lock);
                        if (surf && give_up)
                            surf->release();   // the record's
                        if (surf)
                            surf->release();   // this pass's
                    }
                }
                IOLockLock(g_ps.lock);
                for (unsigned i = 0; i < PS_PIPES; i++) {
                    struct nvga_pipe_state *s = g_ps.pipes[i];
                    for (unsigned j = 0; s && j < PS_RECS; j++)
                        if (s->recs[j].state == REC_QUEUED && !ps_in_queue(core, &s->recs[j])) {
                            s->recs[j].state = REC_DONE;
                            s->signal = true;
                        }
                }
                IOLockUnlock(g_ps.lock);
                for (uint32_t h = 0; h < NVGA_MAX_HEADS; h++)
                    waiting |= core->heads[h].q[0].state == NVGA_TX_WAITING;
                woken = waiting && g_ps.rm && g_ps.rm->sem_wakeups && nvga_pres_waits_woken(core);
                snap = g_ps.pres.stats;
            } else {
                ps_drop_pending();
            }
            nvgak::fam_unlock(a);
        } else {
            ps_drop_pending();
        }

        // without it: flips, forgets, imports, the pool
        for (uint32_t h = 0; h < NVGA_MAX_HEADS; h++) {
            struct ps_flip f;
            IOLockLock(g_ps.lock);
            f = g_ps.flips[h];
            bzero(&g_ps.flips[h], sizeof(g_ps.flips[h]));
            if (f.want && f.home)
                g_ps.home_pending[h] = 1;
            IOLockUnlock(g_ps.lock);
            if (!f.want)
                continue;
            int rc;
            if (f.home) {
                rc = g_ps.fbt.flip(h, nullptr, 0, 0, 0, 0, NvKmsSurfaceMemoryLayoutPitch, nullptr, 0, 0, ps_fb_home_done, &g_ps);
                g_ps.st.homes++;
            } else {
                rc = g_ps.fbt.flip(h, f.mem, f.w, f.h, f.pitch, f.format, NvKmsSurfaceMemoryLayoutPitch, f.ss, f.index,
                                   f.value, ps_fb_done, &g_ps);
                g_ps.st.flips++;
            }
            if (!rc)   // 0.5.10: watched for its done; 0.5.11: a return home too (16th K1: one waited for ever)
                g_ps.flight_ns[h] = ps_now(), g_ps.flight_cancelled[h] = 0;
            if (rc) {   // refused: done() will not come; the core learns it as abandoned
                g_ps.st.flip_refused++;
                g_ps.st.last_flip_status = (uint32_t) rc;
                ps_push_done(h, -1, f.home);
                more = true;
            }
        }
        // 0.5.10: a flip without done for PS_FLIP_CANCEL_MS is cancelled once (15th K1: none came, NVGFB waited for
        // ever). The done follows from NVGFramebuffer (-2, or -1 after 120 vblanks); nothing is freed on cancel alone.
        for (uint32_t h = 0; h < NVGA_MAX_HEADS; h++) {
            const uint64_t t0 = g_ps.flight_ns[h];
            if (!t0 || g_ps.flight_cancelled[h] || ps_now() - t0 < PS_FLIP_CANCEL_MS * 1000ull * 1000 || !g_ps.fbt.cancel)
                continue;
            g_ps.flight_cancelled[h] = 1;
            if (g_ps.fbt.cancel(h))
                g_ps.st.flip_cancel_failed++;
            else
                g_ps.st.flip_cancels++;
            IOLog("NVGA: A5: flip del head %u sin done tras %u ms: cancelado en NVGFramebuffer\n", h, PS_FLIP_CANCEL_MS);
        }
        struct NvKmsKapiMemory **const fg = g_run.fg;
        unsigned nf = 0;
        // 0.5.9: a parked forget is asked again only after a done (the plane may have left the screen) or every
        // PS_FORGET_RETRY_MS; never from a kick of its own, so a flip whose done never comes cannot spin the loop
        const uint64_t fnow = ps_now();
        const bool unpark = nd || fnow - g_ps.forget_retry_ns >= PS_FORGET_RETRY_MS * 1000ull * 1000;
        IOLockLock(g_ps.lock);
        for (unsigned i = 0; i < PS_KM; i++)
            if (g_ps.km[i].state == KM_TAKEN &&
                (g_ps.km[i].forget == PS_FORGET_ASKED || (unpark && g_ps.km[i].forget == PS_FORGET_PARKED)))
                fg[nf++] = g_ps.km[i].mem;
        IOLockUnlock(g_ps.lock);
        if (unpark)
            g_ps.forget_retry_ns = fnow;
        for (unsigned i = 0; i < nf; i++) {
            g_ps.st.forgets++;
            const int busy = g_ps.fbt.forget(fg[i]);
            IOLockLock(g_ps.lock);
            struct ps_km *k = km_of(fg[i]);
            if (k && busy && k->forget != PS_FORGET_PARKED)
                g_ps.st.forget_parked++;
            if (k)
                k->forget = busy ? PS_FORGET_PARKED : PS_FORGET_DONE;
            IOLockUnlock(g_ps.lock);
            if (busy) {
                g_ps.st.forget_busy++;   // on screen or pending: parked until the next done or the retry timer
                continue;
            }
            more = true;   // the core's retry frees it now
        }
        for (unsigned i = 0; i < ni; i++) {
            struct nvga_kapi_import_ss prm;
            bzero(&prm, sizeof(prm));
            prm.hClient = imp[i].h_client;
            prm.hSemaphoreSurface = imp[i].h_surface;
            prm.semaphoreSurfaceSize = imp[i].size;
            void *sem_map = nullptr, *max_map = nullptr;
            IOLockLock(g_ps.kapi_lock);
            // NVKMS copies the parameters in with nvkms_copyin: from this kernel thread, a kernel address ([H], A5 §4)
            if (g_ps.alive)
                imp[i].ss = g_ps.kapi->importSemaphoreSurface(g_ps.dev, (NvU64) (uintptr_t) &prm, sizeof(prm), &sem_map,
                                                              &max_map);
            IOLockUnlock(g_ps.kapi_lock);
            g_ps.st.imports++;
            if (!imp[i].ss)
                g_ps.st.import_failed++;
            more = true;
        }
        if (ni && g_ps.attached && nvgak::fam_lock(a)) {
            for (unsigned i = 0; i < ni; i++)
                nvga_pres_imported(&g_ps.pres, imp[i].ref, imp[i].ss);
            nvgak::fam_unlock(a);
        } else {
            for (unsigned i = 0; i < ni; i++)
                op_sem_free(nullptr, imp[i].ss);
        }
        ps_pool();

        // the pipes whose transactions finished (signalTransactionInterrupt only wakes their event source)
        IOLockLock(g_ps.lock);
        for (unsigned i = 0; i < PS_PIPES; i++)
            if (g_ps.pipes[i] && g_ps.pipes[i]->signal) {
                g_ps.pipes[i]->signal = false;
                nvga_pipe_signal(g_ps.pipes[i]->pipe, nullptr);
            }
        more |= g_ps.ring_r != g_ps.ring_w;
        for (uint32_t h = 0; h < NVGA_MAX_HEADS; h++)
            more |= g_ps.flips[h].want != 0;
        IOLockUnlock(g_ps.lock);
        if (!more)
            break;
        if (pass == 3)
            ps_kick();
    }
    // without the writer's semaphore in NVKMS, a frame waits for its writer: looked at again each millisecond, or
    // (P8, nvgace=1) when the RM wakes the holds' waiters, with a 16 ms backstop for a wake-up that never comes
    if (waiting && woken && g_ps.timer) {
        g_ps.st.gen_sleeps++;
        __atomic_store_n(&g_ps.on_gen, 1u, __ATOMIC_SEQ_CST);
        g_ps.timer->setTimeoutMS(PS_GEN_BACKSTOP_MS);
        if (__atomic_load_n(&g_ps.rm->gen, __ATOMIC_SEQ_CST) != gen0)
            ps_kick();   // a wake-up came during the pass
    } else if (waiting && g_ps.timer) {
        g_ps.timer->setTimeoutUS(1000);
    }
    const uint64_t now = ps_now();
    if (now - g_ps.published_ns >= 500ull * 1000 * 1000) {   // ioreg "nvga-present", at most twice a second
        g_ps.published_ns = now;
        ps_publish(&snap);
    } else if (!waiting && g_ps.timer) {
        g_ps.timer->setTimeoutMS(500);   // what changed now is published by that pass
    }
    if (!waiting && g_ps.timer) {   // 0.5.9: a parked forget is asked again by the timer, not by kicks
        bool parked = false;
        IOLockLock(g_ps.lock);
        for (unsigned i = 0; i < PS_KM && !parked; i++)
            parked = g_ps.km[i].state == KM_TAKEN && g_ps.km[i].forget == PS_FORGET_PARKED;
        IOLockUnlock(g_ps.lock);
        if (parked)
            g_ps.timer->setTimeoutMS(PS_FORGET_RETRY_MS);
        else {
            bool flying = false, queued = false;
            for (uint32_t h = 0; h < NVGA_MAX_HEADS && !flying; h++)
                flying = g_ps.flight_ns[h] && !g_ps.flight_cancelled[h];   // 0.5.10: looked at for the cancel
            IOLockLock(g_ps.lock);
            for (unsigned i = 0; i < PS_PIPES && !flying && !queued; i++)
                for (unsigned j = 0; g_ps.pipes[i] && j < PS_RECS && !queued; j++)
                    queued = g_ps.pipes[i]->recs[j].state == REC_QUEUED;
            IOLockUnlock(g_ps.lock);
            if (flying)
                g_ps.timer->setTimeoutMS(PS_FLIP_CANCEL_MS / 4);
            else if (queued)   // a flip whose done was lost: the core says so after NVGA_PRESENT_STALL_NS
                g_ps.timer->setTimeoutMS(500);
        }
    }
}

// P8: from nvga_surf.cpp's sys_wake, in the RM's notification context (a semaphore waiter's callback; the copy
// engine's too): only a kick, and only while the worker sleeps for it.
void nvgak::present_wake(void)
{
    if (!__atomic_load_n(&g_ps.on_gen, __ATOMIC_ACQUIRE))
        return;
    if (__atomic_exchange_n(&g_ps.on_gen, 0u, __ATOMIC_SEQ_CST)) {
        g_ps.st.gen_wakes++;
        ps_kick();
    }
}

static void ps_work(OSObject *owner, IOInterruptEventSource *src, int count)
{
    (void) owner, (void) src, (void) count;
    ps_run();
}

static void ps_timeout(OSObject *owner, IOTimerEventSource *t)
{
    (void) owner, (void) t;
    g_ps.st.timer_ticks++;
    ps_run();
}
