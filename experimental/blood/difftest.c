/* SPDX-License-Identifier: GPL-3.0-only */
/* Same random inputs through the original C (renamed c_*) and the Blood port. */
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#define X(f) c_##f
#define nvg_heap_round_size X(heap_round_size)
#define nvg_fps_limit_of X(fps_limit_of)
#define nvg_fps_pace_init X(fps_pace_init)
#define nvg_fps_pace_wait X(fps_pace_wait)
#define nvg_frames_add X(frames_add)
#define nvg_game_is_game X(game_is_game)
#define nvg_game_priority_pick X(game_priority_pick)
#define nvg_mm_margin X(mm_margin)
#define nvg_mm_working_set X(mm_working_set)
#define nvg_mm_working_set_rm X(mm_working_set_rm)
#define nvg_mm_pool_target X(mm_pool_target)
#define nvg_mm_idle_due X(mm_idle_due)
#define nvg_vg_enabled X(vg_enabled)
#define nvg_vg_headroom X(vg_headroom)
#define nvg_vg_free X(vg_free)
#define nvg_vg_should_spill X(vg_should_spill)
#define nvg_vg_rm_gap X(vg_rm_gap)
#define nvg_vg_real_free X(vg_real_free)
#define nvg_vg_pressure_headroom X(vg_pressure_headroom)
#define nvg_vg_should_spill_rm X(vg_should_spill_rm)
#define nvg_vg_shortfall X(vg_shortfall)
#define nvg_surface_texture_rule X(surface_texture_rule)
#define nvg_surface_rule_name X(surface_rule_name)
#include "nvg_heap_math.h"
#include "nvg_fps_limit.h"
#include "nvg_frame_stats.h"
#include "nvg_game_priority.h"
#include "nvg_memmgr.h"
#include "nvg_vramgate.h"
#include "nvg_surface_rules.h"
#undef nvg_heap_round_size
#undef nvg_fps_limit_of
#undef nvg_fps_pace_init
#undef nvg_fps_pace_wait
#undef nvg_frames_add
#undef nvg_game_is_game
#undef nvg_game_priority_pick
#undef nvg_mm_margin
#undef nvg_mm_working_set
#undef nvg_mm_working_set_rm
#undef nvg_mm_pool_target
#undef nvg_mm_idle_due
#undef nvg_vg_enabled
#undef nvg_vg_headroom
#undef nvg_vg_free
#undef nvg_vg_should_spill
#undef nvg_vg_rm_gap
#undef nvg_vg_real_free
#undef nvg_vg_pressure_headroom
#undef nvg_vg_should_spill_rm
#undef nvg_vg_shortfall
#undef nvg_surface_texture_rule
#undef nvg_surface_rule_name

int nvg_heap_round_size(uint64_t, uint64_t *);
int nvg_fps_limit_of(const char *, const char *);
void nvg_fps_pace_init(struct nvg_fps_pace *, int);
uint64_t nvg_fps_pace_wait(struct nvg_fps_pace *, uint64_t);
int nvg_frames_add(struct nvg_frames *, const void *, uint64_t, uint64_t *);
int nvg_game_is_game(int, const char *);
uint32_t nvg_game_priority_pick(const char *, int, const char *, const uint32_t *, uint32_t);
uint64_t nvg_mm_margin(uint64_t, int, uint64_t);
uint64_t nvg_mm_working_set(uint64_t, uint64_t, int, uint64_t);
uint64_t nvg_mm_working_set_rm(uint64_t, uint64_t, uint64_t, int, uint64_t);
uint32_t nvg_mm_pool_target(uint64_t, uint64_t, uint64_t);
int nvg_mm_idle_due(uint64_t, uint64_t, uint64_t);
int nvg_vg_enabled(const char *, int);
uint64_t nvg_vg_headroom(uint64_t, uint64_t);
uint64_t nvg_vg_free(uint64_t, uint64_t);
int nvg_vg_should_spill(uint64_t, uint64_t, uint64_t, uint64_t);
uint64_t nvg_vg_rm_gap(uint64_t, uint64_t);
uint64_t nvg_vg_real_free(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t);
uint64_t nvg_vg_pressure_headroom(uint64_t, uint64_t, int);
int nvg_vg_should_spill_rm(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, int);
uint64_t nvg_vg_shortfall(uint64_t, uint64_t, uint64_t, uint64_t);
int nvg_surface_texture_rule(const struct nvg_surface_geometry *, uint32_t, uint32_t, uint32_t, uint32_t);
const char *nvg_surface_rule_name(int);

static uint64_t rng = 0x9e3779b97f4a7c15ull;
static uint64_t r(void) { rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; return rng; }
/* edges, small values, sizes around the thresholds and anything */
static uint64_t v(void)
{
    switch (r() % 6) {
    case 0: return r() % 4;
    case 1: return UINT64_MAX - r() % 70000;
    case 2: return (r() % 9000) << 20;
    case 3: return r() % 200000;
    case 4: return (1ull << (r() % 64)) + r() % 3 - 1;
    default: return r();
    }
}
static uint32_t w(void) { static const uint32_t k[] = { 0, 1, 2, 4, 8, 16, 31, 32, 64, 256, 480, 512, 1024, 1920, 7680, UINT32_MAX }; return r() % 8 ? k[r() % 16] : (uint32_t)r(); }
static const char *word(char *b)
{
    static const char *const k[] = { "", "1", "all", "0", "60", "144", "7", "1001", "Game", "Dock", "WindowServer", "*", "=", ",",
        "Game=", "*=30", "public.app-category.", "games", "-games", "action", "launchd", "ñ", "\xff" };
    if (!(r() % 16)) return NULL;
    b[0] = 0;
    for (int i = r() % 6; i > 0; i--) strcat(b, k[r() % 23]);
    return b;
}

static long fails, checks;
#define EQ(a, b) do { checks++; if ((a) != (b) && fails++ < 10) printf("DIFF line %d, case %ld\n", __LINE__, i); } while (0)

int main(void)
{
    static struct nvg_frames f, cf;
    int k1, k2;
    uint64_t t = 0;
    for (long i = 0; i < 2000000; i++) {
        const uint64_t a = v(), b = v(), c = v(), d = v(), e = v(), g = v(), h = v();
        const int o = r() % 2;
        char s1[128], s2[128], s3[128];   /* word() joins up to 5 pieces of 20 */
        const char *x = word(s1), *y = word(s2), *z = word(s3);
        uint64_t q = 1, cq = 1;
        EQ(nvg_heap_round_size(a, &q), c_heap_round_size(a, &cq)); EQ(q, cq);
        EQ(nvg_fps_limit_of(x, y), c_fps_limit_of(x, y));
        struct nvg_fps_pace p = { a % 100000000, b }, cp = p;
        EQ(nvg_fps_pace_wait(&p, c), c_fps_pace_wait(&cp, c)); EQ(p.next, cp.next);
        nvg_fps_pace_init(&p, (int)a); c_fps_pace_init(&cp, (int)a); EQ(p.step, cp.step);
        EQ(nvg_game_is_game(o, x), c_game_is_game(o, x));
        const uint32_t list[3] = { 128, 256, r() % 2 ? 512 : 0 };
        EQ(nvg_game_priority_pick(x, o, y, list, a % 4), c_game_priority_pick(x, o, y, list, a % 4));
        EQ(nvg_mm_margin(a, o, b), c_mm_margin(a, o, b));
        EQ(nvg_mm_working_set(a, b, o, c), c_mm_working_set(a, b, o, c));
        EQ(nvg_mm_working_set_rm(a, b, c, o, d), c_mm_working_set_rm(a, b, c, o, d));
        EQ(nvg_mm_pool_target(a, b, c), c_mm_pool_target(a, b, c));
        EQ(nvg_mm_idle_due(a, b, c), c_mm_idle_due(a, b, c));
        EQ(nvg_vg_enabled(z, o), c_vg_enabled(z, o));
        EQ(nvg_vg_headroom(a, b), c_vg_headroom(a, b));
        EQ(nvg_vg_should_spill(a, b, c, d), c_vg_should_spill(a, b, c, d));
        EQ(nvg_vg_real_free(a, b, c, d, e), c_vg_real_free(a, b, c, d, e));
        EQ(nvg_vg_pressure_headroom(a, b, o), c_vg_pressure_headroom(a, b, o));
        EQ(nvg_vg_should_spill_rm(a, b, c, d, e, g, h, o), c_vg_should_spill_rm(a, b, c, d, e, g, h, o));
        EQ(nvg_vg_shortfall(a, b, c, d), c_vg_shortfall(a, b, c, d));
        struct nvg_surface_geometry m = { r() % 2 ? v() : 1ull << 28, { r() % 2 ? v() : 0, r() % 2 ? v() : 1ull << 24 },
            { w(), w() }, { w(), w() }, { w(), w() }, { w() % 9, w() % 9 }, { 1, r() % 8 ? 1 : 4 }, { 1, 1 }, r() % 4, r() % 2 };
        const uint32_t pl = r() % 3, wi = r() % 2 ? m.width[pl & 1] : w(), he = r() % 2 ? m.height[pl & 1] : w(), bp = r() % 2 ? m.bytes_per_element[pl & 1] : w();
        if (bp || pl >= 2 || bp == m.bytes_per_element[pl]) EQ(nvg_surface_texture_rule(&m, pl, wi, he, bp), c_surface_texture_rule(&m, pl, wi, he, bp));
        const int er = (int)(r() % 14) - 2;
        EQ(strcmp(nvg_surface_rule_name(er), c_surface_rule_name(er)), 0);
        if (i < 200000) {
            t += r() % 100 ? r() % 30000000 : r() % 3000000000ull;
            const void *key = r() % 50 ? (void *)&k1 : (void *)&k2;
            uint64_t st = 0, cst = 0;
            EQ(nvg_frames_add(&f, key, t + 1, &st), c_frames_add(&cf, key, t + 1, &cst)); EQ(st, cst);
        }
    }
    printf("difftest: %ld checks, %ld differences\n", checks, fails);
    return fails != 0;
}
