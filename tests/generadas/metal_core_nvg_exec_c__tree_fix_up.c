// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de tree_fix_up (metal/core/nvg_exec.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_exec.c"

static uint8_t t[BUDDY_NODES];
int main(void){ tree_init(t); uint32_t n=(1u<<18)-1; /* leaf 0 */
 t[n]=0; tree_fix_up(t,n); uint32_t x=n; for(int d=17;d>=0;d--){ x=(x-1)/2; assert(t[x]==18-d); } assert(x==0 && t[0]==18);
 t[n]=1; tree_fix_up(t,n); x=n; for(int d=17;d>=0;d--){ x=(x-1)/2; assert(t[x]==19-d); }
 /* max of children, both sides */
 tree_init(t); t[1]=0; tree_fix_up(t,1); assert(t[0]==18); t[2]=0; tree_fix_up(t,2); assert(t[0]==0);
 t[1]=18; tree_fix_up(t,1); assert(t[0]==18); t[1]=3; t[2]=5; tree_fix_up(t,2); assert(t[0]==5); t[1]=7; tree_fix_up(t,1); assert(t[0]==7);
 t[0]=77; tree_fix_up(t,0); assert(t[0]==77); }
