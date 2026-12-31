// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_hz_layout (metal/core/nvg_exec.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_exec.c"

#include <assert.h>
int main(void){struct nvg_hz*h=nvg_hz_create();
 assert(nvg_hz_layout(h,10,0,0)==UINT32_MAX);
 nvg_hz_add_image(h,10,3,2,1);nvg_hz_add_buffer(h,11);
 struct hz_res*r=hz_find(h,10);for(int i=0;i<6;i++)r->sub[i].layout=100+i;
 for(int m=0;m<3;m++)for(int l=0;l<2;l++)assert(nvg_hz_layout(h,10,m,l)==(uint32_t)(100+m*2+l));
 assert(nvg_hz_layout(h,10,3,0)==UINT32_MAX&&nvg_hz_layout(h,10,0,2)==UINT32_MAX&&nvg_hz_layout(h,11,0,0)==UINT32_MAX);
 nvg_hz_destroy(h);return 0;}
