// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_mm_margin (metal/core/nvg_memmgr.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_memmgr.h"

#include <assert.h>
int main(void){const uint64_t G=1ull<<30,M=1ull<<20;
 assert(nvg_mm_margin(8*G,0,500)==0&&nvg_mm_margin(8*G,1,500)==500*M&&nvg_mm_margin(8*G,1,0)==0);
 assert(nvg_mm_margin(300,1,500)==100&&nvg_mm_margin(3*M,1,1)==M&&nvg_mm_margin(0,1,5)==0);
 assert(nvg_mm_margin(10*M,1,3)==3*M&&nvg_mm_margin(10*M,1,4)==10*M/3);
 return 0;}
