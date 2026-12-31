// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvxnu_pat_has_reserved (kernel/xnu/include/nvxnu_pat.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/xnu/include/nvxnu_pat.h"


int main(void){
 assert(!nvxnu_pat_has_reserved(0));assert(!nvxnu_pat_has_reserved(NVXNU_PAT_STOCK));assert(!nvxnu_pat_has_reserved(0x0706050401000000ull));
 for(int i=0;i<64;i++)if(i%8>=3)assert(nvxnu_pat_has_reserved(1ull<<i)==1);
 for(int i=0;i<8;i++){assert(nvxnu_pat_has_reserved(2ull<<(8*i))==1);assert(nvxnu_pat_has_reserved(3ull<<(8*i))==1);
  assert(!nvxnu_pat_has_reserved(1ull<<(8*i)));assert(!nvxnu_pat_has_reserved(4ull<<(8*i)));}
 return 0;}
