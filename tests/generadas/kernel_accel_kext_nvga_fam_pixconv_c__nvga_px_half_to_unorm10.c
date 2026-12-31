// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_px_half_to_unorm10 (kernel/accel/kext/nvga_fam_pixconv.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_fam_pixconv.c"

int main(void){
#define H nvga_px_half_to_unorm10
 assert(H(0)==0); assert(H(1)==0); assert(H(0x3ff)==0); assert(H(0x8000)==0); assert(H(0xbc00)==0); assert(H(0xfc00)==0);
 assert(H(0x7c00)==1023); assert(H(0x7c01)==0); assert(H(0x7e00)==0);
 assert(H(0x3c00)==1023); assert(H(0x3c01)==1023); assert(H(0x3dff)==1023); assert(H(0x3fff)==1023); assert(H(0x4000)==1023); assert(H(0x7bff)==1023);
 for(uint32_t h=0x400; h<0x3c00; h++){ uint32_t e=h>>10, m=h&0x3ff;
   double v=(1024+m); for(uint32_t i=e;i<25;i++) v/=2;
   assert(H((uint16_t)h)==(uint32_t)(v*1023+0.5)); }
 return 0;}
