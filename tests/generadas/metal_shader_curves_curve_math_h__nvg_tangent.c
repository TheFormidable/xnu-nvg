// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_tangent (metal/shader/curves/curve_math.h), escrita por Claude */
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
static nvg_cp q[4];
static void set(float a,float b,float c,float d){float v[4]={a,b,c,d};for(int i=0;i<4;i++)q[i]=P(v[i],2*v[i],-v[i],1);}
static void is(int end,float k){nvg_v3 t=nvg_tangent(q,end);assert(eqv(t,k,2*k,-k));}
int main(void){
 set(1,3,7,15); is(0,2); is(1,8);
 set(1,1,7,15); is(0,6); is(1,8);
 set(1,1,1,15); is(0,14); is(1,14);
 set(1,3,15,15); is(1,12);
 set(1,15,15,15); is(1,14); is(0,14);
 set(4,4,4,4); is(0,0); is(1,0);
 return 0;}
