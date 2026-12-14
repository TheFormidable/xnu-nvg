/* SPDX-License-Identifier: Apache-2.0 */
#include "nvg_latency.h"
#include <limits.h>
#include <stddef.h>
#include <string.h>

static uint64_t add_sat(uint64_t a, uint64_t b)
{
    return UINT64_MAX - a < b ? UINT64_MAX : a + b;
}

static uint64_t ewma8(uint64_t old, uint64_t value)
{
    if (!old) return value;
    if (value >= old) return old + (value - old) / 8u;
    return old - (old - value) / 8u;
}

void nvg_latency_init(struct nvg_latency_controller *c)
{
    if (c) memset(c, 0, sizeof *c);
}

int nvg_latency_configure(struct nvg_latency_controller *c, int enabled,
                          uint64_t frame_period_ns, uint32_t min_interval_us,
                          uint64_t safety_margin_ns)
{
    if (!c) return -1;
    if (min_interval_us > UINT64_MAX / 1000u) return -1;
    c->enabled = enabled != 0;
    c->frame_period_ns = frame_period_ns;
    c->min_interval_ns = (uint64_t)min_interval_us * 1000u;
    c->safety_margin_ns = safety_margin_ns;
    return 0;
}

int nvg_latency_record(struct nvg_latency_controller *c, const struct nvg_latency_sample *s)
{
    if (!c || !s) return -1;
    if ((s->cpu_begin_ns && s->cpu_submit_ns && s->cpu_submit_ns < s->cpu_begin_ns) ||
        (s->gpu_begin_ns && s->gpu_end_ns && s->gpu_end_ns < s->gpu_begin_ns) ||
        (s->present_target_ns && s->present_actual_ns && s->present_actual_ns < s->cpu_begin_ns))
        return -1;

    if (s->cpu_begin_ns && s->cpu_submit_ns) {
        const uint64_t elapsed = s->cpu_submit_ns - s->cpu_begin_ns;
        if (elapsed) c->cpu_ewma_ns = ewma8(c->cpu_ewma_ns, elapsed);
    }
    if (s->gpu_begin_ns && s->gpu_end_ns) {
        const uint64_t elapsed = s->gpu_end_ns - s->gpu_begin_ns;
        if (elapsed) c->gpu_ewma_ns = ewma8(c->gpu_ewma_ns, elapsed);
    }
    if (s->present_actual_ns) {
        if (s->present_target_ns && s->present_actual_ns > s->present_target_ns) {
            const uint64_t tolerance = c->frame_period_ns / 8u;
            if (s->present_actual_ns - s->present_target_ns > tolerance &&
                c->missed_deadlines != UINT64_MAX)
                c->missed_deadlines++;
        }
        c->last_present_ns = s->present_actual_ns;
    }
    if (c->frames != UINT64_MAX) c->frames++;
    if (c->samples != UINT32_MAX) c->samples++;
    return 0;
}

int nvg_latency_plan_frame(const struct nvg_latency_controller *c, uint64_t now_ns,
                           uint64_t target_present_ns, struct nvg_latency_plan *p)
{
    if (!c || !p || !target_present_ns) return -1;
    memset(p, 0, sizeof *p);
    p->effective_present_ns = target_present_ns;
    if (!c->enabled) return 0;

    if (c->last_present_ns && c->min_interval_ns) {
        const uint64_t earliest = add_sat(c->last_present_ns, c->min_interval_ns);
        if (p->effective_present_ns < earliest) p->effective_present_ns = earliest;
    }

    uint64_t lead = add_sat(c->cpu_ewma_ns, c->gpu_ewma_ns);
    lead = add_sat(lead, c->safety_margin_ns);
    p->estimated_lead_ns = lead;
    p->wake_at_ns = p->effective_present_ns > lead ? p->effective_present_ns - lead : 0;
    if (p->wake_at_ns > now_ns) p->sleep_ns = p->wake_at_ns - now_ns;
    return 0;
}
