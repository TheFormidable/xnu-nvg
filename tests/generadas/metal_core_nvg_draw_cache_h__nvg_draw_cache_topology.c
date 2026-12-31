// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_draw_cache_topology (metal/core/nvg_draw_cache.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_draw_cache.h"

#include <assert.h>
int main(void){struct nvg_draw_cache c;nvg_draw_cache_reset(&c);int r=9;
 assert(nvg_draw_cache_topology(&c,0,0,&r)==1&&r==1);
 assert(c.topology_plus_one==1&&c.restart_plus_one==1);
 assert(nvg_draw_cache_topology(&c,0,0,&r)==0&&r==0);
 assert(nvg_draw_cache_topology(&c,3,0,&r)==1&&r==0);
 assert(nvg_draw_cache_topology(&c,3,1,&r)==0&&r==1);
 assert(c.topology_plus_one==4&&c.restart_plus_one==2);
 return 0;}
