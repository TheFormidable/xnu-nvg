// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de finish (native/inproc/nvg_s3_tess.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/inproc/nvg_s3_tess.c"

static uint64_t H=1469598103934665603ull;
static void mix(const void*p,size_t n){const unsigned char*b=p;for(size_t i=0;i<n;i++)H=(H^b[i])*1099511628211ull;}
static void gold(uint64_t want){if(getenv("PRINT")){printf("%llu\n",(unsigned long long)H);exit(0);}assert(H==want);}
static uint32_t out[4096];
int main(void){
 struct ctx c; init(&c);
 for(int s=0;s<S_COUNT;s++)for(int i=0;i<3+s;i++)put(&c,s,100*s+i);
 c.id=77;
 uint32_t modes[]={26,3, 22,~0u};
 for(int m=0;m<3;m++)for(int ph=0;ph<2;ph++)for(int gl=0;gl<2;gl++)for(int ni=0;ni<3;ni++)for(int nm=0;nm<3;nm++){
  c.ni=ni; c.iface[0]=11; c.iface[1]=12; memset(out,0,sizeof out);
  size_t n=finish(&c,m,5,6,7,8,ph,gl?9:0,modes,nm,out,4096); assert(n>0 && !out[n]); mix(out,n*4); mix(&n,sizeof n);}
 c.ni=0; size_t n=finish(&c,0,5,6,7,8,0,0,NULL,0,NULL,0); assert(n>5);
 memset(out,0,sizeof out); assert(finish(&c,0,5,6,7,8,0,0,NULL,0,out,3)==n); assert(out[2]==0 && !out[3] && !out[4]); mix(out,16);
 c.ni=100; assert(finish(&c,0,5,6,7,8,0,0,NULL,0,out,4096)>100);
 c.ni=101; assert(finish(&c,0,5,6,7,8,0,0,NULL,0,out,4096)==0);
 c.ni=0; c.bad=1; assert(finish(&c,0,5,6,7,8,0,0,NULL,0,out,4096)==0);
 gold(14611614452659685506ull); return 0;}
