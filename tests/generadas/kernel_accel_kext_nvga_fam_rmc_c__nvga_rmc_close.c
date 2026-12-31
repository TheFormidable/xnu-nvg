// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_rmc_close (kernel/accel/kext/nvga_fam_rmc.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_fam_rmc.c"

int main(void){ struct nvga_rmc s; nvga_rmc_init(&s);
 assert(nvga_rmc_close(&s)==1 && s.closing==1);
 nvga_rmc_init(&s); s.inflight=2; assert(nvga_rmc_close(&s)==0 && s.closing==1 && s.inflight==2); return 0;}
