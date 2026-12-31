// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_s3_blob_build_graphics_state (native/inproc/nvg_s3_blob.c), escrita por Claude */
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
static uint8_t u[4096],o[20000],o2[20000],sc[20000];
int main(void){uint8_t st[748],g[748],r[748];for(int i=0;i<748;i++)st[i]=(uint8_t)(i+9);
 int stages[]={1,2,9,10,6,7};
 for(int i=0;i<6;i++){size_t len=mk(u,stages[i],1,0,0),n=sizeof o;
  assert(nvg_s3_blob_build_graphics_state(u,len,st,o,&n)==0);assert(!nvg_s3_state_from_blob(o,n,r)&&!memcmp(r,st,748));
  n=sizeof o;assert(nvg_s3_blob_build_graphics_state(u,len,NULL,o,&n)==0);nvg_s3_state_graphics(g);assert(!nvg_s3_state_from_blob(o,n,r)&&!memcmp(r,g,748));}
 int bad[]={0,3,4,5,8,11};
 for(int i=0;i<6;i++){size_t len=mk(u,bad[i],1,0,0),n=sizeof o;int rc=nvg_s3_blob_build_graphics_state(u,len,st,o,&n);
  assert(rc==(nvg_s3_nvuc_stage(u,len)<0?NVG_S3_BAD_NVUC:NVG_S3_UNSUPPORTED));assert(n==sizeof o);}
 size_t len=mk(u,5,1,0,0),n=sizeof o;assert(nvg_s3_blob_build_graphics_state(u,len,st,o,&n)==NVG_S3_UNSUPPORTED);
 u[0]=0;assert(nvg_s3_blob_build_graphics_state(u,len,st,o,&n)==NVG_S3_BAD_NVUC);
 len=mk(u,1,1,0,0);n=0;assert(nvg_s3_blob_build_graphics_state(u,len,st,NULL,&n)==NVG_S3_NO_SPACE&&n>0);
 uint32_t k=999;len=mk(u,1,1,&k,0);n=sizeof o;assert(nvg_s3_blob_build_graphics_state(u,len,st,o,&n)==NVG_S3_UNSUPPORTED);return 0;}
