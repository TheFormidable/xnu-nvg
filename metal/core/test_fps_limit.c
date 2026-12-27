/* SPDX-License-Identifier: GPL-3.0-only */
#include <stdio.h>
#include "nvg_fps_limit.h"
static int fails, checks;
#define CHECK(x) do { checks++; if (!(x)) { fails++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #x); } } while (0)
int main(void)
{
    CHECK(nvg_fps_limit_of("60", "Game") == 60);
    CHECK(nvg_fps_limit_of("60", "WindowServer") == 0);
    CHECK(nvg_fps_limit_of("5", "Game") == 0 && nvg_fps_limit_of("1001", "Game") == 0 && nvg_fps_limit_of("60x", "Game") == 0);
    CHECK(nvg_fps_limit_of("Game=144,*=30", "Game") == 144);
    CHECK(nvg_fps_limit_of("Game=144,*=30", "Other") == 30);
    CHECK(nvg_fps_limit_of("Game=144", "Other") == 0);
    CHECK(nvg_fps_limit_of("Game=7,*=60", "Game") == 60);   /* entrada mala: se ignora esa, vale el resto */
    CHECK(nvg_fps_limit_of("Gam=60", "Game") == 0 && nvg_fps_limit_of("Game=0,*=60", "Game") == 0);
    CHECK(nvg_fps_limit_of(NULL, "Game") == 0 && nvg_fps_limit_of("", "Game") == 0);
    struct nvg_fps_pace p;
    nvg_fps_pace_init(&p, 100);   /* 10 ms */
    const uint64_t ms = 1000000ull;
    CHECK(nvg_fps_pace_wait(&p, 1000 * ms) == 0);
    CHECK(nvg_fps_pace_wait(&p, 1002 * ms) == 8 * ms);    /* el siguiente, a 1010 */
    CHECK(nvg_fps_pace_wait(&p, 1010 * ms) == 10 * ms);   /* tras esperar, a 1020 */
    CHECK(nvg_fps_pace_wait(&p, 1025 * ms) == 5 * ms);    /* el ritmo sigue: el siguiente toca a 1030 */
    CHECK(nvg_fps_pace_wait(&p, 1500 * ms) == 0 && p.next == 1510 * ms);   /* parada larga: desde ahora */
    nvg_fps_pace_init(&p, 0);
    CHECK(nvg_fps_pace_wait(&p, 5) == 0);
    printf("test_fps_limit: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
