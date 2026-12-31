// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_draw_cache_vertex (metal/core/nvg_draw_cache.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_draw_cache.h"

#include <assert.h>
int main(void){struct nvg_draw_cache c;nvg_draw_cache_reset(&c);
 assert(nvg_draw_cache_vertex(&c,0,5,0,0)==1);
 assert(nvg_draw_cache_vertex(&c,0,5,0,0)==0);
 assert(nvg_draw_cache_vertex(&c,0,5,0,1)==1);
 assert(nvg_draw_cache_vertex(&c,0,6,0,0)==1);
 assert(nvg_draw_cache_vertex(&c,0,6,8,0)==1);
 assert(c.vertex_buffer[0]==6&&c.vertex_offset[0]==8);
 assert(nvg_draw_cache_vertex(&c,30,6,8,0)==1);
 assert(nvg_draw_cache_vertex(&c,30,6,8,0)==0);
 assert(nvg_draw_cache_vertex(&c,0,0,8,0)==1);
 assert(nvg_draw_cache_vertex(&c,0,0,8,0)==1);
 assert(nvg_draw_cache_vertex(&c,31,5,0,0)==1);
 assert(nvg_draw_cache_vertex(&c,31,5,0,0)==1);
 assert(c.index_buffer==0);
 return 0;}
