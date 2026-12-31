// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_gamma_q16 (kernel/accel/kext/nvga_gamma_core.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_gamma_core.c"

#include <string.h>
static uint32_t fb(float f){uint32_t b;memcpy(&b,&f,4);return b;}
#define Q(f) nvga_gamma_q16(fb(f))
int main(void){
 assert(Q(0.0f)==0); assert(Q(1.0f)==65536); assert(Q(-1.0f)==-65536); assert(Q(0.5f)==32768); assert(Q(1.5f)==98304);
 assert(Q(128.0f)==128*65536); assert(Q(256.0f)==256*65536); assert(Q(-1000.0f)==-1000*65536);
 assert(Q(32767.0f)==32767*65536); assert(Q(32768.0f)==INT32_MAX); assert(Q(-32768.0f)==INT32_MIN);
 assert(Q(1e30f)==INT32_MAX); assert(Q(-1e30f)==INT32_MIN); assert(Q(1e12f)==INT32_MAX);
 assert(nvga_gamma_q16(0x7f800000u)==INT32_MAX); assert(nvga_gamma_q16(0xff800000u)==INT32_MIN);
 assert(nvga_gamma_q16(0x7fc00000u)==0); assert(nvga_gamma_q16(0xffc00000u)==0); assert(nvga_gamma_q16(0x7f800001u)==0);
 assert(nvga_gamma_q16(1)==0); assert(nvga_gamma_q16(0x007fffffu)==0); assert(nvga_gamma_q16(0x807fffffu)==0);
 assert(Q(1.0f/65536)==1); assert(Q(1.0f/131072)==0); assert(Q(1e-30f)==0); assert(Q(-3.0f/65536)==-3);
 /* large exponents up to max finite */
 for(int e=150;e<255;e++){ assert(nvga_gamma_q16((uint32_t)e<<23)==INT32_MAX); }
 for(int e=1;e<110;e++){ assert(nvga_gamma_q16(((uint32_t)e<<23)|0x7fffffu)==0); }
 return 0;}
