/*
 * NVGDisplay (D1): the few XNU primitives the NVKMS OS layer needs beyond NVGRM's nvxnu_kpi.h (D-D3). Fixed C types
 * only. kernel/display/xnu/kpi/nvgd_kpi_xnu.c implements them with Kernel.framework, kernel/display/xnu/host/
 * nvgd_kpi_host.c with pthreads for the host harness.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */
#ifndef NVGD_KPI_H
#define NVGD_KPI_H

/* Give up the CPU to another runnable thread, as Linux's schedule() from a polling loop. Thread context. */
void nvgd_kpi_yield(void);

#endif
