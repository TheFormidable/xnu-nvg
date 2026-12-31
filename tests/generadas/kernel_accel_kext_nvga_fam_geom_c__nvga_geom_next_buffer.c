// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_geom_next_buffer (kernel/accel/kext/nvga_fam_geom.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_fam_geom.c"

int main(void){ assert(nvga_geom_next_buffer(0,0)==32); assert(nvga_geom_next_buffer(1,0)==0); assert(nvga_geom_next_buffer(1,1)==32);
 assert(nvga_geom_next_buffer(0x24,0)==2); assert(nvga_geom_next_buffer(0x24,2)==2); assert(nvga_geom_next_buffer(0x24,3)==5);
 assert(nvga_geom_next_buffer(0x80000000u,0)==31); assert(nvga_geom_next_buffer(0x80000000u,31)==31); assert(nvga_geom_next_buffer(~0u,32)==32); assert(nvga_geom_next_buffer(~0u,40)==32); return 0;}
