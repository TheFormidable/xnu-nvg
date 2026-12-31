// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_pres_reap (kernel/accel/kext/nvga_present_core.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_present_core.c"

static struct nvga_pres p; static int busy, kf, kicks, fg;
static int Fg(void*c,void*k){fg++;return *(int*)k;} static void Kf(void*c,void*k){kf++;} static void Ki(void*c){kicks++;}
int main(void){ int b1=1,b0=0; p.ops.forget=Fg; p.ops.kfree=Kf; p.ops.kick=Ki;
 assert(nvga_pres_reap(&p)==0 && !fg);
 p.scans[0]=(struct nvga_pres_scan){NVGA_PRES_LIVE,3,&b0,0};
 p.scans[1]=(struct nvga_pres_scan){NVGA_PRES_FORGETTING,0,&b0,10};
 p.scans[2]=(struct nvga_pres_scan){NVGA_PRES_FORGETTING,0,&b1,10};
 p.scans[NVGA_PRES_SCANS-1]=(struct nvga_pres_scan){NVGA_PRES_FORGETTING,0,&b1,10};
 assert(nvga_pres_reap(&p)==2); assert(fg==3 && kf==1 && p.stats.forget_retried==3);
 assert(p.scans[0].state==NVGA_PRES_LIVE && p.scans[1].state==NVGA_PRES_FREE && p.scans[2].state==NVGA_PRES_FORGETTING);
 b1=0; assert(nvga_pres_reap(&p)==0 && kf==3 && p.stats.forget_retried==5); return 0;}
