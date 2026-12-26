/*
 * nvxnu_rtd3.h: runtime D3 for the card as a pure state machine, so host/test_rtd3.c runs the same code the kext
 * would. SPDX-License-Identifier: GPL-3.0-only
 *
 * The order is the one the PCI power-management and ACPI power-resource rules force: the GPU is quiesced first (RM
 * suspended), then the power resource named by its _PR3 is turned off with _OFF; on the way back _ON runs first and
 * the GPU is resumed only after it. Switching the resource off under a GPU that still drives a display or has
 * clients would take the screen away, so every condition of nvxnu_rtd3_may_off must hold, and the whole thing is off
 * unless the boot-arg nvgrtd3=1 asked for it. Nothing here touches hardware; the kext supplies the five actions.
 * Not wired to a kext yet: it needs a K1 on a machine whose card has a _PR3 resource. Reference for the behaviour:
 * The reference driver's NVRM (nv_rtd3_policy.h); no code taken from it.
 */
#ifndef NVXNU_RTD3_H
#define NVXNU_RTD3_H

#define NVXNU_RTD3_IDLE_S 60u        /* seconds the card must have been idle before it is switched off */

enum { NVXNU_RTD3_ON = 0, NVXNU_RTD3_OFF = 1 };

struct nvxnu_rtd3 {
    int enabled;                      /* nvgrtd3=1 */
    int have_resource;                /* a power resource path is known */
    int state;                        /* NVXNU_RTD3_ON / NVXNU_RTD3_OFF */
    unsigned idle_s;                  /* seconds idle so far (kept here, reset by any activity) */
    unsigned long long offs, ons, off_failures, on_failures;
};

/* What the monitor needs from the driver; every function returns 1 on success where it has a result. */
struct nvxnu_rtd3_ops {
    void *ctx;
    int (*busy)(void *ctx);           /* a head is lit or a client is attached */
    void (*suspend)(void *ctx);       /* quiesce RM */
    void (*resume)(void *ctx);
    int (*resource_off)(void *ctx);   /* _OFF */
    int (*resource_on)(void *ctx);    /* _ON */
};

enum { NVXNU_RTD3_NONE = 0, NVXNU_RTD3_POWERED_OFF = 1, NVXNU_RTD3_OFF_FAILED = -1, NVXNU_RTD3_WOKE = 2,
       NVXNU_RTD3_WAKE_FAILED = -2 };

static inline void nvxnu_rtd3_init(struct nvxnu_rtd3 *s, int enabled, int have_resource)
{
    s->enabled = enabled; s->have_resource = have_resource; s->state = NVXNU_RTD3_ON; s->idle_s = 0;
    s->offs = s->ons = s->off_failures = s->on_failures = 0;
}

/* Heads that keep this card from being idle: its own, plus a foreign panel when the card composites for it
 * (hybrid switching on). With the switch off a foreign panel says nothing about this card. */
static inline int nvxnu_rtd3_heads_lit(int own_heads, int foreign_heads, int hybrid_on)
{
    return own_heads + (hybrid_on ? foreign_heads : 0);
}
/* Clients of the RM and of the accelerator: every Metal app attaches to the second, so without it a busy card would
 * look idle. */
static inline int nvxnu_rtd3_clients(int rm_clients, int accel_clients) { return rm_clients + accel_clients; }

/* Registers and RM calls are only allowed while the resource is on. */
static inline int nvxnu_rtd3_reachable(const struct nvxnu_rtd3 *s) { return s->state == NVXNU_RTD3_ON; }

/* One poll standing for period_s seconds. Idle long enough: suspend, then _OFF; a failed _OFF resumes at once and the
 * card stays on. Off and something wants the card: _ON first, resume only after it; a failed _ON leaves the card
 * marked off so nothing touches it, and the caller reports the error. */
static inline int nvxnu_rtd3_tick(struct nvxnu_rtd3 *s, const struct nvxnu_rtd3_ops *o, unsigned period_s)
{
    const int busy = o->busy(o->ctx);
    if (s->state == NVXNU_RTD3_ON) {
        if (busy) { s->idle_s = 0; return NVXNU_RTD3_NONE; }
        s->idle_s += period_s;
        if (!s->enabled || !s->have_resource || s->idle_s < NVXNU_RTD3_IDLE_S) return NVXNU_RTD3_NONE;
        o->suspend(o->ctx);
        if (!o->resource_off(o->ctx)) {
            o->resume(o->ctx); s->idle_s = 0; s->off_failures++;
            return NVXNU_RTD3_OFF_FAILED;
        }
        s->state = NVXNU_RTD3_OFF; s->offs++;
        return NVXNU_RTD3_POWERED_OFF;
    }
    if (!busy) return NVXNU_RTD3_NONE;
    if (!o->resource_on(o->ctx)) { s->on_failures++; return NVXNU_RTD3_WAKE_FAILED; }
    s->state = NVXNU_RTD3_ON; s->ons++;
    o->resume(o->ctx);
    s->idle_s = 0;
    return NVXNU_RTD3_WOKE;
}

#endif
