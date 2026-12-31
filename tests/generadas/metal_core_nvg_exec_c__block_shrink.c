// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de block_shrink (metal/core/nvg_exec.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_exec.c"

int main(void){ struct nvg_allocator a; memset(&a,0,sizeof a); struct alloc_block b[6]; memset(b,0,sizeof b); static uint8_t x; a.blocks=b;
 assert(block_shrink(&a,1,1)==3); a.nblocks=1; b[0].tree=&x; b[0].type=1; assert(block_shrink(&a,1,1)==2); assert(block_shrink(&a,2,1)==3);
 b[0].tree=0; assert(block_shrink(&a,1,1)==3);
 a.nblocks=4; for(int i=0;i<4;i++){b[i].tree=&x;b[i].type=1;} assert(block_shrink(&a,1,1)==0); b[3].tree=0; assert(block_shrink(&a,1,1)==0); b[2].tree=0; assert(block_shrink(&a,1,1)==1); a.nblocks=1; assert(block_shrink(&a,1,1)==2);
 a.nblocks=0; uint64_t M=1<<20; assert(block_shrink(&a,1,8*M)==3); assert(block_shrink(&a,1,8*M+1)==2); assert(block_shrink(&a,1,16*M+1)==1); assert(block_shrink(&a,1,32*M+1)==0); assert(block_shrink(&a,1,64*M)==0); assert(block_shrink(&a,1,100*M)==0); }
