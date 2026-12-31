// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_link_late_path (native/link_bridge.c), escrita por Claude */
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
 assert(!nvg_link_defer(128,"liba.so","liba.so.1",ld)); mod(2,"libb.so","libb.so.1");
 assert(nvg_link_late_path(128,"/x/liba.so")==22);
 nvg_link_freeze();
 assert(nvg_link_late_path(128,"/x/liba.so")==22);
 img(128,B); assert(!nvg_link_dynamic(128,B+0x100));
 assert(nvg_link_late_path(0,"/x/liba.so")==22 && nvg_link_late_path(129,"/x/liba.so")==22);
 assert(nvg_link_late_path(128,NULL)==22 && nvg_link_late_path(128,"x/liba.so")==22 && nvg_link_late_path(128,"/x/libb.so")==22);
 assert(nvg_link_late_path(2,"/x/libb.so")==22);
 static char p[5000]; p[0]='/'; memset(p+1,'a',4096); strcpy(p+4096-8,"/liba.so"); assert(strlen(p)==4096);
 assert(nvg_link_late_path(128,p)==22); assert(!modules[128].path[0]);
 memmove(p+1,p+2,strlen(p+2)+1); assert(strlen(p)==4095);
 assert(nvg_link_late_path(128,p)==0); assert(!strcmp(modules[128].path,p) && modules[128].map.name==modules[128].path);
 assert(nvg_link_late_path(128,"/x/liba.so")==22);
 modules[1]=modules[128]; modules[1].path[0]=0; assert(nvg_link_late_path(1,"/x/liba.so")==0);
 return 0;}
