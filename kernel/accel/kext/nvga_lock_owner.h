/* Adapted from the driver of reference (kexts/NVRM/accel/nvaccel_lock_owner.h). Copyright (C) 2026 NullMoth Systems and contributors. SPDX-License-Identifier: GPL-3.0-only */

/* SPDX-License-Identifier: GPL-3.0-only
 *
 * NVGAccelerator A4, increment 2b: who holds the family's lock, so that a page-off may let go of it to wait for the
 * GPU, and only when that is safe.
 *
 * The family's lock (IOGraphicsAccelerator2: IOLock * at +0x88, 25G342) is not recursive. Every family path that takes
 * it calls acceleratorDidLock just after and acceleratorWillUnlock just before letting go (slots 266 and 267, read in
 * the KC: deviceCacheControl, the shared user client and NVGA's own family_lock). NVGAccelerator overrides both and
 * records here which thread holds the lock, how many times (the record of a thread that went through two of those
 * paths), and whether it is pinned.
 *
 * A page-off that must wait for writes in flight (NVGA's holds) may let go of the lock only when the current thread
 * holds it, at one level, and has not pinned it. A thread that does not hold it has nothing to give back; a thread
 * that holds it twice would still hold it after one unlock; and a pinned lock was taken by NVGA's own code (its user
 * client), which reads the core after the call returns and must not see it change underneath. A path that runs
 * without the lock (the device cache's op 4, which the family calls unlocked) asks nvga_owner_held first and takes the
 * lock itself, never twice.
 *
 * Written for NVGA with the rules of the lock owner the reference driver's NVAccel used (its base is the reference driver's, used only as a
 * reference; the pin is this project's own). Pure C, valid C++, no kernel header: the thread is a pointer the caller
 * supplies (current_thread() in the kext), so host/test_lock_owner.c runs every rule and order of events.
 */
#ifndef NVGA_LOCK_OWNER_H
#define NVGA_LOCK_OWNER_H
#include <stdint.h>

/* owner: the thread holding the lock, or NULL. depth: how many acceleratorDidLock it has made without the matching
 * acceleratorWillUnlock. pinned: how many pins it holds; a new owner starts at 0, so a pin left behind by an owner that
 * let go without unpinning never outlives that hold. Only the owner writes depth and pinned, with the lock held. */
struct nvga_lock_owner {
    void *volatile owner;
    volatile int32_t depth;
    volatile int32_t pinned;
};

/* acceleratorDidLock: the caller has just taken the lock, so no other thread is between its own did_lock and its
 * will_unlock. */
static inline void nvga_owner_did_lock(struct nvga_lock_owner *o, void *self)
{
    if (__atomic_load_n(&o->owner, __ATOMIC_ACQUIRE) == self) {
        __atomic_add_fetch(&o->depth, 1, __ATOMIC_RELAXED);
        return;
    }
    __atomic_store_n(&o->depth, 1, __ATOMIC_RELAXED);
    __atomic_store_n(&o->pinned, 0, __ATOMIC_RELAXED);
    __atomic_store_n(&o->owner, self, __ATOMIC_RELEASE);
}

/* acceleratorWillUnlock: only the owner's unlock changes anything; a stray call from another thread must not clear the
 * record of the thread that holds the lock. */
static inline void nvga_owner_will_unlock(struct nvga_lock_owner *o, void *self)
{
    if (__atomic_load_n(&o->owner, __ATOMIC_ACQUIRE) != self)
        return;
    if (__atomic_sub_fetch(&o->depth, 1, __ATOMIC_RELAXED) > 0)
        return;
    __atomic_store_n(&o->depth, 0, __ATOMIC_RELAXED);
    __atomic_store_n(&o->pinned, 0, __ATOMIC_RELAXED);
    __atomic_store_n(&o->owner, (void *) 0, __ATOMIC_RELEASE);
}

/* 1 when `self` holds the lock (at any depth): a path the family may call either way takes it only when this is 0. */
static inline int nvga_owner_held(const struct nvga_lock_owner *o, void *self)
{
    return __atomic_load_n(&o->owner, __ATOMIC_ACQUIRE) == self;
}

/* 1 when `self` may let go of the lock for a long wait: it holds it, at exactly one level, and nothing pinned it. */
static inline int nvga_owner_may_release(const struct nvga_lock_owner *o, void *self)
{
    return __atomic_load_n(&o->owner, __ATOMIC_ACQUIRE) == self && __atomic_load_n(&o->depth, __ATOMIC_RELAXED) == 1 &&
           __atomic_load_n(&o->pinned, __ATOMIC_RELAXED) == 0;
}

/* The owner forbids (pin) and allows again (unpin) letting go of the lock. Pins nest. A thread that does not hold the
 * lock changes nothing, and an unpin with nothing pinned changes nothing. */
static inline void nvga_owner_pin(struct nvga_lock_owner *o, void *self)
{
    if (__atomic_load_n(&o->owner, __ATOMIC_ACQUIRE) == self)
        __atomic_add_fetch(&o->pinned, 1, __ATOMIC_RELAXED);
}

static inline void nvga_owner_unpin(struct nvga_lock_owner *o, void *self)
{
    if (__atomic_load_n(&o->owner, __ATOMIC_ACQUIRE) == self && __atomic_load_n(&o->pinned, __ATOMIC_RELAXED) > 0)
        __atomic_sub_fetch(&o->pinned, 1, __ATOMIC_RELAXED);
}

/* 1 when `self` holds the lock and pinned it: why a page-off waits with the lock held (counted apart). */
static inline int nvga_owner_pinned_by(const struct nvga_lock_owner *o, void *self)
{
    return __atomic_load_n(&o->owner, __ATOMIC_ACQUIRE) == self && __atomic_load_n(&o->pinned, __ATOMIC_RELAXED) > 0;
}

#endif
