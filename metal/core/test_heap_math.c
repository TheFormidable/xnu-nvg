/* SPDX-License-Identifier: GPL-3.0-only */
#include "nvg_heap_math.h"
#include <assert.h>
#include <stdio.h>

int main(void)
{
    uint64_t rounded = 0;
    assert(nvg_heap_round_size(1, &rounded) == 0 && rounded == NVG_HEAP_GRAIN);
    assert(nvg_heap_round_size(NVG_HEAP_GRAIN, &rounded) == 0 && rounded == NVG_HEAP_GRAIN);
    assert(nvg_heap_round_size(NVG_HEAP_GRAIN + 1, &rounded) == 0 && rounded == 2 * NVG_HEAP_GRAIN);

    const uint64_t largest = UINT64_MAX - (NVG_HEAP_GRAIN - 1);
    assert(nvg_heap_round_size(largest, &rounded) == 0 && rounded == largest);
    assert(nvg_heap_round_size(largest + 1, &rounded) == -1);
    assert(nvg_heap_round_size(UINT64_MAX, &rounded) == -1);
    assert(nvg_heap_round_size(1, NULL) == -1);
    assert(nvg_heap_round_size(0, &rounded) == -1);
    puts("test_heap_math: PASS");
    return 0;
}
