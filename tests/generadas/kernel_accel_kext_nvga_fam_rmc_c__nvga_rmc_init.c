// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_rmc_init (kernel/accel/kext/nvga_fam_rmc.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_fam_rmc.c"

int main(void){ struct { struct nvga_rmc s; unsigned char g[64]; } w; unsigned char *p=(void*)&w; for(unsigned i=0;i<sizeof w;i++)p[i]=0xa5;
 nvga_rmc_init(&w.s); for(unsigned i=0;i<sizeof w;i++) assert(p[i]==(i<sizeof w.s?0:0xa5)); return 0;}
