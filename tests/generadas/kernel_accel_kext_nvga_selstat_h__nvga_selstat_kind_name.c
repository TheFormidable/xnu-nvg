// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_selstat_kind_name (kernel/accel/kext/nvga_selstat.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_selstat.h"

#include <string.h>
int main(void){ const char *n[]={"?","open","Device2","Shared2","CommandQueue","Surface","2DContext","NVGA","?"};
 for(unsigned i=0;i<9;i++) assert(!strcmp(nvga_selstat_kind_name(i),n[i]));
 assert(!strcmp(nvga_selstat_kind_name(1000),"?")); return 0;}
