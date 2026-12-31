// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_annexb_split (metal/video/nvg_nal.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/video/nvg_nal.c"

int main(void){ nvg_nal o[8];
 const uint8_t a[]={9,9,0,0,1,0x41,0x42,0,0,0,1,0x43,0,0,1,0,0,1,0x44,0,0};
 memset(o,0,sizeof o); assert(nvg_annexb_split(a,sizeof a,o,8)==3);
 assert(o[0].data==a+5&&o[0].size==2&&o[0].start_off==2); assert(o[1].data==a+11&&o[1].size==1&&o[1].start_off==7); assert(o[2].data==a+18&&o[2].size==1&&o[2].start_off==15);
 memset(o,0,sizeof o); assert(nvg_annexb_split(a,sizeof a,o,1)==3); assert(o[0].size==2&&!o[1].data&&!o[2].data);
 memset(o,0,sizeof o); assert(nvg_annexb_split(a,sizeof a,o,2)==3&&!o[2].data);
 assert(nvg_annexb_split(a,sizeof a,0,0)==3);
 const uint8_t b[]={0,0,1,5}; assert(nvg_annexb_split(b,4,o,8)==1&&o[0].start_off==0&&o[0].data==b+3&&o[0].size==1);
 assert(nvg_annexb_split(b,3,o,8)==0); assert(nvg_annexb_split(b,2,o,8)==0); assert(nvg_annexb_split(b,0,o,8)==0);
 const uint8_t c[]={1,0,1,7,8}; assert(nvg_annexb_split(c,5,o,8)==0);
 const uint8_t d[]={0,1,1,7,0,0,2}; assert(nvg_annexb_split(d,7,o,8)==0);
 const uint8_t e[]={0,0,1,0,0,0,0,1,6}; assert(nvg_annexb_split(e,9,o,8)==1&&o[0].data==e+8&&o[0].start_off==4);
 const uint8_t f[]={0,0,0,1,6}; assert(nvg_annexb_split(f,5,o,8)==1&&o[0].start_off==0&&o[0].data==f+4);
 const uint8_t g[]={0,0,1,5,0,0,1}; assert(nvg_annexb_split(g,7,o,8)==1&&o[0].size==1); return 0; }
