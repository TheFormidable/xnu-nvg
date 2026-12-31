// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_px_check_surface (kernel/accel/kext/nvga_fam_pixconv.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_fam_pixconv.c"

#define S(f,w,h,p) nvga_px_check_surface(f,w,h,p,0)
int main(void){ uint32_t F=NVGA_FOURCC_BGRA, G=NVGA_FOURCC_RGHA, b=99;
 assert(nvga_px_check_surface(F,10,10,40,&b)==NVGA_IOR_SUCCESS && b==4);
 b=99; assert(nvga_px_check_surface(F,0,10,40,&b)==NVGA_IOR_BAD_ARGUMENT && b==99);
 assert(S(0,10,10,40)==NVGA_IOR_UNSUPPORTED);
 assert(S(F,10,0,40)==NVGA_IOR_BAD_ARGUMENT);
 assert(S(F,1,1,4)==NVGA_IOR_SUCCESS);
 assert(S(F,16384,16384,65536)==NVGA_IOR_SUCCESS);
 assert(S(F,16385,1,65540)==NVGA_IOR_BAD_ARGUMENT);
 assert(S(F,1,16385,4)==NVGA_IOR_BAD_ARGUMENT);
 assert(S(F,1,1,0)==NVGA_IOR_BAD_ARGUMENT);
 assert(S(F,1,1,131072)==NVGA_IOR_SUCCESS);
 assert(S(F,1,1,131076)==NVGA_IOR_BAD_ARGUMENT);
 assert(S(F,10,1,36)==NVGA_IOR_BAD_ARGUMENT);
 assert(S(F,1,1,6)==NVGA_IOR_BAD_ARGUMENT);
 assert(S(F,1,1,5)==NVGA_IOR_BAD_ARGUMENT);
 assert(S(G,10,1,76)==NVGA_IOR_BAD_ARGUMENT);
 assert(S(G,10,1,80)==NVGA_IOR_SUCCESS);
 return 0;}
