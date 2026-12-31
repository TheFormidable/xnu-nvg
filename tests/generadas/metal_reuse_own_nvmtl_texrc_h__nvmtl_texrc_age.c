// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvmtl_texrc_age (metal/reuse-own/nvmtl_texrc.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/reuse-own/nvmtl_texrc.h"

static nvmtl_texrc_state s; static nvmtl_texrc_entry o[NVMTL_TEXRC_N+1];
static void add(uint64_t bytes,uint64_t t,uint32_t w){ nvmtl_texrc_entry e={0}; e.bytes=bytes; e.key.w=w; s.e[s.n]=e; s.e[s.n].parked_ns=t; s.n++; s.bytes+=bytes; }
int main(void){ uint64_t A=NVMTL_TEXRC_AGE_NS;
 assert(!nvmtl_texrc_age(&s,5,o));
 add(1,100,1); add(2,200,2); add(4,300,3);
 assert(nvmtl_texrc_age(&s,100+A,o)==0 && s.n==3);
 assert(nvmtl_texrc_age(&s,50,o)==0 && s.n==3);
 assert(nvmtl_texrc_age(&s,201+A,o)==2); assert(o[0].key.w==1&&o[1].key.w==2); assert(s.n==1&&s.bytes==4&&s.aged==2&&s.e[0].key.w==3);
 assert(nvmtl_texrc_age(&s,1000+A,o)==1 && s.n==0 && s.bytes==0 && s.aged==3); return 0; }
