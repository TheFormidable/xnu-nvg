// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_pres_done (kernel/accel/kext/nvga_present_core.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_present_core.c"

static struct nvga_pres p;
int main(void){ assert(nvga_pres_done(&p,0,0)==1); assert(nvga_pres_done(&p,1,5)==1); assert(p.stats.done_ok==2 && !p.stats.done_abandoned);
 assert(nvga_pres_done(&p,0,-1)==0); assert(p.stats.done_abandoned==1 && p.stats.done_ok==2); return 0;}
