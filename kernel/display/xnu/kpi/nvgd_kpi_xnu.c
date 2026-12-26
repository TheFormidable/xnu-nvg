/*
 * NVGDisplay (D1): nvgd_kpi.h on XNU. Kernel.framework only, no NVIDIA header (D-K17).
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include <kern/sched_prim.h>
#include "nvgd_kpi.h"

void nvgd_kpi_yield(void)
{
    /* No wait is asserted, so the thread stays runnable: the scheduler runs another runnable thread if there is
     * one and comes back, as Linux's schedule() from a polling loop. */
    (void)thread_block(THREAD_CONTINUE_NULL);
}
