// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_geom_shape (kernel/accel/kext/nvga_fam_geom.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_fam_geom.c"

int main(void){ struct nvga_geom_shape s; uint32_t A=NVGA_GEOM_PITCH_ALIGN;
 for(int m=0;m<16;m++){ unsigned b=m+1; if(b<4) b=4; assert(nvga_geom_shape((uint32_t)m<<16|0xfff0ffffu,100,7,&s)==1);
  if(m==15) assert(s.bpp==16); else assert(s.bpp==b);
  assert(s.pitch%A==0 && s.pitch>=100*s.bpp && s.pitch<100*s.bpp+A && s.size==(uint64_t)s.pitch*7); }
 assert(nvga_geom_shape(3<<16,A,1,&s) && s.pitch==A*4);
 assert(nvga_geom_shape(15<<16,65535,65535,&s)==0 && s.size==(uint64_t)s.pitch*65535 && s.size>0xffffffffull);
 assert(nvga_geom_shape(15<<16,65535,65535,0)==0); assert(nvga_geom_shape(0,0,0,&s)==1 && !s.pitch && !s.size); return 0;}
