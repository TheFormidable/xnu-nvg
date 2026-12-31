// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_link_dynamic (native/link_bridge.c), escrita por Claude */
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
static int ld(unsigned i){return 0;}
static struct nvg_phdr P[2];
static void set(unsigned id,uint64_t va,uint64_t fs){nvg_link_reset();mod(id,"a","a1");P[0]=PH[0];P[1]=PH[1];P[1].vaddr=va;P[1].filesz=fs;assert(!nvg_link_image(id,B,0x3000,P,2));}
int main(void){
 set(128,0x100,16);
 assert(nvg_link_dynamic(0,B+0x100)==22 && nvg_link_dynamic(129,B+0x100)==22 && nvg_link_dynamic(128,0)==22);
 assert(nvg_link_dynamic(128,B+0x108)==22); assert(nvg_link_dynamic(128,B+0x3000)==22);
 assert(nvg_link_dynamic(128,B+0x100)==0);
 struct nvg_link_map *m=&modules[128].map; assert(m->addr==B && m->name==modules[128].name && m->dynamic==(void*)(B+0x100) && !m->next && !m->prev);
 assert(nvg_link_dynamic(128,B+0x100)==22);
 set(1,0x100,15); assert(nvg_link_dynamic(1,B+0x100)==22);
 set(1,0x1ff0,16); assert(nvg_link_dynamic(1,B+0x1ff0)==0);
 set(1,0x1ff1,16); assert(nvg_link_dynamic(1,B+0x1ff1)==22);
 set(1,0x100,16); P[1].type=3; modules[1].phdr[1].type=3; assert(nvg_link_dynamic(1,B+0x100)==22);
 set(1,0x100,16); nvg_link_freeze(); assert(nvg_link_dynamic(1,B+0x100)==22);
 nvg_link_reset(); assert(!nvg_link_defer(3,"d","d1",ld)); nvg_link_freeze(); img(3,B); assert(nvg_link_dynamic(3,B+0x100)==0);
 return 0;}
