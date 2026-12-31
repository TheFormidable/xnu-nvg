// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_frames_add (metal/core/nvg_frame_stats.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_frame_stats.h"

#include <assert.h>
#define S NVG_SECOND
static struct nvg_frames f;
int main(void){int k,j;uint64_t st=7,t=5*S;
 assert(nvg_frames_add(&f,&k,t,&st)==0&&f.key==&k&&f.last==t&&f.window==t&&f.frames==0&&f.n==0);
 /* 100 frames de 10 ms: una ventana */
 int r=0;for(int i=0;i<100;i++){t+=10000000;r=nvg_frames_add(&f,&k,t,&st);assert(r==(i==99));}
 assert((st&0xffff)==1000&&(st>>16&0xffff)==1000&&(st>>32&0xffff)==1000&&(st>>48)==6&&f.frames==0&&f.window==t&&f.n==100&&f.pos==100);
 /* otra superficie mientras la primera presenta */
 assert(nvg_frames_add(&f,&j,t+1000,&st)==0&&f.key==&k&&f.last==t);
 /* pausa de la misma: conserva muestras */
 t+=2*S;assert(nvg_frames_add(&f,&k,t,&st)==0&&f.n==100&&f.frames==0&&f.window==t);
 /* otra tras pausa: cero */
 t+=2*S;assert(nvg_frames_add(&f,&j,t,&st)==0&&f.key==&j&&f.n==0&&f.pos==0);
 /* justo 1 s no es pausa */
 t+=S;assert(nvg_frames_add(&f,&j,t,&st)==1&&(st&0xffff)==10&&(st>>16&0xffff)==0xffff&&(st>>32&0xffff)==0xffff&&f.n==1);
 /* 1 % peor: 200 muestras, 2 peores son 30 y 20 ms */
 f=(struct nvg_frames){0};t=10*S;nvg_frames_add(&f,&k,t,&st);
 int got=0;for(int i=0;i<200;i++){uint64_t d=i==3?30000000:i==50?20000000:4825000;t+=d;got=nvg_frames_add(&f,&k,t,&st);if(got)break;}
 assert(got);
 uint32_t n=f.n;assert(n>100&&n<=200);assert((st>>32&0xffff)==2500);
 /* anillo de 1000 */
 f=(struct nvg_frames){0};t=10*S;nvg_frames_add(&f,&k,t,&st);
 for(int i=0;i<2500;i++){t+=1000000;nvg_frames_add(&f,&k,t,&st);assert(f.pos<1000&&f.n<=1000);}
 assert(f.n==1000&&f.pos==500&&(st&0xffff)==10000&&(st>>16&0xffff)==100&&(st>>32&0xffff)==100);
 return 0;}
