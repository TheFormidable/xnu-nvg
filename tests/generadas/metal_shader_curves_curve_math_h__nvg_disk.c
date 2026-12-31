// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_disk (metal/shader/curves/curve_math.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/shader/curves/curve_math.h"

/* FLOJA: prueba de nvg_disk (metal/shader/curves/curve_math.h), escrita por Claude */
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
static nvg_cut c={{0,0,5},{0,0,-1},1};
static nvg_best run(nvg_v3 o,nvg_v3 d,float lo,float hi){nvg_best h={lo,hi,-7,0};nvg_disk(&h,o,d,&c,2,.5f);return h;}
int main(void){
 nvg_best h=run(V(0,0,1),V(0,0,1),0,100); assert(h.hit==1&&h.u==.5f); EQ(h.hi,4);
 h=run(V(2,0,1),V(0,0,1),0,100); assert(h.hit); 
 h=run(V(2.1f,0,1),V(0,0,1),0,100); assert(!h.hit&&h.hi==100&&h.u==-7);
 h=run(V(1.5f,1.5f,1),V(0,0,1),0,100); assert(!h.hit);
 h=run(V(0,0,1),V(0,0,1),0,4); assert(!h.hit);
 h=run(V(0,0,1),V(0,0,1),4,100); assert(!h.hit);
 h=run(V(0,0,9),V(0,0,-1),0,100); assert(!h.hit);
 h=run(V(0,0,9),V(0,0,-1),-100,100); assert(!h.hit);
 h=run(V(0,0,1),V(1,0,0),-1e30f,1e30f); assert(!h.hit);
 h=run(V(-3,0,1),V(.6f,0,.8f),0,100); assert(h.hit); EQ(h.hi,5);
 return 0;}
