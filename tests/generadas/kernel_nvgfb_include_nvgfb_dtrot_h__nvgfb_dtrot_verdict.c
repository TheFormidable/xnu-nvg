// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvgfb_dtrot_verdict (kernel/nvgfb/include/nvgfb_dtrot.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/nvgfb/include/nvgfb_dtrot.h"

static struct nvgfb_dtrot_raster ras[3]={{1280,720,0},{1920,1080,200000},{1920,1080,200000}};
static struct nvgfb_dtrot_req B(void){struct nvgfb_dtrot_req r={.pixel_clock=200000,.h_active=1920,.v_active=1080};return r;}
static void T(struct nvgfb_dtrot_req r,int idx,const char*msg){const char*w="zz";int i=nvgfb_dtrot_verdict(&r,ras,3,1920,1080,&w);assert(i==idx);if(msg)assert(w&&!strcmp(w,msg));else assert(!w);
 assert(nvgfb_dtrot_verdict(&r,ras,3,1920,1080,NULL)==idx);}
int main(void){
 struct nvgfb_dtrot_req r=B(); T(r,1,0);
 r.h_inset=1;T(r,-1,"inset");r=B();r.v_inset=1;T(r,-1,"inset");r=B();r.borders=1;T(r,-1,"borders");
 r=B();r.scaler_flags=2;T(r,-1,"unknown scaler flags");r=B();r.scaler_flags=0x100;T(r,-1,"unknown scaler flags");
 r=B();r.scaler_flags=1;T(r,1,0);
 r=B();r.scaler_flags=0x80;T(r,-1,"unknown rotation");
 r=B();r.pixel_clock=0;T(r,-1,"empty timing");r=B();r.h_active=0;T(r,-1,"empty timing");r=B();r.v_active=0;T(r,-1,"empty timing");
 r=B();r.h_scaled=1920;r.v_scaled=1080;T(r,1,0);
 const char*s="scaled desktop (needs the head scaler)";
 r=B();r.h_scaled=2560;r.v_scaled=1440;T(r,1,0);
 r.h_scaled=3840;r.v_scaled=2160;T(r,1,0);
 r.h_scaled=3841;T(r,-1,s);r.h_scaled=3840;r.v_scaled=2161;T(r,-1,s);
 r.h_scaled=1919;r.v_scaled=1440;T(r,-1,s);r.h_scaled=2560;r.v_scaled=1079;T(r,-1,s);
 r.h_scaled=1920;r.v_scaled=1200;T(r,1,0); r.h_scaled=2000;r.v_scaled=1080;T(r,1,0);
 r=B();r.h_scaled=1280;T(r,-1,s);r=B();r.v_scaled=1080;T(r,-1,s);
 r=B();r.h_active=1280;r.v_active=720;r.h_scaled=1920;r.v_scaled=1080;T(r,-1,s);
 r=B();r.v_active=1000;r.h_scaled=2000;r.v_scaled=1100;T(r,-1,s);
 r=B();r.scaler_flags=0x10;T(r,-1,"rotation without a desktop size");
 r.h_scaled=1080;T(r,-1,"rotation without a desktop size");r.h_scaled=0;r.v_scaled=1920;T(r,-1,"rotation without a desktop size");
 r.h_scaled=1080;T(r,1,0);
 const char*t="scaled rotated desktop (needs the head scaler)";
 r.h_scaled=1079;T(r,-1,t);r.h_scaled=1080;r.v_scaled=1919;T(r,-1,t);
 r=B();r.scaler_flags=0x20;r.h_scaled=1920;r.v_scaled=1080;T(r,1,0);
 r.scaler_flags=0x40;T(r,1,0);r.scaler_flags=0x70;T(r,-1,t);
 const char*n="raster not in the mode list";
 r=B();r.pixel_clock=201000;T(r,1,0);r.pixel_clock=201001;T(r,-1,n);r.pixel_clock=199000;T(r,1,0);r.pixel_clock=198999;T(r,-1,n);
 r=B();r.h_active=1921;T(r,-1,n);r=B();r.v_active=1081;T(r,-1,n);
 r=B();r.h_active=1280;r.v_active=720;T(r,-1,n);
 r=B(); assert(nvgfb_dtrot_verdict(&r,ras,1,1920,1080,NULL)==-1);
 return 0;}
