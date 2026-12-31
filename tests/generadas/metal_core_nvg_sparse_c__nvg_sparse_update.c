// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_sparse_update (metal/core/nvg_sparse.c), escrita por Claude */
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
static struct nvg_check u1(struct nvg_sparse_texture*t,uint32_t mode,struct nvg_region r,uint32_t m,uint32_t s,struct nvg_sparse_bind*o,size_t cap,size_t*n){return nvg_sparse_update(t,mode,&r,&m,&s,1,o,cap,n);}
#define R(x,y,z,w,h,d) ((struct nvg_region){{x,y,z},{w,h,d}})
#define BAD(c,s) do{struct nvg_check k=c;assert(k.verdict==NVG_INVALID&&strstr(k.why,s));}while(0)
int main(void){
 struct nvg_sparse_heap*h=nvg_sparse_heap_create(20*PG);
 struct nvg_sparse_layout l=lay();l.width=500;l.height=300; /* mip0 4x3, mip1 2x2 */
 struct nvg_sparse_texture*t=mk(h,l);size_t n=9;
 BAD(u1(t,2,R(0,0,0,1,1,1),0,0,B,256,&n),"MappingMode"); assert(n==0);
 BAD(u1(t,MAP,R(0,0,0,1,1,1),4,0,B,256,&n),"mipmap"); BAD(u1(t,MAP,R(0,0,0,1,1,1),0,2,B,256,&n),"slice");
 BAD(u1(t,MAP,R(5,0,0,0,1,1),0,0,B,256,&n),"region"); BAD(u1(t,MAP,R(0,4,0,1,0,1),0,0,B,256,&n),"region"); BAD(u1(t,MAP,R(0,0,2,1,1,0),0,0,B,256,&n),"region");
 BAD(u1(t,MAP,R(1,0,0,4,1,1),0,0,B,256,&n),"region"); BAD(u1(t,MAP,R(0,1,0,1,3,1),0,0,B,256,&n),"region"); BAD(u1(t,MAP,R(0,0,0,1,1,2),0,0,B,256,&n),"region");
 assert(u1(t,MAP,R(4,3,1,0,0,0),0,0,B,256,&n).verdict==NVG_OK&&n==0);
 assert(h->free==20);
 struct nvg_check c=u1(t,MAP,R(0,0,0,4,3,1),0,0,0,0,&n);assert(c.verdict==NVG_OK&&n==12&&h->free==20&&!nvg_sparse_is_mapped(t,0,0,0,0,0));
 c=u1(t,MAP,R(0,0,0,4,3,1),0,0,B,11,&n);BAD(c,"too small");assert(n==12&&h->free==20&&t->pages[0]==NVG_NO_PAGE);
 c=u1(t,MAP,R(2,1,0,2,2,1),0,1,B,4,&n);assert(c.verdict==NVG_OK&&n==4&&h->free==16);
 struct nvg_sparse_bind *b=&B[3];assert(b->x==384&&b->y==256&&b->z==0&&b->w==116&&b->h==44&&b->d==1&&b->size==PG&&b->layer==1&&b->mip==0&&!b->tail&&b->prev_page==NVG_NO_PAGE);
 assert(B[0].x==256&&B[0].y==128&&B[0].w==128&&B[0].h==128);
 for(int i=0;i<4;i++)assert(B[i].page==(uint32_t)i);
 assert(u1(t,MAP,R(2,1,0,2,2,1),0,1,B,256,&n).verdict==NVG_OK&&n==0);
 /* solapadas en una llamada */
 {struct nvg_region r[2]={R(0,0,0,2,1,1),R(1,0,0,2,1,1)};uint32_t m[2]={0,0},s[2]={0,0};assert(nvg_sparse_update(t,MAP,r,m,s,2,B,256,&n).verdict==NVG_OK&&n==3&&h->free==13);
  assert(nvg_sparse_update(t,UNM,r,m,s,2,0,0,&n).verdict==NVG_OK&&n==3&&h->free==13&&nvg_sparse_mapped_bytes(t)==7*PG&&t->pages[0]<20);
  BAD(nvg_sparse_update(t,UNM,r,m,s,2,B,2,&n),"too small");assert(t->pages[0]<20);
  uint32_t p0=t->pages[0];
  assert(nvg_sparse_update(t,UNM,r,m,s,2,B,256,&n).verdict==NVG_OK&&n==3&&h->free==16&&t->pages[0]==NVG_NO_PAGE);
  assert(B[0].prev_page==p0&&B[0].page==NVG_NO_PAGE);
  assert(nvg_sparse_update(t,UNM,r,m,s,2,B,256,&n).verdict==NVG_OK&&n==0);}
 /* cola */
 c=u1(t,MAP,R(99,99,99,99,99,99),3,1,B,256,&n);assert(c.verdict==NVG_OK&&n==1&&B[0].tail==1&&B[0].layer==1&&B[0].mip==2&&B[0].size==2*PG&&B[0].resource_offset==44*PG&&h->free==14);
 assert(u1(t,UNM,R(0,0,0,0,0,0),2,1,B,256,&n).verdict==NVG_OK&&n==1&&h->free==16);
 /* sin n_out */
 assert(u1(t,MAP,R(0,0,0,1,1,1),1,0,B,256,0).verdict==NVG_OK&&h->free==15);
 /* lleno */
 {struct nvg_sparse_heap*g=nvg_sparse_heap_create(3*PG);struct nvg_sparse_texture*v=mk(g,lay());
  n=7;BAD(u1(v,MAP,R(0,0,0,4,1,1),0,0,B,256,&n),"full");assert(n==0&&g->free==3&&v->pages[0]==NVG_NO_PAGE);
  assert(u1(v,MAP,R(0,0,0,3,1,1),0,0,B,256,&n).verdict==NVG_OK&&g->free==0);
  assert(u1(v,UNM,R(0,0,0,1,1,1),0,0,B,256,&n).verdict==NVG_OK);assert(u1(v,UNM,R(2,0,0,1,1,1),0,0,B,256,&n).verdict==NVG_OK);assert(g->free==2);
  n=7;BAD(u1(v,MAP,R(0,0,0,1,1,1),2,0,B,256,&n),"contiguous");assert(n==0&&g->free==2&&v->pages[v->ntiles]==NVG_NO_PAGE);}
 {struct nvg_sparse_heap*g=nvg_sparse_heap_create(5*PG);struct nvg_sparse_texture*v=mk(g,lay());
  assert(u1(v,MAP,R(0,0,0,3,1,1),0,0,B,256,&n).verdict==NVG_OK);assert(u1(v,UNM,R(1,0,0,1,1,1),0,0,B,256,&n).verdict==NVG_OK);
  /* libres: 1,3,4: tile + cola */
  struct nvg_region r[3]={R(3,0,0,1,1,1),R(0,0,0,1,1,1),R(0,0,0,1,1,1)};uint32_t m[3]={0,2,2},s[3]={0,0,1};
  BAD(nvg_sparse_update(v,MAP,r,m,s,3,B,256,&n),"full");assert(g->free==3);
  BAD(nvg_sparse_update(v,MAP,r,m,s,2,B,256,&n),"contiguous") ;(void)0;}
 return 0;}
