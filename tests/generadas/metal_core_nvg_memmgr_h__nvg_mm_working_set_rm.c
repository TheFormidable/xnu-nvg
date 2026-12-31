// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_mm_working_set_rm (metal/core/nvg_memmgr.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_memmgr.h"

#include <assert.h>
int main(void){
 assert(nvg_mm_working_set_rm(1000,800,0,0,0)==800&&nvg_mm_working_set_rm(1000,800,1000,0,0)==800&&nvg_mm_working_set_rm(1000,800,1200,0,0)==800);
 assert(nvg_mm_working_set_rm(1000,800,900,0,0)==700&&nvg_mm_working_set_rm(1000,0,900,0,0)==900);
 assert(nvg_mm_working_set_rm(1000,100,900,0,0)==1&&nvg_mm_working_set_rm(1000,50,900,0,0)==1&&nvg_mm_working_set_rm(1000,101,900,0,0)==1&&nvg_mm_working_set_rm(1000,103,900,0,0)==3);
 assert(nvg_mm_working_set_rm(3ull<<20,0,2ull<<20,1,1)==(2ull<<20)-(2ull<<20)/3 || nvg_mm_working_set_rm(3ull<<20,0,2ull<<20,1,1)==1ull<<20);
 assert(nvg_mm_working_set_rm(10ull<<20,9ull<<20,0,1,1)==8ull<<20);
 return 0;}
