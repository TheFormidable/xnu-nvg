// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_vg_should_spill (metal/core/nvg_vramgate.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_vramgate.h"

#define M (1ull<<20)
int main(void){uint64_t m=256<<10;
 assert(!nvg_vg_should_spill(m,0,0,0));assert(!nvg_vg_should_spill(m-1,M,M,M));assert(nvg_vg_should_spill(m,M,M,0));
 assert(!nvg_vg_should_spill(m,100*M,0,0));assert(!nvg_vg_should_spill(10*M,100*M,80*M,10*M));assert(nvg_vg_should_spill(10*M+1,100*M,80*M,10*M));
 assert(nvg_vg_should_spill(M,100*M,200*M,0));assert(nvg_vg_should_spill(M,100*M,0,100*M));return 0;}
