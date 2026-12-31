// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_dlclose (native/link_bridge.c), escrita por Claude */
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
int main(void){
 nvg_link_enable_worker_scope(); mod(1,"a","a1"); mod(128,"b","b1"); nvg_link_freeze();
 void*a=nvg_dlopen("a",2); nvg_dlopen("a",2); void*b=nvg_dlopen("b",2); void*m=nvg_dlopen(NULL,2); nvg_dlopen(NULL,2);
 assert(nvg_dlclose(a)==0 && modules[1].refs==1); assert(!nvg_dlerror());
 assert(nvg_dlclose(a)==0 && modules[1].refs==0); assert(nvg_dlclose(a)==-1 && modules[1].refs==0 && nvg_dlerror());
 assert(nvg_dlclose(b)==0 && !modules[128].refs);
 assert(nvg_dlclose(m)==0 && main_refs==1); assert(nvg_dlclose(m)==0 && main_refs==0); assert(nvg_dlclose(m)==-1 && main_refs==0);
 assert(nvg_dlclose(NULL)==-1); assert(nvg_dlclose((void*)1)==-1);
 return 0;}
