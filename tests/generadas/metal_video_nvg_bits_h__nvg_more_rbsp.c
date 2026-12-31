// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_more_rbsp (metal/video/nvg_bits.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/video/nvg_bits.h"

#include <assert.h>
int main(void){nvg_br b;uint8_t d[3]={0x80,0,0};
 nvg_br_init(&b,d,3);assert(!nvg_more_rbsp(&b));
 uint8_t e[2]={0x00,0x00};nvg_br_init(&b,e,2);assert(!nvg_more_rbsp(&b));
 nvg_br_init(&b,e,0);assert(!nvg_more_rbsp(&b));
 uint8_t f[3]={0xFF,0x10,0};nvg_br_init(&b,f,3); /* last 1 at bit 11 */
 for(size_t p=0;p<=24;p++){b.pos=p;assert(nvg_more_rbsp(&b)==(p<11));}
 uint8_t g[1]={0x01};nvg_br_init(&b,g,1);for(size_t p=0;p<=8;p++){b.pos=p;assert(nvg_more_rbsp(&b)==(p<7));}
 uint8_t h[2]={0x00,0x80};nvg_br_init(&b,h,2);b.pos=7;assert(nvg_more_rbsp(&b));b.pos=8;assert(!nvg_more_rbsp(&b));return 0;}
