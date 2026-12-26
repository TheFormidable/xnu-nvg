/* SPDX-License-Identifier: GPL-3.0-only
 *
 * One bus address per page from a DMA segment walker, taking every page a segment covers from that one call. The walker
 * scans the whole contiguous run to size a segment, so asking again for each of its pages is quadratic: 15 GiB pinned
 * held the RM lock past WindowServer's watchdog (23-dic, session closed). Plain C: host/test_dma_fill.c.
 */
#ifndef NVXNU_DMA_FILL_H
#define NVXNU_DMA_FILL_H

/* seg: the segment that starts at byte offset off: its bus address and length. 0, or nonzero on failure. */
typedef int (*nvxnu_seg_fn)(void *ctx, unsigned long long off, unsigned long long *addr, unsigned long long *len);

static inline int nvxnu_dma_fill(nvxnu_seg_fn seg, void *ctx, unsigned long long pages, unsigned long long page,
                                 unsigned long long *bus)
{
    unsigned long long i = 0;

    while (i < pages) {
        unsigned long long addr = 0, len = 0, k, have;
        if (seg(ctx, i * page, &addr, &len) || (have = len / page) == 0)
            return -1;
        for (k = 0; k < have && i < pages; k++, i++)
            bus[i] = addr + k * page;
    }
    return 0;
}

#endif
