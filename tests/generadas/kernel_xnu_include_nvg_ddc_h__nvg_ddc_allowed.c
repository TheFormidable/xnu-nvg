// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_ddc_allowed (kernel/xnu/include/nvg_ddc.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/xnu/include/nvg_ddc.h"

int main(void){
 assert(nvg_ddc_allowed(0x37,1,1));assert(nvg_ddc_allowed(0x37,2,128));assert(nvg_ddc_allowed(0x37,1,128));
 assert(!nvg_ddc_allowed(0x37,1,0));assert(!nvg_ddc_allowed(0x37,1,129));assert(!nvg_ddc_allowed(0x37,0,1));assert(!nvg_ddc_allowed(0x37,3,1));
 assert(nvg_ddc_allowed(0x50,2,128));assert(nvg_ddc_allowed(0x50,1,1));assert(!nvg_ddc_allowed(0x50,1,2));
 assert(!nvg_ddc_allowed(0x50,3,1));assert(!nvg_ddc_allowed(0x50,2,0));
 assert(!nvg_ddc_allowed(0x36,1,1));assert(!nvg_ddc_allowed(0x38,2,1));assert(!nvg_ddc_allowed(0x51,2,1));assert(!nvg_ddc_allowed(0x4f,1,1));
 return 0;}
