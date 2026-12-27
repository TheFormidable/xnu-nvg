/* SPDX-License-Identifier: GPL-3.0-only */
/* Host test of nvg_memmgr.h */
#include <stdio.h>
#include "nvg_memmgr.h"

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)
#define MB (1024ull * 1024ull)
#define GB (1024ull * MB)

int main(void)
{
    /* margin: none (the driver's budget is the answer); the override holds some back, never above a third */
    CHECK(nvg_mm_margin(8 * GB, 0, 0) == 0);
    CHECK(nvg_mm_margin(90 * MB, 0, 0) == 0);
    CHECK(nvg_mm_margin(8 * GB, 1, 0) == 0);
    CHECK(nvg_mm_margin(8 * GB, 1, 300) == 300 * MB);
    CHECK(nvg_mm_margin(8 * GB, 1, 100000) == 8 * GB / 3);
    /* working set: the card of this machine (RTX 5050, 8 GiB): the driver's budget as it is */
    const uint64_t card = 8151ull * MB;
    CHECK(nvg_mm_working_set(card, 0, 0, 0) == card);                    /* no budget from the driver: the heap */
    CHECK(nvg_mm_working_set(card, card, 0, 0) == card);
    CHECK(nvg_mm_working_set(card, 3 * GB, 0, 0) == 3 * GB);              /* other processes hold the rest: it follows */
    CHECK(nvg_mm_working_set(card, 20 * GB, 0, 0) == card);               /* a budget above the heap is the heap */
    CHECK(nvg_mm_working_set(card, card, 1, 512) == card - 512 * MB);     /* NVG_WS_RESERVE_MB=512 */
    /* with the RM's total (K1 reinicio22: Vulkan heap 8151 MiB, RM 7759 MiB): the 392 MiB the RM lacks are not offered */
    CHECK(nvg_mm_working_set_rm(8151 * MB, 8151 * MB, 7759 * MB, 0, 0) == 7759 * MB);
    CHECK(nvg_mm_working_set_rm(8151 * MB, 6000 * MB, 7759 * MB, 0, 0) == (6000 - 392) * MB);   /* others hold some */
    CHECK(nvg_mm_working_set_rm(8151 * MB, 8151 * MB, 0, 0, 0) == 8151 * MB);                    /* RM not known */
    CHECK(nvg_mm_working_set_rm(7000 * MB, 7000 * MB, 7759 * MB, 0, 0) == 7000 * MB);            /* RM has more: no gap */
    CHECK(nvg_mm_working_set_rm(8151 * MB, 0, 7759 * MB, 0, 0) == 7759 * MB);                    /* no budget: the RM's heap */
    CHECK(nvg_mm_working_set_rm(8151 * MB, 8151 * MB, 7759 * MB, 1, 512) == (7759 - 512) * MB);  /* the reserve on top */
    CHECK(nvg_mm_working_set(0, 0, 0, 0) == 0);
    CHECK(nvg_mm_working_set(100 * MB, 0, 1, 100) == 100 * MB - 100 * MB / 3);
    /* idle release: the pool goes back once nothing was allocated for NVG_MM_IDLE_POOL_MS, never when nothing is held */
    CHECK(!nvg_mm_idle_due(10000, 10000, 64 * MB));
    CHECK(!nvg_mm_idle_due(10000 + NVG_MM_IDLE_POOL_MS - 1, 10000, 64 * MB));
    CHECK(nvg_mm_idle_due(10000 + NVG_MM_IDLE_POOL_MS, 10000, 64 * MB));
    CHECK(!nvg_mm_idle_due(10000 + NVG_MM_IDLE_POOL_MS, 10000, 0));
    CHECK(!nvg_mm_idle_due(5000, 10000, 64 * MB));                         /* a stamp from after now (another thread): not idle */
    /* pool: kept while the card has room (4 x the pool's bytes), fewer as it fills, none when short */
    CHECK(nvg_mm_pool_target(0, 0, 64 * MB) == NVG_MM_POOL_BLOCKS);
    CHECK(nvg_mm_pool_target(8 * GB, 1 * GB, 64 * MB) == 2);
    CHECK(nvg_mm_pool_target(8 * GB, 8 * GB - 400 * MB, 64 * MB) == 1);      /* 400 MiB free: room for 4 x 1 block (256), not 4 x 2 (512) */
    CHECK(nvg_mm_pool_target(8 * GB, 8 * GB - 200 * MB, 64 * MB) == 0);
    CHECK(nvg_mm_pool_target(8 * GB, 9 * GB, 64 * MB) == 0);                  /* over budget */
    printf("test_memmgr: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
