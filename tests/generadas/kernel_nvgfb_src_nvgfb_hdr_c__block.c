// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de block (kernel/nvgfb/src/nvgfb_hdr.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/nvgfb/src/nvgfb_hdr.c"

static struct nvgfb_hdr_caps run(const uint8_t*b,unsigned n){struct nvgfb_hdr_caps o;memset(&o,0,sizeof o);block(b,n,&o);return o;}
int main(void){
 uint8_t b[8]={6,0xfd,0xff,64,32,255,0,0};
 struct nvgfb_hdr_caps o=run(b,6);
 assert(o.present==1&&o.eotf==0xd&&o.type1==1&&o.max_milli==200000&&o.avg_milli==100000&&o.min_milli==2000&&!o.bt2020);
 o=run(b,5);assert(o.avg_milli==100000&&o.min_milli==0);
 o=run(b,4);assert(o.max_milli==200000&&o.avg_milli==0);
 o=run(b,3);assert(o.present&&o.max_milli==0&&o.type1);
 o=run(b,2);assert(!o.present&&!o.eotf&&!o.bt2020);
 b[2]=0xfe;o=run(b,3);assert(!o.type1);
 uint8_t c[3]={5,0x20,0};o=run(c,2);assert(o.bt2020&&!o.present);
 c[1]=0x40;assert(run(c,2).bt2020);c[1]=0x80;assert(run(c,3).bt2020);c[1]=0x1f;assert(!run(c,2).bt2020);
 c[1]=0xe0;assert(!run(c,1).bt2020);
 c[0]=7;o=run(c,3);assert(!o.bt2020&&!o.present);
 return 0;}
