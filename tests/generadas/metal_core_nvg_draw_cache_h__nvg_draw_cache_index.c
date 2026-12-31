// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_draw_cache_index (metal/core/nvg_draw_cache.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_draw_cache.h"

#include <assert.h>
int main(void){struct nvg_draw_cache c;nvg_draw_cache_reset(&c);
 assert(nvg_draw_cache_index(&c,5,0,0)==1);
 assert(nvg_draw_cache_index(&c,5,0,0)==0);
 assert(nvg_draw_cache_index(&c,6,0,0)==1);
 assert(nvg_draw_cache_index(&c,6,4,0)==1);
 assert(nvg_draw_cache_index(&c,6,4,1)==1);
 assert(nvg_draw_cache_index(&c,6,4,1)==0);
 assert(c.index_buffer==6&&c.index_offset==4&&c.index_type_plus_one==2);
 assert(nvg_draw_cache_index(&c,0,4,1)==1);
 assert(nvg_draw_cache_index(&c,0,4,1)==1);
 return 0;}
