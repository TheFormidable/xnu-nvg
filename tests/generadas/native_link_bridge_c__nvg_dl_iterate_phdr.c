// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_dl_iterate_phdr (native/link_bridge.c), escrita por Claude */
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
static int n,stop; static struct nvg_phdr_info got[200];
static int cb(struct nvg_phdr_info *i,size_t s,void *a){assert(s==32 && a==&n); got[n++]=*i; return n==stop?7:0;}
static int ld(unsigned i){return 0;}
int main(void){
 assert(nvg_dl_iterate_phdr(NULL,NULL)==-1);
 mod(1,"a","a1"); img(1,B); mod(2,"noimg","n1"); mod(128,"c","c1"); img(128,B+0x10000);
 assert(!nvg_link_defer(3,"d","d1",ld));
 assert(nvg_dl_iterate_phdr(cb,&n)==0 && n==0);
 nvg_link_freeze(); img(3,B+0x20000);
 assert(nvg_dl_iterate_phdr(cb,&n)==0 && n==2);
 assert(got[0].addr==B && got[0].phdr==modules[1].phdr && got[0].phnum==2 && !strcmp(got[0].name,"a"));
 assert(got[1].addr==B+0x10000 && !strcmp(got[1].name,"c"));
 n=0; stop=1; assert(nvg_dl_iterate_phdr(cb,&n)==7 && n==1);
 return 0;}
