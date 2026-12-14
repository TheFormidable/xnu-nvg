/* SPDX-License-Identifier: Apache-2.0 */
#ifndef NVG_LATENCY_H
#define NVG_LATENCY_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Driver-side timing policy shared by NVGMetal and future Vulkan latency entry points.
 *
 * This is deliberately a policy/measurement primitive: it does not sleep, submit GPU work,
 * guess a VBlank, or claim to observe input sampling. The caller supplies an absolute
 * presentation deadline obtained from a real presentation source and calls plan before
 * the input/CPU work it wants to pace.
 */
struct nvg_latency_sample {
    uint64_t cpu_begin_ns;
    uint64_t cpu_submit_ns;
    uint64_t gpu_begin_ns;
    uint64_t gpu_end_ns;
    uint64_t present_target_ns;
    uint64_t present_actual_ns;
};

struct nvg_latency_controller {
    uint64_t frame_period_ns;
    uint64_t min_interval_ns;
    uint64_t safety_margin_ns;
    uint64_t cpu_ewma_ns;
    uint64_t gpu_ewma_ns;
    uint64_t last_present_ns;
    uint64_t frames;
    uint64_t missed_deadlines;
    uint32_t samples;
    uint8_t enabled;
};

struct nvg_latency_plan {
    uint64_t effective_present_ns;
    uint64_t wake_at_ns;
    uint64_t sleep_ns;
    uint64_t estimated_lead_ns;
};

void nvg_latency_init(struct nvg_latency_controller *controller);

/* min_interval_us=0 disables the interval floor. A disabled controller never recommends sleep. */
int nvg_latency_configure(struct nvg_latency_controller *controller, int enabled,
                         uint64_t frame_period_ns, uint32_t min_interval_us,
                         uint64_t safety_margin_ns);

/* Returns -1 for invalid/non-monotonic timestamps; otherwise updates rolling timing estimates. */
int nvg_latency_record(struct nvg_latency_controller *controller,
                       const struct nvg_latency_sample *sample);

/* target_present_ns must come from a real display/presentation clock, not an FPS-derived guess. */
int nvg_latency_plan_frame(const struct nvg_latency_controller *controller,
                           uint64_t now_ns, uint64_t target_present_ns,
                           struct nvg_latency_plan *plan);

#ifdef __cplusplus
}
#endif
#endif
