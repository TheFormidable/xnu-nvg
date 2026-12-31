// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_sparse_mip_tiles (metal/core/nvg_sparse.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_sparse.c"

#define PG 65536ull
static struct nvg_sparse_layout lay(void){struct nvg_sparse_layout l={512,512,1,4,2,128,128,1,2,2*PG,40*PG,4*PG,0};return l;}
static struct nvg_sparse_texture*mk(struct nvg_sparse_heap*h,struct nvg_sparse_layout l){const char*w=0;struct nvg_sparse_texture*t=nvg_sparse_texture_create(h,&l,&w);assert(t);assert(!strcmp(w,"ok"));return t;}
static struct nvg_sparse_bind B[256];
static size_t up(struct nvg_sparse_texture*t,uint32_t mode,uint32_t m,uint32_t s,uint64_t x,uint64_t y,uint64_t w,uint64_t h){struct nvg_region r={{x,y,0},{w,h,1}};size_t n=99;struct nvg_check c=nvg_sparse_update(t,mode,&r,&m,&s,1,B,256,&n);assert(c.verdict==NVG_OK);return n;}
#define MAP NVG_MTL_SPARSE_MAP
#define UNM NVG_MTL_SPARSE_UNMAP
static void eq(struct nvg_size s,uint64_t a,uint64_t b,uint64_t c){assert(s.width==a&&s.height==b&&s.depth==c);}
int main(void){
 struct nvg_sparse_heap*h=nvg_sparse_heap_create(100*PG);
 struct nvg_sparse_layout l={1000,300,9,6,1,128,64,4,4,PG,0,0,0};
 struct nvg_sparse_texture*t=mk(h,l);
 eq(nvg_sparse_mip_tiles(t,0),8,5,3); eq(nvg_sparse_mip_tiles(t,1),4,3,1); eq(nvg_sparse_mip_tiles(t,3),1,1,1);
 eq(nvg_sparse_mip_tiles(t,4),0,0,0); eq(nvg_sparse_mip_tiles(t,5),0,0,0); eq(nvg_sparse_mip_tiles(t,31),0,0,0);
 return 0;}
