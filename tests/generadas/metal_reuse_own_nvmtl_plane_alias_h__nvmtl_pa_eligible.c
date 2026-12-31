// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvmtl_pa_eligible (metal/reuse-own/nvmtl_plane_alias.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/reuse-own/nvmtl_plane_alias.h"

#include <assert.h>
static nvmtl_pa_surface S(void){nvmtl_pa_surface s={4096,2,{{0,128,128,16,1,1,1},{2048,128,64,8,2,1,1}}};return s;}
#define V(x,pl,w,h,b,e) do{nvmtl_pa_surface s=S(); x; assert(nvmtl_pa_eligible(&s,pl,w,h,b)==(e));}while(0)
int main(void){
 assert(nvmtl_pa_eligible(0,0,1,1,1)==NVMTL_PA_PLANES);
 V((void)0,0,128,16,1,0); V((void)0,1,64,8,2,0);
 V(s.planes=1,0,128,16,1,NVMTL_PA_PLANES); V(s.planes=3,0,128,16,1,NVMTL_PA_PLANES);
 V((void)0,2,128,16,1,NVMTL_PA_INDEX);
 V(s.p[0].w=0,1,64,8,2,NVMTL_PA_EMPTY); V(s.p[1].w=0,0,128,16,1,NVMTL_PA_EMPTY);
 V(s.alloc=3000,0,128,16,1,NVMTL_PA_OUTSIDE);
 V(s.p[1].off=2047,0,128,16,1,NVMTL_PA_OVERLAP);
 V(s.p[1].off=0,0,128,16,1,NVMTL_PA_OVERLAP);
 V((s.p[0].off=2048,s.p[1].off=0),0,128,16,1,0);
 V((s.p[0].off=1024,s.p[1].off=0),0,128,16,1,0);
 V((s.p[0].off=1023,s.p[1].off=0),0,128,16,1,NVMTL_PA_OVERLAP);
 V(s.p[1].off=2048,1,64,8,2,0);
 V((void)0,0,128,16,2,NVMTL_PA_FORMAT); V((void)0,1,64,8,1,NVMTL_PA_FORMAT);
 V((void)0,0,127,16,1,NVMTL_PA_SIZE); V((void)0,0,128,15,1,NVMTL_PA_SIZE); V((void)0,1,128,16,2,NVMTL_PA_SIZE);
 return 0;}
