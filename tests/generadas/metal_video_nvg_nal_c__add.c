// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de add (metal/video/nvg_nal.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/video/nvg_nal.c"

int main(void){ static nvg_ps_list l; uint8_t x[100];
 for(int i=0;i<NVG_MAX_PS_NALS;i++){ l.nals[i].start_off=9; assert(add(&l,x+i,i+1)==0); assert(l.count==(size_t)i+1&&l.nals[i].data==x+i&&l.nals[i].size==(size_t)i+1&&l.nals[i].start_off==0); }
 assert(add(&l,x,1)==-1&&l.count==NVG_MAX_PS_NALS); return 0; }
