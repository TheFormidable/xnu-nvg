// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_rmc_pick (kernel/accel/kext/nvga_fam_rmc.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_fam_rmc.c"

int main(void){ struct nvga_rmc s; nvga_rmc_init(&s); int a,b,c;
 assert(nvga_rmc_pick(&s)==0 && s.next==1);
 s.carrier[0]=&a; s.carrier[1]=&b; s.carrier[2]=&c; s.count=3; s.next=0;
 assert(nvga_rmc_pick(&s)==&a); assert(nvga_rmc_pick(&s)==&b); assert(nvga_rmc_pick(&s)==&c); assert(nvga_rmc_pick(&s)==&a);
 assert(s.next==4); return 0;}
