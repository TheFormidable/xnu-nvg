// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_ribbon (metal/shader/curves/curve_math.h), escrita por Claude */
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
static nvg_best h; static nvg_pass p;
static void reset(void){h=(nvg_best){0,100,-7,0};p=(nvg_pass){2,0,0};}
static void rib(nvg_cp a,nvg_cp b,int o0,int o1){nvg_ribbon(&h,&p,V(0,0,0),V(0,0,1),a,b,.2f,.4f,o0,o1);}
int main(void){
 reset(); rib(P(-1,0,5,1),P(3,0,7,1),0,0); EQ(p.miss,0); EQ(p.t,5.5f); EQ(p.u,.3f); assert(!h.hit);
 nvg_close(&h,&p); assert(h.hit); EQ(h.hi,5.5f);
 reset(); rib(P(-1,1.2f,5,1),P(3,1.2f,7,3),0,0); EQ(p.miss,.64f); EQ(p.t,5.5f);
 rib(P(-1,.3f,8,1),P(1,.3f,8,1),0,0); EQ(p.miss,.09f); EQ(p.t,8); EQ(p.u,.4f);
 rib(P(-1,.5f,9,1),P(1,.5f,9,1),0,0); EQ(p.miss,.09f); EQ(p.t,8); assert(!h.hit);
 rib(P(-1,3,9,1),P(1,3,9,1),0,0); assert(h.hit&&p.miss==2); EQ(h.hi,8);
 reset(); rib(P(.5f,0,5,1),P(2,0,5,1),0,0); EQ(p.miss,.25f); EQ(p.u,.2f);
 reset(); rib(P(.5f,0,5,1),P(2,0,5,1),1,0); assert(p.miss==2);
 reset(); rib(P(.5f,0,5,1),P(2,0,5,1),0,1); EQ(p.miss,.25f);
 reset(); rib(P(-2,0,5,1),P(-.5f,0,5,1),0,0); EQ(p.miss,.25f); EQ(p.u,.6f); EQ(p.t,5);
 reset(); rib(P(-2,0,5,1),P(-.5f,0,5,1),0,1); assert(p.miss==2);
 reset(); rib(P(-2,0,5,1),P(-.5f,0,5,1),1,0); EQ(p.miss,.25f);
 reset(); rib(P(-1,0,5,1),P(1,0,5,1),1,1); EQ(p.miss,0);
 reset(); p=(nvg_pass){0,3,.9f}; rib(P(.5f,0,5,1),P(2,0,5,1),1,0); assert(h.hit&&h.u==.9f&&h.hi==3);
 reset(); rib(P(0,.5f,5,1),P(0,.5f,9,1),0,0); EQ(p.miss,.25f); EQ(p.t,5); EQ(p.u,.2f);
 reset(); rib(P(0,1,5,1),P(0,1,9,1),0,0); EQ(p.miss,1); 
 reset(); rib(P(0,1.01f,5,1),P(0,1.01f,9,1),0,0); assert(p.miss==2);
 reset(); rib(P(-1,0,5,0),P(1,0,5,0),0,0); assert(p.miss==2);
 reset(); rib(P(-1,0,5,-1),P(1,0,5,-1),0,0); assert(p.miss==2);
 return 0;}
