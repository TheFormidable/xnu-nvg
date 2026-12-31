// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de from_bgra (kernel/accel/kext/nvga_fam_pixconv.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_fam_pixconv.c"

int main(void){
 assert(from_bgra(0x11223344u,0)==0x11223344u);
 assert(from_bgra(0,1)==0xc0000000u);
 assert(from_bgra(0xffffffffu,1)==0xffffffffu);
 assert(from_bgra(0x00ff0000u,1)==(0xc0000000u|1023u));
 assert(from_bgra(0x0000ff00u,1)==(0xc0000000u|1023u<<10));
 assert(from_bgra(0xff0000ffu,1)==(0xc0000000u|1023u<<20));
 assert(from_bgra(0x00804020u,1)==(0xc0000000u|((0x20u<<2)|0)<<20|((0x40u<<2)|1)<<10|((0x80u<<2)|2)));
 return 0;}
