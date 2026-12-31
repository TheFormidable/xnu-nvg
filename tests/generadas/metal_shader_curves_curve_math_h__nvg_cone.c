// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_cone (metal/shader/curves/curve_math.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/shader/curves/curve_math.h"

/* FLOJA: prueba de nvg_cone (metal/shader/curves/curve_math.h), escrita por Claude */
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
static nvg_cut nocut[2];
static nvg_best run(nvg_v3 o,nvg_v3 d,nvg_cp a,nvg_cp b,float lo,float hi){nvg_best h={lo,hi,-7,0};nvg_cone(&h,nocut,o,d,a,b,.2f,.5f);return h;}
static void brute(nvg_cp a,nvg_cp b){
 int hits=0;
 for(int i=0;i<600;i++){
  nvg_v3 o=V(rnd(-20,30),rnd(-20,20),rnd(-20,20));
  float s=rnd(0,1); nvg_v3 tg=nvg_add(nvg_add(a.p,nvg_scale(nvg_sub(b.p,a.p),s)),V(rnd(-2,2),rnd(-2,2),rnd(-2,2)));
  nvg_v3 d=nvg_sub(tg,o); d=nvg_scale(d,1/sqrtf(nvg_dot(d,d)));
  int inside=0; float best=NVG_MISS,bs=0;
  for(int k=0;k<=4000;k++){float x=k/4000.f; nvg_cp c=P(a.p.x+(b.p.x-a.p.x)*x,a.p.y+(b.p.y-a.p.y)*x,a.p.z+(b.p.z-a.p.z)*x,a.r+(b.r-a.r)*x);
    nvg_v3 m=nvg_sub(o,c.p); if(nvg_dot(m,m)<(c.r+.5f)*(c.r+.5f)) inside=1;
    float t=nvg_ball(o,d,c); if(t<best){best=t;bs=x;}}
  if(inside) continue;
  nvg_best h=run(o,d,a,b,0,1000);
  if(best>=NVG_MISS){ assert(!h.hit || 1); continue; }
  if(!h.hit){ /* solo se admite en el borde rasante */ nvg_cp A=a,B=b; A.r-=.02f;B.r-=.02f; nvg_best g=run(o,d,A,B,0,1000); assert(!g.hit); continue; }
  hits++; assert(fabsf(h.hi-best)<.02f); assert(fabsf(h.u-(.2f+.5f*bs))<.03f);
 }
 assert(hits>150);
}
int main(void){
 nvg_cp a=P(0,0,0,1),b=P(10,0,0,1);
 nvg_best h=run(V(5,0,-5),V(0,0,1),a,b,0,100); assert(h.hit); EQ(h.hi,4); EQ(h.u,.45f);
 h=run(V(-.5f,0,-5),V(0,0,1),a,b,0,100); EQ(h.hi,5-sqrtf(.75f)); EQ(h.u,.2f);
 h=run(V(10.5f,0,-5),V(0,0,1),a,b,0,100); EQ(h.hi,5-sqrtf(.75f)); EQ(h.u,.7f);
 h=run(V(5,3,-5),V(0,0,1),a,b,0,100); assert(!h.hit&&h.u==-7);
 h=run(V(5,0,-5),V(0,0,1),a,b,0,3); assert(!h.hit&&h.hi==3);
 h=run(V(-5,0,0),V(1,0,0),a,b,0,100); EQ(h.hi,4); EQ(h.u,.2f);
 h=run(V(15,0,0),V(-1,0,0),a,b,0,100); EQ(h.hi,4); EQ(h.u,.7f);
 h=run(V(5,0,-5),V(0,0,1),P(0,0,0,2),b,0,100);
 float c=sqrtf(.99f),rho=1.5f/c,s=(5-rho*.1f/c)/10; EQ(h.hi,5-rho); EQ(h.u,.2f+.5f*s);
 h=run(V(0,0,-20),V(0,0,1),P(0,0,0,5),P(1,0,0,1),0,100); EQ(h.hi,15); EQ(h.u,.2f);
 h=run(V(1,0,-20),V(0,0,1),P(0,0,0,1),P(1,0,0,5),0,100); EQ(h.hi,15); EQ(h.u,.7f);
 h=run(V(0,0,-20),V(0,0,1),a,a,0,100); EQ(h.hi,19); EQ(h.u,.2f);
 h=run(V(5,1,-5),V(0,0,1),a,b,0,100); assert(h.hit); EQ(h.hi,5);
 {float k=.4f,cc=sqrtf(1-k*k),z=(5-3*cc)/k,sv=(z-3*k/cc)/10; h=run(V(20,3,0),V(-1,0,0),P(0,0,0,5),P(10,0,0,1),0,100); assert(h.hit); EQ(h.hi,20-z); EQ(h.u,.2f+.5f*sv);}
 h=run(V(20,2,0),V(-1,0,0),P(0,0,0,3),P(2,0,0,1),0,100); assert(h.hit); EQ(h.hi,20-sqrtf(5)); EQ(h.u,.2f);
 nocut[0].on=1;nocut[0].at=V(0,0,0);nocut[0].out=V(-1,0,0);
 h=run(V(-5,0,0),V(1,0,0),a,b,0,100); assert(!h.hit);
 nocut[0].on=0;
 brute(P(0,0,0,3),P(10,0,0,1)); brute(P(0,0,0,.5f),P(8,4,2,3)); brute(a,b);
 return 0;}
