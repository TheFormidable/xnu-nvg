// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_hz_access (metal/core/nvg_exec.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_exec.c"

#include <assert.h>
int main(void){struct nvg_hz*h=nvg_hz_create();
 assert(nvg_hz_access(h,10)==0);
 nvg_hz_add_image(h,10,3,2,0);nvg_hz_add_buffer(h,11);
 assert(nvg_hz_access(h,10)==0);
 struct hz_res*r=hz_find(h,10);r->sub[0].w_access=1;r->sub[3].vis_access=2;r->sub[5].first_access=4;
 assert(nvg_hz_access(h,10)==7&&nvg_hz_access(h,11)==0);
 struct hz_sub two[7]={{0}};two[6].w_access=two[6].vis_access=two[6].first_access=1024;two[1].w_access=8;
 struct hz_sub*old=r->sub;r->sub=two;assert(nvg_hz_access(h,10)==8);r->sub=old;
 struct hz_res*b=hz_find(h,11);old=b->sub;two[1].w_access=1024;b->sub=two;two[0].w_access=64;assert(nvg_hz_access(h,11)==64);b->sub=old;
 nvg_hz_destroy(h);return 0;}
