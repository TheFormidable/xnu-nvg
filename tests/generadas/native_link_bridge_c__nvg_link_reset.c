// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_link_reset (native/link_bridge.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/link_bridge.c"

#define B 0x10000000ul
static struct nvg_phdr PH[2]={{1,0,0,0,0,0x1000,0x2000,0},{2,0,0,0x100,0,0x20,0x20,0}};
static void mod(unsigned id,const char*n,const char*so){assert(!nvg_link_register(id,n,so));}
static void img(unsigned id,uintptr_t b){assert(!nvg_link_image(id,b,0x3000,PH,2));}
static int ok_loader(unsigned id){img(id,B+0x100000*id);assert(!nvg_link_dynamic(id,B+0x100000*id+0x100));return nvg_link_publish(id);}
#include <malloc/malloc.h>
int main(void){
 static struct nvg_phdr many[1024]; for(int i=0;i<1024;i++)many[i]=PH[0];
 unsigned ids[3]={1,2,128}; const char*nm[3]={"a","b","c"}; void*p[3];
 for(int i=0;i<3;i++){mod(ids[i],nm[i],nm[i]); assert(!nvg_link_image(ids[i],B+0x10000*i,0x3000,many,1024)); p[i]=modules[ids[i]].phdr; assert(malloc_size(p[i]));}
 nvg_link_enable_worker_scope(); nvg_link_freeze(); nvg_link_set_error("x");
 nvg_link_reset();
 for(int i=0;i<3;i++) assert(!malloc_size(p[i]));
 assert(!count && !frozen && !worker_scope && !error[0] && !modules[128].name[0]);
 return 0;}
