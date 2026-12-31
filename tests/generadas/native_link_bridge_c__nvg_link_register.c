// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_link_register (native/link_bridge.c), escrita por Claude */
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
 assert(nvg_link_register(0,"a","b")==22 && nvg_link_register(129,"a","b")==22);
 assert(nvg_link_register(1,"a/x","b")==22 && nvg_link_register(1,"a","b/x")==22 && nvg_link_register(1,"","b")==22 && nvg_link_register(1,NULL,"b")==22);
 assert(nvg_link_register(1,"a","b")==0 && !strcmp(modules[1].name,"a") && !strcmp(modules[1].soname,"b"));
 assert(nvg_link_register(1,"c","d")==16);
 assert(nvg_link_register(2,"a","z")==17); assert(nvg_link_register(2,"z","a")==17);
 assert(nvg_link_register(2,"b","z")==17); assert(nvg_link_register(2,"z","b")==17);
 assert(nvg_link_register(128,"e","f")==0); assert(nvg_link_register(2,"e","q")==17);
 assert(nvg_link_register(2,"g","g")==0);
 nvg_link_freeze(); assert(nvg_link_register(3,"h","h")==16 && !modules[3].name[0]);
 return 0;}
