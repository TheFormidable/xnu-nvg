// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_px_check_target (kernel/accel/kext/nvga_fam_pixconv.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_fam_pixconv.c"

int main(void){ char m; struct nvga_px_scanout so={&m,10,20,40,0}, t;
#define C(w,h,p,s) nvga_px_check_target(w,h,p,s)
 assert(C(10,20,40,&so)==NVGA_IOR_SUCCESS);
 assert(C(10,20,4,&so)==NVGA_IOR_SUCCESS);
 assert(C(0,20,40,&so)==NVGA_IOR_BAD_ARGUMENT);
 assert(C(10,0,40,&so)==NVGA_IOR_BAD_ARGUMENT);
 assert(C(10,20,3,&so)==NVGA_IOR_BAD_ARGUMENT);
 assert(C(10,20,40,0)==NVGA_IOR_NOT_READY);
 t=so; t.kva=0; assert(C(10,20,40,&t)==NVGA_IOR_NOT_READY);
 t=so; t.pitch=3; assert(C(10,20,40,&t)==NVGA_IOR_NOT_READY);
 t=so; t.pitch=4; assert(C(10,20,40,&t)==NVGA_IOR_SUCCESS);
 t=so; t.height=0; assert(C(10,20,40,&t)==NVGA_IOR_NOT_READY);
 assert(C(11,20,40,&so)==NVGA_IOR_BAD_ARGUMENT);
 assert(C(10,21,40,&so)==NVGA_IOR_BAD_ARGUMENT);
 return 0;}
