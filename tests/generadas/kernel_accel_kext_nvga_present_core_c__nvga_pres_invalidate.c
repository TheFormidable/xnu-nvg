// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_pres_invalidate (kernel/accel/kext/nvga_present_core.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_present_core.c"

static struct nvga_pres p;
int main(void){ int m; p.enabled=1;
 p.scans[0]=(struct nvga_pres_scan){NVGA_PRES_FORGETTING,0,&m,8};
 p.scans[NVGA_PRES_SCANS-1]=(struct nvga_pres_scan){NVGA_PRES_LIVE,4,&m,8};
 for(int i=0;i<6;i++) p.sems[i]=(struct nvga_pres_sem){i,10+i,2,&m,1};
 p.sems[0].state=NVGA_PRES_SEM_WANTED;
 p.sems[NVGA_PRES_SEMS-1]=(struct nvga_pres_sem){NVGA_PRES_SEM_READY,30,2,&m,3};
 nvga_pres_invalidate(&p);
 assert(!p.enabled && p.stats.invalidated==1);
 assert(!p.scans[0].state && !p.scans[0].kmem && !p.scans[0].bytes);
 struct nvga_pres_scan *s=&p.scans[NVGA_PRES_SCANS-1]; assert(s->state==NVGA_PRES_LIVE && !s->kmem && s->rm_memory==4);
 assert(p.sems[0].state==NVGA_PRES_SEM_KNOWN && p.sems[0].sem_ref==10 && p.sems[0].index==2);
 for(int i=1;i<6;i++) if(i!=3) assert(p.sems[i].state==NVGA_PRES_SEM_KNOWN && !p.sems[i].ss && p.sems[i].sem_ref==10+i);
 assert(p.sems[3].state==NVGA_PRES_SEM_FAILED && !p.sems[3].sem_ref);
 assert(p.sems[NVGA_PRES_SEMS-1].state==NVGA_PRES_SEM_KNOWN && !p.sems[NVGA_PRES_SEMS-1].ss && p.sems[NVGA_PRES_SEMS-1].refs==3);
 assert(p.stats.invalidated==1 && !p.stats.done_ok);
 return 0;}
