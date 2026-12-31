// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_s3_tess_twin_spirv (native/inproc/nvg_s3_tess.c), escrita por Claude */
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
static struct nvg_s3_twin_spec fr(int n){struct nvg_s3_twin_spec f; memset(&f,0,sizeof f); f.n_inputs=n;
 for(int i=0;i<n;i++){f.in[i].location=i; f.in[i].size=1+i%4; f.in[i].type=i%3; f.in[i].read=1; f.in[i].interp=(i%5==0);} return f;}
#define FN nvg_s3_tess_twin_spirv
int main(void){
 for(int k=0;k<6;k++)for(int n=0;n<8;n+=7){struct nvg_s3_tess_spec s=variant(k); struct nvg_s3_twin_spec f=fr(n); memset(out,0,sizeof out);
  size_t r=FN(&s,&f,out,16384); assert(r>5 && r<16384 && out[0]==0x07230203 && !out[r] && FN(&s,&f,NULL,0)==r); mix(out,r*4); mix(&r,sizeof r);}
 struct nvg_s3_tess_spec s=base(); struct nvg_s3_twin_spec f=fr(32); assert(FN(&s,&f,out,16384));
 f.n_inputs=33; assert(!FN(&s,&f,out,16384)); assert(!FN(&s,NULL,out,16384));
 f=fr(1); f.in[0].location=31; assert(FN(&s,&f,out,16384));
 f.in[0].location=32; assert(!FN(&s,&f,out,16384));
 f=fr(1); f.in[0].size=0; assert(!FN(&s,&f,out,16384)); f.in[0].size=5; assert(!FN(&s,&f,out,16384));
 f=fr(1); f.in[0].size=4; assert(FN(&s,&f,out,16384)); f.in[0].type=3; assert(!FN(&s,&f,out,16384));
 s.domain=0; f=fr(1); assert(!FN(&s,&f,out,16384));
 gold(1362925594935484408ull); return 0;}
