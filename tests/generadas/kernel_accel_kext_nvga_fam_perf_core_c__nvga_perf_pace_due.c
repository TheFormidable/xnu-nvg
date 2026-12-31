// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_perf_pace_due (kernel/accel/kext/nvga_fam_perf_core.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_fam_perf_core.c"

int main(void){ struct nvga_perf_pace p; nvga_perf_pace_init(&p); assert(nvga_perf_pace_due(&p,0)==1 && !p.skipped);
 p.not_before_ns=100; assert(!nvga_perf_pace_due(&p,99) && p.skipped==1); assert(nvga_perf_pace_due(&p,100)==1 && p.skipped==1);
 p.stopped=1; assert(!nvga_perf_pace_due(&p,1000) && p.skipped==2); return 0;}
