// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_picks_push (metal/core/nvg_sparse.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_sparse.c"

#include <assert.h>
int main(void){
 struct nvg_picks p={0};
 for(uint32_t i=0;i<200;i++){ struct nvg_pick k={i,i+1,i+2,i+3,i+4,i+5,i&1};
  assert(nvg_picks_push(&p,k)==1); assert(p.n==i+1); assert(p.cap>=p.n);
  if(i<64) assert(p.cap==64); else if(i<128) assert(p.cap==128); else assert(p.cap==256); }
 for(uint32_t i=0;i<200;i++){ assert(p.v[i].idx==i && p.v[i].mip==i+1 && p.v[i].z==i+5 && p.v[i].tail==(int)(i&1)); }
 free(p.v);
 struct nvg_picks q={0}; q.n=q.cap=((size_t)1<<50); q.v=NULL;
 struct nvg_pick k={0}; assert(nvg_picks_push(&q,k)==0); assert(q.n==((size_t)1<<50) && q.cap==((size_t)1<<50) && !q.v);
 return 0;}
