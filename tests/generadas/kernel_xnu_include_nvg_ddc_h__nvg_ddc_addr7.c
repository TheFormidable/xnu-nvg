// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_ddc_addr7 (kernel/xnu/include/nvg_ddc.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/xnu/include/nvg_ddc.h"

int main(void){
 assert(nvg_ddc_addr7(0x6e,0)==0x37);assert(nvg_ddc_addr7(0x6f,1)==0x37);assert(nvg_ddc_addr7(0x6f,5)==0x37);
 assert(nvg_ddc_addr7(0x6e,1)==0);assert(nvg_ddc_addr7(0x6f,0)==0);assert(nvg_ddc_addr7(0xa0,0)==0x50);assert(nvg_ddc_addr7(0xa1,1)==0x50);
 return 0;}
