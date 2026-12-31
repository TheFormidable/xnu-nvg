// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_to_bezier (metal/shader/curves/curve_math.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/shader/curves/curve_math.h"

#include <assert.h>
#include <math.h>
#define EQ(a,b) assert(fabsf((float)(a)-(float)(b))<1e-4f)
static nvg_v3 V(float x,float y,float z){nvg_v3 v={x,y,z};return v;}
static nvg_cp P(float x,float y,float z,float r){nvg_cp c={{x,y,z},r};return c;}
static int eqv(nvg_v3 a,float x,float y,float z){return fabsf(a.x-x)<1e-4f&&fabsf(a.y-y)<1e-4f&&fabsf(a.z-z)<1e-4f;}
static unsigned seed=12345;
static float rnd(float a,float b){seed=seed*1103515245u+12345u;return a+(b-a)*((seed>>8)&0xffff)/65535.0f;}
static const nvg_cp c[4]={{{1,2,3},1},{{7,-1,4},2},{{13,8,-2},5},{{-3,5,9},11}};
static void is(nvg_cp q,float w0,float w1,float w2,float w3){
 float x=w0*c[0].p.x+w1*c[1].p.x+w2*c[2].p.x+w3*c[3].p.x, y=w0*c[0].p.y+w1*c[1].p.y+w2*c[2].p.y+w3*c[3].p.y,
 z=w0*c[0].p.z+w1*c[1].p.z+w2*c[2].p.z+w3*c[3].p.z, r=w0*c[0].r+w1*c[1].r+w2*c[2].r+w3*c[3].r;
 assert(eqv(q.p,x,y,z)); EQ(q.r,r);}
int main(void){ nvg_cp q[4]; const float t=1.f/3,s=1.f/6;
 for(unsigned n=2;n<=4;n+=2){ nvg_to_bezier(NVG_BASIS_LINEAR,n,c,q); is(q[0],1,0,0,0); is(q[1],2*t,t,0,0); is(q[2],t,2*t,0,0); is(q[3],0,1,0,0);}
 nvg_to_bezier(NVG_BASIS_CATMULL_ROM,4,c,q); is(q[0],0,1,0,0); is(q[1],-s,1,s,0); is(q[2],0,s,1,-s); is(q[3],0,0,1,0);
 nvg_to_bezier(NVG_BASIS_BEZIER,4,c,q); is(q[0],1,0,0,0); is(q[1],0,1,0,0); is(q[2],0,0,1,0); is(q[3],0,0,0,1);
 nvg_to_bezier(NVG_BASIS_BSPLINE,4,c,q); is(q[0],s,4*s,s,0); is(q[1],0,2*t,t,0); is(q[2],0,t,2*t,0); is(q[3],0,s,4*s,s);
 nvg_to_bezier(NVG_BASIS_BEZIER,3,c,q); is(q[0],1,0,0,0); is(q[1],t,2*t,0,0); is(q[2],0,2*t,t,0); is(q[3],0,0,1,0);
 nvg_to_bezier(NVG_BASIS_BSPLINE,3,c,q); is(q[0],.5f,.5f,0,0); is(q[1],.5f*t,.5f*t+2*t,0,0); is(q[2],0,2*t+.5f*t,.5f*t,0); is(q[3],0,.5f,.5f,0);
 return 0;}
