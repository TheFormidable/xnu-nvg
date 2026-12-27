/* SPDX-License-Identifier: GPL-3.0-only
 * NVGAccelerator P5: the family's events over the writers' semaphore surfaces (nvga_event_core.h). Kernel C: no libc. */
#include "nvga_event_core.h"

static void ev_zero(void *p, unsigned long n)
{
    volatile unsigned char *b = (volatile unsigned char *) p;
    while (n--)
        *b++ = 0;
}

/* rm/nvga_rm_int.h nvga_sem_value, on the snapshot: a 64-bit semaphore, or a 32-bit one whose high word comes from
 * the max-submitted value (as nvidia-drm and NVKMS read it). */
uint64_t nvga_ev_sem_value(const struct nvga_ev_sem *e)
{
    if (!e->max_map)
        return *(volatile uint64_t *) (uintptr_t) (e->map + e->off);
    uint64_t max = *(volatile uint64_t *) (uintptr_t) (e->max_map + e->max_off);
    __asm__ __volatile__("" ::: "memory");
    uint64_t v = *(volatile uint32_t *) (uintptr_t) (e->map + e->off);
    if ((max & 0xffffffffull) < v)
        max -= 0x100000000ull;
    return v | (max & 0xffffffff00000000ull);
}

void nvga_ev_init(struct nvga_ev *ev, volatile uint32_t *words, uint32_t nwords)
{
    ev_zero(ev, sizeof(*ev));
    ev->words = words;
    ev->nwords = nwords;
}

static struct nvga_ev_slot *slot_of(struct nvga_ev *ev, uint32_t stamp)
{
    if (!nvga_ev_is_mirror(stamp) || stamp >= ev->nwords)
        return 0;
    return &ev->slot[stamp - NVGA_EV_FIRST];
}

static int reached(uint32_t value, uint32_t word) { return (int32_t) (value - word) <= 0; }

/* A value put in an event that the semaphore has not reached and that was not given up. */
static int outstanding(const struct nvga_ev_slot *s) { return s->pending > s->seen && s->pending > s->given; }

/* word(v): the base is a value the semaphore had already reached when it was set, so v < base is reached too. */
static uint32_t word_of(const struct nvga_ev_slot *s, uint64_t v)
{
    return v <= s->base ? s->start : s->start + (uint32_t) (v - s->base);
}

uint32_t nvga_ev_bind(struct nvga_ev *ev, uint32_t sem_ref, const struct nvga_ev_sem *sem, uint64_t now_ns,
                      uint32_t *stamp, int *newly)
{
    *newly = 0;
    if (!sem_ref || !sem || !sem->map)
        return NVGA_EV_INVALID;
    struct nvga_ev_slot *free_slot = 0;
    for (uint32_t i = 0; i < NVGA_EV_STAMPS; i++) {
        struct nvga_ev_slot *s = &ev->slot[i];
        if (s->state == NVGA_EV_BOUND && s->sem_ref == sem_ref) {
            *stamp = NVGA_EV_FIRST + i;
            return NVGA_EV_OK;
        }
        if (s->state == NVGA_EV_FREE && !free_slot && NVGA_EV_FIRST + i < ev->nwords)
            free_slot = s;
    }
    if (!free_slot) {
        ev->st.refused_slots++;
        return NVGA_EV_LIMIT;
    }
    const uint32_t i = (uint32_t) (free_slot - ev->slot);
    const uint64_t now = nvga_ev_sem_value(sem);
    ev_zero(free_slot, sizeof(*free_slot));
    free_slot->state = NVGA_EV_BOUND;
    free_slot->sem_ref = sem_ref;
    free_slot->sem = *sem;
    free_slot->base = now;
    free_slot->start = ev->words[NVGA_EV_FIRST + i];   /* the word goes on from where the last binding left it */
    free_slot->pending = free_slot->seen = now;
    free_slot->t_idle = now_ns;
    ev->st.binds++;
    *stamp = NVGA_EV_FIRST + i;
    *newly = 1;
    return NVGA_EV_OK;
}

uint32_t nvga_ev_pair(struct nvga_ev *ev, uint32_t stamp, uint64_t value, uint64_t now_ns, uint64_t *pair)
{
    struct nvga_ev_slot *s = slot_of(ev, stamp);
    if (!s || s->state != NVGA_EV_BOUND)
        return NVGA_EV_INVALID;
    if (value > s->base && value - s->base >= NVGA_EV_FAR) {
        ev->st.refused_far++;
        return NVGA_EV_LIMIT;
    }
    ev->st.pairs++;
    if (value > s->pending) {
        if (!outstanding(s))              /* nothing was pending: the abandon clock starts now */
            s->t_pending = now_ns;
        s->pending = value;
    }
    s->t_idle = now_ns;
    *pair = (uint64_t) stamp | ((uint64_t) word_of(s, value) << 32);
    return NVGA_EV_OK;
}

static int pair_done(uint64_t p, const volatile uint32_t *words, uint32_t nwords)
{
    const uint32_t i = (uint32_t) p;
    if (i == NVGA_EV_EMPTY)
        return 1;
    if (i >= nwords)
        return 0;   /* not ours to judge: kept */
    return reached((uint32_t) (p >> 32), words[i]);
}

uint32_t nvga_ev_merge(uint64_t event[NVGA_EV_PAIRS], uint64_t pair, const volatile uint32_t *words, uint32_t nwords)
{
    const uint32_t idx = (uint32_t) pair, val = (uint32_t) (pair >> 32);
    for (uint32_t i = 0; i < NVGA_EV_PAIRS; i++)
        if ((uint32_t) event[i] == idx) {
            if ((int32_t) (val - (uint32_t) (event[i] >> 32)) > 0)
                event[i] = pair;
            return NVGA_EV_OK;
        }
    for (uint32_t i = 0; i < NVGA_EV_PAIRS; i++)
        if ((uint32_t) event[i] == NVGA_EV_EMPTY) {
            event[i] = pair;
            return NVGA_EV_OK;
        }
    for (uint32_t i = 0; i < NVGA_EV_PAIRS; i++)
        if (pair_done(event[i], words, nwords)) {
            event[i] = pair;
            return NVGA_EV_OK;
        }
    return NVGA_EV_LIMIT;
}

int nvga_ev_test(const uint64_t event[NVGA_EV_PAIRS], const volatile uint32_t *words, uint32_t nwords)
{
    for (uint32_t i = 0; i < NVGA_EV_PAIRS; i++)
        if (!pair_done(event[i], words, nwords))
            return 0;
    return 1;
}

void nvga_ev_waiter(struct nvga_ev *ev, uint32_t stamp, int delta, uint64_t now_ns)
{
    struct nvga_ev_slot *s = slot_of(ev, stamp);
    if (!s || s->state != NVGA_EV_BOUND)
        return;
    if (delta > 0)
        s->waiters++;
    else if (s->waiters)
        s->waiters--;
    s->t_idle = now_ns;
}

uint32_t nvga_ev_pump(struct nvga_ev *ev, uint64_t now_ns, uint32_t *advanced, int *busy)
{
    uint32_t n = 0;
    *busy = 0;
    ev->st.pumps++;
    for (uint32_t i = 0; i < NVGA_EV_STAMPS; i++) {
        struct nvga_ev_slot *s = &ev->slot[i];
        if (s->state != NVGA_EV_BOUND)
            continue;
        const uint32_t stamp = NVGA_EV_FIRST + i;
        uint64_t v = nvga_ev_sem_value(&s->sem);
        if (v > s->seen)
            s->seen = v;
        if (s->armed && s->seen >= s->armed_value)
            s->armed = 0;                  /* the RM waiter fired (or will): it frees itself (rm/nvga_ce.c) */
        uint32_t w = word_of(s, s->seen);
        if (s->given > s->seen)
            w = word_of(s, s->given);       /* a value given up earlier stays given up */
        if (outstanding(s)) {
            if (now_ns - s->t_pending >= NVGA_EV_ABANDON_NS) {
                s->given = s->pending;        /* the core's rule: a writer that never got there is given up */
                w = word_of(s, s->given);
                ev->st.abandoned++;
            } else {
                *busy = 1;
            }
        }
        if (!outstanding(s)) {
            if (s->waiters)
                s->t_idle = now_ns;
            if (s->seen > s->base && s->seen >= s->given) {   /* rebase: same mapping, a nearer base (NVGA_EV_FAR) */
                s->start = w;
                s->base = s->seen;
            }
        } else {
            s->t_idle = now_ns;
        }
        if (!reached(w, ev->words[stamp])) {
            ev->words[stamp] = w;
            ev->st.advanced++;
            if (advanced)
                advanced[n] = stamp;
            n++;
        }
    }
    return n;
}

uint32_t nvga_ev_want_arm(struct nvga_ev *ev, struct nvga_ev_arm *out, uint32_t max)
{
    uint32_t n = 0;
    for (uint32_t i = 0; i < NVGA_EV_STAMPS && n < max; i++) {
        struct nvga_ev_slot *s = &ev->slot[i];
        if (s->state != NVGA_EV_BOUND || !s->waiters || s->arming || !outstanding(s))
            continue;
        if (s->armed && s->armed_value >= s->pending)
            continue;
        s->arming = 1;
        out[n].stamp = NVGA_EV_FIRST + i;
        out[n].sem_ref = s->sem_ref;
        out[n].value = s->pending;
        n++;
    }
    return n;
}

void nvga_ev_armed(struct nvga_ev *ev, uint32_t stamp, uint64_t value, int ok)
{
    struct nvga_ev_slot *s = slot_of(ev, stamp);
    if (!s || s->state != NVGA_EV_BOUND)
        return;
    s->arming = 0;
    if (ok) {
        /* An earlier waiter for a lower value stays registered and fires before this one; it frees itself. */
        s->armed = 1;
        s->armed_value = value;
        ev->st.arms++;
    } else if (nvga_ev_sem_value(&s->sem) < value) {
        ev->st.arm_failed++;   /* reached meanwhile (the RM's ALREADY_SIGNALLED) is not a failure: the pump sees it */
    }
}

uint32_t nvga_ev_unbind(struct nvga_ev *ev, uint64_t now_ns, int all, struct nvga_ev_release *out, uint32_t max)
{
    uint32_t n = 0;
    for (uint32_t i = 0; i < NVGA_EV_STAMPS && n < max; i++) {
        struct nvga_ev_slot *s = &ev->slot[i];
        if (s->state != NVGA_EV_BOUND)
            continue;
        if (!all && (s->waiters || s->arming || outstanding(s) || now_ns - s->t_idle < NVGA_EV_IDLE_NS))
            continue;
        if (all && outstanding(s)) {   /* going away: nobody will read the semaphore again; waiters let go */
            const uint32_t stamp = NVGA_EV_FIRST + i;
            const uint32_t w = word_of(s, s->pending);
            if (!reached(w, ev->words[stamp]))
                ev->words[stamp] = w;
            ev->st.abandoned++;
        }
        out[n].sem_ref = s->sem_ref;
        out[n].disarm = s->armed;
        out[n].value = s->armed_value;
        n++;
        s->state = NVGA_EV_FREE;
        s->sem_ref = 0;
        ev->st.unbinds++;
    }
    return n;
}

int nvga_ev_family_write(struct nvga_ev *ev, uint32_t stamp)
{
    if (stamp < NVGA_EV_FIRST && stamp < ev->nwords)
        return 1;
    ev->st.writes_refused++;
    return 0;
}
