// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_alloc_set_pool (metal/core/nvg_exec.c), escrita por Claude */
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
int main(void){struct F f={0};struct nvg_allocator*a=nvg_allocator_create(A,R,&f);struct nvg_allocation x[3],w[3];
 nvg_alloc_set_pool(a,3);assert(a->pool_max==3&&f.nrel==0);
 for(int i=0;i<3;i++)assert(!nvg_alloc(a,i+1,100,4,&x[i])&&!nvg_alloc(a,9,40*MiB,4,&w[i]));
 for(int i=0;i<3;i++){nvg_free(a,&x[i]);nvg_free(a,&w[i]);}
 assert(a->pooled==3&&a->nkept==3&&f.nrel==0);
 nvg_alloc_set_pool(a,2);assert(a->pool_max==2&&a->nkept==3&&a->pooled==2&&f.nrel==1&&f.rel[0]==x[0].memory);
 f.nrel=0;nvg_alloc_set_pool(a,1);assert(a->nkept==1&&a->kept_bytes==40*MiB&&a->pooled==1&&f.nrel==3&&f.rel[0]==w[0].memory&&f.rel[1]==w[1].memory);
 f.nrel=0;nvg_alloc_set_pool(a,0);assert(a->nkept==0&&a->pooled==0&&a->pooled_bytes==0&&f.nrel==2&&a->pool_max==0);
 nvg_allocator_destroy(a);
 struct F g={0};a=nvg_allocator_create(A,R,&g);nvg_alloc_set_pool(a,1);
 assert(!nvg_alloc(a,1,64*MiB,4,&x[0]));nvg_free(a,&x[0]);nvg_alloc_set_pool(a,1);assert(a->nkept==1&&g.nrel==0);
 nvg_allocator_destroy(a);return 0;}
