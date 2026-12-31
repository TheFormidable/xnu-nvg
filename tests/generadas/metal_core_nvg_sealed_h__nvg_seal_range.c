// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_seal_range (metal/core/nvg_sealed.h), escrita por Claude */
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
#define R(m,p,n,v) do{struct M x=m;assert(nvg_seal_range(p,n,q,&x)==v);}while(0)
int main(void){
 R(one(0x1000,0x1000,1,1,0),0x1000,0x1000,1); R(one(0x1000,0x1000,1,2,0),0x1800,0x100,1);
 R(one(0x1000,0x1000,1,3,0),0x1000,8,0); R(one(0x1000,0x1000,3,2,0),0x1000,8,0); R(one(0x1000,0x1000,0,2,0),0x1000,8,0); R(one(0x1000,0x1000,1,2,1),0x1000,8,0);
 R(one(0x1000,0x1000,1,2,0),0,8,0); R(one(0x1000,0x1000,1,2,0),0x1000,0,0); R(one(0,~0ull,1,2,0),~0ull-3,8,0);
 {struct M x=many(1);assert(!nvg_seal_range(0x1000,8,0,&x));}
 R(one(0x2000,0x1000,1,2,0),0x1000,0x2000,0);
 R(one(0x1000,0x1000,1,2,0),0x1000,0x1001,0);
 R(many(2),0x1000,0x2000,1); R(many(64),0x1000,64*0x1000,1); R(many(65),0x1000,65*0x1000,0);
 R(one(0x1000,~0ull,1,2,0),0x1000,8,0);
 R(one(0x1000,0,1,2,0),0x1000,8,0);
 {struct M m=many(2);m.r[1].start+=0x1000;R(m,0x1000,0x2000,0);}
 {struct M m=many(2);m.r[1].protection=3;R(m,0x1000,0x2000,0);R(m,0x1000,0x1000,1);}
 /* region que termina justo en at */
 {struct M m=one(0x800,0x800,1,2,0);struct nvg_seal_region r=m.r[0];(void)r;}
 return 0;}
