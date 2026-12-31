// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_pres_format (kernel/accel/kext/nvga_present_core.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_present_core.c"

#define B(x) (1ull<<(x))
int main(void){ uint32_t f,b;
#define T(cc,m) (f=999,b=999,nvga_pres_format(cc,m,&f,&b))
 assert(!T(NVGA_FOURCC_BGRA,B(4)|B(5)) && f==5 && b==4);
 assert(!T(NVGA_FOURCC_BGRA,B(4)) && f==4);
 assert(!T(NVGA_FOURCC_RGBA,B(9)|B(8)) && f==9 && b==4);
 assert(!T(NVGA_FOURCC_RGBA,B(8)) && f==8);
 assert(!T(NVGA_FOURCC_RGHA,B(35)|B(10)) && f==35 && b==8);
 assert(!T(NVGA_FOURCC_RGHA,B(10)) && f==10);
 assert(T(NVGA_FOURCC_BGRA,B(9))==NVGA_ST_UNSUPPORTED && f==999 && b==999);
 assert(T(NVGA_FOURCC_L10R,~0ull)==NVGA_ST_UNSUPPORTED);
 assert(T(0,~0ull)==NVGA_ST_UNSUPPORTED);
 assert(!nvga_pres_format(NVGA_FOURCC_BGRA,B(5),0,0));
 rgb10a2_fourcc=0x1234;
 assert(!T(0x1234,B(6)|B(7)) && f==7 && b==4);
 assert(!T(0x1234,B(6)) && f==6);
 assert(T(0x1234,B(5))==NVGA_ST_UNSUPPORTED && f==999);
 assert(!nvga_pres_format(0x1234,B(7),0,0));
 assert(!T(NVGA_FOURCC_BGRA,B(5)) && f==5);
 assert(bit(~0ull,64)==0 && bit(~0ull,63)==1);
 return 0;}
