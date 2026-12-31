// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_vg_headroom (metal/core/nvg_vramgate.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_vramgate.h"

#define M (1ull<<20)
int main(void){assert(nvg_vg_headroom(0,0)==0);assert(nvg_vg_headroom(0,100)==0);
 assert(nvg_vg_headroom(8192*M,0)==512*M);assert(nvg_vg_headroom(16384*M,0)==512*M);assert(nvg_vg_headroom(4096*M,0)==256*M);
 assert(nvg_vg_headroom(512*M,0)==64*M);assert(nvg_vg_headroom(100*M,0)==50*M);
 assert(nvg_vg_headroom(8192*M,100)==100*M);assert(nvg_vg_headroom(8192*M,4096)==4096*M);assert(nvg_vg_headroom(8192*M,5000)==4096*M);assert(nvg_vg_headroom(100*M,1)==M);assert(nvg_vg_headroom(8192*M,3000)==3000*M);assert(nvg_vg_headroom(128*M,0)==64*M);return 0;}
