// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_selstat_key (kernel/accel/kext/nvga_selstat.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_selstat.h"

int main(void){ uint32_t h=nvga_selstat_fnv("abc");
 uint64_t k=nvga_selstat_key(3,0x1234,"abc");
 assert(k==(((uint64_t)3<<56)|((uint64_t)0x1234<<32)|h));
 assert(((nvga_selstat_key(0x102,1,"abc")>>56))==2);
 assert(nvga_selstat_selector(nvga_selstat_key(1,0xffffffu,"a"))==0xffffffu);
 assert(nvga_selstat_selector(nvga_selstat_key(1,0x1000000u,"a"))==0xffffffu);
 assert(nvga_selstat_selector(nvga_selstat_key(1,0xfffffeu,"a"))==0xfffffeu);
 assert(nvga_selstat_kind(nvga_selstat_key(7,0xffffffffu,"a"))==7);
 return 0;}
