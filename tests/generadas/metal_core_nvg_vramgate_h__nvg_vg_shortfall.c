// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_vg_shortfall (metal/core/nvg_vramgate.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_vramgate.h"

#define M (1ull<<20)
int main(void){
 assert(nvg_vg_shortfall(10*M,100*M,0,0)==0);assert(nvg_vg_shortfall(10*M,100*M,80*M,10*M)==0);assert(nvg_vg_shortfall(10*M,100*M,85*M,10*M)==5*M);
 assert(nvg_vg_shortfall(10*M,100*M,200*M,3*M)==13*M);assert(nvg_vg_shortfall(10,100*M,200*M,0)==0);assert(nvg_vg_shortfall(10*M,0,0,0)==0);return 0;}
