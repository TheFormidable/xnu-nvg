// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de uc_check (native/inproc/nvg_s3_blob.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/inproc/nvg_s3_blob.c"

/* n records of the given kinds, section i has 8 bytes */
static size_t mk(uint8_t*u,uint16_t stage,unsigned n,const uint32_t*kinds,uint64_t base){
 size_t hdr=0x20+0x20*n,total=hdr+8*n;memset(u,0,total);memcpy(u,"NVuc",4);wr32(u+4,1);u[8]=(uint8_t)n;u[9]=(uint8_t)(n>>8);
 u[0x10]=(uint8_t)stage;u[0x12]=4;wr32(u+0x18,(uint32_t)total);
 for(unsigned i=0;i<n;i++){uint8_t*r=u+0x20+0x20*i;wr32(r,kinds?kinds[i]:1);wr32(r+4,8);wr64(r+8,base+hdr+8*i);
  for(int k=0;k<8;k++)u[hdr+8*i+k]=(uint8_t)(0x40+8*i+k);}
 return total;}
#include <assert.h>
int main(void){static uint8_t u[4096];uint32_t n,t;uint64_t b;size_t len=mk(u,5,2,0,0x10000000000ull);
 assert(uc_check(u,len,&n,&t,&b)==NVG_S3_OK&&n==2&&t==len&&b==0x10000000000ull);
 assert(uc_check(u,len+10,&n,&t,&b)==0);assert(uc_check(u,len-1,&n,&t,&b)==NVG_S3_BAD_NVUC);
 assert(uc_check(u,0x1f,&n,&t,&b)==NVG_S3_BAD_NVUC);
 u[0]='X';assert(uc_check(u,len,&n,&t,&b)==1);mk(u,5,2,0,0);u[4]=2;assert(uc_check(u,len,&n,&t,&b)==1);
 mk(u,5,0,0,0);assert(uc_check(u,0x20,&n,&t,&b)==0&&n==0&&t==0x20&&b==0);
 wr32(u+0x18,0x1f);assert(uc_check(u,0x20,&n,&t,&b)==1);
 len=mk(u,5,2,0,0);assert(uc_check(u,len,&n,&t,&b)==0&&b==0);
 wr32(u+0x18,0x5f);assert(uc_check(u,len,&n,&t,&b)==1);
 /* null pointer section is ignored */
 len=mk(u,5,2,0,0x500);wr64(u+0x20+0x20+8,0);wr32(u+0x20+0x20+4,0xffffff);assert(uc_check(u,len,&n,&t,&b)==0&&b==0x500);
 len=mk(u,5,2,0,0x500);wr32(u+0x20+0x20+4,9);assert(uc_check(u,len,&n,&t,&b)==1);
 len=mk(u,5,2,0,0x500);wr32(u+0x20+4,16);assert(uc_check(u,len,&n,&t,&b)==0);
 /* second section below the first one: below the header */
 len=mk(u,5,2,0,0x500);wr64(u+0x20+0x20+8,0x500+0x60-1);assert(uc_check(u,len,&n,&t,&b)==1||b==0x500-1);
 /* one record pointer far above */
 len=mk(u,5,2,0,0x500);wr64(u+0x20+0x20+8,0x500+len+1);wr32(u+0x20+0x20+4,0);assert(uc_check(u,len,&n,&t,&b)==1);
 len=mk(u,5,2,0,0x500);wr64(u+0x20+0x20+8,0x500+len);wr32(u+0x20+0x20+4,0);assert(uc_check(u,len,&n,&t,&b)==0);
 return 0;}
