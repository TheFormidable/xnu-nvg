// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_rmc_add_carrier (kernel/accel/kext/nvga_fam_rmc.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_fam_rmc.c"

int main(void){ struct nvga_rmc s; nvga_rmc_init(&s); int x;
 assert(!nvga_rmc_add_carrier(&s,0) && s.count==0);
 assert(nvga_rmc_add_carrier(&s,&x)==1 && s.count==1 && s.carrier[0]==&x);
 s.sealed=1; assert(!nvga_rmc_add_carrier(&s,&x) && s.count==1); s.sealed=0;
 s.closing=1; assert(!nvga_rmc_add_carrier(&s,&x) && s.count==1); s.closing=0;
 for(unsigned i=1;i<NVGA_RMC_CARRIERS;i++) assert(nvga_rmc_add_carrier(&s,(char*)&x+i)==1 && s.carrier[i]==(char*)&x+i);
 assert(!nvga_rmc_add_carrier(&s,&x) && s.count==NVGA_RMC_CARRIERS && s.next==0);
 return 0;}
