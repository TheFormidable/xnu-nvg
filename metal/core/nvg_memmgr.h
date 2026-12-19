/*
 * nvg_memmgr.h: the policy of the unified memory manager. Pure arithmetic, no Vulkan calls, so test_memmgr.c runs it
 * on any host. SPDX-License-Identifier: Apache-2.0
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
 *    minus a small margin for what the driver charges to the same heap on its own (BAR1 staging, descriptors,
 *    imports). The reference driver holds a fixed 29 % back; here the margin is 1/10 of the budget clamped to [128 MiB, 1 GiB]
 *    and the rest of the safety is run time: the allocator collects and retries, the soft gate and the pager
 *    (nvg_vramgate.h, nvg_pager.h) move what is cold to system memory, an allocation the card refuses spills to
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
#define NVG_MM_MARGIN_MIN   (128ull << 20)
#define NVG_MM_MARGIN_MAX   (1024ull << 20)
#define NVG_MM_POOL_ROOM    (4u)             /* the pool is kept while free >= ROOM x the pool's own bytes */
/* Slim (NVG_MM_SLIM=0 turns both off: the allocator as it was until 18-dic). Every process that draws with Metal
 * has its own allocator, and the card is shared by all of them: WindowServer, the Dock, every app with a window. A 64 MiB first block per
 * memory type was 64 MiB of video memory for a process that needed one small buffer, and the empty blocks and freed
 * dedicated memory kept for reuse (up to NVG_MM_POOL_BLOCKS blocks and as many bytes again) stayed for as long as the
 * process lived when it stopped drawing: pool_tune only runs on the device's own activity. Now the first block of a type
 * is NVG_MM_FIRST_BLOCK and each later one twice the last, up to NVG_ALLOC_BLOCK, and a thread of the device gives back,
 * every NVG_MM_IDLE_TICK_S, what has waited NVG_MM_IDLE_MS unused (and runs the releases whose commits have retired). A
 * process that keeps drawing reuses what it keeps within milliseconds, so the pool still saves its RM round trips. */
#define NVG_MM_FIRST_BLOCK  (8ull << 20)
#define NVG_MM_IDLE_MS      3000u
#define NVG_MM_IDLE_TICK_S  1

/* The margin held back from the budget. override_mb (NVG_WS_RESERVE_MB; the old knob, kept as the one override)
 * wins when given; 0 there means no margin. Never more than a third of the budget. */
static inline uint64_t nvg_mm_margin(uint64_t budget, int have_override, uint64_t override_mb)
{
    uint64_t m;
    if (have_override) m = override_mb << 20;
    else {
        m = budget / 10;
        if (m < NVG_MM_MARGIN_MIN) m = NVG_MM_MARGIN_MIN;
        if (m > NVG_MM_MARGIN_MAX) m = NVG_MM_MARGIN_MAX;
    }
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

/* How many empty blocks the allocator may keep, given the heap's budget and usage (budget 0 = unknown: the default). */
static inline uint32_t nvg_mm_pool_target(uint64_t budget, uint64_t usage, uint64_t block_bytes)
{
    if (!budget) return NVG_MM_POOL_BLOCKS;
    const uint64_t free_b = budget > usage ? budget - usage : 0;
    uint32_t n = NVG_MM_POOL_BLOCKS;
    while (n && free_b < (uint64_t)NVG_MM_POOL_ROOM * n * block_bytes) n--;
    return n;
}
#endif
