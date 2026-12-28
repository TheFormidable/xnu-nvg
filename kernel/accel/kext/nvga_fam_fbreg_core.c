/* SPDX-License-Identifier: GPL-3.0-only
 * Provenance: NVGA A8 (2508c38b:docs/historico/diseno/NVGA-A8-sala-limpia.md §11), written from the clean-room specification (spec 08 §1-§3)
 * and NVGA's own code only.
 *
 * Late registration of framebuffers and arming, the pure part (nvga_fam_fbreg_core.h).
 */
#include "nvga_fam_fbreg_core.h"

static const char *const status_names[NVGA_FBREG_STATUS_COUNT] = {
    "done", "no-machine", "no-primary", "count-unknown", "count-stuck", "count-jump", "pipe-unknown", "pipe-null",
    "rollback-refused", "pipe-fb-unknown", "pipe-other-fb", "poisoned",
};

const char *nvga_fbreg_status_name(uint32_t status)
{
    return status < NVGA_FBREG_STATUS_COUNT ? status_names[status] : "?";
}

uint32_t nvga_fbreg_publish(struct nvga_fbreg *r, void *fb, uint64_t index)
{
    if (!fb)
        return NVGA_FBREG_PUB_NULL;
    if (index >= NVGA_FBREG_HEADS) {   /* not kept: this head gets no pipe */
        r->st.out_of_range++;
        return NVGA_FBREG_PUB_OUT_OF_RANGE;
    }
    struct nvga_fbreg_slot *s = &r->slot[index];
    if (s->fb == fb) {
        r->st.again++;
        return NVGA_FBREG_PUB_AGAIN;
    }
    if (s->fb) {                       /* the first one keeps the slot */
        r->st.duplicates++;
        return NVGA_FBREG_PUB_DUPLICATE;
    }
    s->fb = fb;
    s->registered = 0;
    r->published |= 1u << index;
    r->st.published++;
    return NVGA_FBREG_PUB_STORED;
}

void *nvga_fbreg_primary(const struct nvga_fbreg *r)
{
    return r->slot[0].fb;
}

/* One head: found_framebuffer, then the count, the new pipe and its framebuffer. *count is the family's count before
 * and, on return, after. Returns NVGA_FBREG_DONE when the head has its pipe (the walk goes on), else why it stopped. */
static uint32_t register_head(struct nvga_fbreg *r, const struct nvga_fbreg_ops *ops, uint32_t h, uint32_t *count)
{
    struct nvga_fbreg_slot *s = &r->slot[h];
    const uint32_t n0 = *count;
    uint32_t n1 = 0;
    ops->found(ops->ctx, s->fb);
    r->st.found_calls++;
    if (ops->count(ops->ctx, &n1) < 0) {
        /* it was readable a moment ago; now nothing says whether the family kept a NULL pipe: assume it might */
        r->st.unknown++;
        s->registered = 1;
        r->poisoned = 1;
        return NVGA_FBREG_COUNT_UNKNOWN;
    }
    if (n1 == n0) {                    /* the family did not take it: it may be offered again later */
        r->st.stuck++;
        return NVGA_FBREG_COUNT_STUCK;
    }
    *count = n1;
    if (n1 != n0 + 1) {                /* the family counted it somehow: never offered again */
        r->st.jumps++;
        s->registered = 1;
        r->poisoned = 1; /* unverified additional table entries */
        return NVGA_FBREG_COUNT_JUMP;
    }
    void *pipe = 0;
    if (ops->pipe_at(ops->ctx, n0, &pipe) < 0) {
        r->st.unknown++;
        s->registered = 1;
        r->poisoned = 1;               /* a NULL pipe may be in the table, and nothing can tell */
        return NVGA_FBREG_PIPE_UNKNOWN;
    }
    if (!pipe) {
        r->st.pipe_null++;
        uint32_t back = n1;
        if (ops->set_count(ops->ctx, n0) == 0 && ops->count(ops->ctx, &back) == 0 && back == n0) {
            r->st.rollbacks++;
            *count = n0;
            return NVGA_FBREG_PIPE_NULL;   /* not registered: the next walk offers it again */
        }
        r->st.rollback_refused++;
        s->registered = 1;
        r->poisoned = 1;
        if (ops->count(ops->ctx, &back) == 0)
            *count = back;
        return NVGA_FBREG_ROLLBACK_REFUSED;
    }
    s->registered = 1;
    r->st.registered++;
    void *drives = 0;
    if (ops->pipe_fb(ops->ctx, pipe, &drives) < 0) {
        r->st.unknown++;
        return NVGA_FBREG_PIPE_FB_UNKNOWN;
    }
    if (drives != s->fb) {             /* the pipe stays the family's; this head is not counted as piped */
        r->st.other_fb++;
        return NVGA_FBREG_PIPE_OTHER_FB;
    }
    r->piped |= 1u << h;
    r->st.piped++;
    return NVGA_FBREG_DONE;
}

uint32_t nvga_fbreg_register(struct nvga_fbreg *r, const struct nvga_fbreg_ops *ops, int have_machine,
                             uint32_t *before, uint32_t *after)
{
    uint32_t b = 0, a = 0, st = NVGA_FBREG_DONE;
    r->st.walks++;
    if (r->poisoned)
        st = NVGA_FBREG_POISONED;
    else if (!have_machine)
        st = NVGA_FBREG_NO_MACHINE;
    else if (!r->slot[0].fb)
        st = NVGA_FBREG_NO_PRIMARY;
    else if (ops->count(ops->ctx, &b) < 0) {
        r->st.unknown++;
        st = NVGA_FBREG_COUNT_UNKNOWN;
    } else {
        a = b;
        for (uint32_t h = 0; h < NVGA_FBREG_HEADS; h++) {
            if (!r->slot[h].fb)
                break;                 /* an empty slot ends the walk: no later head takes another's pipe number */
            if (r->slot[h].registered)
                continue;
            st = register_head(r, ops, h, &a);
            if (st != NVGA_FBREG_DONE)
                break;
        }
    }
    r->last_status = st;
    if (before)
        *before = b;
    if (after)
        *after = a;
    return st;
}

int nvga_fbreg_should_arm(const struct nvga_fbreg *r, uint32_t before, uint32_t after)
{
    return !r->poisoned && after > before && (r->piped & 1u) != 0;
}

/* The family can change its table after registration. Re-read every entry
 * immediately before our broadcast; the caller holds the registration lock.
 * This cannot serialize independent family mutations outside that lock. */
static uint32_t verify_broadcast(struct nvga_fbreg *r, const struct nvga_fbreg_ops *ops, uint32_t expected)
{
    uint32_t count = 0, seen = 0;
    if (ops->count(ops->ctx, &count) < 0)
        return NVGA_FBREG_COUNT_UNKNOWN;
    if (count != expected || count == 0)
        return NVGA_FBREG_COUNT_JUMP;
    for (uint32_t i = 0; i < count; i++) {
        void *pipe = 0, *fb = 0;
        /* pipe_at checks the actual family's table capacity. */
        if (ops->pipe_at(ops->ctx, i, &pipe) < 0)
            return NVGA_FBREG_PIPE_UNKNOWN;
        if (!pipe)
            return NVGA_FBREG_PIPE_NULL;
        if (ops->pipe_fb(ops->ctx, pipe, &fb) < 0)
            return NVGA_FBREG_PIPE_FB_UNKNOWN;
        if (!fb)
            return NVGA_FBREG_PIPE_OTHER_FB;
        for (uint32_t h = 0; h < NVGA_FBREG_HEADS; h++) {
            if (r->slot[h].fb != fb) continue;
            if (seen & (1u << h))
                return NVGA_FBREG_PIPE_OTHER_FB;
            seen |= 1u << h;
        }
    }
    if (!(seen & 1u) || (seen & r->piped) != r->piped)
        return NVGA_FBREG_PIPE_OTHER_FB;
    return NVGA_FBREG_DONE;
}

struct nvga_fbreg_result nvga_fbreg_level(struct nvga_fbreg *r, const struct nvga_fbreg_ops *ops, uint32_t level,
                                          int have_machine)
{
    struct nvga_fbreg_result res = { NVGA_IOR_SUCCESS, NVGA_FBREG_DONE, 0, 0, 0 };
    r->st.levels++;
    if (level < 1 || level > 4) {
        r->st.bad_levels++;
        res.ior = NVGA_IOR_BAD_ARGUMENT;
        return res;
    }
    r->last_level = level;
    if (!have_machine)
        res.status = NVGA_FBREG_NO_MACHINE;
    else if (r->poisoned)
        res.status = NVGA_FBREG_POISONED;
    if (res.status != NVGA_FBREG_DONE) {
        r->last_status = res.status;
        return res;
    }
    if (level == 2) {
        uint32_t n = 0;
        if (ops->count(ops->ctx, &n) < 0) {
            r->st.unknown++;
            res.status = NVGA_FBREG_COUNT_UNKNOWN;
        } else {
            res.before = res.after = n;
            if (n == 0) {
                ops->rescan(ops->ctx);
                r->st.rescans++;
                res.did |= NVGA_FBREG_DID_RESCAN;
                if (ops->count(ops->ctx, &n) < 0) {
                    r->st.unknown++;
                    res.status = NVGA_FBREG_COUNT_UNKNOWN;
                } else
                    res.after = n;
            }
        }
        r->last_status = res.status;
    } else {
        res.status = nvga_fbreg_register(r, ops, 1, &res.before, &res.after);
        res.did |= NVGA_FBREG_DID_REGISTER;
    }
    /* Count growth alone does not prove a usable display pipe. */
    const int verified = res.status == NVGA_FBREG_DONE || res.status == NVGA_FBREG_PIPE_NULL;
    const int arm = verified && (nvga_fbreg_should_arm(r, res.before, res.after) ||
        (level >= 3 && !r->armed && !r->poisoned && (r->piped & 1u)));
    const int redeliver = level >= 3 && verified && !r->poisoned && (r->piped & 1u) && r->armed;
    if (arm || redeliver) {
        const uint32_t check = verify_broadcast(r, ops, res.after);
        if (check != NVGA_FBREG_DONE) {
            r->last_status = res.status = check;
            return res;
        }
    }
    if (arm) {
        ops->mode_change(ops->ctx);
        r->armed = 1;
        r->st.arms++;
        res.did |= NVGA_FBREG_DID_ARM;
    } else if (redeliver) {
        ops->mode_change(ops->ctx);
        r->st.redeliveries++;
        res.did |= NVGA_FBREG_DID_REDELIVER;
    }
    return res;
}
