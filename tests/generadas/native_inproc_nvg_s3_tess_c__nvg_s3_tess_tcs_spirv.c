// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_s3_tess_tcs_spirv (native/inproc/nvg_s3_tess.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/inproc/nvg_s3_tess.c"

static uint64_t H=1469598103934665603ull;
static void mix(const void*p,size_t n){const unsigned char*b=p;for(size_t i=0;i<n;i++)H=(H^b[i])*1099511628211ull;}
static void gold(uint64_t want){if(getenv("PRINT")){printf("%llu\n",(unsigned long long)H);exit(0);}assert(H==want);}
static struct nvg_s3_tess_spec base(void){struct nvg_s3_tess_spec s; memset(&s,0,sizeof s); s.n_attrs=3; s.domain=1; s.control_points=3;
 s.attr[0]=(struct nvg_s3_tess_attr){0,4,0,0xf}; s.attr[1]=(struct nvg_s3_tess_attr){2,1,1,1}; s.attr[2]=(struct nvg_s3_tess_attr){31,3,2,5}; return s;}
static struct nvg_s3_tess_spec variant(int k){struct nvg_s3_tess_spec s=base();
 if(k==1){s.domain=2;s.control_points=4;}
 if(k==2){s.per_patch=1;s.pow2=1;}
 if(k==3){s.domain=2;s.control_points=32;s.spacing=1;s.ccw=1;s.point_mode=1;}
 if(k==4){s.spacing=2;s.n_attrs=1;s.control_points=1;s.attr[0].read=0;}
 if(k==5){s.n_attrs=16;for(int i=0;i<16;i++)s.attr[i]=(struct nvg_s3_tess_attr){i,1+i%4,i%3,(i&1)};}
 return s;}
static uint32_t out[16384];
int main(void){
 for(int k=0;k<6;k++){struct nvg_s3_tess_spec s=variant(k); memset(out,0,sizeof out); size_t n=nvg_s3_tess_tcs_spirv(&s,out,16384);
  assert(n>5 && n<16384 && out[0]==0x07230203 && !out[n] && nvg_s3_tess_tcs_spirv(&s,NULL,0)==n); mix(out,n*4); mix(&n,sizeof n);}
 struct nvg_s3_tess_spec s=base(); s.domain=0; assert(!nvg_s3_tess_tcs_spirv(&s,out,16384)); s.domain=3; assert(!nvg_s3_tess_tcs_spirv(&s,out,16384));
 s=base(); s.control_points=33; assert(!nvg_s3_tess_tcs_spirv(&s,out,16384)); assert(!nvg_s3_tess_tcs_spirv(NULL,out,16384));
 gold(12275875146809040040ull); return 0;}
