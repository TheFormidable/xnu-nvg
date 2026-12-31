// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_vg_should_spill_rm (metal/core/nvg_vramgate.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_vramgate.h"

#define M (1ull<<20)
int main(void){uint64_t m=256<<10,B=8000*M;
 assert(!nvg_vg_should_spill_rm(M,0,0,0,0,0,0,0));assert(!nvg_vg_should_spill_rm(m-1,B,B,0,0,0,0,0));assert(nvg_vg_should_spill_rm(m,B,B,0,0,0,0,0));
 /* sin presion */
 assert(!nvg_vg_should_spill_rm(1000*M,B,6000*M,0,0,0,100*M,0));assert(!nvg_vg_should_spill_rm(1900*M,B,6000*M,0,0,0,100*M,0));assert(nvg_vg_should_spill_rm(1900*M+1,B,6000*M,0,0,0,100*M,0));
 /* presion: head minimo 512M */
 assert(!nvg_vg_should_spill_rm(288*M,B,7200*M,0,0,0,64*M,0));assert(nvg_vg_should_spill_rm(288*M+1,B,7200*M,0,0,0,64*M,0));assert(!nvg_vg_should_spill_rm(736*M,B,7200*M,0,0,0,64*M,1));
 /* cifras del RM */
 assert(nvg_vg_should_spill_rm(M,B,0,B,B,100*M,64*M,0));assert(!nvg_vg_should_spill_rm(M,B,0,B,B,4000*M,64*M,0));
 assert(nvg_vg_should_spill_rm(5000*M,B,0,B,4000*M,8000*M,64*M,0));
 return 0;}
