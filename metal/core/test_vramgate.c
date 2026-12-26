/* Host test of the soft VRAM gate policy (nvg_vramgate.h). SPDX-License-Identifier: GPL-3.0-only */
#include "nvg_vramgate.h"
#include <stdio.h>
static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)
#define MB(x) ((uint64_t)(x) << 20)
int main(void)
{
    const uint64_t b8 = 8192ull << 20;                           /* an 8 GiB card */
    CHECK(nvg_vg_headroom(0, 0) == 0);
    CHECK(nvg_vg_headroom(b8, 0) == MB(512));                    /* 1/16 of 8 GiB = 512 MiB, at the cap */
    CHECK(nvg_vg_headroom(MB(1024), 0) == MB(64));               /* 1/16 = 64 MiB */
    CHECK(nvg_vg_headroom(MB(512), 0) == MB(64));                /* floor */
    CHECK(nvg_vg_headroom(MB(100), 0) == MB(50));                /* never more than half a tiny budget */
    CHECK(nvg_vg_headroom(b8, 200) == MB(200));
    CHECK(nvg_vg_headroom(MB(100), 200) == MB(50));
    CHECK(nvg_vg_free(MB(100), MB(30)) == MB(70) && nvg_vg_free(MB(100), MB(130)) == 0);
    CHECK(nvg_vg_should_spill(MB(10), 0, 0, MB(64)) == 0);       /* no budget reported: never gates */
    CHECK(nvg_vg_should_spill(NVG_VG_MIN_GATED - 1, MB(100), MB(100), MB(64)) == 0);   /* tiny: never */
    CHECK(nvg_vg_should_spill(MB(10), b8, MB(1000), MB(512)) == 0);                    /* plenty free */
    CHECK(nvg_vg_should_spill(MB(10), b8, b8 - MB(500), MB(512)) == 1);                /* 500 free < 10 + 512 */
    CHECK(nvg_vg_should_spill(MB(10), b8, b8 - MB(522), MB(512)) == 0);                /* exactly fits */
    CHECK(nvg_vg_should_spill(MB(10), b8, b8 - MB(521), MB(512)) == 1);
    CHECK(nvg_vg_should_spill(MB(9000), b8, 0, MB(512)) == 1);                         /* larger than the card */
    CHECK(nvg_vg_should_spill(MB(10), b8, b8 + MB(5), MB(512)) == 1);                  /* usage over budget */
    CHECK(nvg_vg_shortfall(MB(10), b8, MB(1000), MB(512)) == 0);
    CHECK(nvg_vg_shortfall(MB(10), b8, b8 - MB(500), MB(512)) == MB(22));
    /* the RM's figures (K1 reinicio22: Vulkan heap 8151 MiB, RM 7759 MiB) */
    {
        const uint64_t heap = MB(8151), rmt = MB(7759);
        CHECK(nvg_vg_rm_gap(heap, rmt) == MB(392));
        CHECK(nvg_vg_rm_gap(heap, 0) == 0 && nvg_vg_rm_gap(rmt, heap) == 0);
        /* budget says 1000 free; the gap takes 392; the RM snapshot says 2000: 608 really free */
        CHECK(nvg_vg_real_free(heap, heap - MB(1000), heap, rmt, MB(2000)) == MB(608));
        /* the RM snapshot is smaller: it wins */
        CHECK(nvg_vg_real_free(heap, heap - MB(1000), heap, rmt, MB(300)) == MB(300));
        /* RM not known: the budget alone, as before */
        CHECK(nvg_vg_real_free(heap, heap - MB(1000), heap, 0, 0) == MB(1000));
        CHECK(nvg_vg_real_free(heap, heap - MB(100), heap, rmt, MB(2000)) == 0);   /* the gap eats it all */
        /* pressure: under 1 GiB really free the headroom is at least 512 MiB; an explicit override is kept */
        CHECK(nvg_vg_pressure_headroom(MB(64), MB(1023), 0) == MB(512));
        CHECK(nvg_vg_pressure_headroom(MB(64), MB(1024), 0) == MB(64));
        CHECK(nvg_vg_pressure_headroom(MB(600), MB(100), 0) == MB(600));
        CHECK(nvg_vg_pressure_headroom(MB(64), MB(100), 1) == MB(64));
        /* the case of reinicio22: budget-usage 900 MiB, headroom 1/16 ~ 509 MiB, a 4 MiB texture. Before: admitted
         * (4 + 509 <= 900). With the RM: 900 - 392 = 508 really free, under pressure: 4 + 512 > 508, spilled. */
        const uint64_t head = nvg_vg_headroom(heap, 0);
        CHECK(nvg_vg_should_spill(MB(4), heap, heap - MB(900), head) == 0);
        CHECK(nvg_vg_should_spill_rm(MB(4), heap, heap - MB(900), heap, rmt, MB(3000), head, 0) == 1);
        CHECK(nvg_vg_should_spill_rm(MB(4), heap, heap - MB(900), heap, 0, 0, head, 0) == 0);   /* no RM: as before */
        CHECK(nvg_vg_should_spill_rm(MB(4), heap, MB(1000), heap, rmt, MB(6000), head, 0) == 0); /* plenty free */
        CHECK(nvg_vg_should_spill_rm(NVG_VG_MIN_GATED - 1, heap, heap, heap, rmt, 0, head, 0) == 0);   /* tiny: never */
        CHECK(nvg_vg_should_spill_rm(MB(4), 0, 0, heap, rmt, MB(10), head, 0) == 0);   /* no budget: never */
    }
    CHECK(nvg_vg_enabled(NULL, 0) == 1);                        /* on by default in apps */
    CHECK(nvg_vg_enabled("", 0) == 1);
    CHECK(nvg_vg_enabled("0", 0) == 0);                          /* NVG_VRAM_GATE=0 */
    CHECK(nvg_vg_enabled(NULL, 1) == 0);                         /* the compositor is who the room is for */
    CHECK(nvg_vg_enabled("1", 1) == 1);                          /* asked for */
    printf("test_vramgate: %d/%d checks passed\n", checks - fails, checks);
    return fails ? 1 : 0;
}
