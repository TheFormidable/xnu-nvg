// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_hz_add_image (metal/core/nvg_exec.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_exec.c"

#include <assert.h>
int main(void){struct nvg_hz*h=nvg_hz_create();uint32_t m,l;
 assert(nvg_hz_add_image(h,10,0,1,0)==-1&&nvg_hz_add_image(h,10,1,0,0)==-1&&nvg_hz_shape(h,10,&m,&l)==-1);
 assert(nvg_hz_add_image(h,10,3,2,NVG_LAYOUT_GENERAL)==0);
 assert(!nvg_hz_shape(h,10,&m,&l)&&m==3&&l==2);
 assert(nvg_hz_layout(h,10,2,1)==NVG_LAYOUT_GENERAL);
 assert(nvg_hz_add_image(h,10,1,1,0)==-1&&nvg_hz_add_image(h,1,1,1,0)==-1);
 assert(nvg_hz_add_image(h,11,1,1,5)==0&&nvg_hz_layout(h,11,0,0)==5);
 nvg_hz_destroy(h);return 0;}
