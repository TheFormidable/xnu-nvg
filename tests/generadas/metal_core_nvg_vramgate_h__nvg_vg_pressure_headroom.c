// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_vg_pressure_headroom (metal/core/nvg_vramgate.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_vramgate.h"

#define M (1ull<<20)
int main(void){
 assert(nvg_vg_pressure_headroom(64*M,0,0)==512*M);assert(nvg_vg_pressure_headroom(64*M,1024*M-1,0)==512*M);assert(nvg_vg_pressure_headroom(64*M,1024*M,0)==64*M);
 assert(nvg_vg_pressure_headroom(64*M,0,1)==64*M);assert(nvg_vg_pressure_headroom(600*M,0,0)==600*M);assert(nvg_vg_pressure_headroom(512*M,0,0)==512*M);return 0;}
