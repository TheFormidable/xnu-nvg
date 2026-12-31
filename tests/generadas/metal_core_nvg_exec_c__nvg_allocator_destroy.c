// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_allocator_destroy (metal/core/nvg_exec.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_exec.c"

#include <assert.h>
struct F{int fail_n,rc,calls,nrel;uint64_t next,last_size,rel[64];uint32_t rtype[64],atype;};
static int A(void*c,uint32_t t,uint64_t sz,uint64_t*h){struct F*f=c;f->calls++;f->atype=t;f->last_size=sz;if(f->fail_n){f->fail_n--;return f->rc;}*h=++f->next;return 0;}
static void R(void*c,uint32_t t,uint64_t h){struct F*f=c;f->rtype[f->nrel]=t;f->rel[f->nrel++]=h;}
#define MiB (1ull<<20)
#define ST(a) nvg_alloc_stats(a)
int main(void){struct F f={0};
 assert(nvg_allocator_destroy(0)==0);
 struct nvg_allocator*a=nvg_allocator_create(A,R,&f);nvg_alloc_set_pool(a,4);
 struct nvg_allocation x,y,k,l;
 assert(!nvg_alloc(a,1,1000,16,&x)&&!nvg_alloc(a,2,1000,16,&y)&&!nvg_alloc(a,4,8*MiB,16,&k)&&!nvg_alloc(a,5,8*MiB,16,&l));
 nvg_free(a,&k);nvg_free(a,&l);
 assert(nvg_allocator_destroy(a)==2);
 assert(f.nrel==4&&f.rel[0]==k.memory&&f.rtype[0]==4&&f.rel[1]==l.memory&&f.rtype[1]==5&&f.rel[2]==x.memory&&f.rtype[2]==1&&f.rel[3]==y.memory&&f.rtype[3]==2);
 return 0;}
