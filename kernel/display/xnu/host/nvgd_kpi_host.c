/* NVGDisplay host harness: nvgd_kpi.h with the host's scheduler. SPDX-License-Identifier: GPL-3.0-only */
#include <sched.h>
#include "nvgd_kpi.h"

void nvgd_kpi_yield(void)
{
    (void)sched_yield();
}
