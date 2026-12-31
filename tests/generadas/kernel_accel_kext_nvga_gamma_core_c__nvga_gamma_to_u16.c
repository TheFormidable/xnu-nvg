// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_gamma_to_u16 (kernel/accel/kext/nvga_gamma_core.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_gamma_core.c"

#include <string.h>
static uint32_t fb(float f){uint32_t b;memcpy(&b,&f,4);return b;}
int main(void){ uint32_t in[9]; uint16_t o[32];
 float v[9]={0,0.25f,-1.0f, 0.5f,0.5f,0.5f, 1.0f,0.75f,2.0f}; for(int i=0;i<9;i++)in[i]=fb(v[i]);
 uint32_t z=fb(0), one=fb(1);
 assert(nvga_gamma_to_u16(0,3,z,one,o,3)==-1); assert(nvga_gamma_to_u16(in,3,z,one,0,3)==-1);
 assert(nvga_gamma_to_u16(in,1,z,one,o,3)==-1); assert(nvga_gamma_to_u16(in,3,z,one,o,1)==-1);
 assert(nvga_gamma_to_u16(in,3,one,one,o,3)==-1); assert(nvga_gamma_to_u16(in,3,one,z,o,3)==-1);
 memset(o,0x11,sizeof o);
 assert(nvga_gamma_to_u16(in,3,z,one,o,3)==0);
 uint16_t half=32768, q=16384, tq=49151;
 uint16_t exp[9]={0,half,65535, q,half,tq, 0,half,65535};
 for(int i=0;i<9;i++) assert(o[i]==exp[i]);
 assert(o[9]==0x1111);
 /* interpolation between two points */
 assert(nvga_gamma_to_u16(in,2,z,one,o,3)==0);
 assert(o[0]==0 && o[1]==16384 && o[2]==half);
 assert(o[3]==q && o[5]==half && o[4]==(q+half+1)/2);
 /* m=2 takes the ends */
 assert(nvga_gamma_to_u16(in,3,z,one,o,2)==0); assert(o[0]==0 && o[1]==65535 && o[2]==q && o[3]==tq);
 /* non-zero min */
 assert(nvga_gamma_to_u16(in,3,fb(0.5f),one,o,3)==0); assert(o[0]==0 && o[1]==0 && o[2]==65535);
 return 0;}
