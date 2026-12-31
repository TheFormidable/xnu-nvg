// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_hz_written (metal/core/nvg_exec.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_exec.c"

#include <assert.h>
int main(void){struct nvg_hz*h=nvg_hz_create();
 assert(nvg_hz_written(h,10)==-1);
 nvg_hz_add_image(h,10,3,2,0);nvg_hz_add_buffer(h,11);
 assert(nvg_hz_written(h,10)==0&&nvg_hz_written(h,11)==0);
 struct hz_res*r=hz_find(h,10);r->sub[5].wrote=1;assert(nvg_hz_written(h,10)==1);
 r->sub[5].wrote=0;r->sub[0].wrote=1;assert(nvg_hz_written(h,10)==1);
 hz_find(h,11)->sub[0].wrote=1;assert(nvg_hz_written(h,11)==1);
 nvg_hz_destroy(h);return 0;}
