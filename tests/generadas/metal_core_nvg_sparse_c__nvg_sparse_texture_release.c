// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_sparse_texture_release (metal/core/nvg_sparse.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_sparse.c"

#define PG 65536ull
static struct nvg_sparse_layout lay(void){struct nvg_sparse_layout l={512,512,1,4,2,128,128,1,2,2*PG,40*PG,4*PG,0};return l;}
static struct nvg_sparse_texture*mk(struct nvg_sparse_heap*h,struct nvg_sparse_layout l){const char*w=0;struct nvg_sparse_texture*t=nvg_sparse_texture_create(h,&l,&w);assert(t);return t;}
static struct nvg_sparse_bind B[256];
static size_t up(struct nvg_sparse_texture*t,uint32_t mode,uint32_t m,uint32_t s,uint64_t x,uint64_t y,uint64_t w,uint64_t h){struct nvg_region r={{x,y,0},{w,h,1}};size_t n=99;struct nvg_check c=nvg_sparse_update(t,mode,&r,&m,&s,1,B,256,&n);assert(c.verdict==NVG_OK);return n;}
#define MAP NVG_MTL_SPARSE_MAP
#define UNM NVG_MTL_SPARSE_UNMAP
int main(void){
 struct nvg_sparse_heap*h=nvg_sparse_heap_create(20*PG);struct nvg_sparse_texture*t=mk(h,lay());
 static struct nvg_sparse_bind O[64];
 assert(nvg_sparse_texture_release(t,O,64)==0);
 up(t,MAP,0,1,2,3,1,1);up(t,MAP,1,0,1,1,1,1);up(t,MAP,2,1,0,0,1,1);up(t,MAP,0,0,0,0,1,1);
 assert(nvg_sparse_texture_release(t,0,0)==4);assert(nvg_sparse_texture_release(t,0,64)==4);assert(nvg_sparse_texture_release(t,O,3)==4);assert(h->free==15);
 O[4].page=1234;
 assert(nvg_sparse_texture_release(t,O,4)==4);assert(h->free==20&&nvg_sparse_mapped_bytes(t)==0&&O[4].page==1234);
 for(int i=0;i<20;i++)assert(!h->used[i]);
 for(int i=0;i<4;i++)assert(O[i].page==NVG_NO_PAGE);
 assert(O[0].mip==0&&O[0].layer==0&&O[0].prev_page==4&&O[0].x==0);
 assert(O[1].mip==0&&O[1].layer==1&&O[1].x==256&&O[1].y==384&&O[1].prev_page==0&&!O[1].tail);
 assert(O[2].mip==1&&O[2].layer==0&&O[2].x==128&&O[2].y==128&&O[2].prev_page==1);
 assert(O[3].tail==1&&O[3].layer==1&&O[3].mip==2&&O[3].prev_page==2&&O[3].resource_offset==44*PG);
 assert(nvg_sparse_texture_release(t,O,64)==0);
 /* 3D */
 struct nvg_sparse_layout l={256,256,4,1,1,128,128,2,1,0,0,0,0};struct nvg_sparse_texture*u=mk(h,l);
 struct nvg_region r={{1,1,1},{1,1,1}};uint32_t m=0,s=0;size_t n;assert(nvg_sparse_update(u,MAP,&r,&m,&s,1,B,256,&n).verdict==NVG_OK);
 assert(nvg_sparse_texture_release(u,O,64)==1&&O[0].x==128&&O[0].y==128&&O[0].z==2&&h->free==20);
 return 0;}
