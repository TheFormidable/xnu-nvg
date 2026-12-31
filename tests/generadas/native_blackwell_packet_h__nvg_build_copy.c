// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_build_copy (native/blackwell_packet.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/blackwell_packet.h"

int main(void){ struct nvg_copy_packet p; uint64_t b=0x1234560000ull, m=(1ull<<40)-NVG_ARENA_BYTES;
 for(unsigned i=0;i<2;i++){ assert(!nvg_build_copy(b,NVG_ARENA_BYTES,i,77,&p));
  uint64_t src=b+0x54000+i*4096, dst=b+0x59000+i*4096, sem=b+0x50000+16*i, cmd=b+0x40000+128*i; uint32_t len=i?12288:4096;
  uint32_t w[18]={nvg_copy_header(0,1),77,nvg_copy_header(0x400,6),src>>32,(uint32_t)src,dst>>32,(uint32_t)dst,len,len,nvg_copy_header(0x418,2),len,1,nvg_copy_header(0x240,3),sem>>32,(uint32_t)sem,nvg_release_value(i),nvg_copy_header(0x300,1),0x38e};
  assert(!memcmp(w,p.words,sizeof w)); assert(p.entry[0]==(uint32_t)cmd&&p.entry[1]==((uint32_t)(cmd>>32)|(18u<<10))); }
 assert(!nvg_build_copy(m,NVG_ARENA_BYTES,0,1,&p)); assert(!nvg_build_copy(0,NVG_ARENA_BYTES,0,1,&p));
 assert(nvg_build_copy(b,NVG_ARENA_BYTES,0,1,0)==22); assert(nvg_build_copy(b,NVG_ARENA_BYTES,0,0,&p)==22); assert(nvg_build_copy(b,NVG_ARENA_BYTES,2,1,&p)==22);
 assert(nvg_build_copy(b+8,NVG_ARENA_BYTES,0,1,&p)==22); assert(nvg_build_copy(b,NVG_ARENA_BYTES-4096,0,1,&p)==22); assert(nvg_build_copy(m+4096,NVG_ARENA_BYTES,0,1,&p)==22); return 0; }
