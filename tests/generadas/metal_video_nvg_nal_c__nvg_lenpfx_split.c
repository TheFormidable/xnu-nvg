// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_lenpfx_split (metal/video/nvg_nal.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/video/nvg_nal.c"

#include <assert.h>
int main(void){nvg_nal o[4];memset(o,0,sizeof o);
 uint8_t b[]={0,2,'a','b',0,0,0,1,'c'};
 assert(nvg_lenpfx_split(b,9,2,o,4)==2);assert(o[0].data==b+2&&o[0].size==2&&o[0].start_off==0);
 assert(o[1].data==b+8&&o[1].size==1&&o[1].start_off==6);
 memset(o,0,sizeof o);assert(nvg_lenpfx_split(b,9,2,o,1)==2&&o[1].size==0&&o[0].size==2);
 assert(nvg_lenpfx_split(b,0,2,o,4)==0);
 assert(nvg_lenpfx_split(b,9,0,o,4)==-1);assert(nvg_lenpfx_split(b,9,5,o,4)==-1);assert(nvg_lenpfx_split(b,0,5,o,4)==-1);
 assert(nvg_lenpfx_split(b,5,2,o,4)==-1);assert(nvg_lenpfx_split(b,3,2,o,4)==-1);assert(nvg_lenpfx_split(b,8,2,o,4)==-1);
 uint8_t c[]={1,'x'};assert(nvg_lenpfx_split(c,2,1,o,4)==1&&o[0].data==c+1&&o[0].size==1);
 uint8_t d[]={0,0,0,1,'y'};assert(nvg_lenpfx_split(d,5,4,o,4)==1&&o[0].data==d+4);
 uint8_t e[]={0,0,1,'y'};assert(nvg_lenpfx_split(e,4,3,o,4)==1&&o[0].data==e+3);
 uint8_t g[258]={1,0};assert(nvg_lenpfx_split(g,258,2,o,4)==1&&o[0].size==256);
 uint8_t h[]={1,0,0};assert(nvg_lenpfx_split(h,1,1,o,4)==-1);return 0;}
