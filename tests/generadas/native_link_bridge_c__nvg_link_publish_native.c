// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_link_publish_native (native/link_bridge.c), escrita por Claude */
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
int main(void){
 mod(1,"a","a1"); assert(!nvg_link_export(1,"f","",5));
 assert(!nvg_link_defer(128,"d","d1",ld)); assert(!nvg_link_defer(3,"e","e1",ld)); assert(!nvg_link_defer(4,"g","g1",ld));
 assert(!nvg_link_export(128,"f","",5)); assert(!nvg_link_export(4,"f","",5));
 assert(nvg_link_publish_native(128)==22);
 nvg_link_freeze();
 assert(nvg_link_publish_native(0)==22 && nvg_link_publish_native(129)==22 && nvg_link_publish_native(1)==22 && nvg_link_publish_native(3)==22);
 img(4,B); assert(nvg_link_publish_native(4)==22);
 assert(nvg_link_publish_native(128)==0 && modules[128].deferred==D_PUBLISHED);
 assert(nvg_link_publish_native(128)==22);
 modules[1]=modules[4]; modules[1].phdr=NULL; modules[1].map.dynamic=(void*)1; assert(nvg_link_publish_native(1)==22); modules[1].map.dynamic=NULL; assert(nvg_link_publish_native(1)==0);
 return 0;}
