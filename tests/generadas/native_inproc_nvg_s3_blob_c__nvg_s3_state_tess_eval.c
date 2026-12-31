// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_s3_state_tess_eval (native/inproc/nvg_s3_blob.c), escrita por Claude */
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
int main(void){ uint8_t s[ST],e[ST]; uint32_t D[]={4,7,0x8e7a},S[]={0x202,0x8e7b,0x8e7c};
 for(int d=0;d<3;d++) for(int p=0;p<3;p++) for(int c=0;c<2;c++) for(int pm=0;pm<2;pm++) for(int g=0;g<3;g++){ struct nvg_s3_tess t={d,p,c,pm};
  nvg_s3_state_graphics(e); if(g)W(0x2dc,g==2?8:5); W(4,D[d]); W(8,S[p]); W(12,c?0x901:0x900); if(pm)W(16,1); assert(nvg_s3_state_tess_eval(s,&t,g)==0); same(s,e); }
 struct nvg_s3_tess bad[]={{-1,0},{3,0},{0,-1},{0,3}}; for(int i=0;i<4;i++){ nvg_s3_state_graphics(e); memset(s,9,ST); assert(nvg_s3_state_tess_eval(s,&bad[i],0)==-1); same(s,e); } return 0; }
