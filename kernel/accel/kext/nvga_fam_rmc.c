/* SPDX-License-Identifier: GPL-3.0-only
 * Provenance: NVGA A8 (2508c38b:docs/historico/diseno/NVGA-A8-sala-limpia.md), written from the clean-room specification (spec 02) and NVGA's
 * own code only.
 *
 * RM clients through the accelerator, the pure part (nvga_fam_rmc.h).
 */
#include "nvga_fam_rmc.h"

uint32_t nvga_rmc_route(uint32_t type, uint32_t *rm_kind)
{
    if ((type & NVGA_UC_TYPE_MASK) != NVGA_UC_TYPE_BASE)
        return NVGA_RMC_FAMILY;
    if (type - NVGA_RMC_RMT_FIRST >= NVGA_RMC_RMT_COUNT)   /* unsigned: below the block wraps high */
        return NVGA_RMC_NVGA;
    if (rm_kind)
        *rm_kind = type - NVGA_RMC_RMT_FIRST;
    return NVGA_RMC_RMT;
}

void nvga_rmc_init(struct nvga_rmc *s)
{
    uint8_t *p = (uint8_t *) s;
    for (unsigned long i = 0; i < sizeof(*s); i++)
        p[i] = 0;
}

int nvga_rmc_add_carrier(struct nvga_rmc *s, void *carrier)
{
    if (!carrier || s->sealed || s->closing || s->count >= NVGA_RMC_CARRIERS)
        return 0;
    s->carrier[s->count++] = carrier;
    return 1;
}

void nvga_rmc_seal(struct nvga_rmc *s)
{
    s->sealed = 1;
}

void *nvga_rmc_pick(struct nvga_rmc *s)
{
    const uint32_t turn = s->next++;
    return s->count ? s->carrier[turn % s->count] : (void *) 0;
}

int nvga_rmc_enter(struct nvga_rmc *s)
{
    if (s->closing)
        return 0;
    s->inflight++;
    return 1;
}

int nvga_rmc_leave(struct nvga_rmc *s)
{
    return --s->inflight == 0 && s->closing;
}

int nvga_rmc_close(struct nvga_rmc *s)
{
    s->closing = 1;
    return s->inflight == 0;
}

int nvga_rmc_drained(const struct nvga_rmc *s)
{
    return s->closing && s->inflight == 0;
}

uint32_t nvga_rmc_take(struct nvga_rmc *s, void **out)
{
    if (!nvga_rmc_drained(s))
        return 0;
    const uint32_t n = s->count;
    for (uint32_t i = 0; i < NVGA_RMC_CARRIERS; i++) {
        if (i < n)
            out[i] = s->carrier[i];
        s->carrier[i] = (void *) 0;
    }
    s->count = 0;
    return n;
}

/* Under the lock: the open is over, with result r (step: the counter it adds to, NULL for none). */
static uint32_t finish(struct nvga_rmc *s, const struct nvga_rmc_ops *o, uint64_t *step, uint32_t r)
{
    o->lock(o->ctx);
    if (step)
        (*step)++;
    if (step == &s->st.rm_refused)
        s->st.last_rm_status = r;
    if (nvga_rmc_leave(s))
        o->wake(o->ctx);
    o->unlock(o->ctx);
    return r;
}

uint32_t nvga_rmc_open(struct nvga_rmc *s, const struct nvga_rmc_ops *o, void *task, void *security, uint32_t type,
                       void **handler)
{
    uint32_t kind = 0;
    if (handler)
        *handler = (void *) 0;
    o->lock(o->ctx);
    s->st.opens++;
    if (nvga_rmc_route(type, &kind) != NVGA_RMC_RMT || !task || !handler) {
        s->st.refused_args++;
        o->unlock(o->ctx);
        return NVGA_IOR_BAD_ARGUMENT;
    }
    if (!nvga_rmc_enter(s)) {
        s->st.refused_closing++;
        o->unlock(o->ctx);
        return NVGA_IOR_NOT_ATTACHED;
    }
    o->unlock(o->ctx);

    /* 1. the RM of this GPU */
    void *rm = o->find_rm(o->ctx);
    if (!rm)
        return finish(s, o, &s->st.no_rm, NVGA_IOR_NOT_ATTACHED);
    /* 2. its user client for the opening task */
    void *uc = (void *) 0;
    const uint32_t r = o->new_client(o->ctx, rm, task, security, kind, &uc);
    o->put_rm(o->ctx, rm);
    if (r != NVGA_IOR_SUCCESS) {
        if (uc)
            o->release(o->ctx, uc);
        return finish(s, o, &s->st.rm_refused, r);
    }
    if (!uc)
        return finish(s, o, &s->st.rm_empty, NVGA_IOR_NO_RESOURCES);
    /* 3. a carrier in turn (it stays in the table, and so alive, while this open is in flight) */
    o->lock(o->ctx);
    void *c = nvga_rmc_pick(s);
    o->unlock(o->ctx);
    if (!c) {
        o->release(o->ctx, uc);
        return finish(s, o, &s->st.no_carrier, NVGA_IOR_NO_RESOURCES);
    }
    /* 4. and 5. under the carrier */
    if (!o->attach(o->ctx, uc, c)) {
        o->release(o->ctx, uc);
        return finish(s, o, &s->st.attach_failed, NVGA_IOR_INTERNAL_ERROR);
    }
    if (!o->start(o->ctx, uc, c)) {
        o->detach(o->ctx, uc, c);
        o->release(o->ctx, uc);
        return finish(s, o, &s->st.start_failed, NVGA_IOR_INTERNAL_ERROR);
    }
    /* 6. */
    *handler = uc;
    return finish(s, o, &s->st.opened, NVGA_IOR_SUCCESS);
}
