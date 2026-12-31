// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_s3_nvuc_normalize (native/inproc/nvg_s3_blob.c), escrita por Claude */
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
int main(void){static uint8_t u[4096],w[4096];size_t sz=7,len=mk(u,5,3,0,0x7f0000000000ull);wr64(u+0x20+0x20+8,0);
 assert(nvg_s3_nvuc_normalize(u,len+100,&sz)==0&&sz==len);
 /* base is taken from the lowest non-null pointer */
 assert(rd64(u+0x28)==0x80&&rd64(u+0x48)==0&&rd64(u+0x68)==0x90);
 memcpy(w,u,len);assert(nvg_s3_nvuc_normalize(u,len,&sz)==0&&!memcmp(u,w,len));
 sz=7;u[0]=0;memcpy(w,u,len);assert(nvg_s3_nvuc_normalize(u,len,&sz)==NVG_S3_BAD_NVUC&&sz==7&&!memcmp(u,w,len));return 0;}
