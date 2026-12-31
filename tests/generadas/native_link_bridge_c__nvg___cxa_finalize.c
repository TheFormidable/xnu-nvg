// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg___cxa_finalize (native/link_bridge.c), escrita por Claude */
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
static int ord[16],n;
static void f(void*a){ord[n++]=(int)(intptr_t)a;}
static void nest(void*a){f(a); nvg___cxa_atexit(f,(void*)9,0);}
int main(void){
 int d1,d2; nvg___cxa_finalize(0); assert(!n);
 nvg___cxa_atexit(f,(void*)1,&d1); nvg___cxa_atexit(f,(void*)2,&d2); nvg___cxa_atexit(f,(void*)3,&d1);
 nvg___cxa_finalize(&d1); assert(n==2 && ord[0]==3 && ord[1]==1);
 nvg___cxa_finalize(&d1); assert(n==2);
 nvg___cxa_atexit(nest,(void*)4,0); n=0; nvg___cxa_finalize(0); assert(n==3 && ord[0]==4 && ord[1]==9 && ord[2]==2);
 nvg___cxa_finalize(0); assert(n==3);
 return 0;}
