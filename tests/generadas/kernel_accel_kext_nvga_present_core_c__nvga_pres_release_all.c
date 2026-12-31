// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_pres_release_all (kernel/accel/kext/nvga_present_core.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_present_core.c"

static struct nvga_pres p; static int n; static void *last;
static void Sf(void*c,void*s){assert(c==&p);n++;last=s;}
static void fill(void){ int *m=(int*)&p; for(unsigned i=0;i<NVGA_PRES_SEMS;i++) p.sems[i]=(struct nvga_pres_sem){NVGA_PRES_SEM_KNOWN,i+1,2,&p,1}; }
int main(void){ int s; p.ops.ctx=&p; p.ops.sem_free=Sf;
 fill(); p.sems[1].state=NVGA_PRES_SEM_READY; p.sems[1].ss=&s; p.sems[2].state=NVGA_PRES_SEM_READY; p.sems[2].ss=0;
 p.sems[NVGA_PRES_SEMS-1].state=NVGA_PRES_SEM_READY; p.sems[NVGA_PRES_SEMS-1].ss=&s; p.scans[0].state=1;
 nvga_pres_release_all(&p); assert(n==2 && last==&s);
 for(unsigned i=0;i<NVGA_PRES_SEMS;i++) assert(!p.sems[i].state && !p.sems[i].sem_ref && !p.sems[i].ss && !p.sems[i].refs);
 assert(p.scans[0].state==1);
 p.ops.sem_free=0; p.sems[0]=(struct nvga_pres_sem){NVGA_PRES_SEM_READY,1,0,&s,1}; nvga_pres_release_all(&p); assert(!p.sems[0].state && n==2); return 0;}
