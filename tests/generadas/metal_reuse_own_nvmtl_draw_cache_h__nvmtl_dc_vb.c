// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvmtl_dc_vb (metal/reuse-own/nvmtl_draw_cache.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/reuse-own/nvmtl_draw_cache.h"

int main(void){static nvmtl_draw_cache d;
 assert(nvmtl_dc_vb(&d,1,0,5,0,0)==1);assert(d.vb_buf[0]==5);assert(!nvmtl_dc_vb(&d,1,0,5,0,0));assert(nvmtl_dc_vb(&d,1,1,5,0,0));
 assert(nvmtl_dc_vb(&d,1,0,5,8,0));assert(d.vb_off[0]==8);assert(nvmtl_dc_vb(&d,1,0,6,8,0));assert(nvmtl_dc_vb(&d,0,0,6,8,0));
 assert(nvmtl_dc_vb(&d,1,0,7,1,1));assert(d.vb_buf[0]==7&&d.vb_off[0]==1);assert(!nvmtl_dc_vb(&d,1,0,7,1,0));
 assert(nvmtl_dc_vb(&d,1,2,0,0,0));assert(nvmtl_dc_vb(&d,1,2,0,0,0));
 assert(nvmtl_dc_vb(&d,1,30,9,9,0));assert(!nvmtl_dc_vb(&d,1,30,9,9,0));
 nvmtl_draw_cache c=d;assert(nvmtl_dc_vb(&d,1,31,9,9,0)==1);assert(nvmtl_dc_vb(&d,1,31,9,9,0)==1);assert(!memcmp(&c,&d,sizeof d));
 return 0;}
