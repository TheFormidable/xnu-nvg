// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_bind_index (metal/core/nvg_sparse.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_sparse.c"

#include <assert.h>
int main(void){
 struct nvg_sparse_texture t; memset(&t,0,sizeof t);
 t.l.width=64;t.l.height=48;t.l.depth=16;t.l.mipmaps=3;t.l.layers=4;t.l.gran_w=16;t.l.gran_h=8;t.l.gran_d=4;t.tail_lod=2;t.ntiles=900;
 uint64_t base[3]={0,500,900}; t.mip_base=base;
 struct nvg_sparse_bind b={0};
 b.tail=1;b.layer=3; assert(nvg_bind_index(&t,&b)==903);
 t.l.single_miptail=1; assert(nvg_bind_index(&t,&b)==900);
 b.tail=0;b.mip=0;b.layer=1;b.x=32;b.y=24;b.z=8; /* mip0 4x6x4 */
 assert(nvg_bind_index(&t,&b)==96+(2*6+3)*4+2);
 b.mip=1;b.x=16;b.y=8;b.z=4; /* 32x24x8 -> 2x3x2 */
 assert(nvg_bind_index(&t,&b)==500+12+(1*3+1)*2+1);
 return 0;}
