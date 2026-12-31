// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de known (kernel/accel/control/nvga_ctl_all.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/control/nvga_ctl_all.c"

int main(void){ assert(known(0)); assert(known("")); const char*n[]={"publish","surf","hold","cpulock","ce","flip"};
 for(int i=0;i<6;i++) assert(known(n[i])); assert(known("publish,surf,hold,cpulock,ce,flip")); assert(!known("x")); assert(!known("c")); assert(!known("cee"));
 assert(!known("ce,x")); assert(!known("x,ce")); assert(!known("ab")); assert(!known("ce,,flip")); assert(known("ce,")); return 0;}
