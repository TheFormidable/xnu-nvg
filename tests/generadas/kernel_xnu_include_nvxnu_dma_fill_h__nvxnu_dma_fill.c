// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvxnu_dma_fill (kernel/xnu/include/nvxnu_dma_fill.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/xnu/include/nvxnu_dma_fill.h"

static int calls,fail;static unsigned long long seglen,offs[16];
static int seg(void*c,unsigned long long off,unsigned long long*a,unsigned long long*l){assert(c==&calls);offs[calls++]=off;*a=0x100000+off*2;*l=seglen;return calls==fail;}
int main(void){
 unsigned long long bus[12];
 for(int i=0;i<12;i++)bus[i]=9;
 assert(nvxnu_dma_fill(seg,&calls,0,4096,bus)==0&&calls==0);
 seglen=3*4096+100;
 assert(nvxnu_dma_fill(seg,&calls,7,4096,bus)==0&&calls==3&&offs[1]==3*4096&&offs[2]==6*4096&&bus[7]==9);
 for(int i=0;i<7;i++)assert(bus[i]==0x100000+(i/3)*3*4096ull*2+(i%3)*4096);
 calls=0;seglen=4095;assert(nvxnu_dma_fill(seg,&calls,2,4096,bus)==-1&&calls==1);
 calls=0;seglen=4096;fail=2;bus[1]=9;assert(nvxnu_dma_fill(seg,&calls,3,4096,bus)==-1&&calls==2&&bus[1]==9);
 return 0;}
