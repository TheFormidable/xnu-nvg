// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvmtl_texrc_eligible (metal/reuse-own/nvmtl_texrc.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/reuse-own/nvmtl_texrc.h"

static int f(int k,uint64_t bytes){ int a,b,c,d; const void *img=&a,*mem=&b,*mi=&a,*mm=&b; int on=1,g=1,pl=0,po=0,sp=0,sy=0;
 switch(k){case 1:on=0;break;case 2:g=0;break;case 3:img=mi=0;break;case 4:mem=mm=0;break;case 5:mi=&c;break;case 6:mm=&d;break;case 7:pl=1;break;case 8:po=1;break;case 9:sp=1;break;case 10:sy=1;break;}
 return nvmtl_texrc_eligible(on,g,img,mem,mi,mm,pl,po,sp,sy,bytes); }
int main(void){ assert(f(0,1)==1); assert(f(0,NVMTL_TEXRC_MAX1)==1); assert(!f(0,NVMTL_TEXRC_MAX1+1)); assert(!f(0,0));
 for(int k=1;k<=10;k++) assert(f(k,100)==0); return 0; }
