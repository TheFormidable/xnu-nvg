// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de kind_known (native/inproc/nvg_s3_blob.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/inproc/nvg_s3_blob.c"

#include <assert.h>
static int in(uint32_t k,const uint32_t*l){for(;*l;l++)if(*l==k)return 1;return 0;}
int main(void){
 uint32_t c[]={1,3,33,57,69,21,24,16,0x1210,0x1204,23,55,58,83,60,0},v[]={1,3,33,57,69,21,23,45,53,54,55,58,83,78,0},
 tc[]={1,3,33,57,69,45,53,54,55,58,83,0},f[]={1,3,33,57,69,21,16,0x1210,44,45,53,23,55,58,83,0},
 me[]={1,3,33,57,69,23,45,53,54,55,58,77,83,0x4b,0},tk[]={1,3,33,57,69,23,45,53,54,55,58,83,0x4c,0},un[]={1,3,33,57,69,0};
 struct{uint32_t s;const uint32_t*l;}t[]={{5,c},{1,v},{6,tc},{7,tc},{2,f},{9,me},{10,tk},{0,un},{3,un}};
 for(int i=0;i<9;i++)for(uint32_t k=0;k<0x1300;k++){
   assert(!!kind_known(t[i].s,k)==in(k,t[i].l));
   uint32_t h=k|0x40000u;int w=(t[i].s==9&&k==0x4b)||(t[i].s==10&&k==0x4c);assert(!!kind_known(t[i].s,h)==w);}
 return 0;}
