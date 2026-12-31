// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_gamma_peak (kernel/accel/kext/nvga_gamma_core.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_gamma_core.c"

int main(void){ uint16_t o[10]={1,2,3,4,5,6,0,0,0,900};
 assert(nvga_gamma_peak(o,3)==6); assert(nvga_gamma_peak(o,2)==6); assert(nvga_gamma_peak(o,1)==3); assert(nvga_gamma_peak(o,0)==0);
 assert(nvga_gamma_peak(0,3)==0); o[0]=65535; assert(nvga_gamma_peak(o,3)==65535); o[0]=1; o[8]=700; assert(nvga_gamma_peak(o,3)==700);
 return 0;}
