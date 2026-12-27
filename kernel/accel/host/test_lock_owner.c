/* SPDX-License-Identifier: GPL-3.0-only
 *
 * Host test of kext/nvga_lock_owner.h: who holds the family's lock, at what depth, pinned or not, and when a page-off
 * may let go of it. Each rule, then a few short orders of events between two threads (the record is written only by
 * the thread that holds the lock, so the orders are those of did_lock/will_unlock pairs). Exit 0 when every check
 * passed.
 */
#include <stdio.h>
#include "nvga_lock_owner.h"

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static int ta, tb;   /* two threads, as pointers */
#define A ((void *) &ta)
#define B ((void *) &tb)

static void rules(void)
{
    struct nvga_lock_owner o = { 0, 0, 0 };
    CHECK(!nvga_owner_held(&o, A) && !nvga_owner_may_release(&o, A));
    nvga_owner_did_lock(&o, A);
    CHECK(nvga_owner_held(&o, A) && nvga_owner_may_release(&o, A));
    CHECK(!nvga_owner_held(&o, B) && !nvga_owner_may_release(&o, B));
    /* depth 2: still held, but letting go once would not free it */
    nvga_owner_did_lock(&o, A);
    CHECK(nvga_owner_held(&o, A) && !nvga_owner_may_release(&o, A));
    nvga_owner_will_unlock(&o, A);
    CHECK(nvga_owner_may_release(&o, A));
    /* a stray unlock from another thread changes nothing */
    nvga_owner_will_unlock(&o, B);
    CHECK(nvga_owner_held(&o, A) && o.depth == 1);
    /* pin: held, not releasable; pins nest; unpin with nothing pinned is harmless */
    nvga_owner_pin(&o, A);
    CHECK(nvga_owner_held(&o, A) && !nvga_owner_may_release(&o, A) && nvga_owner_pinned_by(&o, A));
    nvga_owner_pin(&o, A);
    nvga_owner_unpin(&o, A);
    CHECK(!nvga_owner_may_release(&o, A));
    nvga_owner_unpin(&o, A);
    CHECK(nvga_owner_may_release(&o, A) && !nvga_owner_pinned_by(&o, A));
    nvga_owner_unpin(&o, A);
    CHECK(o.pinned == 0);
    /* another thread cannot pin a lock it does not hold */
    nvga_owner_pin(&o, B);
    CHECK(o.pinned == 0 && nvga_owner_may_release(&o, A));
    nvga_owner_will_unlock(&o, A);
    CHECK(!nvga_owner_held(&o, A) && o.owner == 0 && o.depth == 0);
}

/* a pin left behind by an owner that let go without unpinning never reaches the next owner */
static void stale_pin(void)
{
    struct nvga_lock_owner o = { 0, 0, 0 };
    nvga_owner_did_lock(&o, A);
    nvga_owner_pin(&o, A);
    nvga_owner_will_unlock(&o, A);
    CHECK(o.pinned == 0 && o.owner == 0);
    nvga_owner_did_lock(&o, B);
    CHECK(nvga_owner_may_release(&o, B));
    nvga_owner_will_unlock(&o, B);
    /* and when the same thread takes it again */
    nvga_owner_did_lock(&o, A);
    nvga_owner_pin(&o, A);
    nvga_owner_will_unlock(&o, A);
    nvga_owner_did_lock(&o, A);
    CHECK(nvga_owner_may_release(&o, A));
    nvga_owner_will_unlock(&o, A);
}

/* The page-off's own release and retake inside a family path (deviceCacheControl op 0: did_lock at depth 1), with
 * another thread taking the lock while it is free: the record follows the holder at every step. */
static void release_inside_family_path(void)
{
    struct nvga_lock_owner o = { 0, 0, 0 };
    nvga_owner_did_lock(&o, A);                 /* the family took it for A                       */
    CHECK(nvga_owner_may_release(&o, A));
    nvga_owner_will_unlock(&o, A);              /* the page-off lets it go                         */
    nvga_owner_did_lock(&o, B);                 /* B takes it meanwhile (NVGA's user client: pins) */
    nvga_owner_pin(&o, B);
    CHECK(!nvga_owner_held(&o, A) && nvga_owner_pinned_by(&o, B) && !nvga_owner_may_release(&o, B));
    nvga_owner_unpin(&o, B);
    nvga_owner_will_unlock(&o, B);
    nvga_owner_did_lock(&o, A);                 /* the page-off takes it back                      */
    CHECK(nvga_owner_held(&o, A) && o.depth == 1);
    nvga_owner_will_unlock(&o, A);              /* the family lets it go                           */
    CHECK(o.owner == 0);
}

/* The device cache's op 4 runs without the lock: the page-off sees it does not hold it and takes it itself, once. */
static void op4_without_lock(void)
{
    struct nvga_lock_owner o = { 0, 0, 0 };
    CHECK(!nvga_owner_held(&o, A));
    nvga_owner_did_lock(&o, A);
    CHECK(nvga_owner_may_release(&o, A));
    nvga_owner_will_unlock(&o, A);
    /* and when op 4 comes from a release NVGA made with the lock held (its own sweep): held, so not taken again */
    nvga_owner_did_lock(&o, A);
    nvga_owner_pin(&o, A);
    CHECK(nvga_owner_held(&o, A) && !nvga_owner_may_release(&o, A));
    nvga_owner_unpin(&o, A);
    nvga_owner_will_unlock(&o, A);
}

int main(void)
{
    rules();
    stale_pin();
    release_inside_family_path();
    op4_without_lock();
    printf("test_lock_owner: %d/%d\n", checks - failures, checks);
    return failures != 0;
}
