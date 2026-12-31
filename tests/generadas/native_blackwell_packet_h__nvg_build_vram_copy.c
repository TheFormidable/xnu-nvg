// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_build_vram_copy (native/blackwell_packet.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/blackwell_packet.h"

#define V(l,i) nvg_build_vram_copy(b,NVG_ARENA_BYTES,l,i,5,&p)
int main(void){ struct nvg_copy_packet p,q; uint64_t b=0x1000000000ull, l=0x2345670000ull, max=(1ull<<40)-NVG_VRAM_BYTES;
 for(unsigned i=0;i<4;i++){ assert(!V(l,i)); assert(!nvg_build_copy(b,NVG_ARENA_BYTES,i%2,5,&q));
  uint64_t off=(i&1)*4096, gpu=l+0x1000+off, src=i<2?b+0x54000+off:gpu, dst=i<2?gpu:b+0x59000+off, sem=b+0x50000+16*i, cmd=b+0x40000+128*i;
  q.words[3]=src>>32;q.words[4]=src;q.words[5]=dst>>32;q.words[6]=dst;q.words[13]=sem>>32;q.words[14]=sem;q.words[15]=nvg_release_value(i);
  q.entry[0]=cmd;q.entry[1]=(uint32_t)(cmd>>32)|(18u<<10); assert(!memcmp(&p,&q,sizeof p)); }
 assert(V(l,4)==22); assert(V(l+1,0)==22); assert(!V(max,0)); assert(V(max+4096,0)==22); assert(nvg_build_vram_copy(b+1,NVG_ARENA_BYTES,l,0,5,&p)==22);
 assert(V(b,0)==22); assert(V(b+NVG_ARENA_BYTES-4096,0)==22); assert(!V(b+NVG_ARENA_BYTES,0)); assert(V(b-NVG_VRAM_BYTES+4096,0)==22); assert(!V(b-NVG_VRAM_BYTES,0)); return 0; }
