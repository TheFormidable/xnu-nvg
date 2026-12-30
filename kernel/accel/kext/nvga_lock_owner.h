/*
 * Quién tiene el cerrojo de la familia (docs/reescritura/lock-owner.md). C y C++, sin kernel.
 * SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 TheFormidable
 */
#ifndef NVGA_LOCK_OWNER_H
#define NVGA_LOCK_OWNER_H

#include <stdint.h>

struct nvga_lock_owner {
    void *owner;     /* hilo dueño, 0 si nadie; atómico */
    uint32_t depth;  /* veces que lo ha tomado */
    uint32_t pinned; /* marcas de «no soltar» */
};

static inline int nvga_owner_held(const struct nvga_lock_owner *o, const void *me)
{
    return __atomic_load_n(&o->owner, __ATOMIC_RELAXED) == me;
}

/* justo después de tomar el cerrojo */
static inline void nvga_owner_did_lock(struct nvga_lock_owner *o, void *me)
{
    if (nvga_owner_held(o, me)) {
        o->depth++;
        return;
    }
    o->depth = 1;
    o->pinned = 0;
    __atomic_store_n(&o->owner, me, __ATOMIC_RELAXED);
}

/* justo antes de soltarlo */
static inline void nvga_owner_will_unlock(struct nvga_lock_owner *o, const void *me)
{
    if (!nvga_owner_held(o, me) || --o->depth)
        return;
    o->pinned = 0;
    __atomic_store_n(&o->owner, (void *)0, __ATOMIC_RELAXED);
}

static inline void nvga_owner_pin(struct nvga_lock_owner *o, const void *me)
{
    if (nvga_owner_held(o, me))
        o->pinned++;
}

static inline void nvga_owner_unpin(struct nvga_lock_owner *o, const void *me)
{
    if (nvga_owner_held(o, me) && o->pinned)
        o->pinned--;
}

static inline int nvga_owner_pinned_by(const struct nvga_lock_owner *o, const void *me)
{
    return nvga_owner_held(o, me) && o->pinned;
}

/* soltarlo una vez lo dejaría libre, y nadie pidió conservarlo */
static inline int nvga_owner_may_release(const struct nvga_lock_owner *o, const void *me)
{
    return nvga_owner_held(o, me) && o->depth == 1 && !o->pinned;
}

#endif
