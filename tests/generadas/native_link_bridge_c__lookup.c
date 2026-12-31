// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de lookup (native/link_bridge.c), escrita por Claude */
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
static void no(void*h,const char*n,const char*v){assert(!lookup(h,n,v)); assert(nvg_dlerror());}
int main(void){
 mod(1,"a","a1"); mod(2,"b","b1"); assert(!nvg_link_defer(3,"c","c1",ld));
 assert(!nvg_link_export(1,"f","",5)); assert(!nvg_link_export(2,"f","",6)); assert(!nvg_link_export(1,"g","",7)); assert(!nvg_link_export(2,"g","",7));
 assert(!nvg_link_export(1,"v","V1",8)); assert(!nvg_link_export(3,"h","",9));
 nvg_link_freeze(); void*a=nvg_dlopen("a",2),*b=nvg_dlopen("b",2);
 assert(lookup(a,"f","")==(void*)5 && lookup(b,"f","")==(void*)6 && lookup(a,"v","V1")==(void*)8);
 assert(!nvg_dlerror());
 no(a,"v",""); no(a,"f","V1"); no(b,"v","V1"); no(a,"zz",""); no(a,"",""); no(a,NULL,""); no((void*)1,"f",""); no(NULL,"f","");
 nvg_link_reset(); nvg_link_enable_worker_scope();
 mod(1,"a","a1"); mod(2,"b","b1"); assert(!nvg_link_defer(3,"c","c1",ld));
 assert(!nvg_link_export(1,"f","",5)); assert(!nvg_link_export(2,"f","",6)); assert(!nvg_link_export(1,"g","",7)); assert(!nvg_link_export(2,"g","",7)); assert(!nvg_link_export(3,"h","",9)); assert(!nvg_link_export(2,"only2","",11));
 nvg_link_freeze(); void*m=nvg_dlopen(NULL,2); a=nvg_dlopen("a",2);
 assert(lookup(a,"f","")==(void*)5); no(a,"only2",""); assert(lookup(m,"only2","")==(void*)11);
 no(m,"f",""); assert(strstr(returned,"ambiguous")); assert(lookup(m,"g","")==(void*)7); assert(lookup(NULL,"g","")==(void*)7); no(NULL,"h","");
 nvg_link_trace_enable(); assert(lookup(m,"g","")); no(m,"","");
 return 0;}
