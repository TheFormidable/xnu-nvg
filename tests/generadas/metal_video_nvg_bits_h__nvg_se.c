// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_se (metal/video/nvg_bits.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/video/nvg_bits.h"

#include <assert.h>
#include <string.h>
static int cnt,lb;static int64_t lv;
static void t(void*c,const char*n,int64_t v,int b){assert(c==&cnt&&!strcmp(n,"s"));cnt++;lv=v;lb=b;}
int main(void){nvg_br b;
 uint8_t d[3]={0xA6,0x42,0x98}; /* ue 0,1,2,3,4,5 */
 nvg_br_init(&b,d,3);b.trace=t;b.tctx=&cnt;
 int want[]={0,1,-1,2,-2,3};int bits[]={1,3,3,5,5,5};
 for(int i=0;i<6;i++){assert(nvg_se(&b,"s")==want[i]);assert(cnt==i+1&&lv==want[i]&&lb==bits[i]);}
 nvg_br_init(&b,d,0);b.trace=t;b.tctx=&cnt;assert(nvg_se(&b,"s")==0&&b.err&&cnt==6);
 nvg_br_init(&b,d,3);assert(nvg_se(&b,"s")==0&&nvg_se(&b,"s")==1&&cnt==6);return 0;}
