// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_ball (metal/shader/curves/curve_math.h), escrita por Claude */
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
int main(void){ nvg_v3 d=V(0,0,1);
 EQ(nvg_ball(V(0,0,-5),d,P(0,0,0,1)),4);
 EQ(nvg_ball(V(0,0,-5),d,P(0,0,0,2)),3);
 EQ(nvg_ball(V(1,0,-5),d,P(0,0,0,1)),5);
 assert(nvg_ball(V(2,0,-5),d,P(0,0,0,1))==NVG_MISS);
 EQ(nvg_ball(V(.6f,0,-5),d,P(0,0,0,1)),4.2f);
 EQ(nvg_ball(V(0,0,0),d,P(0,0,0,1)),-1);
 EQ(nvg_ball(V(0,0,0),d,P(1,2,10,3)),10-2);
 EQ(nvg_ball(V(5,0,0),V(-1,0,0),P(1,0,0,1)),3);
 return 0;}
