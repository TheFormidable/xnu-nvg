// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_mtlb_parse (metal/core/nvg_metallib.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_metallib.c"

#include <assert.h>
static uint8_t F[4096];static size_t N;
static void p32(uint8_t*p,uint32_t v){for(int i=0;i<4;i++)p[i]=v>>(8*i);}
static void p64(uint8_t*p,uint64_t v){p32(p,(uint32_t)v);p32(p+4,v>>32);}
static void pb(uint8_t*p,uint32_t v){for(int i=0;i<4;i++)p[i]=v>>(24-8*i);}
static uint8_t*tag(uint8_t*p,const char*t,const void*v,int n){memcpy(p,t,4);p[4]=n;p[5]=n>>8;memcpy(p+6,v,n);return p+6+n;}
/* header 88, list at 88, bitcode at 1024 size 256 */
static size_t mk(const char*skip,int nfn){
 memset(F,0,sizeof F);memcpy(F,"MTLB",4);uint8_t*fl=F+88,*p=fl+4;
 p32(fl,nfn);
 for(int i=0;i<nfn;i++){
  uint8_t*e=p,*q=p+4;char nm[4]={'f','0'+i,0};uint8_t ty=2,h[32],o[24]={0},m[8];memset(h,7,32);p64(o+16,i*40);p64(m,24);
  if(!skip||strcmp(skip,"NAME"))q=tag(q,"NAME",nm,3);
  if(!skip||strcmp(skip,"TYPE"))q=tag(q,"TYPE",&ty,1);
  q=tag(q,"HASH",h,32);
  if(!skip||strcmp(skip,"OFFT"))q=tag(q,"OFFT",o,24);
  if(!skip||strcmp(skip,"MDSZ"))q=tag(q,"MDSZ",m,8);
  memcpy(q,"ENDT",4);q+=4;p32(e,q-e);p=q;
  p32(F+1024+i*40,0x0B17C0DE);
 }
 p64(F+24,88);p64(F+32,p-fl-4);p64(F+72,1024);p64(F+80,256);
 return N=1280;}
static int P(const void*d,size_t n){struct nvg_mtlb m;const char*w=0;int r=nvg_mtlb_parse(d,n,&m,&w);if(!r)free(m.fn);else{assert(r==-1&&w&&!m.fn&&!m.count);}return r;}
int main(void){struct nvg_mtlb m;const char*w;
 mk(0,2);assert(!nvg_mtlb_parse(F,N,&m,&w)&&m.count==2&&m.base==F&&m.size==N);
 assert(!strcmp(m.fn[1].name,"f1")&&m.fn[1].kind==2&&m.fn[1].hash[31]==7&&m.fn[1].air==F+1064&&m.fn[1].air_size==24&&m.fn[0].air==F+1024);free(m.fn);
 assert(P(0,100)==-1&&P(F,7)==-1&&P(F,87)==-1);assert(nvg_mtlb_parse(F,3,&m,0)==-1);
 mk(0,0);assert(!nvg_mtlb_parse(F,N,&m,&w)&&m.count==0);free(m.fn);
 const char*t[]={"NAME","TYPE","OFFT","MDSZ"};for(int i=0;i<4;i++){mk(t[i],1);assert(P(F,N)==-1);}
 mk(0,1);F[0]='X';assert(P(F,N)==-1);
 mk(0,1);p64(F+32,UINT64_MAX);assert(P(F,N)==-1);
 mk(0,1);p64(F+24,N);assert(P(F,N)==-1);
 mk(0,1);p64(F+80,4096);assert(P(F,N)==-1);
 mk(0,1);p32(F+88,1000);assert(P(F,N)==-1);
 mk(0,1);p32(F+92,7);assert(P(F,N)==-1);
 mk(0,1);p32(F+92,5000);assert(P(F,N)==-1);
 mk(0,1);p32(F+92,8);assert(P(F,N)==-1);
 mk(0,1);p32(F+92,13);assert(P(F,N)==-1);
 mk(0,1);F[100]=255;F[101]=255;assert(P(F,N)==-1);
 mk(0,1);F[104]='x';assert(P(F,N)==-1);
 mk(0,1);p64(F+80,23);assert(P(F,N)==-1);
 mk(0,1);p32(F+1024,1);assert(P(F,N)==-1);
 /* universal */
 static uint8_t U[8192];mk(0,1);memset(U,0,sizeof U);pb(U,0xCAFEBABE);pb(U+4,2);pb(U+8,5);pb(U+28,0x01000017);pb(U+36,64);pb(U+40,N);memcpy(U+64,F,N);
 assert(!nvg_mtlb_parse(U,64+N,&m,&w)&&m.base==U+64&&m.size==N&&m.count==1);free(m.fn);
 assert(P(U,64+N-1)==-1);
 pb(U+28,6);assert(P(U,64+N)==-1);
 pb(U+4,0);assert(P(U,64+N)==-1);
 pb(U+4,1000);assert(P(U,64+N)==-1);
 return 0;}
