// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_y422_decode_row (metal/core/nvg_y422.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_y422.h"

int main(void){
 uint8_t p[12],o[64];for(int i=0;i<12;i++)p[i]=(uint8_t)(i*i*7+i*13+5);
 for(uint32_t mtl=240;mtl<=241;mtl++)for(uint32_t w=0;w<=6;w++){
  memset(o,0xAB,sizeof o);nvg_y422_decode_row(mtl,p,w,o);
  uint32_t np=(w+1)/2;
  for(uint32_t x=0;x<w;x++){uint32_t k=x/2,n=(x&1)?(k+1<np?k+1:k):(k?k-1:0);
   int R=mtl==240?3:2,Bx=mtl==240?1:0,Y=mtl==240?((x&1)?2:0):((x&1)?3:1);
   assert(o[4*x]==(3*p[4*k+R]+p[4*n+R]+2)/4);assert(o[4*x+1]==p[4*k+Y]);assert(o[4*x+2]==(3*p[4*k+Bx]+p[4*n+Bx]+2)/4);assert(o[4*x+3]==255);}
  for(int i=4*w;i<64;i++)assert(o[i]==0xAB);
 }
 return 0;}
