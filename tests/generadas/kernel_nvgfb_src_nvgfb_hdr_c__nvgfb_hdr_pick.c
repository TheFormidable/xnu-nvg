// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvgfb_hdr_pick (kernel/nvgfb/src/nvgfb_hdr.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/nvgfb/src/nvgfb_hdr.c"

int main(void){
 struct nvgfb_hdr_caps c={.present=1,.type1=1,.eotf=0xf};
 assert(nvgfb_hdr_pick(&c,"pq")==4);assert(nvgfb_hdr_pick(&c,"hlg")==8);
 const char*bad[]={"sdr","","p","pqx","px","xq","h","hl","hlx","hlgx","hxg","xlg"};
 for(int i=0;i<12;i++)assert(nvgfb_hdr_pick(&c,bad[i])==0);
 assert(!nvgfb_hdr_pick(NULL,"pq"));assert(!nvgfb_hdr_pick(&c,NULL));
 c.eotf=8;assert(!nvgfb_hdr_pick(&c,"pq"));c.eotf=4;assert(!nvgfb_hdr_pick(&c,"hlg"));
 c.eotf=0xf;c.present=0;assert(!nvgfb_hdr_pick(&c,"pq"));c.present=1;c.type1=0;assert(!nvgfb_hdr_pick(&c,"pq"));
 return 0;}
