/*
 * nvg_vramgate.h: the soft VRAM gate. Pure policy, no Vulkan calls, so test_vramgate.c runs it on any host.
 * SPDX-License-Identifier: GPL-3.0-only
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

/* What the RM says about the card (NVGAccelerator's PerformanceStatistics: vramUsedBytes + vramFreeBytes, read by the kext
 * from NV2080_CTRL_CMD_FB_GET_INFO_V2 every 250 ms). rm_total 0 = not known: the budget alone decides, as before.
 * K1 reinicio22 (No Man's Sky, MetalFX): Vulkan's heap says 8151 MiB, the RM's heap 7759 MiB; the 392 MiB between them
 * do not exist, so the gate let the card fill and the RM refused 64 KiB VIDMEM allocations of the binds themselves. */
#define NVG_VG_PRESSURE_FREE (1024ull << 20)  /* under this much really free the card is under pressure */
#define NVG_VG_PRESSURE_HEAD (512ull << 20)   /* the headroom kept then, at least (the gate only, not the working set) */

/* The part of the Vulkan heap the RM does not have: heap - rm_total, 0 when the RM is not known or has as much. */
static inline uint64_t nvg_vg_rm_gap(uint64_t heap, uint64_t rm_total)
{
    return rm_total && heap > rm_total ? heap - rm_total : 0;
}

/* Really free: the budget's free less the gap, and never more than the RM's own free figure (a 250 ms old snapshot for
 * the whole card; rm_total 0 = not known, then only the budget). */
static inline uint64_t nvg_vg_real_free(uint64_t budget, uint64_t usage, uint64_t heap, uint64_t rm_total, uint64_t rm_free)
{
    uint64_t f = nvg_vg_free(budget, usage);
    const uint64_t gap = nvg_vg_rm_gap(heap, rm_total);
    f = f > gap ? f - gap : 0;
    if (rm_total && rm_free < f) f = rm_free;
    return f;
}

/* The headroom under pressure: at least NVG_VG_PRESSURE_HEAD while less than NVG_VG_PRESSURE_FREE is really free
 * (an explicit NVG_VRAM_HEADROOM_MB, have_override, is kept as given). */
static inline uint64_t nvg_vg_pressure_headroom(uint64_t head, uint64_t real_free, int have_override)
{
    if (have_override || real_free >= NVG_VG_PRESSURE_FREE) return head;
    return head < NVG_VG_PRESSURE_HEAD ? NVG_VG_PRESSURE_HEAD : head;
}

/* The gate with the RM's figures: the budget is replaced by what is really free (usage 0). */
static inline int nvg_vg_should_spill_rm(uint64_t want, uint64_t budget, uint64_t usage, uint64_t heap, uint64_t rm_total,
                                         uint64_t rm_free, uint64_t head, int have_override)
{
    if (!budget || want < NVG_VG_MIN_GATED) return 0;
    const uint64_t f = nvg_vg_real_free(budget, usage, heap, rm_total, rm_free);
    return want + nvg_vg_pressure_headroom(head, f, have_override) > f;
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
