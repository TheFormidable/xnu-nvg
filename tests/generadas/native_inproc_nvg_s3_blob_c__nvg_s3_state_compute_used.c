// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_s3_state_compute_used (native/inproc/nvg_s3_blob.c), escrita por Claude */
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
int main(void){ uint8_t s[ST],e[ST];
 for(int m=0;m<64;m++) for(int tg=0;tg<=512;tg+=512) for(int b16=0;b16<=3;b16+=3){
  struct nvg_s3_use us={0}; us.table=m&1; us.bank3=m>>1&1; us.bank4=m>>2&1; us.bank0=m>>3&1; us.global=m>>4&1; us.bank0_16=b16;
  nvg_s3_state_compute(e,1,2,3); W(0x30,m&7); W(0x34,(m&8)?0x10000:0); W(0x50,0x100); if(b16){W(0x64,2);W(0x68,b16);} W(0x2dc,(m&16)?5:2); W(0x44,tg); if(tg){W(0x54,0x1000000);W(0x58,0x100);}
  nvg_s3_state_compute_used(s,1,2,3,tg,&us); same(s,e); } return 0; }
