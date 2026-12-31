// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_seal_range_readonly (metal/core/nvg_sealed.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_sealed.h"

struct M{int n,calls;struct nvg_seal_region r[80];};
static int q(void*c,uint64_t a,struct nvg_seal_region*o){struct M*m=c;m->calls++;for(int i=0;i<m->n;i++)if(m->r[i].start+m->r[i].size>a||m->r[i].start+m->r[i].size<m->r[i].start){*o=m->r[i];return 0;}return 1;}
static struct M one(uint64_t s,uint64_t z,int p,int sm,int e){struct M m={1,0,{{s,z,p,sm,e}}};return m;}
static struct M many(int n){struct M m={n,0};for(int i=0;i<n;i++)m.r[i]=(struct nvg_seal_region){0x1000+0x1000ull*i,0x1000,1,2,0};return m;}
static char w[200];
#define R(m,p,n,v,s) do{struct M x=m;strcpy(w,"zz");assert(nvg_seal_range_readonly(p,n,q,&x,w,sizeof w)==v);if(s)assert(strstr(w,s));else assert(!w[0]);}while(0)
int main(void){
 R(one(0x1000,0x1000,1,2,0),0x1000,0x1000,1,(char*)0);
 R(one(0x1000,0x1000,1,3,0),0x1000,8,1,"share mode 3");
 R(one(0x1000,0x1000,1,2,1),0x1000,8,1,"pager 1");
 R(one(0x1000,0x1000,3,2,0),0x1000,8,0,"prot 0x3");
 R(one(0x1000,0x1000,0,2,0),0x1000,8,0,"prot 0x0");
 R(one(0x2000,0x1000,1,2,0),0x1000,0x2000,0,"hole at 0x1000");
 R(one(0x1000,~0ull,1,2,0),0x1000,8,0,"hole");
 R(one(0x1000,0,1,2,0),0x1000,8,0,"");
 R(one(0x1000,0x1000,1,2,0),0x1000,0x1001,0,"no region at 0x2000");
 R(one(0x1000,0x1000,1,2,0),0,8,0,(char*)0); R(one(0x1000,0x1000,1,2,0),0x1000,0,0,(char*)0); R(one(0,~0ull,1,2,0),~0ull-3,8,0,(char*)0);
 {struct M x=many(1);assert(!nvg_seal_range_readonly(0x1000,8,0,&x,w,sizeof w));}
 R(many(64),0x1000,64*0x1000,1,(char*)0); R(many(65),0x1000,65*0x1000,0,"no region");
 {struct M m=many(2);m.r[0].share_mode=3;m.r[1].share_mode=4;R(m,0x1000,0x2000,1,"share mode 3");}
 {struct M x=many(1);assert(nvg_seal_range_readonly(0x1000,8,q,&x,0,0)==1);x.r[0].share_mode=3;assert(nvg_seal_range_readonly(0x1000,8,q,&x,0,9)==1);
  assert(nvg_seal_range_readonly(0x9000,8,q,&x,0,9)==0);assert(nvg_seal_range_readonly(0x800,0x1000,q,&x,0,9)==0);
  w[0]='z';assert(nvg_seal_range_readonly(0x1000,8,q,&x,w,0)==1);assert(w[0]=='z');
  assert(nvg_seal_range_readonly(0x9000,8,q,&x,w,0)==0);}
 return 0;}
