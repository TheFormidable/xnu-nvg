// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de hz_grow (metal/core/nvg_exec.c), escrita por Claude */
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
static void run(int live,int dead,size_t want){ struct nvg_hz *h=nvg_hz_create();
 size_t cap=h->cap; assert(cap==64);
 for(int i=0;i<live+dead;i++){ nvg_rid r=i<live?1000+i:HZ_TOMB; size_t j=i<live?hz_hash(r,cap):(size_t)0; while(h->tab[j].rid) j=(j+1)&(cap-1); h->tab[j].rid=r; h->tab[j].mips=i; h->tab[j].layers=2; h->tab[j].sub=NULL; h->used++; }
 assert(hz_grow(h)==0); assert(h->cap==want); assert(h->used==(size_t)live);
 size_t c=0; for(size_t i=0;i<h->cap;i++){ assert(h->tab[i].rid!=HZ_TOMB); if(h->tab[i].rid) c++; } assert(c==(size_t)live);
 for(int i=0;i<live;i++){ struct hz_res *r=hz_find(h,1000+i); assert(r && r->mips==(uint32_t)i && r->layers==2); } }
int main(void){ run(0,40,64); run(10,30,64); run(31,10,64); run(32,0,128); run(48,0,128); run(1,0,64); run(64,0,128); }
