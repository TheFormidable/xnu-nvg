/* SPDX-License-Identifier: GPL-3.0-only */
#include <stdio.h>
#include "nvg_game_priority.h"
static int fails, checks;
#define CHECK(x) do { checks++; if (!(x)) { fails++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #x); } } while (0)
int main(void)
{
    CHECK(nvg_game_is_game(1, NULL));
    CHECK(nvg_game_is_game(0, "public.app-category.games"));
    CHECK(nvg_game_is_game(0, "public.app-category.action-games"));
    CHECK(!nvg_game_is_game(0, "public.app-category.productivity"));
    CHECK(!nvg_game_is_game(0, "com.example.games") && !nvg_game_is_game(0, NULL));
    const uint32_t lmh[3] = { 128, 256, 512 }, lm[2] = { 128, 256 };
    CHECK(nvg_game_priority_pick("1", 1, "Game", lmh, 3) == NVG_PRIO_HIGH);
    CHECK(nvg_game_priority_pick("1", 1, "Game", lm, 2) == 0);          /* the driver does not offer high */
    CHECK(nvg_game_priority_pick("1", 1, "Game", NULL, 0) == NVG_PRIO_HIGH);
    CHECK(nvg_game_priority_pick("1", 0, "Safari", lmh, 3) == 0);       /* not a game */
    CHECK(nvg_game_priority_pick("all", 0, "Safari", lmh, 3) == NVG_PRIO_HIGH);
    CHECK(nvg_game_priority_pick("all", 1, "WindowServer", lmh, 3) == 0);
    CHECK(nvg_game_priority_pick(NULL, 1, "Game", lmh, 3) == 0 && nvg_game_priority_pick("0", 1, "Game", lmh, 3) == 0);
    printf("test_game_priority: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
