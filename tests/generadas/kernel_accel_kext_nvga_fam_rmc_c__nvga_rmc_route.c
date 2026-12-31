// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_rmc_route (kernel/accel/kext/nvga_fam_rmc.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_fam_rmc.c"

int main(void){ uint32_t k=77;
 assert(nvga_rmc_route(0,&k)==NVGA_RMC_FAMILY && k==77);
 assert(nvga_rmc_route(0x4e480100u,&k)==NVGA_RMC_FAMILY);
 assert(nvga_rmc_route(NVGA_UC_TYPE_BASE,&k)==NVGA_RMC_NVGA && k==77);
 assert(nvga_rmc_route(NVGA_RMC_RMT_FIRST-1,&k)==NVGA_RMC_NVGA);
 assert(nvga_rmc_route(NVGA_RMC_RMT_FIRST,&k)==NVGA_RMC_RMT && k==0);
 assert(nvga_rmc_route(NVGA_RMC_RMT_FIRST+NVGA_RMC_RMT_COUNT-1,&k)==NVGA_RMC_RMT && k==NVGA_RMC_RMT_COUNT-1);
 k=77; assert(nvga_rmc_route(NVGA_RMC_RMT_FIRST+NVGA_RMC_RMT_COUNT,&k)==NVGA_RMC_NVGA && k==77);
 assert(nvga_rmc_route(NVGA_RMC_RMT_FIRST+1,0)==NVGA_RMC_RMT);
 return 0;}
