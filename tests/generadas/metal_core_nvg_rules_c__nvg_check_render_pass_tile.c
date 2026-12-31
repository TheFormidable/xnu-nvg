// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_check_render_pass_tile (metal/core/nvg_rules.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_rules.c"

static void chk(uint64_t a,uint64_t b,uint64_t c,uint64_t e,int v,const char*w){struct nvg_render_pass_tile d={a,b,c,e};struct nvg_check r=nvg_check_render_pass_tile(&d);assert((int)r.verdict==v);assert(strstr(r.why,w));}
int main(void){
 chk(0,0,0,0,0,"ok"); chk(1,0,0,0,2,"tileWidth"); chk(0,1,0,0,2,"tileWidth"); chk(0,0,1,0,2,"imageblocks"); chk(0,0,0,1,2,"threadgroup");
 return 0;}
