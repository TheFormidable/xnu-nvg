// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_dladdr1 (native/link_bridge.c), escrita por Claude */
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
 mod(1,"a","a1"); img(1,B); assert(!nvg_link_dynamic(1,B+0x100)); assert(!nvg_link_export(1,"f","",B+0x200)); assert(!nvg_link_symbol_record(1,"f",B+0x200,B+0x40));
 nvg_link_freeze();
 struct nvg_dl_info o; void *e=NULL;
 assert(nvg_dladdr1((void*)(B+0x200),&o,&e,0)==0); assert(nvg_dladdr1((void*)(B+0x200),&o,&e,3)==0); assert(!e);
 assert(nvg_dladdr1((void*)(B+0x200),&o,&e,1)==1 && e==(void*)(B+0x40) && !strcmp(o.sname,"f") && o.saddr==(void*)(B+0x200) && o.fbase==(void*)B);
 assert(nvg_dladdr1((void*)(B+0x200),&o,&e,2)==1 && e==&modules[1].map);
 assert(nvg_dladdr1((void*)1,&o,&e,1)==0); assert(nvg_dladdr1((void*)(B+0x200),NULL,&e,1)==0); assert(nvg_dladdr1((void*)(B+0x200),&o,NULL,1)==0);
 nvg_link_trace_enable(); assert(nvg_dladdr1((void*)(B+0x200),&o,&e,2)==1);
 return 0;}
