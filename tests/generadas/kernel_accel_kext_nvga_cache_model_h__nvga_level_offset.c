// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_level_offset (kernel/accel/kext/nvga_cache_model.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_cache_model.h"

int main(void){ int32_t p; int ok;
 assert(nvga_level_offset(1,256,0x1000,0,0,1,&p,&ok)==0x1000 && p==256 && ok==1);
 assert(nvga_level_offset(1,256,0x1000,0,0,0,&p,&ok)==0 && p==256 && ok==1);
 assert(nvga_level_offset(1,0x7fffffffull,8,0,0,1,&p,&ok)==8 && p==0x7fffffff && ok);
 assert(nvga_level_offset(1,0x80000000ull,8,0,0,1,&p,&ok)==0 && !p && !ok);
 assert(nvga_level_offset(0,256,8,0,0,1,&p,&ok)==0 && !p && !ok);
 assert(nvga_level_offset(1,0,8,0,0,1,&p,&ok)==0 && !p && !ok);
 assert(nvga_level_offset(1,4,8,1,0,1,&p,&ok)==0 && !p && !ok);
 assert(nvga_level_offset(1,4,8,0,1,1,&p,&ok)==0 && !p && !ok);
 assert(nvga_level_offset(1,4,8,0,0,1,0,0)==8); return 0;}
