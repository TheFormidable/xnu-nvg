// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_curve_hit (metal/shader/curves/curve_math.h), escrita por Claude */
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
static float T,U;
static int hit(int flat,unsigned caps,unsigned ends,nvg_v3 o,nvg_v3 d,float lo,float hi){T=-9;U=-9;return nvg_curve_hit(q,flat,caps,ends,o,d,lo,hi,&T,&U);}
#define NEAR(a,b) assert(fabsf((a)-(b))<2e-3f)
static void line(void){for(int i=0;i<4;i++)q[i]=P(10*i/3.f,0,0,1);}
static void brute(void){
 int hits=0;
 for(int i=0;i<500;i++){
  nvg_v3 o=V(rnd(-20,30),rnd(-20,30),rnd(8,25)), tg=nvg_bezier(q,rnd(0,1)).p;
  tg=nvg_add(tg,V(rnd(-1,1),rnd(-1,1),rnd(-1,1)));
  nvg_v3 d=nvg_sub(tg,o); float len=sqrtf(nvg_dot(d,d)); d=nvg_scale(d,1/len);
  float best=NVG_MISS,bs=0;
  for(int k=0;k<=3000;k++){float t=nvg_ball(o,d,nvg_bezier(q,k/3000.f)); if(t<best){best=t;bs=k/3000.f;}}
  if(!hit(0,NVG_CAPS_SPHERE,3,o,nvg_scale(d,4),0,1000)) { assert(best>=NVG_MISS || nvg_ball(o,d,P(0,0,0,0))==NVG_MISS); continue; }
  if(best>=NVG_MISS) continue;
  if(fabsf(T*4-best)<.1f){hits++; (void)bs;}
 }
 assert(hits>300);
}
static void one(unsigned caps,unsigned ends,float x0,float dx,int h,float t,float u){
 int r=hit(0,caps,ends,V(x0,0,0),V(dx,0,0),0,100); assert(r==h); if(h){NEAR(T,t);NEAR(U,u);} else assert(T==-9&&U==-9);}
int main(void){
 line();
 assert(hit(0,0,0,V(5,0,-5),V(0,0,1),0,100)); NEAR(T,4); NEAR(U,.5f);
 assert(hit(0,0,0,V(5,0,-5),V(0,0,2),0,100)); NEAR(T,2); NEAR(U,.5f);
 assert(!hit(0,0,0,V(5,0,-5),V(0,0,0),0,100));
 assert(!hit(0,0,0,V(5,5,-5),V(0,0,1),0,100));
 assert(!hit(0,0,0,V(5,0,-5),V(0,0,2),0,1.9f));
 assert(!hit(0,0,0,V(5,0,-5),V(0,0,2),2.1f,100));
 assert(hit(0,0,0,V(5,0,-5),V(0,0,2),1.9f,2.1f));
 assert(hit(0,0,0,V(2.5f,0,-5000),V(0,0,1),0,1e6f)); assert(fabsf(T-4999)<.01f); NEAR(U,.25f);
 one(NVG_CAPS_NONE,3,-5,1,0,0,0); one(NVG_CAPS_NONE,3,15,-1,0,0,0);
 one(NVG_CAPS_DISK,3,-5,1,1,5,0); one(NVG_CAPS_DISK,3,15,-1,1,5,1);
 one(NVG_CAPS_SPHERE,3,-5,1,1,4,0); one(NVG_CAPS_SPHERE,3,15,-1,1,4,1);
 one(NVG_CAPS_DISK,0,-5,1,1,4,0); one(NVG_CAPS_DISK,0,15,-1,1,4,1);
 one(NVG_CAPS_DISK,1,15,-1,1,4,1); one(NVG_CAPS_DISK,2,-5,1,1,4,0);
 one(NVG_CAPS_DISK,1,-5,1,1,5,0); one(NVG_CAPS_DISK,2,15,-1,1,5,1);
 one(NVG_CAPS_NONE,1,15,-1,1,4,1); one(NVG_CAPS_NONE,2,-5,1,1,4,0);
 /* cinta */
 assert(hit(1,0,0,V(5,0,-5),V(0,0,1),0,100)); NEAR(T,5); NEAR(U,.5f);
 assert(hit(1,0,0,V(2.5f,.5f,-5),V(0,0,2),0,100)); NEAR(T,2.5f); NEAR(U,.25f);
 assert(!hit(1,0,3,V(-.5f,0,-5),V(0,0,1),0,100)); assert(!hit(1,0,3,V(10.5f,0,-5),V(0,0,1),0,100));
 assert(hit(1,0,0,V(-.5f,0,-5),V(0,0,1),0,100)); NEAR(U,0); assert(hit(1,0,0,V(10.5f,0,-5),V(0,0,1),0,100)); NEAR(U,1);
 assert(!hit(1,NVG_CAPS_DISK,3,V(-.5f,0,-5),V(0,0,1),0,100));
 assert(hit(1,NVG_CAPS_SPHERE,3,V(-.5f,0,-5),V(0,0,1),0,100));
 assert(!hit(1,NVG_CAPS_DISK,3,V(-5,0,0),V(1,0,0),4.5f,100) || T>4.5f);
 assert(!hit(1,NVG_CAPS_DISK,3,V(0,0,-5),V(0,0,1),5.5f,100));
 /* curva: comparar con fuerza bruta */
 q[0]=P(0,0,0,1);q[1]=P(3,8,0,1.5f);q[2]=P(8,-6,3,.7f);q[3]=P(12,4,0,1); brute();
 /* curva en U: los planos de corte no recortan el resto */
 q[0]=P(0,0,0,.5f);q[1]=P(10,0,0,.5f);q[2]=P(10,4,0,.5f);q[3]=P(-8,4,0,.5f);
 nvg_cp m=nvg_bezier(q,.92f); assert(m.p.x<-1);
 assert(hit(0,0,3,V(m.p.x,m.p.y,-5),V(0,0,1),0,100)); NEAR(U,.92f) ; 
 q[0]=P(-8,4,0,.5f);q[1]=P(10,4,0,.5f);q[2]=P(10,0,0,.5f);q[3]=P(0,0,0,.5f);
 assert(hit(0,0,3,V(m.p.x,m.p.y,-5),V(0,0,1),0,100)); NEAR(T,4.5f);
 assert(hit(1,0,3,V(m.p.x,m.p.y,-5),V(0,0,1),0,100));
 return 0;}
