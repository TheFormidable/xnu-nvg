// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de from_l10r (kernel/accel/kext/nvga_fam_pixconv.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_fam_pixconv.c"

int main(void){
 uint32_t w=(1000u<<20)|(500u<<10)|7u;
 assert(from_l10r(w,0)==(0xff000000u|250u<<16|125u<<8|1u));
 assert(from_l10r(0,0)==0xff000000u);
 assert(from_l10r(w,1)==(0xc0000000u|7u<<20|500u<<10|1000u));
 assert(from_l10r(0xffffffffu,0)==0xffffffffu);
 return 0;}
