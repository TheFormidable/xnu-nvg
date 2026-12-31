// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de is_base (kernel/nvgfb/src/nvgfb_hdr.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/nvgfb/src/nvgfb_hdr.c"

int main(void){ uint8_t e[128]={0,255,255,255,255,255,255,0}; assert(is_base(e)==1); e[8]=7; assert(is_base(e)==1);
 for(int i=0;i<8;i++){ e[i]^=1; assert(is_base(e)==0); e[i]^=1; } }
