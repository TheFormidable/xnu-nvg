// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_po_words (kernel/accel/kext/nvga_cache_model.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_cache_model.h"

int main(void){ uint16_t w[8]={0};
 nvga_po_words(0,1,3); nvga_po_words(w,0,3); for(int i=0;i<8;i++) assert(!w[i]);
 w[0]=0x10; w[6]=0x20; nvga_po_words(w,4,3); assert(w[0]==0x14 && w[6]==0x24);
 nvga_po_words(w,4,2); assert(w[0]==0x14 && w[6]==0x20);
 nvga_po_words(w,4,1); assert(w[0]==0x10 && w[6]==0x24);
 nvga_po_words(w,4,0); assert(w[0]==0x10 && w[6]==0x20);
 for(int i=1;i<8;i++) if(i!=6) assert(!w[i]); return 0;}
