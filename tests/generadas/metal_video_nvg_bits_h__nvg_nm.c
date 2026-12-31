// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_nm (metal/video/nvg_bits.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/video/nvg_bits.h"

#include <assert.h>
#include <string.h>
static void t(void*c,const char*n,int64_t v,int b){(void)c;(void)n;(void)v;(void)b;}
int main(void){nvg_br b;uint8_t d[1]={0};nvg_br_init(&b,d,1);
 assert(!strcmp(nvg_nm(&b,"x%d",3),""));assert(b.nm[0]==0);
 b.trace=t;const char*r=nvg_nm(&b,"a[%d][%s]",7,"q");assert(r==b.nm);assert(!strcmp(r,"a[7][q]"));
 char big[200];memset(big,'z',199);big[199]=0;r=nvg_nm(&b,"%s",big);assert(strlen(r)==95);assert(b.err==0&&b.pos==0);return 0;}
