// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_px_check_resource (kernel/accel/kext/nvga_fam_pixconv.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_fam_pixconv.c"

#define R nvga_px_check_resource
int main(void){
 assert(R(10,10,40,400)==NVGA_IOR_SUCCESS);
 assert(R(10,10,40,399)==NVGA_IOR_OVERRUN);
 assert(R(10,10,39,100000)==NVGA_IOR_BAD_ARGUMENT);
 assert(R(10,0,40,0)==NVGA_IOR_SUCCESS);
 assert(R(1,2,~0ull,~0ull)==NVGA_IOR_OVERRUN);
 assert(R(0x40000000u,1,4,100)==NVGA_IOR_BAD_ARGUMENT);
 return 0;}
