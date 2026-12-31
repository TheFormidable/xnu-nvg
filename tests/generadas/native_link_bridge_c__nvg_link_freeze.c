// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_link_freeze (native/link_bridge.c), escrita por Claude */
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
 unsigned ids[]={1,2,5,128}; const char*nm[]={"a","b","c","d"};
 for(int i=0;i<4;i++){mod(ids[i],nm[i],nm[i]); img(ids[i],B+0x10000*i);}
 assert(!nvg_link_dynamic(1,B+0x100)); assert(!nvg_link_dynamic(5,B+0x20100)); assert(!nvg_link_dynamic(128,B+0x30100));
 assert(!nvg_link_defer(3,"e","e",ld)); img(3,B+0x90000); assert(!nvg_link_dynamic(3,B+0x90100));
 assert(!frozen); assert(nvg_link_freeze()==0 && frozen==1);
 struct nvg_link_map *a=&modules[1].map,*c=&modules[5].map,*d=&modules[128].map;
 assert(!a->prev && a->next==c && c->prev==a && c->next==d && d->prev==c && !d->next);
 assert(!modules[3].map.prev && !modules[3].map.next && !modules[2].map.prev);
 a->next=NULL; assert(nvg_link_freeze()==0 && !a->next && frozen==1);
 return 0;}
