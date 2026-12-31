// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de failed (kernel/accel/kext/nvga_fam_perf_core.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_fam_perf_core.c"

int main(void){ uint32_t ok=1,why=0,n=0; int lf=9; failed(&ok,&why,&n,3,&lf); assert(!ok && why==3 && lf==1 && n==1);
 failed(&ok,&why,&n,4,&lf); assert(why==4 && lf==0 && n==2); failed(&ok,&why,&n,4,0); assert(n==3);
 n=0xfffffffeu; failed(&ok,&why,&n,1,0); assert(n==0xffffffffu); failed(&ok,&why,&n,1,&lf); assert(n==0xffffffffu && !lf); return 0;}
