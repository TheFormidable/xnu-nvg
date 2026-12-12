/* SPDX-License-Identifier: Apache-2.0 */
/* nvg_pager.h: which resident images the VRAM pager should move to system memory when the card is short, as pure
 * policy (no Vulkan, no allocation), so metal/core/test_pager.c runs the same code the device layer would.
 *
 * Why: the soft VRAM gate (nvg_vramgate.h) decides that a NEW allocation goes to system memory; this decides what
 * ALREADY resident goes there to make room, so a long-running app does not fall off the card after its first few
 * hundred MB of textures. Reference for the behaviour: the reference driver's res2 pager (plugin/NVMTLObjects.m,
 * nvmtl_res2_nowait.h); the policy below is written from its documented rules, not from its code.
 *
 * Rules:
 *  - only images in VRAM that nobody holds (refs == 0) and that no command buffer in flight may touch
 *    (use_epoch <= drained_epoch) are candidates; never a render target of the current frame (pinned);
 *  - the least recently used go first; among equally old ones the larger first (fewer moves for the same bytes);
 *  - an image used in the last `protect` epochs is left alone unless that is not enough (the second pass relaxes
 *    it, `force` in the request, as the reference driver forces when the driver itself refused an allocation);
 *  - tiny images (< NVG_PG_MIN_BYTES) are not worth a copy: they never move;
 *  - the pick stops as soon as the bytes asked for are covered.
 * What the caller does after the pick (copy to system memory, rewrite the descriptor slot, defer freeing the old
 * backing until the epoch drains) is the device layer's: this file only chooses. */
#ifndef NVG_PAGER_H
#define NVG_PAGER_H
#include <stdint.h>
#include <stddef.h>

#define NVG_PG_MIN_BYTES  (256u * 1024u)
#define NVG_PG_PROTECT    2u          /* epochs of recent use that shield an image in the first pass */

enum { NVG_PG_VRAM = 1, NVG_PG_PINNED = 2 };

struct nvg_pg_item {
    uint64_t bytes;
    uint64_t last_use;                /* epoch of its latest use by a command buffer */
    uint32_t refs;                    /* holders outside the pager (an argument buffer being encoded, a map) */
    uint32_t flags;                   /* NVG_PG_* */
};

/* The request's bit 63, as a want that must be met whatever the recency. */
#define NVG_PG_FORCE (1ull << 63)

static inline int nvg_pg_candidate(const struct nvg_pg_item *it, uint64_t now, uint64_t drained, uint64_t protect,
                                   int relaxed)
{
    if (!(it->flags & NVG_PG_VRAM) || (it->flags & NVG_PG_PINNED) || it->refs) return 0;
    if (it->bytes < NVG_PG_MIN_BYTES) return 0;
    if (it->last_use > drained) return 0;                      /* a command buffer in flight may still read it */
    if (!relaxed && now - it->last_use < protect && now >= it->last_use) return 0;
    return 1;
}

/* Fills out[0..max) with indexes of the images to move, oldest first, until their bytes reach want (want carries
 * NVG_PG_FORCE in bit 63 to allow the relaxed pass). *covered gets the bytes picked. Returns how many. `scratch`
 * (n entries) is the caller's work area for the ordering, so nothing is allocated. */
static inline size_t nvg_pg_pick(const struct nvg_pg_item *it, size_t n, uint64_t now, uint64_t drained, uint64_t want,
                                 uint32_t *out, size_t max, uint32_t *scratch, uint64_t *covered)
{
    const int force = (int)(want >> 63);
    size_t pass, cnt = 0;
    uint64_t sum = 0;
    want &= ~NVG_PG_FORCE;
    for (pass = 0; pass < 2 && sum < want; pass++) {
        size_t m = 0, i, j;
        if (pass == 1 && !force) break;
        for (i = 0; i < n; i++) {
            size_t k;
            int taken = 0;
            if (!nvg_pg_candidate(&it[i], now, drained, NVG_PG_PROTECT, pass == 1)) continue;
            for (k = 0; k < cnt; k++) if (out[k] == i) { taken = 1; break; }
            if (!taken) scratch[m++] = (uint32_t)i;
        }
        /* insertion sort: oldest first, larger first among equals; n is the number of candidates, not of images */
        for (i = 1; i < m; i++) {
            const uint32_t v = scratch[i];
            for (j = i; j > 0; j--) {
                const struct nvg_pg_item *a = &it[scratch[j - 1]], *b = &it[v];
                if (a->last_use < b->last_use || (a->last_use == b->last_use && a->bytes >= b->bytes)) break;
                scratch[j] = scratch[j - 1];
            }
            scratch[j] = v;
        }
        for (i = 0; i < m && sum < want && cnt < max; i++) { out[cnt++] = scratch[i]; sum += it[scratch[i]].bytes; }
    }
    if (covered) *covered = sum;
    return cnt;
}

/* What the thread that asked for room does after the pass when the card has no more free VRAM than before it: the
 * evicted backings are freed only once every command buffer of their epoch has completed, which at 20 fps can be
 * a 50 ms frame. Waiting for that stalls whoever is allocating, so by default the caller reaps once without blocking
 * and goes on (its own allocation takes the system-memory fallback); a blocking wait of up to 16 ms is the old
 * behaviour, kept for WindowServer-class callers when asked. */
enum { NVG_PG_DRAIN_NONE = 0, NVG_PG_DRAIN_REAP = 1, NVG_PG_DRAIN_SLEEP = 2 };
static inline int nvg_pg_drain_action(int nowait, int freed_nothing, uint64_t grave_bytes, uint64_t now_ns,
                                      uint64_t blind_until_ns)
{
    if (!freed_nothing || !grave_bytes) return NVG_PG_DRAIN_NONE;
    if (nowait) return NVG_PG_DRAIN_REAP;
    return now_ns >= blind_until_ns ? NVG_PG_DRAIN_SLEEP : NVG_PG_DRAIN_NONE;
}

/* NVG_PAGER_NOWAIT: on unless the value starts with 0; a blocking caller is off by default for everyone. */
static inline int nvg_pg_nowait_default(const char *env)
{
    return !(env && env[0] == '0');
}

#endif
