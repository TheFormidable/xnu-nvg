/* SPDX-License-Identifier: GPL-3.0-only */
/* Time per call: the C as the driver builds it (-O2, inline) against the Blood port. */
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

#include <time.h>

#define N 4096
static uint64_t A[N], B[N], C[N];
static volatile uint64_t sink;
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e9 + t.tv_nsec; }
/* best of 5 rounds, ns per call; the barrier stops the compiler from hoisting or dropping the call */
#define BENCH(out, calls, expr) do { double best = 1e30; for (int k = 0; k < 5; k++) { uint64_t acc = 0; const double t0 = now(); \
    for (long i = 0; i < (calls); i++) { const int j = i & (N - 1); acc += (uint64_t)(expr); __asm__ volatile("" : : : "memory"); } \
    const double t = (now() - t0) / (calls); sink = acc; if (t < best) best = t; } out = best; } while (0)
#define ROW(name, calls, c_expr, b_expr) do { double c, b; BENCH(c, calls, c_expr); BENCH(b, calls, b_expr); \
    printf("%-22s %9.2f %9.2f %8.1fx\n", name, c, b, b / c); } while (0)

int main(void)
{
    uint64_t x = 0x9e3779b97f4a7c15ull;
    for (int i = 0; i < N; i++) {
        x ^= x << 13; x ^= x >> 7; x ^= x << 17;
        A[i] = (x % 8000 + 1) << 20; B[i] = (x >> 16) % 9000 << 20; C[i] = (x >> 32) % 9000 << 20;
    }
    static const char *const exe[4] = { "Game", "Other", "Safari", "Dock" };
    const uint32_t list[3] = { 128, 256, 512 };
    const struct nvg_surface_geometry g = { 1920 * 1080 * 3 / 2, { 0, 1920 * 1080 }, { 1920, 1920 }, { 1920, 960 }, { 1080, 540 }, { 1, 2 }, { 1, 1 }, { 1, 1 }, 2, 0 };
    static struct nvg_frames f, cf;
    static int key;
    uint64_t t = 1, ct = 1, q = 0, st = 0;
    struct nvg_fps_pace p = { 10000000, 0 }, cp = p;

    printf("%-22s %9s %9s %9s\n", "ns por llamada", "C", "Blood", "Blood/C");
    ROW("heap_round_size", 20000000, (c_heap_round_size(A[j], &q), q), (nvg_heap_round_size(A[j], &q), q));
    ROW("fps_limit_of", 5000000, c_fps_limit_of("Game=144,*=30", exe[j & 3]), nvg_fps_limit_of("Game=144,*=30", exe[j & 3]));
    ROW("fps_pace_wait", 20000000, c_fps_pace_wait(&cp, (uint64_t)i * 9000000), nvg_fps_pace_wait(&p, (uint64_t)i * 9000000));
    ROW("frames_add (~100 fps)", 200000, c_frames_add(&cf, &key, ct += 7000000 + A[j] % 6000000, &st), nvg_frames_add(&f, &key, t += 7000000 + A[j] % 6000000, &st));   /* jitter: the sort gets unsorted data */
    ROW("game_priority_pick", 5000000, c_game_priority_pick("1", 1, exe[j & 3], list, 3), nvg_game_priority_pick("1", 1, exe[j & 3], list, 3));
    ROW("mm_working_set_rm", 20000000, c_mm_working_set_rm(A[j], B[j], C[j], 0, 0), nvg_mm_working_set_rm(A[j], B[j], C[j], 0, 0));
    ROW("vg_should_spill_rm", 20000000, c_vg_should_spill_rm(A[j], B[j], C[j], A[j], B[j], C[j], A[j], 0), nvg_vg_should_spill_rm(A[j], B[j], C[j], A[j], B[j], C[j], A[j], 0));
    ROW("surface_texture_rule", 10000000, c_surface_texture_rule(&g, j & 1, g.width[j & 1], g.height[j & 1], g.bytes_per_element[j & 1]), nvg_surface_texture_rule(&g, j & 1, g.width[j & 1], g.height[j & 1], g.bytes_per_element[j & 1]));
    return 0;
}
