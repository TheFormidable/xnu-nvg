// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_build_release_at (native/blackwell_packet.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/blackwell_packet.h"

int main(void){ struct nvg_release_packet p; uint64_t b=0x123456000ull, m=(1ull<<40)-NVG_ARENA_BYTES;
 assert(nvg_build_release_at(b,NVG_ARENA_BYTES,3,&p)==0); uint64_t c=b+0x40000+96, s=b+0x50000+48;
 assert(p.words[0]==0x20050017u&&p.words[1]==(uint32_t)s&&p.words[2]==(s>>32)&&p.words[3]==nvg_release_value(3)&&p.words[4]==0&&p.words[5]==1);
 assert(p.entry[0]==(uint32_t)c&&p.entry[1]==((uint32_t)(c>>32)|(6u<<10)));
 assert(!nvg_build_release_at(m,NVG_ARENA_BYTES,1023,&p)); assert((p.words[2])==0xff); assert(!nvg_build_release_at(0,NVG_ARENA_BYTES,0,&p));
 assert(nvg_build_release_at(b,NVG_ARENA_BYTES,0,0)==22); assert(nvg_build_release_at(b,NVG_ARENA_BYTES,1024,&p)==22);
 assert(nvg_build_release_at(b+1,NVG_ARENA_BYTES,0,&p)==22); assert(nvg_build_release_at(b+2048,NVG_ARENA_BYTES,0,&p)==22);
 assert(nvg_build_release_at(b,NVG_ARENA_BYTES-1,0,&p)==22); assert(nvg_build_release_at(b,NVG_ARENA_BYTES+1,0,&p)==22); assert(nvg_build_release_at(m+4096,NVG_ARENA_BYTES,0,&p)==22); return 0; }
