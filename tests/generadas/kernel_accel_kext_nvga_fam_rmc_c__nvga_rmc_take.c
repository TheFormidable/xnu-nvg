// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_rmc_take (kernel/accel/kext/nvga_fam_rmc.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_fam_rmc.c"

int main(void){ struct nvga_rmc s; nvga_rmc_init(&s); int x[40]; void *out[NVGA_RMC_CARRIERS+1];
 for(int i=0;i<3;i++) nvga_rmc_add_carrier(&s,&x[i]);
 for(unsigned i=0;i<=NVGA_RMC_CARRIERS;i++) out[i]=&x[39];
 assert(nvga_rmc_take(&s,out)==0 && s.count==3 && out[0]==&x[39]);
 s.carrier[NVGA_RMC_CARRIERS-1]=&x[5];
 s.closing=1; s.inflight=1; assert(nvga_rmc_take(&s,out)==0 && s.count==3);
 s.inflight=0; s.next=123; assert(nvga_rmc_take(&s,out)==3 && s.count==0); assert(s.next==123);
 for(int i=0;i<3;i++) assert(out[i]==&x[i]);
 assert(out[3]==&x[39] && out[NVGA_RMC_CARRIERS]==&x[39]);
 for(unsigned i=0;i<NVGA_RMC_CARRIERS;i++) assert(!s.carrier[i]);
 assert(nvga_rmc_take(&s,out)==0); return 0;}
