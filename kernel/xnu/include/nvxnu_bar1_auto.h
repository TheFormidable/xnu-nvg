/*
 * nvxnu_bar1_auto.h: where BAR1 goes when no xnvgbar1=<base> names the place, as pure logic (no kernel call), so
 * host/test_bar1_auto.c runs the same code as the kext.
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Written from ACPI 6.5 6.4.3.5.1 (QWord Address Space Descriptor) and 6.4.2/6.4.3 (small and large resource items).
 * Behaviour guide: the reference driver's BAR1 placement (host bridge _CRS window, CPU reach, top-down, size-aligned,
 * skip a slot another device holds); no code taken from it.
 *
 *  - the host bridge's _CRS lists the memory windows the root complex decodes; BAR1 can only live inside one of them;
 *  - of the 64-bit memory windows, the largest is taken, clipped to what the CPU and IOKit can address
 *    (IOGeneralMemoryDescriptor refuses a physical range whose last page number does not fit 32 bits);
 *  - BAR1 and the other prefetchable BARs (total bytes, BAR1 first) go to the highest size-aligned slot of the window
 *    that no other device uses; at most 16 slots are tried, downwards.
 * No window, no free slot: BAR1 stays where the firmware put it (the layer never invents an address).
 */
#ifndef NVXNU_BAR1_AUTO_H
#define NVXNU_BAR1_AUTO_H
#include <stdint.h>

struct nvxnu_win { uint64_t min, max; };

/* The memory windows of a resource template (_CRS buffer): QWord descriptors (0x8a) of resource type 0 (memory),
 * with max >= min, and DWord ones (0x87) too, for completeness. Returns how many were written to out (at most n).
 * A malformed template stops the walk; what was found before stays. */
static inline unsigned nvxnu_crs_mem_windows(const uint8_t *b, unsigned len, struct nvxnu_win *out, unsigned n)
{
    unsigned i = 0, k = 0;

    while (b && i < len) {
        const uint8_t t = b[i];
        if (!(t & 0x80u)) {                       /* small item: tag in 6:3, length in 2:0 */
            if (((t >> 3) & 0xfu) == 0xfu) break; /* end tag */
            i += 1u + (t & 7u);
            continue;
        }
        if (i + 3u > len) break;
        {
            const unsigned l = (unsigned)b[i + 1] | ((unsigned)b[i + 2] << 8);
            const uint8_t *d = b + i + 3;
            if (i + 3u + l > len) break;
            if (t == 0x8au && l >= 43u && d[0] == 0) {           /* QWord, memory */
                uint64_t mn = 0, mx = 0;
                int j;
                for (j = 7; j >= 0; j--) { mn = (mn << 8) | d[11 + j]; mx = (mx << 8) | d[19 + j]; }
                if (mx >= mn && k < n) { out[k].min = mn; out[k].max = mx; k++; }
            } else if (t == 0x87u && l >= 23u && d[0] == 0) {    /* DWord, memory */
                uint64_t mn = 0, mx = 0;
                int j;
                for (j = 3; j >= 0; j--) { mn = (mn << 8) | d[7 + j]; mx = (mx << 8) | d[11 + j]; }
                if (mx >= mn && k < n) { out[k].min = mn; out[k].max = mx; k++; }
            }
            i += 3u + l;
        }
    }
    return k;
}

/* The highest address BAR1 may end at: the CPU's physical reach (0 bits = unknown, 39 assumed: the smallest of the
 * x86-64 parts macOS runs on) and IOKit's page-number limit. */
static inline uint64_t nvxnu_bar_addr_max(unsigned cpu_bits)
{
    const uint64_t io = (0xffffffffull << 12) - 1u;
    uint64_t cpu;
    if (cpu_bits == 0) cpu_bits = 39;
    cpu = cpu_bits >= 64 ? ~0ull : ((uint64_t)1 << cpu_bits) - 1u;
    return cpu < io ? cpu : io;
}

/* Of the windows, the largest part above 4 GiB that the CPU reaches. 1 with *w set, 0 when there is none. */
static inline int nvxnu_bar1_pick_window(const struct nvxnu_win *ws, unsigned n, unsigned cpu_bits, struct nvxnu_win *w)
{
    const uint64_t top = nvxnu_bar_addr_max(cpu_bits), four = (uint64_t)1 << 32;
    uint64_t best = 0;
    unsigned i;
    int found = 0;

    for (i = 0; i < n; i++) {
        uint64_t mn = ws[i].min < four ? four : ws[i].min, mx = ws[i].max > top ? top : ws[i].max;
        if (ws[i].max < four || mx <= mn) continue;
        if (mx - mn + 1u > best) { best = mx - mn + 1u; w->min = mn; w->max = mx; found = 1; }
    }
    return found;
}

/* The base for size bytes of BAR1 followed by the rest of total bytes, in w: the highest size-aligned slot for which
 * busy(ctx, base, total) is 0, trying at most 16 slots downwards. 1 with *base set; 0 when nothing fits or every
 * tried slot is busy (busy < 0, the check could not run, counts as busy). */
static inline int nvxnu_bar1_pick_slot(const struct nvxnu_win *w, uint64_t size, uint64_t total,
                                       int (*busy)(void *ctx, uint64_t base, uint64_t len), void *ctx, uint64_t *base)
{
    uint64_t b;
    unsigned tries;

    if (!w || size == 0 || (size & (size - 1u)) != 0 || total < size || w->max <= w->min ||
        w->max - w->min + 1u < total)
        return 0;
    b = ((w->max + 1u - total) / size) * size;
    for (tries = 0; tries < 16u; tries++) {
        if (b < w->min) return 0;
        if (busy == 0 || busy(ctx, b, total) == 0) { *base = b; return 1; }
        if (b < size) return 0;
        b -= size;
    }
    return 0;
}

/* The size BAR1 is to have once placed, or 0 to leave it where the firmware put it. cur: its size now (0: macOS gave
 * it no address); mask: the sizes the card offers (bit k: 2^k MiB); console_inside: the boot screen sits in it.
 *  - never above 8 GiB, the size proven on hardware: a larger one is brought down to it when the card offers it;
 *  - smaller than the largest offered: it grows (8 GiB on a card with Resizable BAR, 256 MiB on a Turing one);
 *  - already at the largest offered and under 4 GiB with the boot screen inside (GTX 16, RTX 20, or a card whose
 *    firmware offers no more): it moves at its own size, so video memory stops sharing addresses with the console. */
static inline uint64_t nvxnu_bar1_target(uint64_t cur, uint32_t mask, int console_inside)
{
    const uint64_t cap = (uint64_t)8 << 30;
    uint64_t best = 0;
    unsigned k;

    for (k = 0; k <= 13u; k++)
        if (mask & (1u << k)) best = (uint64_t)1 << (20 + k);
    if (best == 0) return 0;
    if (cur > cap) return best == cap ? cap : 0;
    if (best > cur) return best;
    return best == cur && cur < ((uint64_t)4 << 30) && console_inside ? cur : 0;
}

/* Turing needs about ten seconds after its BAR1 moves before the display is brought up (behaviour seen by the
 * reference driver on a GTX 1660 SUPER and an RTX 2070 SUPER); the later generations half a second. PCI device ids:
 * 1e00-1fff and 2180-21ff are all the Turing boards of NVIDIA's supported-gpus.json. */
static inline int nvxnu_bar1_settle_ms(uint16_t dev)
{
    return (dev >= 0x1e00u && dev <= 0x1fffu) || (dev >= 0x2180u && dev <= 0x21ffu) ? 10000 : 500;
}

/* Where the boot console may sit while BAR1 moves. Normally the BAR1 macOS has (old, old_size). With Resizable BAR on
 * in the firmware, IOPCIFamily leaves the 8 GiB BAR1 without an address (size 0) while the console still points where
 * the firmware had it, which is where BAR1 goes (base): then the 8 GiB there. */
static inline void nvxnu_bar1_console_range(uint64_t old, uint64_t old_size, uint64_t base,
                                            uint64_t *range_base, uint64_t *range_len)
{
    *range_base = old_size ? old : base;
    *range_len = old_size ? old_size : (uint64_t)8 << 30;
}

#endif
