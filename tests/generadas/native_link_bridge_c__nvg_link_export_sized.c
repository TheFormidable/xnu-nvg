// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_link_export_sized (native/link_bridge.c), escrita por Claude */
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
 mod(1,"a","a1"); mod(128,"b","b1"); assert(!nvg_link_defer(3,"d","d1",ld));
 assert(nvg_link_export_sized(0,"f","",1,0)==22 && nvg_link_export_sized(129,"f","",1,0)==22);
 assert(nvg_link_export_sized(1,"","",1,0)==22 && nvg_link_export_sized(1,NULL,"",1,0)==22 && nvg_link_export_sized(1,"f",NULL,1,0)==22 && nvg_link_export_sized(1,"f","",0,0)==22);
 static char v[300]; memset(v,'v',256); assert(nvg_link_export_sized(1,"f",v,1,0)==22); v[255]=0; assert(nvg_link_export_sized(1,"f",v,1,0)==0);
 assert(nvg_link_export_sized(2,"f","",1,0)==22);
 assert(nvg_link_export_sized(1,"f","",5,7)==0); assert(symbols[1].id==1 && symbols[1].address==5 && symbols[1].size==7 && !strcmp(symbols[1].name,"f") && count==2);
 assert(nvg_link_export_sized(1,"f","",6,0)==17); assert(nvg_link_export_sized(1,"f","V",6,0)==0); assert(nvg_link_export_sized(128,"f","",6,0)==0);
 assert(nvg_link_export_sized(1,"g","",6,0)==0);
 nvg_link_freeze(); assert(nvg_link_export_sized(1,"h","",6,0)==22); assert(nvg_link_export_sized(3,"h","",6,0)==0);
 count=SYMBOLS-1; assert(nvg_link_export_sized(3,"i","",6,0)==0); assert(count==SYMBOLS); assert(nvg_link_export_sized(3,"j","",6,0)==12);
 return 0;}
