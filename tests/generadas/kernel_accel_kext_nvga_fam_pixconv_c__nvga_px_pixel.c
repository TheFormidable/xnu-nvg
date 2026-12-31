// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_px_pixel (kernel/accel/kext/nvga_fam_pixconv.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_fam_pixconv.c"

#include <string.h>
int main(void){ uint8_t b[8]; uint32_t w=0x80ff0040u; memcpy(b,&w,4);
 assert(nvga_px_pixel(NVGA_FOURCC_BGRA,b,0)==w);
 assert(nvga_px_pixel(NVGA_FOURCC_BGRA,b,5)==from_bgra(w,1));
 assert(from_bgra(w,1)!=w);
 w=(1023u<<20)|(512u<<10)|4u; memcpy(b,&w,4);
 assert(nvga_px_pixel(NVGA_FOURCC_L10R,b,0)==0xffff8001u);
 assert(nvga_px_pixel(NVGA_FOURCC_L10R,b,2)==(0xc0000000u|4u<<20|512u<<10|1023u));
 uint16_t h[4]={0x3c00,0x3800,0,0}; memcpy(b,h,8);
 assert(nvga_px_pixel(NVGA_FOURCC_RGHA,b,0)==0xffff8000u);
 assert(nvga_px_pixel(NVGA_FOURCC_RGHA,b,4)==(0xc0000000u|512u<<10|1023u));
 assert(nvga_px_pixel(0,b,0)==0);
 return 0;}
