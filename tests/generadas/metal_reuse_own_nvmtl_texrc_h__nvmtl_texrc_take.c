// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvmtl_texrc_take (metal/reuse-own/nvmtl_texrc.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/reuse-own/nvmtl_texrc.h"

static nvmtl_texrc_state s; static nvmtl_texrc_entry o[NVMTL_TEXRC_N+1];
static void add(uint64_t bytes,uint64_t t,uint32_t w){ nvmtl_texrc_entry e={0}; e.bytes=bytes; e.key.w=w; s.e[s.n]=e; s.e[s.n].parked_ns=t; s.n++; s.bytes+=bytes; }
int main(void){ nvmtl_texrc_key k={0}; nvmtl_texrc_entry out; k.w=1;
 assert(!nvmtl_texrc_take(&s,&k,&out));
 add(1,10,1); add(2,20,2); add(4,30,1); add(8,40,3);
 assert(nvmtl_texrc_take(&s,&k,&out)==1 && out.bytes==4 && out.parked_ns==30); assert(s.n==3&&s.bytes==11&&s.reused==1&&s.e[2].bytes==8);
 assert(nvmtl_texrc_take(&s,&k,&out)==1 && out.bytes==1 && s.n==2 && s.e[0].bytes==2);
 out.bytes=77; assert(!nvmtl_texrc_take(&s,&k,&out) && out.bytes==77 && s.n==2 && s.reused==2);
 k.w=3; assert(nvmtl_texrc_take(&s,&k,&out)==1 && out.bytes==8); return 0; }
