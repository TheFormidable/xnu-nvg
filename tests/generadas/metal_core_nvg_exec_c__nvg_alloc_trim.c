// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_alloc_trim (metal/core/nvg_exec.c), escrita por Claude */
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
int main(void){struct F f={0};struct nvg_allocator*a=nvg_allocator_create(A,R,&f);struct nvg_allocation x,y,z,w;
 assert(nvg_alloc_trim(a)==0&&f.nrel==0);
 nvg_alloc_set_pool(a,4);
 assert(!nvg_alloc(a,1,100,4,&x)&&!nvg_alloc(a,2,100,4,&y)&&!nvg_alloc(a,3,100,4,&z)&&!nvg_alloc(a,4,5*MiB,4,&w));
 struct nvg_allocation v;assert(!nvg_alloc(a,4,6*MiB,4,&v));
 nvg_free(a,&x);nvg_free(a,&y);nvg_free(a,&w);nvg_free(a,&v);
 assert(f.nrel==0);
 assert(nvg_alloc_trim(a)==4&&f.nrel==4&&a->nkept==0&&a->kept_bytes==0&&a->pooled==0&&a->pooled_bytes==0);
 assert(ST(a).blocks==1&&a->pool_max==4);
 assert(nvg_alloc_trim(a)==0);
 nvg_allocator_destroy(a);return 0;}
