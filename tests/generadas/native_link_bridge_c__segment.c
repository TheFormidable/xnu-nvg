// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de segment (native/link_bridge.c), escrita por Claude */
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
 struct nvg_phdr p[3]={{2,0,0,0,0,0,0x3000,0},{1,0,0,0x10,0,0,0x100,0},{1,0,0,0x1000,0,0,0x2000,0}};
 struct module m; memset(&m,0,sizeof m); m.base=B; m.span=0x2000; m.phnum=3;
 assert(!segment(&m,B+0x10)); m.phdr=p;
 assert(segment(&m,B+0x10)==&p[1]); assert(segment(&m,B+0x10f)==&p[1]); assert(!segment(&m,B+0x110)); assert(!segment(&m,B+0xf));
 assert(segment(&m,B+0x1000)==&p[2]); assert(segment(&m,B+0x1fff)==&p[2]); assert(!segment(&m,B+0x2000)); assert(!segment(&m,B+0x2001));
 assert(!segment(&m,B-1)); p[1].vaddr=0; assert(segment(&m,B)==&p[1]);
 m.phnum=1; assert(!segment(&m,B+0x20));
 return 0;}
