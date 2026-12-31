// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_link_fd_resolver (native/link_bridge.c), escrita por Claude */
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
static int f1(int a,char*b,size_t c){return 0;} static int f2(int a,char*b,size_t c){return 1;}
int main(void){
 assert(nvg_link_fd_resolver(NULL)==16 && !fd_resolver);
 assert(nvg_link_fd_resolver(f1)==0 && fd_resolver==f1); assert(nvg_link_fd_resolver(f1)==0);
 assert(nvg_link_fd_resolver(f2)==16 && fd_resolver==f1);
 nvg_link_reset(); nvg_link_freeze(); assert(nvg_link_fd_resolver(f1)==16 && !fd_resolver);
 return 0;}
