// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de to16 (kernel/accel/kext/nvga_gamma_core.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_gamma_core.c"

static uint32_t F(float f){ uint32_t u; memcpy(&u,&f,4); return u; }
int main(void){
 assert(to16(F(0.f),0,65536)==0); assert(to16(F(-1.f),0,65536)==0);
 assert(to16(F(1.f),0,65536)==0xffff); assert(to16(F(2.f),0,65536)==0xffff);
 assert(to16(F(.5f),0,65536)==32768);
 assert(to16(F(.25f),0,65536)==16384);
 assert(to16(F(1.f),65536,65536)==0);
 assert(to16(F(1.f),32768,65536)==32768);
 assert(to16(F(1.f/65536),0,3)==21845);
 assert(to16(F(2.f/65536),0,3)==43690);
 assert(to16(F(1.f/65536),0,2)==32768);
 return 0;}
