// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_pieces (metal/shader/curves/curve_math.h), escrita por Claude */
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
static int N(float x0,float x1,float x2,float x3,float r0,float r1,float r2,float r3){
 nvg_cp q[4]={{{x0,0,0},r0},{{x1,0,0},r1},{{x2,0,0},r2},{{x3,0,0},r3}};return nvg_pieces(q);}
int main(void){
 assert(N(0,1,2,3,1,1,1,1)==1); assert(N(5,5,5,5,0,0,0,0)==1);
 assert(N(0,0,1,2,1,1,1,1)==7); assert(N(0,1,2,4,1,1,1,1)==7);
 assert(N(0,0,2,4,1,1,1,1)==9); assert(N(0,1,2,5,1,1,1,1)==9);
 assert(N(0,0,1,2,4,0,0,0)==7); assert(N(0,0,1,2,0,4,0,0)==7); assert(N(0,0,1,2,0,0,4,0)==7); assert(N(0,0,1,2,0,0,0,4)==7);
 assert(N(0,0,1,2,4,4,4,4)==4);
 assert(N(0,0,1,2,0,0,0,0)==32); assert(N(0,0,26,52,1,1,1,1)==32); assert(N(0,0,25,50,1,1,1,1)==31); assert(N(0,0,40,80,1,1,1,1)==32);
 assert(N(0,0,1000,2000,1,1,1,1)==32);
 nvg_cp q[4]={{{0,0,0},1},{{0,0,0},1},{{0,3,4},1},{{0,6,8},1}}; assert(nvg_pieces(q)==14); /* sqrt(187.5)=13.7 */
 return 0;}
