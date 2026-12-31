// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_pres_imports_to_do (kernel/accel/kext/nvga_present_core.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_present_core.c"

static struct nvga_pres p;
int main(void){ uint32_t r[8]={0},x[8]={0};
 unsigned at[3]={0,5,NVGA_PRES_SEMS-1};
 for(int i=0;i<3;i++) p.sems[at[i]]=(struct nvga_pres_sem){NVGA_PRES_SEM_WANTED,10+i,20+i,0,1};
 p.sems[1]=(struct nvga_pres_sem){NVGA_PRES_SEM_KNOWN,99,9,0,1};
 assert(nvga_pres_imports_to_do(&p,r,x,8)==0 && p.sems[0].state==NVGA_PRES_SEM_WANTED);
 p.enabled=1; assert(nvga_pres_imports_to_do(&p,r,x,0)==0);
 assert(nvga_pres_imports_to_do(&p,r,x,2)==2); assert(r[0]==10&&r[1]==11&&x[0]==20&&x[1]==21&&!r[2]);
 assert(p.sems[0].state==NVGA_PRES_SEM_IMPORTING && p.sems[5].state==NVGA_PRES_SEM_IMPORTING && p.sems[at[2]].state==NVGA_PRES_SEM_WANTED);
 assert(nvga_pres_imports_to_do(&p,r,x,8)==1 && r[0]==12 && x[0]==22);
 assert(p.sems[1].state==NVGA_PRES_SEM_KNOWN); return 0;}
