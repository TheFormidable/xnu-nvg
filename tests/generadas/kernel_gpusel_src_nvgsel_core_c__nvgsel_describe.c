// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvgsel_describe (kernel/gpusel/src/nvgsel_core.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/gpusel/src/nvgsel_core.c"

int main(void){
 struct nvgsel_gpu g[3]; struct nvgsel_result r; char b[512]; memset(g,0,sizeof g); memset(&r,0,sizeof r);
 g[0].id=0x1a;g[0].online=1;g[1].id=0x2b;g[1].online=1;g[1].integrated=1;g[2].id=0x3c;g[2].removable=1;
 r.n=3;r.primary=1;r.why=NVGSEL_WHY_FORCED;r.order[0]=1;r.order[1]=0;r.order[2]=2;r.headless[0]=1;
 memset(b,'#',sizeof b);
 assert(nvgsel_describe(g,&r,NULL,5)==0); assert(nvgsel_describe(g,&r,b,0)==0&&b[0]=='#');
 const char*e="primary=0x2b(forced) 0x2b:primary,screen,integrated 0x1a:secondary,headless 0x3c:offline,removable";
 assert(nvgsel_describe(g,&r,b,sizeof b)==strlen(e)&&!strcmp(b,e));
 r.primary=-1;r.why=NVGSEL_WHY_NONE;r.n=0; nvgsel_describe(g,&r,b,sizeof b); assert(!strcmp(b,"primary=none(none)"));
 assert(nvgsel_describe(g,&r,b,4)==3&&!strcmp(b,"pri"));
 assert(nvgsel_describe(g,&r,b,1)==0&&!b[0]);
 return 0;}
