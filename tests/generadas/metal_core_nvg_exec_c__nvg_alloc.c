// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_alloc (metal/core/nvg_exec.c), escrita por Claude */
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
 assert(nvg_alloc(a,0,0,16,&x)==-1&&nvg_alloc(a,0,16,0,&x)==-1&&nvg_alloc(a,0,16,3,&x)==-1&&f.calls==0);
 assert(!nvg_alloc(a,7,1000,16,&x));
 assert(f.calls==1&&f.atype==7&&f.last_size==8*MiB&&x.memory==1&&x.offset==0&&x.size==1000&&x.memory_type==7&&!x.dedicated&&x.block==0);
 assert(ST(a).blocks==1&&ST(a).block_bytes==8*MiB&&ST(a).allocations==1&&ST(a).used_bytes==1024);
 assert(!nvg_alloc(a,7,100,4096,&y)&&y.memory==1&&y.offset==4096&&y.size==100&&f.calls==1&&ST(a).used_bytes==1024+4096&&ST(a).allocations==2);
 assert(!nvg_alloc(a,7,256,1,&z)&&z.offset==1024&&ST(a).used_bytes==1024+4096+256);
 assert(!nvg_alloc(a,8,4*MiB,4,&z)&&z.memory==2&&z.block==1&&!z.dedicated&&f.last_size==8*MiB);
 assert(!nvg_alloc(a,8,4*MiB,4,&z)&&z.memory==2&&z.offset==4*MiB);
 assert(!nvg_alloc(a,8,4*MiB,4,&z)&&z.memory==3&&f.last_size==16*MiB);
 for(int i=0;i<3;i++)assert(!nvg_alloc(a,8,4*MiB,4,&z));
 assert(z.memory==3&&!nvg_alloc(a,8,4*MiB,4,&z)&&z.memory==4&&f.last_size==32*MiB);
 nvg_allocator_destroy(a);
 struct F g={0};a=nvg_allocator_create(A,R,&g);
 assert(!nvg_alloc(a,1,4*MiB+1,16,&x)&&x.dedicated==1&&x.dsize==5*MiB&&g.last_size==5*MiB&&x.size==4*MiB+1&&x.block==UINT32_MAX&&x.offset==0);
 assert(ST(a).dedicated==1&&ST(a).dedicated_bytes==4*MiB+1&&ST(a).used_bytes==4*MiB+1&&ST(a).allocations==1&&ST(a).blocks==0);
 assert(!nvg_alloc(a,1,16,8*MiB,&y)&&y.dedicated==1&&y.dsize==MiB);
 g.fail_n=1;g.rc=-2;int c=g.calls;assert(nvg_alloc(a,1,10*MiB,16,&z)==-2&&g.calls==c+1&&ST(a).allocations==2);
 g.fail_n=1;assert(nvg_alloc(a,1,100,16,&z)==-2&&ST(a).blocks==0);
 nvg_alloc_set_pool(a,4);struct nvg_allocation p,q,r;
 assert(!nvg_alloc(a,1,10*MiB,16,&p)&&!nvg_alloc(a,1,9*MiB,16,&q)&&!nvg_alloc(a,1,8*MiB,16,&r));
 nvg_free(a,&p);nvg_free(a,&q);nvg_free(a,&r);c=g.calls;
 assert(!nvg_alloc(a,1,8*MiB,16,&z)&&z.memory==r.memory&&z.dsize==8*MiB&&g.calls==c&&a->nkept==2&&a->kept_bytes==19*MiB);
 assert(a->kept[0].handle==p.memory&&a->kept[1].handle==q.memory);
 assert(!nvg_alloc(a,2,9*MiB,16,&z)&&g.calls==c+1);
 assert(!nvg_alloc(a,1,7*MiB,16,&z)&&g.calls==c+2);
 assert(!nvg_alloc(a,1,8*MiB,16,&z)&&z.memory==q.memory&&g.calls==c+2);
 g.fail_n=1;g.nrel=0;c=g.calls;assert(!nvg_alloc(a,3,20*MiB,16,&z)&&g.calls==c+2&&g.nrel==1&&g.rel[0]==p.memory);
 nvg_allocator_destroy(a);
 struct F k={0};k.rc=-2;a=nvg_allocator_create(A,R,&k);nvg_alloc_set_pool(a,2);
 assert(!nvg_alloc(a,1,100,4,&x));nvg_free(a,&x);assert(a->pooled==1&&a->pooled_bytes==8*MiB);
 assert(!nvg_alloc(a,1,100,4,&y)&&a->pooled==0&&a->pooled_bytes==0&&y.memory==x.memory);nvg_free(a,&y);
 k.fail_n=1;c=k.calls;assert(!nvg_alloc(a,2,100,4,&z)&&k.calls==c+2&&k.nrel==1&&z.memory_type==2);
 nvg_allocator_destroy(a);return 0;}
