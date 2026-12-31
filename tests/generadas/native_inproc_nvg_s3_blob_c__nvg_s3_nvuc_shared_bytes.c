// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_s3_nvuc_shared_bytes (native/inproc/nvg_s3_blob.c), escrita por Claude */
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
int main(void){ uint32_t a[]={60,1,60,3}; mk(5,4,a); w32(u+32+20,100); w32(u+32+32+20,9999); w32(u+32+64+20,300); w32(u+32+96+20,8888); assert(nvg_s3_nvuc_shared_bytes(u,ul)==300);
 w32(u+32+20,400); assert(nvg_s3_nvuc_shared_bytes(u,ul)==400); assert(!nvg_s3_nvuc_shared_bytes(u,8)); u[0x10]=2; assert(!nvg_s3_nvuc_shared_bytes(u,ul)); u[0x10]=5; u[0x12]=3; assert(!nvg_s3_nvuc_shared_bytes(u,ul));
 uint32_t b=1; mk(5,1,&b); w32(u+52,77); assert(!nvg_s3_nvuc_shared_bytes(u,ul)); return 0; }
