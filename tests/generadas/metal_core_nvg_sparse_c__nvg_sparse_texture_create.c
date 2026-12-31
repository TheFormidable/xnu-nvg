// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_sparse_texture_create (metal/core/nvg_sparse.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_sparse.c"

#include <malloc/malloc.h>
#define PG 65536ull
static struct nvg_sparse_layout lay(void){struct nvg_sparse_layout l={512,512,1,4,2,128,128,1,2,2*PG,40*PG,4*PG,0};return l;}
static struct nvg_sparse_texture*mk(struct nvg_sparse_heap*h,struct nvg_sparse_layout l){const char*w=0;struct nvg_sparse_texture*t=nvg_sparse_texture_create(h,&l,&w);assert(t);assert(!strcmp(w,"ok"));return t;}
static struct nvg_sparse_bind B[256];
static size_t up(struct nvg_sparse_texture*t,uint32_t mode,uint32_t m,uint32_t s,uint64_t x,uint64_t y,uint64_t w,uint64_t h){struct nvg_region r={{x,y,0},{w,h,1}};size_t n=99;struct nvg_check c=nvg_sparse_update(t,mode,&r,&m,&s,1,B,256,&n);assert(c.verdict==NVG_OK);return n;}
#define MAP NVG_MTL_SPARSE_MAP
#define UNM NVG_MTL_SPARSE_UNMAP
static void bad(struct nvg_sparse_heap*h,struct nvg_sparse_layout l,const char*s){const char*w="?";assert(!nvg_sparse_texture_create(h,&l,&w));assert(strstr(w,s));assert(!nvg_sparse_texture_create(h,&l,0));}
#define BAD(s,...) do{struct nvg_sparse_layout l=lay();__VA_ARGS__;bad(h,l,s);}while(0)
#define OK(...) do{struct nvg_sparse_layout l=lay();__VA_ARGS__;struct nvg_sparse_texture*t=mk(h,l);nvg_sparse_texture_destroy(t);}while(0)
int main(void){
 struct nvg_sparse_heap*h=nvg_sparse_heap_create(8*PG);
 {struct nvg_sparse_layout l=lay();bad(0,l,"no sparse heap");}
 BAD("empty",l.width=0);BAD("empty",l.height=0);BAD("empty",l.depth=0);BAD("empty",l.mipmaps=0);BAD("empty",l.layers=0);
 BAD("granularity",l.gran_w=0);BAD("granularity",l.gran_h=0);BAD("granularity",l.gran_d=0);
 BAD("32 mip",l.mipmaps=33); OK(l.mipmaps=32);
 BAD("3D",l.depth=2); OK(l.depth=2;l.layers=1);
 BAD("whole number of 64",l.tail_size=0);BAD("whole number of 64",l.tail_size=PG+1);BAD("whole number of 64",l.tail_offset=5);
 OK(l.tail_first_lod=4;l.tail_size=1;l.tail_offset=5;l.tail_stride=1);
 OK(l.tail_first_lod=9;l.tail_size=0);
 BAD("stride",l.tail_stride=PG);BAD("stride",l.tail_stride=2*PG+1);
 OK(l.tail_stride=2*PG); OK(l.tail_stride=0;l.single_miptail=1); OK(l.tail_stride=0;l.layers=1);
 BAD("larger than the heap",l.tail_size=9*PG;l.tail_stride=9*PG); OK(l.tail_size=8*PG;l.tail_stride=8*PG);
 struct nvg_sparse_texture*t=mk(h,lay());
 assert(t->heap==h&&t->tail_lod==2&&t->ntails==2&&t->tail_pages==2&&t->ntiles==40);
 assert(t->mip_base[0]==0&&t->mip_base[1]==32&&t->mip_base[2]==40);
 for(int i=0;i<42;i++)assert(t->pages[i]==NVG_NO_PAGE);
 struct nvg_sparse_layout l=lay();l.single_miptail=1;t=mk(h,l);assert(t->ntails==1);
 l=lay();l.tail_first_lod=7;t=mk(h,l);assert(t->tail_lod==4&&t->ntails==0);
 l=lay();l.mipmaps=32;t=mk(h,l);assert(malloc_size(t->mip_base)>=33*sizeof(uint64_t));
 return 0;}
