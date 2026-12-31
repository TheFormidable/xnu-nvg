// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_link_symbol_record (native/link_bridge.c), escrita por Claude */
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
 mod(128,"a","a1"); img(128,B); mod(2,"b","b1");
 assert(!nvg_link_export(2,"f","",5)); assert(!nvg_link_export(128,"f","V",5)); assert(!nvg_link_export(128,"g","",5)); assert(!nvg_link_export(128,"f","",5));
 assert(nvg_link_symbol_record(0,"f",5,B)==22 && nvg_link_symbol_record(129,"f",5,B)==22 && nvg_link_symbol_record(128,NULL,5,B)==22 && nvg_link_symbol_record(128,"f",5,0)==22);
 assert(nvg_link_symbol_record(128,"f",5,B+0x2000)==22); assert(nvg_link_symbol_record(128,"f",5,B+0x2000-23)==22);
 assert(nvg_link_symbol_record(128,"f",6,B)==22); assert(nvg_link_symbol_record(128,"h",5,B)==22);
 assert(nvg_link_symbol_record(128,"f",5,B+0x2000-24)==0);
 assert(symbols[3].elf_record==B+0x2000-24 && !symbols[0].elf_record && !symbols[1].elf_record && !symbols[2].elf_record);
 assert(nvg_link_symbol_record(128,"f",5,B)==22);
 nvg_link_freeze(); assert(nvg_link_symbol_record(128,"g",5,B)==22);
 nvg_link_reset(); assert(!nvg_link_defer(3,"d","d1",ld)); nvg_link_freeze(); img(3,B); assert(!nvg_link_export(3,"f","",5));
 assert(nvg_link_symbol_record(3,"f",5,B)==0);
 return 0;}
