// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_link_image (native/link_bridge.c), escrita por Claude */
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
static int try(unsigned id,uint64_t va,uint64_t fs,uint64_t ms){struct nvg_phdr p={1,0,0,va,0,fs,ms,0};return nvg_link_image(id,B,0x3000,&p,1);}
int main(void){
 mod(1,"a","a1"); mod(2,"b","b1"); mod(128,"c","c1"); assert(!nvg_link_defer(3,"d","d1",ld));
 assert(nvg_link_image(0,B,0x3000,PH,2)==22 && nvg_link_image(129,B,0x3000,PH,2)==22);
 assert(nvg_link_image(1,0,0x3000,PH,2)==22 && nvg_link_image(1,B,0,PH,2)==22);
 assert(nvg_link_image(1,B,2048ull*1024*1024+1,PH,2)==22);
 assert(nvg_link_image(1,UINTPTR_MAX-0x1000,0x3000,PH,2)==22);
 assert(nvg_link_image(1,B,0x3000,NULL,2)==22 && nvg_link_image(1,B,0x3000,PH,0)==22);
 static struct nvg_phdr many[1025]; for(int i=0;i<1025;i++)many[i]=PH[0];
 assert(nvg_link_image(1,B,0x3000,many,1025)==22);
 assert(try(1,0,2,1)==22); assert(try(1,0x3001,0,0)==22); assert(try(1,0x2000,0,0x1001)==22); assert(try(1,0,0,0)==22);
 assert(nvg_link_image(1,B,0x3000,&PH[1],1)==22);
 assert(try(4,0,0,1)==16);
 assert(try(1,0x2000,0x1000,0x1000)==0); assert(try(1,0,0,1)==16);
 assert(modules[1].base==B && modules[1].span==0x3000 && modules[1].phnum==1 && modules[1].phdr->vaddr==0x2000);
 assert(nvg_link_image(2,B+0x2fff,0x3000,PH,2)==17); assert(nvg_link_image(2,B-0x2fff,0x3000,PH,2)==17);
 assert(nvg_link_image(2,B+0x3000,0x3000,PH,2)==0); assert(nvg_link_image(128,B-0x3000,0x3000,many,1024)==0);
 nvg_link_reset(); mod(1,"a","a1"); assert(!nvg_link_image(1,B,2048ull*1024*1024,PH,2));
 nvg_link_reset(); mod(1,"a","a1"); assert(!nvg_link_defer(3,"d","d1",ld)); nvg_link_freeze();
 assert(nvg_link_image(1,B,0x3000,PH,2)==16); assert(nvg_link_image(3,B,0x3000,PH,2)==0);
 return 0;}
