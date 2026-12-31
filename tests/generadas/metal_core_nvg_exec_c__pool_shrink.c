// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de pool_shrink (metal/core/nvg_exec.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_exec.c"

static uint64_t H[8]; static int C; static void rel(void*c,uint32_t t,uint64_t h){ H[C++]=h; }
static struct nvg_allocator a; static struct alloc_block b[5];
static void rs(void){ memset(&a,0,sizeof a); memset(b,0,sizeof b); C=0; a.release=rel; a.blocks=b; a.nblocks=5;
 for(int i=0;i<5;i++){ b[i].handle=i; b[i].bytes=10+i; b[i].tree=malloc(1); }
 free(b[0].tree); b[0].tree=0; b[1].count=2; a.pooled=3; a.pooled_bytes=12+13+14; a.st.blocks=4; a.st.block_bytes=11+12+13+14; }
int main(void){
 rs(); assert(pool_shrink(&a,3)==0 && !C);
 rs(); assert(pool_shrink(&a,2)==1 && C==1 && H[0]==2 && a.pooled==2 && a.pooled_bytes==27 && !b[2].tree && b[3].tree && a.st.blocks==3 && a.st.block_bytes==38);
 rs(); assert(pool_shrink(&a,0)==3 && C==3 && H[2]==4 && a.pooled==0 && a.pooled_bytes==0 && b[1].tree);
 rs(); a.nblocks=3; assert(pool_shrink(&a,0)==1 && C==1); }
