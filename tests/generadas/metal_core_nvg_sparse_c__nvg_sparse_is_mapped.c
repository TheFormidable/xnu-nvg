// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_sparse_is_mapped (metal/core/nvg_sparse.c), escrita por Claude */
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
int main(void){
 struct nvg_sparse_heap*h=nvg_sparse_heap_create(20*PG);
 struct nvg_sparse_texture*t=mk(h,lay());
 assert(!nvg_sparse_is_mapped(t,0,0,0,0,0)); assert(!nvg_sparse_is_mapped(t,2,0,0,0,0));
 up(t,MAP,0,1,3,2,1,1);
 assert(nvg_sparse_is_mapped(t,0,1,3,2,0)); assert(!nvg_sparse_is_mapped(t,0,0,3,2,0)); assert(!nvg_sparse_is_mapped(t,0,1,2,2,0));
 assert(!nvg_sparse_is_mapped(t,4,0,0,0,0)); assert(!nvg_sparse_is_mapped(t,0,2,0,0,0));
 /* fuera de rango que aliasaria */
 up(t,MAP,0,1,0,3,1,1); assert(!nvg_sparse_is_mapped(t,0,1,4,2,0));
 up(t,MAP,1,0,0,0,1,1); assert(!nvg_sparse_is_mapped(t,0,1,0,4,0)); assert(!nvg_sparse_is_mapped(t,0,1,0,0,1));
 up(t,MAP,2,1,0,0,1,1);
 assert(nvg_sparse_is_mapped(t,2,1,0,0,0)); assert(nvg_sparse_is_mapped(t,3,1,9,9,9)); assert(!nvg_sparse_is_mapped(t,2,0,0,0,0));
 assert(!nvg_sparse_is_mapped(t,4,1,0,0,0)); assert(!nvg_sparse_is_mapped(t,2,2,0,0,0));
 struct nvg_sparse_layout l=lay();l.single_miptail=1;struct nvg_sparse_texture*u=mk(h,l);up(u,MAP,2,1,0,0,1,1);
 assert(nvg_sparse_is_mapped(u,2,0,0,0,0)&&nvg_sparse_is_mapped(u,2,1,0,0,0));
 /* capas altas: dimensiones */
 struct nvg_sparse_layout k={256,256,1,1,3,128,128,1,1,0,0,0,0};struct nvg_sparse_texture*v=mk(h,k);up(v,MAP,0,2,1,1,1,1);
 assert(nvg_sparse_is_mapped(v,0,2,1,1,0));assert(!nvg_sparse_is_mapped(v,0,3,0,0,0));assert(!nvg_sparse_is_mapped(v,1,0,0,0,0));
 return 0;}
