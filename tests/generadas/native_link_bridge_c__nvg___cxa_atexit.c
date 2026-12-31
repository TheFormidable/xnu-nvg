// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg___cxa_atexit (native/link_bridge.c), escrita por Claude */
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
static void f(void*a){}
int main(void){
 int x,y; assert(nvg___cxa_atexit(NULL,&x,&y)==-1 && used==0);
 assert(nvg___cxa_atexit(f,&x,&y)==0 && used==1 && dtors[0].fn==f && dtors[0].arg==&x && dtors[0].dso==&y);
 while(used<DTORS) assert(nvg___cxa_atexit(f,0,0)==0);
 assert(nvg___cxa_atexit(f,0,0)==-1 && used==DTORS); assert(nvg___cxa_atexit(f,0,0)==-1);
 return 0;}
