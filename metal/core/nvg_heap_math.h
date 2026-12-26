/* SPDX-License-Identifier: GPL-3.0-only */
/* Heap size rounding shared by the Metal heap implementation and its host-only boundary test. */
#ifndef NVG_HEAP_MATH_H
#define NVG_HEAP_MATH_H

#include <stdint.h>

#define NVG_HEAP_GRAIN 65536ull

static inline int nvg_heap_round_size(uint64_t size, uint64_t *rounded)
{
    if (!rounded || !size || size > UINT64_MAX - (NVG_HEAP_GRAIN - 1)) return -1;
    *rounded = (size + NVG_HEAP_GRAIN - 1) / NVG_HEAP_GRAIN * NVG_HEAP_GRAIN;
    return 0;
}

#endif
