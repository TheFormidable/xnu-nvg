// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_ws_bpp (kernel/accel/kext/nvga_wsurf_plan.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_wsurf_plan.h"

int main(void){
 assert(nvga_ws_bpp(0x42475241u)==4); assert(nvga_ws_bpp(0x52474241u)==4); assert(nvga_ws_bpp(0x6c313072u)==4);
 assert(nvga_ws_bpp(0x77333072u)==4); assert(nvga_ws_bpp(32)==4); assert(nvga_ws_bpp(0x52476841u)==8);
 assert(nvga_ws_bpp(0)==0); assert(nvga_ws_bpp(33)==0);
 return 0;}
