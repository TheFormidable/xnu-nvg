// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_s3_twin_spirv (native/inproc/nvg_s3_twin.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/inproc/nvg_s3_twin.c"

static uint64_t H=1469598103934665603ull;
static void mix(const void*p,size_t n){const unsigned char*b=p;for(size_t i=0;i<n;i++)H=(H^b[i])*1099511628211ull;}
static void gold(uint64_t want){if(getenv("PRINT")){printf("%llu\n",(unsigned long long)H);exit(0);}assert(H==want);}
static uint32_t out[8192];
#define FN nvg_s3_twin_spirv
static struct nvg_s3_twin_spec base(void){struct nvg_s3_twin_spec s; memset(&s,0,sizeof s); s.out_size=4; return s;}
static struct nvg_s3_twin_spec one(void){struct nvg_s3_twin_spec s=base(); s.n_inputs=1; s.in[0]=(struct nvg_s3_twin_input){0,4,1,0,0,0}; return s;}
static void run1(struct nvg_s3_twin_spec s){memset(out,0,sizeof out); size_t n=FN(&s,out,8192); assert(n>5 && n<8192 && !out[n] && FN(&s,NULL,0)==n); mix(out,n*4); mix(&n,sizeof n);}
#define BAD(...) do{struct nvg_s3_twin_spec s=one(); __VA_ARGS__; assert(!FN(&s,out,8192));}while(0)
#define OK(...) do{struct nvg_s3_twin_spec s=one(); __VA_ARGS__; run1(s);}while(0)
int main(void){
 run1(base()); run1(one());
 for(unsigned b=1;b<=1024;b<<=1) OK(s.builtins=b);
 OK(s.builtins=2047); OK(s.frag_coord=15; s.point_coord=3); OK(s.frag_coord=5); OK(s.point_coord=2);
 for(int t=0;t<3;t++)for(int z=1;z<=4;z++){OK(s.out_type=t; s.out_size=z); OK(s.out_type=t; s.out_size=z; s.builtins=256);
   OK(s.n_extra=7; for(int e=0;e<7;e++){s.extra_type[e]=(t+e)%3; s.extra_size[e]=(z+e)%5;});}
 OK(s.in[0].interp=1); OK(s.in[0].interp=2); OK(s.in[0].aux=1); OK(s.in[0].aux=2); OK(s.in[0].aux=3);
 OK(s.in[0].type=1; s.in[0].interp=1); OK(s.in[0].type=2; s.in[0].interp=1; s.in[0].size=1);
 OK(s.in[0].read=15; s.in[0].location=31);
 OK(s.n_inputs=32; for(int i=0;i<32;i++)s.in[i]=(struct nvg_s3_twin_input){i,1+i%4,1,0,0,0});
 BAD(s.n_inputs=33); BAD(s.out_type=3); BAD(s.out_size=0); BAD(s.out_size=5); BAD(s.n_extra=8); BAD(s.frag_coord=16); BAD(s.point_coord=4);
 BAD(s.n_extra=1; s.extra_type[0]=3); BAD(s.n_extra=1; s.extra_size[0]=5);
 BAD(s.in[0].location=32); BAD(s.in[0].size=0); BAD(s.in[0].size=5); BAD(s.in[0].read=0); BAD(s.in[0].size=2; s.in[0].read=4);
 BAD(s.in[0].type=3; s.in[0].interp=1); BAD(s.in[0].interp=3); BAD(s.in[0].aux=4); BAD(s.in[0].type=1); BAD(s.n_inputs=2; s.in[1]=s.in[0]);
 struct nvg_s3_twin_spec s=one(); size_t n=FN(&s,out,8192); memset(out,0,sizeof out); assert(FN(&s,out,7)==n && out[6] && !out[7]);
 gold(17611735766595655763ull); return 0;}
