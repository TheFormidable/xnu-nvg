/*
 * nvg_place.h: where a resource's memory goes and what is done when the card refuses it. One chain for images and buffers
 * (before, each had its own copy and they had drifted). Pure: the steps are callbacks, so test_place.c runs the policy on
 * any host. SPDX-License-Identifier: GPL-3.0-only
 *
 * The chain, in this order (the proprietary driver decides; nvg-core only moves the resource to where it fits):
 *  1. the soft VRAM gate (nvg_vramgate.h): with the card near full, system memory first;
 *  2. video memory;
 *  3. refused: make room (what the packages keep parked, the dead memory, the allocator's empty blocks) and video again;
 *  4. still refused, or gated: system memory with the same host access (the reference driver's spill: slower, still right);
 *  5. gated and system memory refused too: video memory after all (the gate is a guess, not a refusal);
 *  6. the bind. Refused (-2: the driver's own VIDMEM for the bind, K1 reinicio22): make room and the same bind again;
 *  7. still refused: the other kind of memory (video → system, system → video) and its bind;
 *  8. nothing left: the resource fails, with one line that says what was tried.
 */
#ifndef NVG_PLACE_H
#define NVG_PLACE_H
#include <stdint.h>
#include "nvg_exec.h"   /* struct nvg_allocation */

enum { NVG_PLACE_OOM = -2 };   /* VK_ERROR_OUT_OF_DEVICE_MEMORY's value: what the driver answers when the card is full */

enum nvg_place_why {           /* how the resource ended where it is (for the SPILLED line) */
    NVG_PLACE_VRAM = 0,        /* in video memory, as asked */
    NVG_PLACE_SYS_GATE,        /* system memory: the soft gate sent it there */
    NVG_PLACE_SYS_REFUSED,     /* system memory: video memory refused the allocation */
    NVG_PLACE_SYS_BIND,        /* system memory: the bind in video memory was refused */
    NVG_PLACE_VRAM_BIND,       /* video memory: the bind in system memory was refused */
    NVG_PLACE_HOST             /* a host type was asked for: nothing to move */
};

struct nvg_place_alloc { struct nvg_allocation al; uint32_t type; void *map; };   /* type: the memory type it is in */

struct nvg_place_ops {
    void *ctx;
    int (*device_local)(void *ctx, uint32_t type);
    int (*gate)(void *ctx, uint32_t type, uint64_t size);                  /* 1: system memory first */
    int (*sys_type)(void *ctx);                                             /* the system type for this resource, -1: none */
    int (*alloc)(void *ctx, uint32_t type, struct nvg_place_alloc *out);    /* 0, or the driver's error */
    void (*free)(void *ctx, struct nvg_place_alloc *a);
    int (*bind)(void *ctx, const struct nvg_place_alloc *a);               /* 0, or the driver's error */
    void (*make_room)(void *ctx);                                           /* parked, dead and pooled memory go back */
};

struct nvg_place_result { int err; enum nvg_place_why why; int tried_sys, tried_vram, rooms; };

static inline struct nvg_place_result nvg_place(const struct nvg_place_ops *o, uint32_t type, uint64_t size, struct nvg_place_alloc *a)
{
    struct nvg_place_result res = { 0, NVG_PLACE_VRAM, 0, 0, 0 };
    if (!o->device_local(o->ctx, type)) {
        res.why = NVG_PLACE_HOST;
        if ((res.err = o->alloc(o->ctx, type, a))) return res;
        if ((res.err = o->bind(o->ctx, a))) o->free(o->ctx, a);
        return res;
    }
    const int gated = o->gate(o->ctx, type, size);
    const int sys = o->sys_type(o->ctx);
    int e = NVG_PLACE_OOM, in_vram = 0;
    if (!gated) {
        res.tried_vram = 1;
        e = o->alloc(o->ctx, type, a);
        if (e) { o->make_room(o->ctx); res.rooms++; e = o->alloc(o->ctx, type, a); }
        if (!e) in_vram = 1;
    }
    if (e && sys >= 0) {
        res.tried_sys = 1;
        e = o->alloc(o->ctx, (uint32_t)sys, a);
        if (!e) res.why = gated ? NVG_PLACE_SYS_GATE : NVG_PLACE_SYS_REFUSED;
    }
    if (e && gated) {
        res.tried_vram = 1;
        e = o->alloc(o->ctx, type, a);
        if (!e) { in_vram = 1; res.why = NVG_PLACE_VRAM; }
    }
    if (e) { res.err = e; return res; }
    int r = o->bind(o->ctx, a);
    if (r == NVG_PLACE_OOM) { o->make_room(o->ctx); res.rooms++; r = o->bind(o->ctx, a); }
    if (r == NVG_PLACE_OOM && (in_vram ? sys >= 0 : 1)) {
        struct nvg_place_alloc b;
        const uint32_t other = in_vram ? (uint32_t)sys : type;
        if (in_vram) res.tried_sys = 1; else res.tried_vram = 1;
        if (!o->alloc(o->ctx, other, &b)) {
            if (!(r = o->bind(o->ctx, &b))) {
                o->free(o->ctx, a);
                *a = b;
                res.why = in_vram ? NVG_PLACE_SYS_BIND : NVG_PLACE_VRAM_BIND;
            } else o->free(o->ctx, &b);
        }
    }
    if (r) { o->free(o->ctx, a); res.err = r; }
    return res;
}

static inline const char *nvg_place_why_name(enum nvg_place_why w)
{
    switch (w) {
    case NVG_PLACE_SYS_GATE: return "soft VRAM gate";
    case NVG_PLACE_SYS_REFUSED: return "VRAM refused it";
    case NVG_PLACE_SYS_BIND: return "its bind was refused";
    case NVG_PLACE_VRAM_BIND: return "its bind in system memory was refused";
    default: return "";
    }
}
#endif
