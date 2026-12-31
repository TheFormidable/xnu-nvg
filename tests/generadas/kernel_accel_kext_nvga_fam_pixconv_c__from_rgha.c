// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de from_rgha (kernel/accel/kext/nvga_fam_pixconv.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_fam_pixconv.c"

int main(void){
 uint16_t px[4]={0x3c00,0x3800,0x0000,0x1234};
 const uint8_t *s=(const uint8_t*)px;
 uint32_t g=nvga_px_half_to_unorm10(0x3800);
 assert(from_rgha(s,0)==(0xff000000u|255u<<16|nvga_px_unorm10_to_8(g)<<8));
 assert(from_rgha(s,1)==(0xc0000000u|g<<10|1023u));
 uint16_t q[4]={0,0,0x3c00,0};
 assert(from_rgha((uint8_t*)q,0)==0xff0000ffu);
 assert(from_rgha((uint8_t*)q,1)==(0xc0000000u|1023u<<20));
 return 0;}
