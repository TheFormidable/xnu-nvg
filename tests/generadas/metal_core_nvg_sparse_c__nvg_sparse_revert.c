// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_sparse_revert (metal/core/nvg_sparse.c), escrita por Claude */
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
static int used(struct nvg_sparse_heap*h){int c=0;for(uint32_t i=0;i<h->pages;i++)c+=h->used[i];return c;}
int main(void){
 struct nvg_sparse_heap*h=nvg_sparse_heap_create(20*PG);struct nvg_sparse_texture*t=mk(h,lay());
 static struct nvg_sparse_bind M[64],U[64];
 size_t a=up(t,MAP,0,1,1,1,2,1);memcpy(M,B,a*sizeof*B);
 assert(nvg_sparse_revert(t,M,a)==0&&h->free==20&&used(h)==0&&nvg_sparse_mapped_bytes(t)==0);
 assert(nvg_sparse_revert(t,M,a)==a&&h->free==20);
 a=up(t,MAP,2,1,0,0,1,1);memcpy(M,B,sizeof*B);assert(nvg_sparse_revert(t,M,1)==0&&h->free==20&&used(h)==0);
 assert(nvg_sparse_revert(t,M,0)==0);
 /* revert de unmap */
 up(t,MAP,0,0,0,0,2,1);up(t,MAP,2,0,0,0,1,1);assert(h->free==16);
 uint32_t p0=t->pages[0],pt=t->pages[t->ntiles];
 up(t,UNM,0,0,0,0,1,1);memcpy(U,B,sizeof*B);up(t,UNM,2,0,0,0,1,1);U[1]=B[0];assert(h->free==19);
 assert(nvg_sparse_revert(t,U,2)==0&&h->free==16&&t->pages[0]==p0&&t->pages[t->ntiles]==pt&&used(h)==4);
 assert(nvg_sparse_revert(t,U,2)==2&&h->free==16);
 /* pagina previa ocupada */
 up(t,UNM,0,0,0,0,1,1);memcpy(U,B,sizeof*B);h->used[p0]=1;h->free--;
 assert(nvg_sparse_revert(t,U,1)==1&&t->pages[0]==NVG_NO_PAGE);h->used[p0]=0;h->free++;
 /* mismo tile: mas nuevo primero */
 a=up(t,MAP,0,0,0,0,1,1);M[0]=U[0];M[1]=B[0];assert(nvg_sparse_revert(t,M+1,1)==0);
 a=up(t,MAP,1,0,0,0,1,1);M[0]=B[0];up(t,UNM,1,0,0,0,1,1);M[1]=B[0];int f=h->free;
 assert(nvg_sparse_revert(t,M,2)==0&&h->free==f&&!nvg_sparse_is_mapped(t,1,0,0,0,0));
 /* otra pagina */
 up(t,MAP,1,1,0,0,1,1);M[0]=B[0];M[0].page++;assert(nvg_sparse_revert(t,M,1)==1&&nvg_sparse_is_mapped(t,1,1,0,0,0));
 /* sin paginas: nada */
 M[0].page=M[0].prev_page=NVG_NO_PAGE;assert(nvg_sparse_revert(t,M,1)==0);
 assert(!nvg_heap_claim_(h,21,0));
 return 0;}
