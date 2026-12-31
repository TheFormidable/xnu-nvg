// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_surface_plane_valid (metal/core/nvg_surface_rules.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_surface_rules.h"

#include <assert.h>
static struct nvg_surface_geometry G(void){struct nvg_surface_geometry g={0};
 g.allocation_size=1024*10+64; g.offset[1]=64; g.row_bytes[1]=1024; g.width[1]=256; g.height[1]=10; g.bytes_per_element[1]=4; g.element_width[1]=g.element_height[1]=1; return g;}
#define V(x,e) do{struct nvg_surface_geometry g=G(); x; assert(nvg_surface_plane_valid(&g,1)==(e));}while(0)
int main(void){
 V((void)0,0);
 V(g.width[1]=0,NVG_SURFACE_RULE_EMPTY); V(g.height[1]=0,NVG_SURFACE_RULE_EMPTY); V(g.row_bytes[1]=0,NVG_SURFACE_RULE_EMPTY); V(g.bytes_per_element[1]=0,NVG_SURFACE_RULE_EMPTY);
 V(g.element_width[1]=2,NVG_SURFACE_RULE_BLOCK); V(g.element_height[1]=4,NVG_SURFACE_RULE_BLOCK);
 V(g.width[1]=257,NVG_SURFACE_RULE_ROW); V(g.width[1]=255,0);
 V(g.width[1]=0x40000001u,NVG_SURFACE_RULE_ROW);
 V((g.row_bytes[1]=1040,g.height[1]=1),NVG_SURFACE_RULE_PITCH);
 V(g.offset[1]=65,NVG_SURFACE_RULE_RANGE);
 V(g.offset[1]=1024*10+65,NVG_SURFACE_RULE_RANGE);
 V(g.allocation_size=1024*10-1,NVG_SURFACE_RULE_RANGE);
 V((g.allocation_size=1024*10-1,g.offsets_unknown=1),NVG_SURFACE_RULE_RANGE);
 V((g.allocation_size=1024*10,g.offsets_unknown=1),0);
 V((g.offset[1]=99999999,g.offsets_unknown=1),0);
 V((g.allocation_size=0,g.offsets_unknown=1),0);
 V(g.allocation_size=0,NVG_SURFACE_RULE_RANGE);
 V((g.allocation_size=1ull<<40,g.offset[1]=0x100000000ull),NVG_SURFACE_RULE_RANGE);
 V((g.allocation_size=1ull<<40,g.offset[1]=0xffffffffull),0);
 V((g.allocation_size=0,g.offsets_unknown=1,g.row_bytes[1]=0x10000,g.height[1]=0x10000),NVG_SURFACE_RULE_RANGE);
 V((g.allocation_size=0,g.offsets_unknown=1,g.row_bytes[1]=0x10000,g.height[1]=0xffff),0);
 return 0;}
