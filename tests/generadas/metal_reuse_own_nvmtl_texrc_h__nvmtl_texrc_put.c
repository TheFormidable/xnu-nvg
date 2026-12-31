// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvmtl_texrc_put (metal/reuse-own/nvmtl_texrc.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/reuse-own/nvmtl_texrc.h"

static nvmtl_texrc_state s; static nvmtl_texrc_entry o[NVMTL_TEXRC_N+1];
static void add(uint64_t bytes,uint64_t t,uint32_t w){ nvmtl_texrc_entry e={0}; e.bytes=bytes; e.key.w=w; s.e[s.n]=e; s.e[s.n].parked_ns=t; s.n++; s.bytes+=bytes; }
int main(void){ nvmtl_texrc_entry e={0}; e.bytes=10; e.key.w=7; e.parked_ns=999;
 assert(nvmtl_texrc_put(&s,&e,5,o)==0); assert(s.n==1&&s.bytes==10&&s.parked==1&&s.e[0].parked_ns==5&&s.e[0].key.w==7&&!s.evicted);
 memset(&s,0,sizeof s); for(uint32_t i=0;i<NVMTL_TEXRC_N-1;i++) add(1,10,i);
 e.key.w=100; assert(nvmtl_texrc_put(&s,&e,11,o)==0 && s.n==NVMTL_TEXRC_N);
 e.key.w=101; assert(nvmtl_texrc_put(&s,&e,12,o)==1); assert(o[0].key.w==0 && s.n==NVMTL_TEXRC_N && s.evicted==1 && s.e[s.n-1].key.w==101 && s.e[0].key.w==1);
 memset(&s,0,sizeof s); add(NVMTL_TEXRC_BYTES-20,10,1); e.bytes=20; assert(!nvmtl_texrc_put(&s,&e,11,o) && s.bytes==NVMTL_TEXRC_BYTES);
 memset(&s,0,sizeof s); add(NVMTL_TEXRC_BYTES-20,10,1); add(5,10,2); e.bytes=20; assert(nvmtl_texrc_put(&s,&e,11,o)==1 && o[0].key.w==1 && s.bytes==25 && s.n==2);
 memset(&s,0,sizeof s); add(3,10,1); add(4,NVMTL_TEXRC_AGE_NS,2); for(int i=0;i<30;i++) add(1,NVMTL_TEXRC_AGE_NS,3);
 e.bytes=1; assert(nvmtl_texrc_put(&s,&e,NVMTL_TEXRC_AGE_NS+11,o)==1 && o[0].key.w==1 && s.aged==1 && !s.evicted && s.n==32);
 memset(&s,0,sizeof s); add(3,10,1); for(int i=0;i<31;i++) add(1,NVMTL_TEXRC_AGE_NS,3+i);
 e.bytes=NVMTL_TEXRC_BYTES; assert(nvmtl_texrc_put(&s,&e,NVMTL_TEXRC_AGE_NS+11,o)==32 && s.n==1 && o[0].key.w==1 && o[31].key.w==33 && s.evicted==31);
 return 0; }
