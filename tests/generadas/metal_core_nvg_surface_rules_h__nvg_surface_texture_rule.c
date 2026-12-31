// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_surface_texture_rule (metal/core/nvg_surface_rules.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_surface_rules.h"

static struct nvg_surface_geometry g2(void){struct nvg_surface_geometry g={0};g.plane_count=2;g.allocation_size=4096;g.offset[0]=0;g.offset[1]=2048;
 for(int i=0;i<2;i++){g.element_width[i]=g.element_height[i]=1;g.row_bytes[i]=64;}g.width[0]=64;g.height[0]=32;g.bytes_per_element[0]=1;g.width[1]=32;g.height[1]=16;g.bytes_per_element[1]=2;return g;}
#define T(v,p,w,h,b,...) do{struct nvg_surface_geometry g=g2();__VA_ARGS__;assert(nvg_surface_texture_rule(&g,p,w,h,b)==NVG_SURFACE_RULE_##v);}while(0)
int main(void){
 assert(nvg_surface_texture_rule(0,0,1,1,1)==NVG_SURFACE_RULE_PLANES);
 T(PLANES,0,64,32,1,g.plane_count=0); T(PLANES,0,64,32,1,g.plane_count=3);
 T(OK,0,64,32,1,(void)0); T(OK,1,32,16,2,(void)0); T(OK,0,64,32,1,g.plane_count=1); T(INDEX,1,64,32,1,g.plane_count=1); T(INDEX,2,64,32,1,(void)0);
 T(EMPTY,0,64,32,1,g.height[1]=0); T(EMPTY,1,32,16,2,g.width[0]=0); T(BLOCK,0,64,32,1,g.element_width[1]=4);
 T(OK,0,64,32,1,g.plane_count=1;g.height[1]=0);
 T(OVERLAP,0,64,32,1,g.offset[1]=1984); T(OVERLAP,0,64,32,1,g.offset[1]=0); T(OVERLAP,0,64,32,1,g.offset[0]=1023;g.offset[1]=0);
 T(OK,0,64,32,1,g.offset[0]=1024;g.offset[1]=0); 
 T(OK,0,64,32,1,g.offsets_unknown=1;g.offset[1]=0);
 T(OK,0,16,32,4,(void)0); T(OK,1,16,16,4,(void)0); T(OK,0,32,32,2,(void)0);
 T(FORMAT,0,15,32,4,(void)0); T(FORMAT,0,17,32,4,(void)0);
 T(SIZE,0,16,31,4,(void)0); T(SIZE,0,16,33,4,(void)0);
 T(FORMAT,0,1,32,64,g.width[0]=64;g.row_bytes[0]=96;g.offset[1]=3072;g.allocation_size=5000);
 T(SIZE,0,63,32,1,(void)0); T(SIZE,0,64,31,1,(void)0); T(SIZE,1,32,32,2,(void)0); T(SIZE,1,64,16,2,(void)0);
 return 0;}
