// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_free (metal/core/nvg_exec.c), escrita por Claude */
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
int main(void){struct F f={0};struct nvg_allocator*a=nvg_allocator_create(A,R,&f);struct nvg_allocation x,y,z;
 assert(!nvg_alloc(a,1,1000,16,&x)&&!nvg_alloc(a,1,4096,16,&y));
 nvg_free(a,&x);assert(ST(a).allocations==1&&ST(a).used_bytes==4096&&f.nrel==0);
 assert(!nvg_alloc(a,1,1000,16,&z)&&z.offset==x.offset);nvg_free(a,&z);
 struct nvg_allocation bad=y;bad.block=5;nvg_free(a,&bad);bad.block=1;nvg_free(a,&bad);assert(ST(a).allocations==1);
 nvg_free(a,&y);assert(f.nrel==1&&f.rel[0]==y.memory&&f.rtype[0]==1&&ST(a).blocks==0&&ST(a).block_bytes==0&&ST(a).allocations==0&&ST(a).used_bytes==0);
 nvg_free(a,&y);assert(f.nrel==1&&ST(a).allocations==0);
 /* dedicated without pool */
 f.nrel=0;assert(!nvg_alloc(a,3,5*MiB,16,&x));nvg_free(a,&x);
 assert(f.nrel==1&&f.rel[0]==x.memory&&f.rtype[0]==3&&ST(a).dedicated==0&&ST(a).dedicated_bytes==0&&ST(a).used_bytes==0&&ST(a).allocations==0&&a->nkept==0);
 /* pool of 1 block */
 nvg_alloc_set_pool(a,1);f.nrel=0;
 assert(!nvg_alloc(a,1,100,4,&x)&&!nvg_alloc(a,2,100,4,&y));
 nvg_free(a,&x);assert(a->pooled==1&&a->pooled_bytes==8*MiB&&f.nrel==0);
 nvg_free(a,&y);assert(a->pooled==1&&f.nrel==1&&f.rel[0]==y.memory);
 nvg_alloc_trim(a);f.nrel=0;
 assert(!nvg_alloc(a,4,64*MiB,16,&x));nvg_free(a,&x);assert(a->nkept==1&&a->kept_bytes==64*MiB&&a->kept[0].handle==x.memory&&a->kept[0].type==4&&f.nrel==0);
 assert(!nvg_alloc(a,5,5*MiB,16,&y));nvg_free(a,&y);assert(f.nrel==1&&f.rel[0]==x.memory&&a->nkept==1&&a->kept_bytes==5*MiB);
 assert(!nvg_alloc(a,6,65*MiB,16,&z));nvg_free(a,&z);assert(f.nrel==2&&f.rel[1]==z.memory&&a->nkept==1);
 nvg_alloc_trim(a);nvg_alloc_set_pool(a,4);f.nrel=0;
 struct nvg_allocation v[9];for(int i=0;i<9;i++)assert(!nvg_alloc(a,1,5*MiB,16,&v[i]));
 for(int i=0;i<9;i++)nvg_free(a,&v[i]);
 assert(a->nkept==8&&f.nrel==1&&f.rel[0]==v[0].memory&&a->kept_bytes==40*MiB&&ST(a).dedicated==0);
 struct nvg_allocation nod={0};nod.dedicated=1;nod.memory=77;nod.size=MiB;a->st.dedicated=1;a->st.allocations=1;a->st.dedicated_bytes=a->st.used_bytes=MiB;
 nvg_free(a,&nod);assert(a->kept[7].handle==77&&a->kept[7].size==MiB);
 nvg_allocator_destroy(a);return 0;}
