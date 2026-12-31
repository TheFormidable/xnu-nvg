// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de hz_add (metal/core/nvg_exec.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_exec.c"

#include <unistd.h>
#include <sys/mman.h>
/* calloc con página de guarda al final: un desborde de 1 revienta */
void *calloc(size_t n,size_t s){ size_t len=n*s, pg=sysconf(_SC_PAGESIZE), m=(len+pg-1)/pg*pg; if(!m) m=pg;
 char *p=mmap(0,m+pg,PROT_READ|PROT_WRITE,MAP_ANON|MAP_PRIVATE,-1,0); assert(p!=MAP_FAILED); assert(!mprotect(p+m,pg,PROT_NONE)); return p+m-len; }
void free(void *p){}
int main(void){ struct nvg_hz *h=nvg_hz_create();
 assert(hz_add(h,0,0,0,0)==-1); assert(hz_add(h,HZ_TOMB,0,0,0)==-1); assert(h->used==0);
 assert(hz_add(h,10,3,4,7)==0); assert(hz_add(h,10,0,0,0)==-1); assert(h->used==1);
 struct hz_res *r=hz_find(h,10); assert(r && r->mips==3 && r->layers==4); for(int i=0;i<12;i++) assert(r->sub[i].layout==7 && !r->sub[i].wrote);
 assert(hz_add(h,11,0,0,5)==0); r=hz_find(h,11); assert(r && !r->mips && r->sub[0].layout==5);
 size_t u=h->used; nvg_hz_remove(h,11); assert(hz_add(h,11,0,0,0)==0); assert(h->used==u);
 for(nvg_rid i=100;h->used<48;i++) assert(hz_add(h,i,0,0,0)==0);
 assert(h->cap==64); assert(hz_add(h,5000,0,0,0)==0); assert(h->cap==128); assert(h->used==49); assert(hz_find(h,10) && hz_find(h,5000));
 h=nvg_hz_create(); for(nvg_rid i=100;i<147;i++) assert(hz_add(h,i,0,0,0)==0); assert(hz_add(h,900,0,0,0)==0); assert(h->cap==64 && h->used==48);
 /* con la tabla casi llena de colisiones sigue habiendo un hueco */
 h=nvg_hz_create(); for(nvg_rid i=2;i<2000;i++) assert(hz_add(h,i,1,1,3)==0); for(nvg_rid i=2;i<2000;i++) assert(hz_find(h,i)); }
