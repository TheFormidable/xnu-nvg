// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_bits_raw (metal/video/nvg_bits.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/video/nvg_bits.h"

#include <assert.h>
int main(void){nvg_br b;uint8_t d[6]={0xA5,0x3C,0xFF,0x01,0x80,0x55};
 nvg_br_init(&b,d,6);assert(nvg_bits_raw(&b,0)==0&&b.pos==0&&!b.err);
 assert(nvg_bits_raw(&b,1)==1);assert(nvg_bits_raw(&b,3)==2);assert(nvg_bits_raw(&b,8)==0x53);assert(b.pos==12);
 nvg_br_init(&b,d,6);assert(nvg_bits_raw(&b,32)==0xA53CFF01u&&!b.err&&b.pos==32);
 assert(nvg_bits_raw(&b,16)==0x8055&&!b.err&&b.pos==48);
 assert(nvg_bits_raw(&b,1)==0&&b.err&&b.pos==48);
 nvg_br_init(&b,d,6);assert(nvg_bits_raw(&b,33)==0&&b.err&&b.pos==48);
 nvg_br_init(&b,d,6);assert(nvg_bits_raw(&b,-1)==0&&b.err&&b.pos==48);
 nvg_br_init(&b,d,1);b.pos=1;assert(nvg_bits_raw(&b,8)==0&&b.err&&b.pos==8);return 0;}
