// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_convert_sparse_pixel_regions (metal/core/nvg_sparse.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_sparse.c"

static struct nvg_region c1(uint64_t a,uint64_t b,uint64_t c,uint64_t d,uint64_t e,uint64_t f,struct nvg_size ts,uint32_t m){struct nvg_region p={{a,b,c},{d,e,f}},t={{9,9,9},{9,9,9}};nvg_convert_sparse_pixel_regions(&p,&t,ts,m,1);return t;}
#define EQ(r,a,b,c,d,e,f) do{struct nvg_region q=r;assert(q.origin.x==a&&q.origin.y==b&&q.origin.z==c&&q.size.width==d&&q.size.height==e&&q.size.depth==f);}while(0)
int main(void){
 struct nvg_size ts={100,10,4},z={0,0,0};
 EQ(c1(150,15,5,100,10,4,ts,0),1,1,1,2,2,2);
 EQ(c1(150,15,5,200,20,8,ts,1),2,2,2,1,1,1);
 EQ(c1(100,10,4,100,10,4,ts,0),1,1,1,1,1,1);
 EQ(c1(100,10,4,100,10,4,ts,1),1,1,1,1,1,1);
 EQ(c1(101,11,5,10,2,1,ts,1),2,2,2,0,0,0);
 EQ(c1(3,4,5,6,7,8,z,0),3,4,5,6,7,8);
 EQ(c1(3,4,5,6,7,8,z,1),3,4,5,6,7,8);
 EQ(c1(3,4,5,6,7,8,z,7),3,4,5,6,7,8);
 struct nvg_region p[2]={{{0,0,0},{100,10,4}},{{200,20,8},{1,1,1}}},t[3]={0};t[2].origin.x=77;
 nvg_convert_sparse_pixel_regions(p,t,ts,0,2);assert(t[0].size.width==1&&t[1].origin.x==2&&t[1].origin.y==2&&t[1].origin.z==2&&t[1].size.depth==1&&t[2].origin.x==77);
 return 0;}
