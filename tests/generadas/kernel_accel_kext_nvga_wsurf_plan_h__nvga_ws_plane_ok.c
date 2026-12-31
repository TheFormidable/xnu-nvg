// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_ws_plane_ok (kernel/accel/kext/nvga_wsurf_plan.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_wsurf_plan.h"

static int ok(uint32_t w,uint32_t h,uint32_t pi,uint64_t b){ struct nvga_ws_plane p={w,h,pi,0,b}; return nvga_ws_plane_ok(&p,4); }
int main(void){
 assert(ok(10,4,64,64*3+40)); assert(!ok(10,4,64,64*3+39));
 assert(ok(10,1,40,40)); assert(!ok(10,1,39,100));
 assert(!ok(0,4,64,1000)); assert(!ok(10,0,64,~0ull));
 assert(!ok(0x80000000u,1,0xffffffffu,~0ull)); assert(!ok(1,0x80000000u,4,~0ull));
 assert(ok(1,0x7fffffffu,4,~0ull)); assert(!ok(0x40000000u,1,100,~0ull));
 struct nvga_ws_plane q={0x7fffffffu,1,0x7fffffffu,0,~0ull}; assert(nvga_ws_plane_ok(&q,1));
 return 0;}
