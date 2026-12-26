/*
 * nvg_memmgr.h: the policy of the unified memory manager. Pure arithmetic, no Vulkan calls, so test_memmgr.c runs it
 * on any host. SPDX-License-Identifier: GPL-3.0-only
 *
 * ADAPTER FIRST: the proprietary driver already has a memory manager (it pages device-local allocations to system
 * memory by priority when the card is full: VK_EXT_pageable_device_local_memory + VK_EXT_memory_priority, both
 * reported by 620.70.06). When the device has them (caps.pageable) nvg-core only feeds it (priorities, the budget)
 * and its own pager and soft gate stay off; what follows is what is ours either way (what to advertise, how
 * allocations are grouped into blocks) and, where the driver cannot page, the fallback.
 *
 * One manager, three decisions, all taken from the driver's own figures (VK_EXT_memory_budget: heapBudget and
 * heapUsage of the device-local heap) instead of a fixed share of the card:
 *  - how much working set to advertise (recommendedMaxWorkingSetSize): the budget the driver gives this process now,
 *    as it is. heapBudget is already the driver's own answer (the heap less what other processes and the driver itself
 *    hold), so no margin of ours is taken off it (it was 1/10, clamped to [128 MiB, 1 GiB]: about 815 MiB of an 8 GiB card
 *    an idle desktop never saw; the reference driver holds a fixed 29 % back). The safety is run time: the allocator collects and retries, the soft gate
 *    (nvg_vramgate.h) move what is cold to system memory, an allocation the card refuses spills to
 *    system memory;
 *  - how many empty 64 MiB blocks the allocator keeps for reuse instead of handing them back to the driver the moment
 *    the last allocation in them dies (allocating a block from the RM is the slow part of a frame that needs one):
 *    NVG_MM_POOL_BLOCKS while the card has room, none when it is short, so the pool is never what makes it short;
 *  - when the pool is trimmed: when the target falls (pressure), and always before an allocation the driver refused
 *    is tried again.
 */
#ifndef NVG_MEMMGR_H
#define NVG_MEMMGR_H
#include <stdint.h>

#define NVG_MM_POOL_BLOCKS  2u               /* empty blocks kept (128 MiB of 64 MiB blocks) while there is room */
#define NVG_MM_POOL_ROOM    (4u)             /* the pool is kept while free >= ROOM x the pool's own bytes */
/* Idle release. What the pool keeps is for the next allocation of a process that is working; a process that stopped
 * (an app left open in the background) would otherwise hold it until it works again, because the pool only follows
 * the card at collection time. So a timer lets it go: the empty blocks and the kept dedicated memory once nothing was
 * allocated for NVG_MM_IDLE_POOL_MS; parked images age out on their own clock (NVMTL_TEXRC_AGE_NS, 1 s), now looked at
 * by the same timer. A game reuses within a frame, so it never reaches either. NVG_IDLE_RELEASE=0 turns it off. */
#define NVG_MM_IDLE_TICK_MS 1000u
#define NVG_MM_IDLE_POOL_MS 5000u

/* The margin held back from the budget: none, the driver's budget is the answer. override_mb (NVG_WS_RESERVE_MB, MiB)
 * holds some back when given. Never more than a third of the budget. */
static inline uint64_t nvg_mm_margin(uint64_t budget, int have_override, uint64_t override_mb)
{
    const uint64_t m = have_override ? override_mb << 20 : 0;
    return m > budget / 3 ? budget / 3 : m;
}

/* recommendedMaxWorkingSetSize. heap: the device-local heap's size; budget: heapBudget (0 = the driver did not say:
 * the heap's size is then what there is). The figure never exceeds the heap. */
static inline uint64_t nvg_mm_working_set(uint64_t heap, uint64_t budget, int have_override, uint64_t override_mb)
{
    const uint64_t all = budget && budget < heap ? budget : heap;
    const uint64_t m = nvg_mm_margin(all, have_override, override_mb);
    return all > m ? all - m : all;
}

/* The same with the RM's figure for the card (rm_total, 0 = not known): the part of the Vulkan heap the RM does not
 * have (heap - rm_total, K1 reinicio22: 8151 against 7759 MiB) is not offered to the app. No fixed margin here: the
 * gate's pressure headroom (nvg_vramgate.h) is not part of the working set. */
static inline uint64_t nvg_mm_working_set_rm(uint64_t heap, uint64_t budget, uint64_t rm_total, int have_override, uint64_t override_mb)
{
    const uint64_t gap = rm_total && heap > rm_total ? heap - rm_total : 0;
    if (gap) { heap -= gap; budget = budget > gap ? budget - gap : (budget ? 1 : 0); }
    return nvg_mm_working_set(heap, budget, have_override, override_mb);
}

/* How many empty blocks the allocator may keep, given the heap's budget and usage (budget 0 = unknown: the default). */
static inline uint32_t nvg_mm_pool_target(uint64_t budget, uint64_t usage, uint64_t block_bytes)
{
    if (!budget) return NVG_MM_POOL_BLOCKS;
    const uint64_t free_b = budget > usage ? budget - usage : 0;
    uint32_t n = NVG_MM_POOL_BLOCKS;
    while (n && free_b < (uint64_t)NVG_MM_POOL_ROOM * n * block_bytes) n--;
    return n;
}
/* 1 when the pool's held bytes should go back: something is held and the last allocation is old enough. */
static inline int nvg_mm_idle_due(uint64_t now_ms, uint64_t last_alloc_ms, uint64_t held_bytes)
{
    return held_bytes && now_ms >= last_alloc_ms && now_ms - last_alloc_ms >= NVG_MM_IDLE_POOL_MS;
}
#endif
