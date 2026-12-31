// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_px_bpp (kernel/accel/kext/nvga_fam_pixconv.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_fam_pixconv.c"

int main(void){
 assert(nvga_px_bpp(NVGA_FOURCC_BGRA)==4); assert(nvga_px_bpp(NVGA_FOURCC_L10R)==4);
 assert(nvga_px_bpp(NVGA_FOURCC_RGHA)==8); assert(nvga_px_bpp(NVGA_FOURCC_RGBA)==0); assert(nvga_px_bpp(0)==0); return 0;}
