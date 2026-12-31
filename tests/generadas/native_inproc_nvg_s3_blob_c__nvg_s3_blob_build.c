// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_s3_blob_build (native/inproc/nvg_s3_blob.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/inproc/nvg_s3_blob.c"

static uint8_t u[4096]; static size_t ul;
static void w32(uint8_t *p,uint32_t v){ memcpy(p,&v,4); } static void w64(uint8_t *p,uint64_t v){ memcpy(p,&v,8); } static uint32_t g32(const uint8_t *p){ uint32_t v; memcpy(&v,p,4); return v; }
/* cada sección: 64 bytes de datos tras los registros */
static void mk(int stage,int n,const uint32_t *kinds){ memset(u,0,sizeof u); memcpy(u,"NVuc",4); w32(u+4,1); u[8]=n; u[0x10]=stage; u[0x12]=4;
 ul=32+32*n+64*n; w32(u+0x18,ul); for(int i=0;i<n;i++){ uint8_t *r=u+32+32*i; w32(r,kinds[i]); w32(r+4,64); w64(r+8,32+32*n+64*i); } }
#define ST NVG_S3_STATE_SIZE
static void same(const uint8_t *a,uint8_t *e){ assert(!memcmp(a,e,ST)); }
#define W(o,v) w32(e+(o),v)
static uint8_t out[20000],s[20000],st[ST];
static const uint8_t *unpack(size_t sz){ size_t n; const uint8_t *in=nvg_s3_blob_inner(out,sz,s,sizeof s,&n); assert(in&&n==8+ul+ST+NVG_S3_PAD); return in+8+ul; }
int main(void){ uint32_t k=1; mk(5,1,&k); size_t sz=sizeof out; uint8_t e[ST];
 assert(!nvg_s3_blob_build(u,ul,0,4,5,6,321,out,&sz)); nvg_s3_state_compute(e,4,5,6); W(0x44,321); W(0x2d0,0); W(0x2d8,0); W(0x2e0,0); same(unpack(sz),e);
 for(int i=0;i<ST;i++) st[i]=i*7+1; memcpy(e,st,ST); W(0x38,4); W(0x3c,5); W(0x40,6); W(0x2d0,0); W(0x2d8,0); W(0x2e0,0);
 sz=sizeof out; assert(!nvg_s3_blob_build(u,ul,st,4,5,6,321,out,&sz)); same(unpack(sz),e);
 size_t need=0; assert(nvg_s3_blob_build(u,ul,0,1,1,1,0,0,&need)==NVG_S3_NO_SPACE&&need==sz);
 u[0x10]=2; assert(nvg_s3_blob_build(u,ul,0,1,1,1,0,out,&sz)==NVG_S3_UNSUPPORTED); k=999; mk(5,1,&k); sz=sizeof out; assert(nvg_s3_blob_build(u,ul,0,1,1,1,0,out,&sz)==NVG_S3_UNSUPPORTED); return 0; }
