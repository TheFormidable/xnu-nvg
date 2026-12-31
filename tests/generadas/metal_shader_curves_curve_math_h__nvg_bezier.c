// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_bezier (metal/shader/curves/curve_math.h), escrita por Claude */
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
int main(void){
 nvg_cp q[4]={{{1,0,0},1},{{2,3,0},2},{{5,7,1},3},{{11,13,17},9}};
 nvg_cp o=nvg_bezier(q,0); assert(eqv(o.p,1,0,0)); EQ(o.r,1);
 o=nvg_bezier(q,1); assert(eqv(o.p,11,13,17)); EQ(o.r,9);
 o=nvg_bezier(q,0.25f); float a=27/64.f,b=27/64.f,c=9/64.f,d=1/64.f;
 assert(eqv(o.p,a*1+b*2+c*5+d*11,b*3+c*7+d*13,c*1+d*17)); EQ(o.r,a+2*b+3*c+9*d);
 for(int i=0;i<4;i++) q[i].r=-1; o=nvg_bezier(q,0.5f); assert(o.r==0.0f);
 return 0;}
