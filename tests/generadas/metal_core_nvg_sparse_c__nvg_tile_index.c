// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_tile_index (metal/core/nvg_sparse.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_sparse.c"

#include <assert.h>
int main(void){
 struct nvg_sparse_texture t; memset(&t,0,sizeof t);
 t.l.width=64;t.l.height=48;t.l.depth=20;t.l.mipmaps=3;t.l.layers=2;t.l.gran_w=16;t.l.gran_h=16;t.l.gran_d=4;t.tail_lod=2;
 uint64_t base[3]={0,1000,5000}; t.mip_base=base;
 /* mip0: 4x3x5 */
 assert(nvg_tile_index(&t,0,0,0,0,0)==0);
 assert(nvg_tile_index(&t,0,0,3,0,0)==3);
 assert(nvg_tile_index(&t,0,0,0,1,0)==4);
 assert(nvg_tile_index(&t,0,0,0,0,1)==12);
 assert(nvg_tile_index(&t,0,1,0,0,0)==60);
 assert(nvg_tile_index(&t,0,1,2,2,3)==60+(3*3+2)*4+2);
 /* mip1: 32x24x10 -> 2x2x3 */
 assert(nvg_tile_index(&t,1,0,0,0,0)==1000);
 assert(nvg_tile_index(&t,1,1,1,1,2)==1000+12+(2*2+1)*2+1);
 return 0;}
