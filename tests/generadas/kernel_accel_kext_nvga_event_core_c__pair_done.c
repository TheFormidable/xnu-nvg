// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de pair_done (kernel/accel/kext/nvga_event_core.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_event_core.c"

static uint64_t P(uint32_t i,uint32_t v){ return i|((uint64_t)v<<32); }
int main(void){
 uint32_t w[4]={0,100,0xfffffff0u,7};
 assert(pair_done(P(NVGA_EV_EMPTY,5),w,4)==1);
 assert(pair_done(P(1,100),w,4)==1); assert(pair_done(P(1,99),w,4)==1); assert(pair_done(P(1,101),w,4)==0);
 assert(pair_done(P(2,5),w,4)==0); assert(pair_done(P(2,0xffffffe0u),w,4)==1);
 assert(pair_done(P(3,7),w,3)==0); assert(pair_done(P(9,0),w,4)==0);
 return 0;}
