// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_perf_pace_after (kernel/accel/kext/nvga_fam_perf_core.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_fam_perf_core.c"

int main(void){ struct nvga_perf_pace p; nvga_perf_pace_init(&p); uint64_t H=NVGA_PERF_HANG_NS;
 assert(!nvga_perf_pace_after(&p,10,10+H) && !p.slow_reads && !p.not_before_ns);
 assert(nvga_perf_pace_after(&p,10,11+H)==1 && p.slow_reads==1 && p.slow_in_row==1 && !p.stopped && p.not_before_ns==11+H+NVGA_PERF_BACKOFF_NS);
 assert(!nvga_perf_pace_after(&p,H*5,3) && !p.slow_in_row && p.slow_reads==1);
 assert(nvga_perf_pace_after(&p,0,H+1) && nvga_perf_pace_after(&p,0,H+1) && !p.stopped);
 assert(nvga_perf_pace_after(&p,0,H+1) && p.stopped==1 && p.slow_reads==4); return 0;}
