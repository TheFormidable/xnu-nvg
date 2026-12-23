/*
 * nvg_vramgate.h: the soft VRAM gate. Pure policy, no Vulkan calls, so test_vramgate.c runs it on any host.
 * SPDX-License-Identifier: Apache-2.0
 *
 * Why: the driver refuses a device-local allocation only when the card is really full, and by then WindowServer's
 * next frame has already failed. The reference driver asks first (VK_EXT_memory_budget: heapBudget - heapUsage) and puts a
 * resource that would not leave headroom in system memory, keeping the window compositing. Same idea here, own
 * numbers: allocations below kMinGated are never gated (cursors, tiny textures), the headroom is 1/16 of the budget
 * clamped to [64, 512] MiB, and a budget the driver did not report (0) never gates (the RM decides, as before). On in
 * every app, with the driver's own pager too: it moves what Vulkan allocated, but a new process's channel needs video
 * memory for its context buffers from the kernel, and with the card full it gets none (K1 reinicio21: a game open, no
 * GPU for any app started after it). Not in WindowServer, the one the room is for. NVG_VRAM_GATE=0 off, =1 on everywhere.
 */
#ifndef NVG_VRAMGATE_H
#define NVG_VRAMGATE_H
#include <stdint.h>

#define NVG_VG_MIN_GATED   (256ull << 10)
#define NVG_VG_HEAD_MIN    (64ull << 20)
#define NVG_VG_HEAD_MAX    (512ull << 20)

/* env: NVG_VRAM_GATE as read (NULL = unset). */
static inline int nvg_vg_enabled(const char *env, int windowserver)
{
    if (env && *env) return *env != '0';
    return !windowserver;
}

/* Headroom to keep free: override_mb (NVG_VRAM_HEADROOM_MB, 0 = none) wins, capped at half the budget. */
static inline uint64_t nvg_vg_headroom(uint64_t budget, uint64_t override_mb)
{
    uint64_t h;
    if (!budget) return 0;
    if (override_mb) { h = override_mb << 20; return h > budget / 2 ? budget / 2 : h; }
    h = budget / 16;
    if (h < NVG_VG_HEAD_MIN) h = NVG_VG_HEAD_MIN;
    if (h > NVG_VG_HEAD_MAX) h = NVG_VG_HEAD_MAX;
    return h > budget / 2 ? budget / 2 : h;
}

/* What is free according to the driver: budget - usage, 0 when over. */
static inline uint64_t nvg_vg_free(uint64_t budget, uint64_t usage)
{
    return budget > usage ? budget - usage : 0;
}

/* 1 when an allocation of `want` bytes in the heap should go to system memory without asking the driver. */
static inline int nvg_vg_should_spill(uint64_t want, uint64_t budget, uint64_t usage, uint64_t headroom)
{
    if (!budget || want < NVG_VG_MIN_GATED) return 0;
    return want + headroom > nvg_vg_free(budget, usage);
}

/* How many bytes to give back (collect, recycle) before the decision is taken again: the shortfall, 0 if admitted. */
static inline uint64_t nvg_vg_shortfall(uint64_t want, uint64_t budget, uint64_t usage, uint64_t headroom)
{
    uint64_t fr;
    if (!nvg_vg_should_spill(want, budget, usage, headroom)) return 0;
    fr = nvg_vg_free(budget, usage);
    return want + headroom - fr;
}
#endif
