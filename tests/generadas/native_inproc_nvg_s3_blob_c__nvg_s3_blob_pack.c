// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_s3_blob_pack (native/inproc/nvg_s3_blob.c), escrita por Claude */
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
static uint8_t u[400000],o[400000],sc[400000];
int main(void){uint8_t st[NVG_S3_STATE_SIZE],got_[NVG_S3_STATE_SIZE];for(unsigned i=0;i<sizeof st;i++)st[i]=(uint8_t)(i*3+1);
 uint32_t kinds[]={1,3,33};size_t len=mk(u,5,3,kinds,0x123456789000ull);wr64(u+0x20+0x20+8,0);
 size_t osz=0;assert(nvg_s3_blob_pack(u,len,st,0,NULL,&osz)==NVG_S3_NO_SPACE);size_t need=osz;assert(need==4+frame_size(8+len+748+4096));
 osz=need-1;assert(nvg_s3_blob_pack(u,len,st,0,o,&osz)==NVG_S3_NO_SPACE&&osz==need);
 memset(o,0xCC,sizeof o);osz=need+50;assert(nvg_s3_blob_pack(u,len,st,0,o,&osz)==0&&osz==need-4+4||osz<=need);
 size_t n;const uint8_t*in=nvg_s3_blob_inner(o,osz,sc,sizeof sc,&n);assert(in&&n==8+len+748+4096);
 assert(!memcmp(in,"NVDANVVM",8));static uint8_t w[400000];memcpy(w,u,len);size_t s2;assert(!nvg_s3_nvuc_normalize(w,len,&s2));
 assert(!memcmp(in+8,w,len));assert(!memcmp(in+8+len,st,748));for(size_t i=8+len+748;i<n;i++)assert(in[i]==0);
 assert(!nvg_s3_state_from_blob(o,osz,got_)&&!memcmp(got_,st,748));
 /* kinds */
 uint32_t bad[]={1,999};len=mk(u,5,2,bad,0);osz=sizeof o;assert(nvg_s3_blob_pack(u,len,st,0,o,&osz)==NVG_S3_UNSUPPORTED);
 osz=sizeof o;assert(nvg_s3_blob_pack(u,len,st,NVG_S3_ANY_KIND,o,&osz)==0);
 u[0x12]=3;osz=sizeof o;assert(nvg_s3_blob_pack(u,len,st,0,o,&osz)==NVG_S3_UNSUPPORTED);
 u[0]=0;assert(nvg_s3_blob_pack(u,len,st,0,o,&osz)==NVG_S3_BAD_NVUC);
 /* several blocks */
 len=mk(u,5,1,0,0x1000);size_t big=300000;wr32(u+0x18,(uint32_t)big);for(size_t i=len;i<big;i++)u[i]=(uint8_t)(i%251);
 osz=sizeof o;assert(!nvg_s3_blob_pack(u,big,st,0,o,&osz));in=nvg_s3_blob_inner(o,osz,sc,sizeof sc,&n);assert(in&&n==8+big+748+4096);
 memcpy(w,u,big);assert(!nvg_s3_nvuc_normalize(w,big,&s2));assert(!memcmp(in+8,w,big)&&!memcmp(in+8+big,st,748));
 /* exact multiple of a block */
 big=131072-8-748-4096;wr32(u+0x18,(uint32_t)big);osz=sizeof o;assert(!nvg_s3_blob_pack(u,big,st,0,o,&osz));
 assert(nvg_s3_blob_inner(o,osz,sc,sizeof sc,&n)&&n==131072);return 0;}
