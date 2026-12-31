// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvgfb_hdr_parse (kernel/nvgfb/src/nvgfb_hdr.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/nvgfb/src/nvgfb_hdr.c"

static uint8_t e[10*128+1];
static void base(void){memset(e,0,sizeof e);memset(e+1,0xff,6);}
static void ext(int k,int dtd){uint8_t*x=e+k*128;x[0]=2;x[1]=3;x[2]=dtd;x[4]=0xe3;x[5]=6;x[6]=4;x[7]=1;}
static struct nvgfb_hdr_caps o;
static int P(uint32_t len){memset(&o,0xaa,sizeof o);return nvgfb_hdr_parse(e,len,&o);}
int main(void){
 base();ext(1,8);
 assert(nvgfb_hdr_parse(e,256,NULL)==0);
 memset(&o,0xaa,sizeof o);assert(!nvgfb_hdr_parse(NULL,256,&o)&&!o.present&&!o.max_milli&&!o.min_milli);
 assert(!P(0)&&!o.present);assert(!P(127));assert(!P(129));assert(!P(255));
 assert(P(128)&&!o.present&&!o.eotf&&!o.bt2020&&!o.min_milli);
 assert(P(256)&&o.present&&o.eotf==4&&o.type1);
 e[0]=1;assert(!P(256)&&!o.present);base();ext(1,8);
 e[7]=1;assert(!P(256));base();
 ext(1,8);e[128]=1;assert(P(256)&&!o.present);
 ext(1,8);e[129]=2;assert(P(256)&&!o.present);
 ext(1,8);e[129]=4;assert(P(256)&&o.present);
 ext(1,7);assert(P(256)&&!o.present); /* bloque se sale */
 ext(1,3);assert(P(256)&&!o.present);
 ext(1,128);assert(P(256)&&!o.present);
 ext(1,127);assert(P(256)&&o.present);
 base();ext(7,8);assert(P(8*128)&&o.present);
 base();ext(8,8);assert(P(10*128)&&!o.present);
 base();ext(2,8);assert(P(3*128)&&o.present);
 /* bloque que no es tag 7, seguido del HDR */
 base();{uint8_t*x=e+128;x[0]=2;x[1]=3;x[2]=11;x[4]=0x42;x[5]=6;x[6]=4;x[7]=0xe2;x[8]=5;x[9]=0x80;}
 assert(P(256)&&!o.present&&o.bt2020);
 base();{uint8_t*x=e+128;x[0]=2;x[1]=3;x[2]=12;x[4]=0x23;x[5]=6;x[6]=4;x[7]=1;x[8]=0xe2;x[9]=5;x[10]=0x80;}
 assert(P(256)&&!o.present&&o.bt2020);
 base();{uint8_t*x=e+128;x[0]=2;x[1]=3;x[2]=6;x[4]=0xe0;x[5]=6;x[6]=4;}
 assert(P(256)&&!o.present);
 return 0;}
