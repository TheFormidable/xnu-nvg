// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_pick (metal/core/nvg_sparse.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_sparse.c"

#include <assert.h>
int main(void){
 struct nvg_sparse_texture t; memset(&t,0,sizeof t);
 uint32_t pg[4]={NVG_NO_PAGE,7,8,NVG_NO_PAGE}; t.pages=pg;
 struct nvg_picks p={0}; struct nvg_pick k={0};
 k.idx=0; assert(nvg_pick(&t,&p,NVG_MTL_SPARSE_MAP,k)==1); assert(p.n==1 && pg[0]==NVG_MARK_MAP && p.v[0].idx==0);
 assert(nvg_pick(&t,&p,NVG_MTL_SPARSE_MAP,k)==1); assert(p.n==1);
 k.idx=1; assert(nvg_pick(&t,&p,NVG_MTL_SPARSE_MAP,k)==1); assert(p.n==1 && pg[1]==7);
 assert(nvg_pick(&t,&p,NVG_MTL_SPARSE_UNMAP,k)==1); assert(p.n==2 && pg[1]==(7|NVG_MARK_UNMAP) && p.v[1].idx==1);
 assert(nvg_pick(&t,&p,NVG_MTL_SPARSE_UNMAP,k)==1); assert(p.n==2 && pg[1]==(7|NVG_MARK_UNMAP));
 k.idx=3; assert(nvg_pick(&t,&p,NVG_MTL_SPARSE_UNMAP,k)==1); assert(p.n==2 && pg[3]==NVG_NO_PAGE);
 struct nvg_picks q={0}; q.n=q.cap=(size_t)1<<50;
 k.idx=3; assert(nvg_pick(&t,&q,NVG_MTL_SPARSE_MAP,k)==0); assert(pg[3]==NVG_NO_PAGE);
 k.idx=2; assert(nvg_pick(&t,&q,NVG_MTL_SPARSE_UNMAP,k)==0); assert(pg[2]==8);
 free(p.v); return 0;}
