/* Host test of nvg_pager.h */
#include <stdio.h>
#include <string.h>
#include "nvg_pager.h"

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)
#define MB (1024ull * 1024ull)

static struct nvg_pg_item mk(uint64_t mb, uint64_t last, uint32_t refs, uint32_t flags)
{
    struct nvg_pg_item i;
    i.bytes = mb * MB; i.last_use = last; i.refs = refs; i.flags = flags;
    return i;
}

int main(void)
{
    struct nvg_pg_item it[8];
    uint32_t out[8], sc[8];
    uint64_t cov = 0;
    size_t n;

    it[0] = mk(64, 10, 0, NVG_PG_VRAM);              /* old, big */
    it[1] = mk(16, 10, 0, NVG_PG_VRAM);              /* as old, smaller */
    it[2] = mk(32,  3, 0, NVG_PG_VRAM);              /* oldest */
    it[3] = mk(48, 20, 0, NVG_PG_VRAM);              /* used this epoch */
    it[4] = mk(40,  1, 2, NVG_PG_VRAM);              /* held: never */
    it[5] = mk(40,  1, 0, NVG_PG_VRAM | NVG_PG_PINNED);   /* pinned: never */
    it[6] = mk(40,  1, 0, 0);                        /* already in system memory */
    it[7] = (struct nvg_pg_item){ 100 * 1024, 0, 0, NVG_PG_VRAM };   /* tiny */

    /* want 30 MB: the oldest alone covers it */
    n = nvg_pg_pick(it, 8, 20, 20, 30 * MB, out, 8, sc, &cov);
    CHECK(n == 1 && out[0] == 2 && cov == 32 * MB);
    /* want 50 MB: oldest, then the larger of the two equally old */
    n = nvg_pg_pick(it, 8, 20, 20, 50 * MB, out, 8, sc, &cov);
    CHECK(n == 2 && out[0] == 2 && out[1] == 0 && cov == 96 * MB);
    /* want more than the first pass can give, without force: the recent one stays */
    n = nvg_pg_pick(it, 8, 20, 20, 500 * MB, out, 8, sc, &cov);
    CHECK(n == 3 && out[0] == 2 && out[1] == 0 && out[2] == 1 && cov == 112 * MB);
    /* with force the recent one goes too, after the others */
    n = nvg_pg_pick(it, 8, 20, 20, (500 * MB) | NVG_PG_FORCE, out, 8, sc, &cov);
    CHECK(n == 4 && out[3] == 3 && cov == 160 * MB);
    /* nothing in flight may move: drained epoch 5 leaves only the epoch-3 image */
    n = nvg_pg_pick(it, 8, 20, 5, 500 * MB, out, 8, sc, &cov);
    CHECK(n == 1 && out[0] == 2);
    n = nvg_pg_pick(it, 8, 20, 2, (500 * MB) | NVG_PG_FORCE, out, 8, sc, &cov);
    CHECK(n == 0 && cov == 0);
    /* a limit on the number of moves per pass */
    n = nvg_pg_pick(it, 8, 20, 20, (500 * MB) | NVG_PG_FORCE, out, 2, sc, &cov);
    CHECK(n == 2 && cov == 96 * MB);
    /* want 0 picks nothing; the tiny image never moves */
    n = nvg_pg_pick(it, 8, 20, 20, 0, out, 8, sc, &cov);
    CHECK(n == 0);
    { size_t i; int tiny = 0; n = nvg_pg_pick(it, 8, 20, 20, (1000 * MB) | NVG_PG_FORCE, out, 8, sc, &cov);
      for (i = 0; i < n; i++) { if (out[i] == 7) tiny = 1; }
      CHECK(!tiny); }
    /* an image used "in the future" of now (a stale epoch counter) is not protected by wraparound */
    it[3].last_use = 25;
    n = nvg_pg_pick(it, 8, 30, 30, 500 * MB, out, 8, sc, &cov);
    CHECK(n == 4);
    /* the picks are all distinct */
    n = nvg_pg_pick(it, 8, 30, 30, (500 * MB) | NVG_PG_FORCE, out, 8, sc, &cov);
    { size_t i, j; int dup = 0; for (i = 0; i < n; i++) for (j = i + 1; j < n; j++) if (out[i] == out[j]) dup = 1; CHECK(!dup); }

    CHECK(nvg_pg_drain_action(1, 1, 10, 0, 0) == NVG_PG_DRAIN_REAP);
    CHECK(nvg_pg_drain_action(1, 0, 10, 0, 0) == NVG_PG_DRAIN_NONE);
    CHECK(nvg_pg_drain_action(1, 1, 0, 0, 0) == NVG_PG_DRAIN_NONE);
    CHECK(nvg_pg_drain_action(0, 1, 10, 100, 50) == NVG_PG_DRAIN_SLEEP);
    CHECK(nvg_pg_drain_action(0, 1, 10, 40, 50) == NVG_PG_DRAIN_NONE);
    CHECK(nvg_pg_nowait_default(NULL) == 1 && nvg_pg_nowait_default("0") == 0 && nvg_pg_nowait_default("1") == 1);

    printf("test_pager: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
