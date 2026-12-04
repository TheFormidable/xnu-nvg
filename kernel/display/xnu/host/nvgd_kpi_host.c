/* NVGDisplay host harness: nvgd_kpi.h with the host's scheduler. SPDX-License-Identifier: Apache-2.0 */
#include <sched.h>
#include "nvgd_kpi.h"

void nvgd_kpi_yield(void)
{
    (void)sched_yield();
}
