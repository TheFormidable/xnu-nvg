// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_hz_shape (metal/core/nvg_exec.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_exec.c"

#include <assert.h>
int main(void){struct nvg_hz*h=nvg_hz_create();uint32_t m=9,l=9;
 assert(nvg_hz_shape(h,10,&m,&l)==-1&&m==9&&l==9);
 nvg_hz_add_image(h,10,3,2,0);nvg_hz_add_buffer(h,11);
 assert(!nvg_hz_shape(h,10,&m,&l)&&m==3&&l==2);
 assert(!nvg_hz_shape(h,11,&m,&l)&&m==0&&l==0);
 nvg_hz_remove(h,10);assert(nvg_hz_shape(h,10,&m,&l)==-1&&nvg_hz_shape(h,1,&m,&l)==-1&&nvg_hz_shape(h,0,&m,&l)==-1);
 nvg_hz_destroy(h);return 0;}
