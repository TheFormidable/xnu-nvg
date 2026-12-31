// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de hz_hash (metal/core/nvg_exec.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_exec.c"

int main(void){ for(uint64_t r=0;r<2000;r++){ uint64_t rid=(r<<32)|(r*7+2); for(size_t cap=1;cap<=4096;cap<<=2){ uint64_t x=rid*0x9e3779b97f4a7c15ull; assert(hz_hash(rid,cap)==(size_t)((x>>17)&(cap-1))); } } assert(hz_hash(0,64)==0); }
