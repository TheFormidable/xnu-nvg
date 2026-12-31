// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvxnu_rtd3_tick (kernel/xnu/include/nvxnu_rtd3.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/xnu/include/nvxnu_rtd3.h"

#include <assert.h>
#include <string.h>
struct F{int busy,offok,onok,n;char log[64];};
static void L(struct F*f,char c){f->log[f->n++]=c;f->log[f->n]=0;}
static int B(void*c){return ((struct F*)c)->busy;}
static void S(void*c){L(c,'s');}
static void R(void*c){L(c,'r');}
static int Of(void*c){struct F*f=c;L(f,'f');return f->offok;}
static int On(void*c){struct F*f=c;L(f,'o');return f->onok;}
int main(void){
 struct F f={0,1,1,0,""};struct nvxnu_rtd3_ops o={&f,B,S,R,Of,On};struct nvxnu_rtd3 s;
 nvxnu_rtd3_init(&s,1,1);
 assert(nvxnu_rtd3_tick(&s,&o,59)==NVXNU_RTD3_NONE&&s.idle_s==59&&f.n==0);
 f.busy=1;assert(nvxnu_rtd3_tick(&s,&o,5)==0&&s.idle_s==0&&f.n==0);f.busy=0;
 assert(nvxnu_rtd3_tick(&s,&o,30)==0);
 assert(nvxnu_rtd3_tick(&s,&o,30)==NVXNU_RTD3_POWERED_OFF&&!strcmp(f.log,"sf")&&s.state==NVXNU_RTD3_OFF&&s.offs==1);
 assert(nvxnu_rtd3_tick(&s,&o,100)==0&&f.n==2&&s.state==1);
 f.busy=1;f.onok=0;assert(nvxnu_rtd3_tick(&s,&o,1)==NVXNU_RTD3_WAKE_FAILED&&s.state==1&&s.on_failures==1&&s.ons==0&&!strcmp(f.log,"sfo"));
 f.onok=1;s.idle_s=70;assert(nvxnu_rtd3_tick(&s,&o,1)==NVXNU_RTD3_WOKE&&s.state==0&&s.ons==1&&s.idle_s==0&&!strcmp(f.log,"sfoor"));
 f.busy=0;f.offok=0;f.n=0;
 assert(nvxnu_rtd3_tick(&s,&o,60)==NVXNU_RTD3_OFF_FAILED&&!strcmp(f.log,"sfr")&&s.state==0&&s.idle_s==0&&s.off_failures==1&&s.offs==1);
 f.n=0;nvxnu_rtd3_init(&s,0,1);assert(nvxnu_rtd3_tick(&s,&o,600)==0&&f.n==0&&s.idle_s==600);
 nvxnu_rtd3_init(&s,1,0);assert(nvxnu_rtd3_tick(&s,&o,600)==0&&f.n==0&&s.state==0);
 return 0;}
