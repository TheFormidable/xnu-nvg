// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_link_publish (native/link_bridge.c), escrita por Claude */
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
 mod(1,"a","a1"); img(1,B); assert(!nvg_link_dynamic(1,B+0x100));
 mod(2,"b","b1"); img(2,B+0x10000); assert(!nvg_link_dynamic(2,B+0x10100));
 assert(!nvg_link_defer(128,"d","d1",ld)); assert(!nvg_link_defer(3,"e","e1",ld)); assert(!nvg_link_defer(4,"f","f1",ld));
 assert(nvg_link_publish(128)==22);
 nvg_link_freeze();
 assert(nvg_link_publish(0)==22 && nvg_link_publish(129)==22 && nvg_link_publish(1)==22);
 assert(nvg_link_publish(128)==22); img(128,B+0x20000); assert(nvg_link_publish(128)==22); assert(!nvg_link_dynamic(128,B+0x20100));
 assert(nvg_link_publish(128)==0 && modules[128].deferred==D_PUBLISHED);
 assert(modules[2].map.next==&modules[128].map && modules[128].map.prev==&modules[2].map && !modules[128].map.next && modules[1].map.next==&modules[2].map);
 assert(nvg_link_publish(128)==22);
 img(3,B+0x30000); assert(!nvg_link_dynamic(3,B+0x30100)); assert(nvg_link_publish(3)==0);
 assert(modules[3].map.prev==&modules[128].map && modules[128].map.next==&modules[3].map && !modules[3].map.next);
 nvg_link_reset(); assert(!nvg_link_defer(3,"e","e1",ld)); nvg_link_freeze(); img(3,B); assert(!nvg_link_dynamic(3,B+0x100)); assert(!nvg_link_publish(3)); assert(!modules[3].map.prev && !modules[3].map.next);
 return 0;}
