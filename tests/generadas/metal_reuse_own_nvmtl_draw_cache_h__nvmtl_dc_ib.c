// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvmtl_dc_ib (metal/reuse-own/nvmtl_draw_cache.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/reuse-own/nvmtl_draw_cache.h"

int main(void){nvmtl_draw_cache d={0};
 assert(nvmtl_dc_ib(&d,1,5,0,0)==1&&d.ib_buf==5&&d.ib_off==0&&d.ib_type1==1);
 assert(!nvmtl_dc_ib(&d,1,5,0,0));assert(nvmtl_dc_ib(&d,1,6,0,0));assert(nvmtl_dc_ib(&d,1,6,4,0));assert(nvmtl_dc_ib(&d,1,6,4,1));assert(!nvmtl_dc_ib(&d,1,6,4,1));
 assert(nvmtl_dc_ib(&d,0,6,4,1));assert(d.ib_off==4&&d.ib_type1==2);
 assert(nvmtl_dc_ib(&d,1,0,0,0));assert(nvmtl_dc_ib(&d,1,0,0,0));
 return 0;}
