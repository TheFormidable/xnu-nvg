// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvgsel_resolve (kernel/gpusel/src/nvgsel_core.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/gpusel/src/nvgsel_core.c"

int main(void){
 struct nvgsel_gpu g[4]; struct nvgsel_result r; memset(g,0,sizeof g); memset(&r,0,sizeof r);
 for(int i=0;i<4;i++){g[i].online=1;g[i].id=100+i;}
 r.n=4; r.primary=-1; assert(nvgsel_resolve(g,&r,NVGSEL_REQ_DEFAULT,0)==-1); assert(nvgsel_resolve(g,&r,NVGSEL_REQ_ID,100)==-1);
 r.primary=1; r.order[0]=1;r.order[1]=3;r.order[2]=2;r.order[3]=0;
 assert(nvgsel_resolve(g,&r,NVGSEL_REQ_DEFAULT,0)==1);
 assert(nvgsel_resolve(g,&r,NVGSEL_REQ_LOW_POWER,0)==1);
 assert(nvgsel_resolve(g,&r,NVGSEL_REQ_NOT_HEADLESS,0)==1);
 g[2].integrated=1; g[0].integrated=1; g[2].heads_connected=1; g[0].heads_connected=1;
 assert(nvgsel_resolve(g,&r,NVGSEL_REQ_LOW_POWER,0)==2);
 assert(nvgsel_resolve(g,&r,NVGSEL_REQ_NOT_HEADLESS,0)==2);
 g[2].online=0;
 assert(nvgsel_resolve(g,&r,NVGSEL_REQ_LOW_POWER,0)==0);
 assert(nvgsel_resolve(g,&r,NVGSEL_REQ_NOT_HEADLESS,0)==0);
 g[1].integrated=1; g[3].integrated=0; g[2].integrated=0; g[2].online=1;
 assert(nvgsel_resolve(g,&r,NVGSEL_REQ_HIGH_PERF,0)==3);
 g[3].online=0; assert(nvgsel_resolve(g,&r,NVGSEL_REQ_HIGH_PERF,0)==2);
 g[2].online=0; assert(nvgsel_resolve(g,&r,NVGSEL_REQ_HIGH_PERF,0)==1);
 assert(nvgsel_resolve(g,&r,NVGSEL_REQ_ID,101)==1);
 assert(nvgsel_resolve(g,&r,NVGSEL_REQ_ID,100)==0);
 assert(nvgsel_resolve(g,&r,NVGSEL_REQ_ID,103)==-1);
 assert(nvgsel_resolve(g,&r,NVGSEL_REQ_ID,999)==-1);
 r.n=1; assert(nvgsel_resolve(g,&r,NVGSEL_REQ_ID,101)==-1);
 assert(nvgsel_resolve(g,&r,(enum nvgsel_req_kind)99,0)==-1);
 return 0;}
