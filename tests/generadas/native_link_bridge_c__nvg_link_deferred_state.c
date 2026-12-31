// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_link_deferred_state (native/link_bridge.c), escrita por Claude */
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
 assert(nvg_link_deferred_state(1)==0); assert(!nvg_link_defer(1,"a","a1",ld)); assert(!nvg_link_defer(128,"b","b1",ld));
 assert(nvg_link_deferred_state(1)==1 && nvg_link_deferred_state(128)==1);
 modules[128].deferred=D_REFUSED; assert(nvg_link_deferred_state(128)==3);
 modules[0].deferred=2; assert(nvg_link_deferred_state(0)==0 && nvg_link_deferred_state(129)==0);
 return 0;}
