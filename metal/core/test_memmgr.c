/* SPDX-License-Identifier: Apache-2.0 */
/* Host test of nvg_memmgr.h */
#include <stdio.h>
#include "nvg_memmgr.h"

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)
#define MB (1024ull * 1024ull)
#define GB (1024ull * MB)

int main(void)
{
    /* margin: 1/10, clamped; the override wins, 0 is none, never above a third */
    CHECK(nvg_mm_margin(8 * GB, 0, 0) == 8 * GB / 10);
    CHECK(nvg_mm_margin(512 * MB, 0, 0) == NVG_MM_MARGIN_MIN);
    CHECK(nvg_mm_margin(64 * GB, 0, 0) == NVG_MM_MARGIN_MAX);
    CHECK(nvg_mm_margin(8 * GB, 1, 0) == 0);
    CHECK(nvg_mm_margin(8 * GB, 1, 300) == 300 * MB);
    CHECK(nvg_mm_margin(8 * GB, 1, 100000) == 8 * GB / 3);
    CHECK(nvg_mm_margin(90 * MB, 0, 0) == 30 * MB);
    /* working set: the card of this machine (RTX 5050, 8 GiB) against the reference driver's fixed 29 % */
    const uint64_t card = 8151ull * MB;
    CHECK(nvg_mm_working_set(card, 0, 0, 0) == card - card / 10);        /* no budget from the driver: the heap */
    CHECK(nvg_mm_working_set(card, card, 0, 0) == card - card / 10);
    CHECK(nvg_mm_working_set(card, card, 0, 0) > card - card / 100 * 29 + 1 * GB);   /* about 1.5 GiB more than the fixed reserve */
    CHECK(nvg_mm_working_set(card, 3 * GB, 0, 0) == 3 * GB - 3 * GB / 10);   /* other processes hold the rest: it follows */
    CHECK(nvg_mm_working_set(card, 20 * GB, 0, 0) == card - card / 10);       /* a budget above the heap is the heap */
    CHECK(nvg_mm_working_set(card, card, 1, 0) == card);                      /* NVG_WS_RESERVE_MB=0: all of it */
    CHECK(nvg_mm_working_set(0, 0, 0, 0) == 0);
    CHECK(nvg_mm_working_set(100 * MB, 0, 0, 0) == 100 * MB - 100 * MB / 3);
    /* pool: kept while the card has room (4 x the pool's bytes), fewer as it fills, none when short */
    CHECK(nvg_mm_pool_target(0, 0, 64 * MB) == NVG_MM_POOL_BLOCKS);
    CHECK(nvg_mm_pool_target(8 * GB, 1 * GB, 64 * MB) == 2);
    CHECK(nvg_mm_pool_target(8 * GB, 8 * GB - 400 * MB, 64 * MB) == 1);      /* 400 MiB free: room for 4 x 1 block (256), not 4 x 2 (512) */
    CHECK(nvg_mm_pool_target(8 * GB, 8 * GB - 200 * MB, 64 * MB) == 0);
    CHECK(nvg_mm_pool_target(8 * GB, 9 * GB, 64 * MB) == 0);                  /* over budget */
    printf("test_memmgr: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
