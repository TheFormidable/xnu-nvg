// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvgfb_hdr_text (kernel/nvgfb/src/nvgfb_hdr.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/nvgfb/src/nvgfb_hdr.c"

int main(void){
 char b[200];struct nvgfb_hdr_caps c;memset(&c,0,sizeof c);
 nvgfb_hdr_text(b,sizeof b,NULL);assert(!strcmp(b,"none"));
 c.eotf=0xf;nvgfb_hdr_text(b,sizeof b,&c);assert(!strcmp(b,"none"));
 c.present=1;c.type1=1;c.bt2020=1;c.max_milli=600123;c.avg_milli=400999;c.min_milli=1005;
 nvgfb_hdr_text(b,sizeof b,&c);assert(!strcmp(b,"HDR10 HLG HDRgamma SDR type1, BT.2020, max 600 cd/m2 avg 400 min 1.0050"));
 c.type1=0;c.bt2020=0;
 const char*n[]={"SDR ","HDRgamma ","HDR10 ","HLG "};
 for(int i=0;i<4;i++){char x[200];c.eotf=1u<<i;nvgfb_hdr_text(b,sizeof b,&c);snprintf(x,200,"%ssRGB only, max 600 cd/m2 avg 400 min 1.0050",n[i]);assert(!strcmp(b,x));}
 nvgfb_hdr_text(b,3,&c);assert(strlen(b)==2);
 return 0;}
