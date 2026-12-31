// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_picks_restore (metal/core/nvg_sparse.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_sparse.c"

#include <assert.h>
int main(void){
 struct nvg_sparse_texture t; memset(&t,0,sizeof t);
 uint32_t pg[5]={NVG_MARK_MAP,7,NVG_MARK_MAP,9|NVG_MARK_UNMAP,3|NVG_MARK_UNMAP}; t.pages=pg;
 struct nvg_pick v[3]={{0},{0},{0}}; struct nvg_picks p={v,2,3};
 v[0].idx=0; v[1].idx=2; v[2].idx=1;
 nvg_picks_restore(&t,&p,NVG_MTL_SPARSE_MAP);
 assert(pg[0]==NVG_NO_PAGE && pg[2]==NVG_NO_PAGE && pg[1]==7);
 v[0].idx=3; v[1].idx=4;
 nvg_picks_restore(&t,&p,NVG_MTL_SPARSE_UNMAP);
 assert(pg[3]==9 && pg[4]==3 && pg[1]==7);
 p.n=0; pg[3]=5|NVG_MARK_UNMAP; nvg_picks_restore(&t,&p,NVG_MTL_SPARSE_UNMAP); assert(pg[3]==(5|NVG_MARK_UNMAP));
 return 0;}
