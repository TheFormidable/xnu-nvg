// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvmtl_pa_set_plane (metal/reuse-own/nvmtl_plane_alias.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/reuse-own/nvmtl_plane_alias.h"

#include <assert.h>
int main(void){
 nvmtl_pa_plane p;
 nvmtl_pa_set_plane(&p,1000,1256,128,64,32,2,1,3);
 assert(p.off==256&&p.row==128&&p.w==64&&p.h==32&&p.bpe==2&&p.ew==1&&p.eh==3);
 nvmtl_pa_set_plane(&p,1000,1000,0,0,0,0,0,0); assert(p.off==0);
 nvmtl_pa_set_plane(&p,1000,999,1,1,1,1,1,1); assert(p.off==UINT64_MAX);
 nvmtl_pa_set_plane(&p,0,999,1,1,1,1,1,1); assert(p.off==UINT64_MAX);
 nvmtl_pa_set_plane(&p,1,5,(size_t)1<<32,(size_t)1<<33,0xffffffffu,(size_t)1<<40,(size_t)1<<32,(size_t)0x100000001ull);
 assert(p.off==4&&p.row==0xffffffffu&&p.w==0xffffffffu&&p.h==0xffffffffu&&p.bpe==0xffffffffu&&p.ew==0xffffffffu&&p.eh==0xffffffffu);
 return 0;}
