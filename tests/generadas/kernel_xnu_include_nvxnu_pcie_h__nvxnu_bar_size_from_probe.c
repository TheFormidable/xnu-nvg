// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvxnu_bar_size_from_probe (kernel/xnu/include/nvxnu_pcie.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/xnu/include/nvxnu_pcie.h"

int main(void){
 assert(nvxnu_bar_size_from_probe(0xff000000u,0,0)==0x1000000ull);
 assert(nvxnu_bar_size_from_probe(0xfffffff0u,0,0)==16);assert(nvxnu_bar_size_from_probe(0xfffffff8u,0,0)==16);
 assert(nvxnu_bar_size_from_probe(0xff00000cu,0xffffffffu,1)==0x1000000ull);
 assert(nvxnu_bar_size_from_probe(0x0000000cu,0xfffffffcu,1)==(4ull<<32));
 assert(nvxnu_bar_size_from_probe(0xff000000u,0x12345678u,0)==0x1000000ull);
 assert(nvxnu_bar_size_from_probe(0xff000001u,0,0)==0);assert(nvxnu_bar_size_from_probe(0xffffffffu,0xffffffffu,1)==0);
 assert(nvxnu_bar_size_from_probe(0,0,0)==0);assert(nvxnu_bar_size_from_probe(8,0,0)==0);assert(nvxnu_bar_size_from_probe(0,0,1)==0);
 assert(nvxnu_bar_size_from_probe(0,5,0)==0);
 return 0;}
