// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvxnu_bar1_pick_slot (kernel/xnu/include/nvxnu_bar1_auto.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/xnu/include/nvxnu_bar1_auto.h"

static uint64_t seen[40],lens;static int calls,freeat,ret;
static int busy(void*c,uint64_t b,uint64_t l){assert(c==&calls);seen[calls]=b;lens=l;calls++;return calls>freeat?0:ret;}
static int run(uint64_t mn,uint64_t mx,uint64_t size,uint64_t total,int f,uint64_t*base){struct nvxnu_win w={mn,mx};calls=0;freeat=f;return nvxnu_bar1_pick_slot(&w,size,total,busy,&calls,base);}
int main(void){
 uint64_t b=7;
 assert(!nvxnu_bar1_pick_slot(NULL,16,16,busy,&calls,&b));ret=1;
 assert(!run(0,1023,0,16,0,&b));assert(!run(0,1023,3,16,0,&b));assert(!run(0,1023,32,16,0,&b));
 assert(!run(1023,1023,1,1,0,&b));assert(!run(2000,1000,16,16,0,&b));assert(!run(1000,1015,16,32,0,&b));assert(b==7&&calls==0);
 assert(run(0,1023,256,256,0,&b)&&b==768&&lens==256&&calls==1);
 assert(run(0,1023,256,300,0,&b)&&b==512&&lens==300);
 assert(run(0,1023,256,1024,0,&b)&&b==0);
 assert(run(0,1023,256,256,2,&b)&&b==256&&calls==3&&seen[1]==512);
 ret=-1;assert(run(0,1023,256,256,1,&b)&&b==512);ret=1;
 b=7;assert(!run(0,1023,256,256,99,&b)&&calls==4&&b==7);
 assert(!run(512,1023,256,256,99,&b)&&calls==2);
 assert(!run(1,256,256,256,0,&b)&&calls==0);
 assert(!run(0,100000,16,16,99,&b)&&calls==16);
 assert(run(0,100000,16,16,15,&b)&&calls==16);
 struct nvxnu_win w={0,1023};assert(nvxnu_bar1_pick_slot(&w,256,256,0,0,&b)&&b==768);
 return 0;}
