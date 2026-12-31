// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvmtl_dc_topo (metal/reuse-own/nvmtl_draw_cache.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/reuse-own/nvmtl_draw_cache.h"

int main(void){nvmtl_draw_cache d={0};int r=9;
 assert(nvmtl_dc_topo(&d,1,0,0,&r)==1&&r==1&&d.topo1==1&&d.restart1==1);
 assert(nvmtl_dc_topo(&d,1,0,0,&r)==0&&r==0);
 assert(nvmtl_dc_topo(&d,1,3,0,&r)==1&&r==0&&d.topo1==4);
 assert(nvmtl_dc_topo(&d,1,3,1,&r)==0&&r==1&&d.restart1==2);
 assert(nvmtl_dc_topo(&d,0,3,1,&r)==1&&r==1);
 nvmtl_dc_topo_unknown(&d);assert(nvmtl_dc_topo(&d,1,3,1,&r)==1&&r==1);
 return 0;}
