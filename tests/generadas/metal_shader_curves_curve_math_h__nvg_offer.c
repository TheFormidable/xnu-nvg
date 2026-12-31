// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_offer (metal/shader/curves/curve_math.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/shader/curves/curve_math.h"

/* FLOJA: prueba de nvg_offer (metal/shader/curves/curve_math.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <assert.h>
#include <math.h>
#define EQ(a,b) assert(fabsf((float)(a)-(float)(b))<1e-4f)
static nvg_v3 V(float x,float y,float z){nvg_v3 v={x,y,z};return v;}
static nvg_cp P(float x,float y,float z,float r){nvg_cp c={{x,y,z},r};return c;}
static int eqv(nvg_v3 a,float x,float y,float z){return fabsf(a.x-x)<1e-4f&&fabsf(a.y-y)<1e-4f&&fabsf(a.z-z)<1e-4f;}
static unsigned seed=12345;
static float rnd(float a,float b){seed=seed*1103515245u+12345u;return a+(b-a)*((seed>>8)&0xffff)/65535.0f;}
static nvg_cut c[3]={{{0,0,0},{0,0,0},0},{{0,0,0},{0,0,0},0},{{-100,0,0},{1,0,0},1}};
static int off(float t,float u,nvg_best *h){h->lo=1;h->hi=10;h->u=-1;h->hit=0;nvg_offer(h,c,V(1,0,0),V(1,0,0),t,u);return h->hit;}
int main(void){ nvg_best h;
 assert(off(5,.3f,&h)&&h.hi==5&&h.u==.3f&&h.lo==1&&h.hit==1);
 assert(!off(1,0,&h)); assert(!off(10,0,&h)); assert(!off(.5f,0,&h)); assert(!off(11,0,&h)); assert(!off(NAN,0,&h)); assert(h.hi==10&&h.u==-1);
 c[0].on=1;c[0].at=V(4,0,0);c[0].out=V(1,0,0); /* x=1+t */
 assert(off(2,0,&h)); assert(off(3,0,&h)); assert(!off(4,0,&h)); assert(h.hi==10);
 c[0].on=0; c[1].on=1; c[1].at=V(4,0,0); c[1].out=V(-1,0,0);
 assert(!off(2,0,&h)); assert(off(3,0,&h)); assert(off(4,0,&h));
 c[1].on=0; assert(off(2,0,&h));
 return 0;}
