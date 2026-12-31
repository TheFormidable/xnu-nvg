// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvmtl_pa_pat (metal/reuse-own/nvmtl_plane_alias.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/reuse-own/nvmtl_plane_alias.h"

#include <assert.h>
static uint8_t ref(uint32_t gen,uint64_t i){uint64_t x=(i+1)*0x9E3779B97F4A7C15ull^((uint64_t)gen+1)*0xD1B54A32D192ED03ull;x^=x>>31;x*=0xBF58476D1CE4E5B9ull;x^=x>>29;x*=0x94D049BB133111EBull;x^=x>>32;return (uint8_t)x;}
int main(void){
 int same_i=0,same_g=0;
 for(uint64_t i=0;i<4096;i++){ assert(nvmtl_pa_pat(0,i)==ref(0,i)); assert(nvmtl_pa_pat(7,i)==ref(7,i));
  same_i+=nvmtl_pa_pat(0,i)==nvmtl_pa_pat(0,i+1); same_g+=nvmtl_pa_pat(0,i)==nvmtl_pa_pat(1,i); }
 assert(same_i<100 && same_g<100);
 assert(nvmtl_pa_pat(0xffffffffu,5)==ref(0xffffffffu,5)); assert(nvmtl_pa_pat(3,1ull<<40)==ref(3,1ull<<40));
 return 0;}
