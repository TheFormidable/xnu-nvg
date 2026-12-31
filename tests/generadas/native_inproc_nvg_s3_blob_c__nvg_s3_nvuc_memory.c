// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_s3_nvuc_memory (native/inproc/nvg_s3_blob.c), escrita por Claude */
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
static void ins(int i,uint32_t a,uint32_t b,uint32_t c,uint32_t d){ uint8_t *p=u+64+16*i; w32(p,a); w32(p+4,b); w32(p+8,c); w32(p+12,d); }
static struct nvg_s3_mem m;
static void one(uint32_t a,uint32_t b,uint32_t c){ uint32_t k=1; mk(5,1,&k); for(int i=0;i<4;i++) ins(i,0x321,0,0,0); ins(3,a,b,c,0); assert(!nvg_s3_nvuc_memory(u,ul,&m)); }
int main(void){ memset(&m,9,sizeof m); assert(nvg_s3_nvuc_memory(u,3,&m)==NVG_S3_BAD_NVUC); assert(!m.global_load&&!m.unknown_op);
 one(0x381,0,0); assert(m.global_load&&!m.global_store&&!m.surface_load&&!m.generic&&!m.unknown_op);
 one(0x386,0,0); assert(m.global_store&&m.store_not_ticket&&!m.global_load); one(0x3a8,0,0); assert(m.global_store&&!m.store_not_ticket); one(0x9a8,0,0); assert(m.global_store&&!m.store_not_ticket); one(0x98e,0,0); assert(m.global_store&&!m.store_not_ticket);
 one(0x998,0,0); assert(m.surface_load&&!m.surface_store); one(0x99c,0,0); assert(m.surface_store&&!m.surface_load&&!m.global_store);
 one(0x980,0,0); assert(m.generic&&!m.generic_store&&!m.global_load); one(0x385,0,0); assert(m.generic&&m.generic_store); one(0x985,0,0); assert(m.generic&&m.generic_store);
 one(0xff0002f8u&0|0xff000321u,0x2f8<<8,0); assert(m.instance_id&&!m.flat_input&&!m.global_load); one(0x01000321u,0x2f8<<8,0); assert(!m.instance_id); one(0xff000321u,0x2fc<<8,0); assert(!m.instance_id); one(0xff000322u,0x2f8<<8,0); assert(!m.instance_id);
 one(0x326,0,4<<12); assert(m.flat_input&&!m.instance_id); one(0x326,0,0); assert(!m.flat_input); one(0x321,0,4<<12); assert(!m.flat_input);
 one(0x001,7,8); assert(m.unknown_op==1&&m.global_load&&m.unknown_words[0]==1&&m.unknown_words[1]==7&&m.unknown_words[2]==8&&!m.unknown_words[3]);
 one(0xfff,0,0); assert(m.unknown_op==0xfff&&m.global_load);
 uint32_t k=1; mk(5,1,&k); for(int i=0;i<4;i++) ins(i,0x321,0,0,0); ins(0,0x001,5,0,0); ins(1,0x002,6,0,0); assert(!nvg_s3_nvuc_memory(u,ul,&m)); assert(m.unknown_op==1&&m.unknown_words[1]==5);
 mk(5,1,&k); for(int i=0;i<4;i++) ins(i,0x321,0,0,0); ins(3,0x381,0,0,0); w32(u+32+4,63); assert(!nvg_s3_nvuc_memory(u,ul,&m)&&!m.global_load);
 k=3; mk(5,1,&k); ins(0,0x381,0,0,0); assert(!nvg_s3_nvuc_memory(u,ul,&m)&&!m.global_load);
 k=1; mk(5,1,&k); ins(0,0x381,0,0,0); w64(u+40,0); assert(!nvg_s3_nvuc_memory(u,ul,&m)&&!m.global_load); { uint32_t two[]={3,1}; mk(5,2,two); w32(u+160,0x381); assert(!nvg_s3_nvuc_memory(u,ul,&m)&&m.global_load);
  w64(u+40,0x10000060); w64(u+72,0x100000a0); assert(!nvg_s3_nvuc_memory(u,ul,&m)&&m.global_load&&!m.unknown_op); }
 { uint32_t two[]={1,1}; mk(5,2,two); for(int i=0;i<4;i++){ w32(u+96+16*i,0x321); w32(u+160+16*i,0x386); } u[8]=1; w64(u+40,64); assert(!nvg_s3_nvuc_memory(u,ul,&m)&&!m.global_store); }
 return 0; }
