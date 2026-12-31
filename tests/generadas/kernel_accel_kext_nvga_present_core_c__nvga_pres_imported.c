// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_pres_imported (kernel/accel/kext/nvga_present_core.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_present_core.c"

static struct nvga_pres p; static int n; static void *last; static void Sf(void*c,void*s){n++;last=s;}
int main(void){ int a,b; p.ops.sem_free=Sf; p.enabled=1;
 p.sems[3]=(struct nvga_pres_sem){NVGA_PRES_SEM_IMPORTING,7,0,0,1};
 nvga_pres_imported(&p,7,&a); assert(p.sems[3].state==NVGA_PRES_SEM_READY && p.sems[3].ss==&a && p.stats.sem_imports==1 && !n);
 p.sems[NVGA_PRES_SEMS-1]=(struct nvga_pres_sem){NVGA_PRES_SEM_IMPORTING,8,0,0,1};
 nvga_pres_imported(&p,8,0); assert(p.sems[NVGA_PRES_SEMS-1].state==NVGA_PRES_SEM_FAILED && p.stats.sem_import_failed==1 && p.stats.sem_imports==1);
 /* gone meanwhile */
 p.sems[0]=(struct nvga_pres_sem){NVGA_PRES_SEM_FAILED,5,1,0,1};
 p.sems[1]=(struct nvga_pres_sem){NVGA_PRES_SEM_FAILED,0,1,0,1};
 p.sems[2]=(struct nvga_pres_sem){NVGA_PRES_SEM_FAILED,0,1,0,1};
 nvga_pres_imported(&p,50,&b); assert(n==1 && last==&b && p.sems[0].state==NVGA_PRES_SEM_FAILED && !p.sems[1].state && !p.sems[1].refs && p.sems[2].state==NVGA_PRES_SEM_FAILED);
 nvga_pres_imported(&p,50,0); assert(n==1 && !p.sems[2].state);
 p.enabled=0; nvga_pres_imported(&p,50,&b); assert(n==1);
 /* a ready entry with the same ref is not taken */
 p.enabled=1; nvga_pres_imported(&p,7,&b); assert(p.sems[3].ss==&a && n==2); return 0;}
