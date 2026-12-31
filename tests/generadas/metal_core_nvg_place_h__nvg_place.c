// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_place (metal/core/nvg_place.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_place.h"

#include <assert.h>
struct X{int dl,gate,sys,ar[6],na,br[6],nb,nf,rooms;uint32_t at[6],ft[6];char log[64];int n;};
static void L(struct X*x,char c){x->log[x->n++]=c;}
static int DL(void*c,uint32_t t){(void)t;return ((struct X*)c)->dl;}
static int G(void*c,uint32_t t,uint64_t s){(void)t;assert(s==123);return ((struct X*)c)->gate;}
static int S(void*c){return ((struct X*)c)->sys;}
static int A(void*c,uint32_t t,struct nvg_place_alloc*o){struct X*x=c;L(x,'a');x->at[x->na]=t;o->type=t;return x->ar[x->na++];}
static void Fr(void*c,struct nvg_place_alloc*a){struct X*x=c;L(x,'f');x->ft[x->nf++]=a->type;}
static int B(void*c,const struct nvg_place_alloc*a){struct X*x=c;(void)a;L(x,'b');return x->br[x->nb++];}
static void M(void*c){struct X*x=c;L(x,'m');x->rooms++;}
static struct nvg_place_alloc a;
static struct nvg_place_result run(struct X*x){struct nvg_place_ops o={x,DL,G,S,A,Fr,B,M};memset(&a,0,sizeof a);return nvg_place(&o,1,123,&a);}
#define T(...) struct X x={__VA_ARGS__};struct nvg_place_result r=run(&x)
#define CK(lg,e,w,s,v,m) assert(!strcmp(x.log,lg)&&r.err==e&&(int)r.why==w&&r.tried_sys==s&&r.tried_vram==v&&r.rooms==m)
int main(void){
 {T(.dl=0,.sys=2);CK("ab",0,NVG_PLACE_HOST,0,0,0);assert(a.type==1);}
 {T(.dl=0,.ar={-5});CK("a",-5,NVG_PLACE_HOST,0,0,0);}
 {T(.dl=0,.br={-2});CK("abf",-2,NVG_PLACE_HOST,0,0,0);}
 {T(.dl=1,.sys=2);CK("ab",0,NVG_PLACE_VRAM,0,1,0);assert(a.type==1);}
 {T(.dl=1,.sys=2,.ar={-2,0});CK("amab",0,NVG_PLACE_VRAM,0,1,1);}
 {T(.dl=1,.sys=2,.ar={-2,-2,0});CK("amaab",0,NVG_PLACE_SYS_REFUSED,1,1,1);assert(a.type==2);}
 {T(.dl=1,.sys=0,.ar={-2,-2,0});CK("amaab",0,NVG_PLACE_SYS_REFUSED,1,1,1);assert(a.type==0);}
 {T(.dl=1,.sys=-1,.ar={-2,-3});CK("ama",-3,NVG_PLACE_VRAM,0,1,1);}
 {T(.dl=1,.sys=2,.ar={-2,-2,-4});CK("amaa",-4,NVG_PLACE_VRAM,1,1,1);}
 {T(.dl=1,.gate=1,.sys=2);CK("ab",0,NVG_PLACE_SYS_GATE,1,0,0);assert(a.type==2);}
 {T(.dl=1,.gate=1,.sys=2,.ar={-2,0});CK("aab",0,NVG_PLACE_VRAM,1,1,0);assert(a.type==1);}
 {T(.dl=1,.gate=1,.sys=-1);CK("ab",0,NVG_PLACE_VRAM,0,1,0);assert(a.type==1);}
 {T(.dl=1,.gate=1,.sys=-1,.ar={-7});CK("a",-7,NVG_PLACE_VRAM,0,1,0);}
 {T(.dl=1,.sys=2,.br={-2,0});CK("abmb",0,NVG_PLACE_VRAM,0,1,1);}
 {T(.dl=1,.sys=2,.br={-2,-2,0});CK("abmbabf",0,NVG_PLACE_SYS_BIND,1,1,1);assert(a.type==2&&x.ft[0]==1);}
 {T(.dl=1,.sys=2,.br={-2,-2,-9});CK("abmbabff",-9,NVG_PLACE_VRAM,1,1,1);assert(x.ft[0]==2&&x.ft[1]==1);}
 {T(.dl=1,.sys=2,.br={-2,-2},.ar={0,-2});CK("abmbaf",-2,NVG_PLACE_VRAM,1,1,1);}
 {T(.dl=1,.sys=-1,.br={-2,-2});CK("abmbf",-2,NVG_PLACE_VRAM,0,1,1);}
 {T(.dl=1,.sys=2,.br={-3});CK("abf",-3,NVG_PLACE_VRAM,0,1,0);}
 {T(.dl=1,.gate=1,.sys=2,.br={-2,-2,0});CK("abmbabf",0,NVG_PLACE_VRAM_BIND,1,1,1);assert(a.type==1&&x.ft[0]==2);}
 return 0;}
