/* SPDX-License-Identifier: Apache-2.0 */
#include <stdint.h>
#include <stdio.h>
#include "nvg_latency.h"

static int checks, fails;
#define CHECK(x, ...) do { checks++; if (!(x)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

int main(void)
{
    struct nvg_latency_controller c;
    struct nvg_latency_plan p;
    nvg_latency_init(&c);
    CHECK(!c.enabled && !c.frames, "init is disabled and empty");

    struct nvg_latency_controller uncalibrated;
    nvg_latency_init(&uncalibrated);
    CHECK(nvg_latency_configure(&uncalibrated, 1, 0, 0, 0) == 0, "configure without a measured refresh period");
    struct nvg_latency_sample unknown_period = {
        .cpu_begin_ns = 10, .cpu_submit_ns = 20,
        .present_target_ns = 30, .present_actual_ns = 50
    };
    CHECK(nvg_latency_record(&uncalibrated, &unknown_period) == 0 &&
          uncalibrated.missed_deadlines == 0,
          "do not invent missed deadlines without a measured frame period");
    CHECK(nvg_latency_plan_frame(&c, 80, 100, &p) == 0 && p.sleep_ns == 0,
          "disabled mode never stalls a caller");

    CHECK(nvg_latency_configure(&c, 1, 16666667, 16667, 500000) == 0,
          "configure 60 Hz pacing floor");
    struct nvg_latency_sample s = {
        .cpu_begin_ns = 1000000, .cpu_submit_ns = 4000000,
        .gpu_begin_ns = 5000000, .gpu_end_ns = 9000000,
        .present_target_ns = 20000000, .present_actual_ns = 20100000
    };
    CHECK(nvg_latency_record(&c, &s) == 0, "record first frame");
    CHECK(c.cpu_ewma_ns == 3000000 && c.gpu_ewma_ns == 4000000,
          "first sample seeds CPU/GPU estimates");
    CHECK(c.frames == 1 && c.samples == 1 && c.last_present_ns == 20100000,
          "frame and presentation telemetry");

    CHECK(nvg_latency_plan_frame(&c, 50000000, 100000000, &p) == 0,
          "plan a frame against an absolute presentation deadline");
    CHECK(p.estimated_lead_ns == 7500000 && p.wake_at_ns == 92500000 &&
          p.sleep_ns == 42500000, "CPU+GPU+margin lead: %llu ns",
          (unsigned long long)p.sleep_ns);
    CHECK(nvg_latency_plan_frame(&c, 99000000, 100000000, &p) == 0 && p.sleep_ns == 0,
          "late caller is never asked to sleep");

    s.cpu_begin_ns = 21000000; s.cpu_submit_ns = 25000000;
    s.gpu_begin_ns = 26000000; s.gpu_end_ns = 32000000;
    s.present_target_ns = 36000000; s.present_actual_ns = 39000000;
    CHECK(nvg_latency_record(&c, &s) == 0, "record second frame");
    CHECK(c.cpu_ewma_ns == 3125000 && c.gpu_ewma_ns == 4250000,
          "EWMA updates without overflowing");
    CHECK(c.missed_deadlines == 1, "late presentation counted");

    CHECK(nvg_latency_plan_frame(&c, 30000000, 40000000, &p) == 0 &&
          p.effective_present_ns == 55667000,
          "minimum interval floor follows last real presentation (%llu)",
          (unsigned long long)p.effective_present_ns);

    s.cpu_begin_ns = 50; s.cpu_submit_ns = 49;
    CHECK(nvg_latency_record(&c, &s) == -1, "reject non-monotonic CPU timestamps");
    s.cpu_begin_ns = 0; s.cpu_submit_ns = 0; s.gpu_begin_ns = 90; s.gpu_end_ns = 89;
    CHECK(nvg_latency_record(&c, &s) == -1, "reject non-monotonic GPU timestamps");
    CHECK(nvg_latency_configure(&c, 0, 0, 0, 0) == 0 &&
          nvg_latency_plan_frame(&c, 1, 100, &p) == 0 && p.sleep_ns == 0,
          "runtime disable restores no-wait behavior");

    struct nvg_latency_controller edge;
    nvg_latency_init(&edge);
    CHECK(nvg_latency_configure(&edge, 1, 8000000, 1, 0) == 0,
          "configure boundary controller");
    struct nvg_latency_sample boundary = {
        .cpu_begin_ns = 100, .cpu_submit_ns = 200,
        .present_target_ns = 10000000, .present_actual_ns = 11000000
    };
    CHECK(nvg_latency_record(&edge, &boundary) == 0 && edge.missed_deadlines == 0,
          "deadline miss tolerance is inclusive at one eighth of a frame");
    boundary.present_actual_ns++;
    CHECK(nvg_latency_record(&edge, &boundary) == 0 && edge.missed_deadlines == 1,
          "deadline miss increments only beyond the measured tolerance");
    CHECK(edge.gpu_ewma_ns == 0,
          "missing GPU timestamps do not fabricate GPU duration");
    boundary.present_target_ns = 0;
    boundary.present_actual_ns = 99;
    CHECK(nvg_latency_record(&edge, &boundary) == -1,
          "reject early actual presentation even when no target was requested");
    edge.frames = UINT64_MAX;
    edge.samples = UINT32_MAX;
    edge.missed_deadlines = UINT64_MAX;
    boundary.present_actual_ns = 12000000;
    CHECK(nvg_latency_record(&edge, &boundary) == 0 &&
          edge.frames == UINT64_MAX && edge.samples == UINT32_MAX &&
          edge.missed_deadlines == UINT64_MAX,
          "telemetry counters saturate instead of wrapping");

    edge.last_present_ns = UINT64_MAX - 10;
    CHECK(nvg_latency_plan_frame(&edge, 1, 2, &p) == 0 &&
          p.effective_present_ns == UINT64_MAX,
          "minimum interval addition saturates at UINT64_MAX");

    printf("nvg_latency: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
