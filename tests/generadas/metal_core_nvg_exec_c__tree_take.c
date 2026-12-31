// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de tree_take (metal/core/nvg_exec.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_exec.c"

static uint8_t t[BUDDY_NODES];
int main(void){ uint32_t n; uint64_t off;
 tree_init(t); assert(tree_take(t,19,&n,&off)==-1); assert(tree_take(t,18,&n,&off)==0 && n==0 && off==0); assert(t[0]==0); assert(tree_take(t,0,&n,&off)==-1);
 tree_init(t); assert(tree_take(t,17,&n,&off)==0 && n==1 && off==NVG_ALLOC_BLOCK/2*0); assert(tree_take(t,17,&n,&off)==0 && n==2 && off==NVG_ALLOC_BLOCK/2); assert(tree_take(t,17,&n,&off)==-1);
 tree_init(t); for(int i=0;i<5;i++){ assert(tree_take(t,0,&n,&off)==0); assert(off==256u*i && n==(1u<<18)-1+i); }
 assert(tree_take(t,2,&n,&off)==0 && off==2048 && n==(1u<<16)-1+2); assert(tree_take(t,0,&n,&off)==0 && off==1280);
 tree_init(t); assert(tree_take(t,18-1,&n,&off)==0); assert(tree_take(t,18,&n,&off)==-1); }
