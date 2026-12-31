// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_pageoff_copy_is_redundant (kernel/accel/kext/nvga_copy_timeline.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_copy_timeline.h"

int main(void){ nvga_copy_timeline t={20,10};
 assert(nvga_pageoff_copy_is_redundant(&t,0,0,5,8)==0);
 assert(nvga_pageoff_copy_is_redundant(&t,1,1,5,9)==1);
 assert(nvga_pageoff_copy_is_redundant(&t,0,1,5,10)==0);
 assert(nvga_pageoff_copy_is_redundant(&t,0,1,9,10)==0);
 assert(nvga_pageoff_copy_is_redundant(&t,0,1,10,10)==1);
 assert(nvga_pageoff_copy_is_redundant(&t,1,1,10,10)==0);
 assert(nvga_pageoff_copy_is_redundant(&t,0,0,10,10)==0); return 0;}
