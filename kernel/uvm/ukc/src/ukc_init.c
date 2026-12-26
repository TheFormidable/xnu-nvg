// SPDX-License-Identifier: GPL-3.0-only
// ukc: lifecycle. ukc_init runs before nvidia-uvm's module_init (uvm_init), ukc_exit after its module_exit; the
// XnuNvgUVM glue (U2) calls them from nvxnu_uvm_start/stop in thread context.
#include "ukc_internal.h"

static int g_ready;

int ukc_initialized(void) { return READ_ONCE(g_ready); }

int ukc_init(void)
{
    int ret;
    if (g_ready) return -EBUSY;
    if ((ret = ukc_park_init()) != 0) return ret;           /* everything that sleeps parks here */
    if ((ret = ukc_cpu_init()) != 0) goto out_park;
    if ((ret = ukc_slab_init()) != 0) goto out_park;
    if ((ret = ukc_sched_init()) != 0) goto out_slab;
    if ((ret = ukc_page_init()) != 0) goto out_sched;
    if ((ret = ukc_workqueue_init()) != 0) goto out_page;    /* system_wq: a kthread */
    if ((ret = ukc_time_init()) != 0) goto out_wq;           /* the timer thread */
    WRITE_ONCE(g_ready, 1);
    return 0;
out_wq:
    ukc_workqueue_exit();
out_page:
    ukc_page_exit();
out_sched:
    ukc_sched_exit();
out_slab:
    ukc_slab_exit();
out_park:
    ukc_park_exit();
    return ret;
}

void ukc_exit(void)
{
    if (!g_ready) return;
    WRITE_ONCE(g_ready, 0);
    /* what nvidia-uvm left behind is reported (WARN), then ukc's own state goes */
    ukc_file_exit();
    ukc_procfs_exit();
    ukc_dma_exit();
    ukc_mm_exit();
    ukc_page_exit();          /* flushes deferred frees on system_wq */
    ukc_time_exit();          /* before the workqueues: a delayed work's timer queues onto them */
    ukc_workqueue_exit();
    ukc_sched_exit();
    ukc_slab_exit();
    ukc_park_exit();
}
