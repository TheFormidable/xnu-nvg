// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_vg_enabled (metal/core/nvg_vramgate.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_vramgate.h"

int main(void){assert(nvg_vg_enabled(0,0)==1);assert(nvg_vg_enabled(0,1)==0);assert(nvg_vg_enabled("",0)==1);assert(nvg_vg_enabled("",1)==0);
 assert(nvg_vg_enabled("0",0)==0);assert(nvg_vg_enabled("0",1)==0);assert(nvg_vg_enabled("1",1)==1);assert(nvg_vg_enabled("1",0)==1);return 0;}
