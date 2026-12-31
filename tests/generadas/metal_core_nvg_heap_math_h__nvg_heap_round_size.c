// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_heap_round_size (metal/core/nvg_heap_math.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_heap_math.h"

#include <assert.h>
int main(void){uint64_t r=7;
 assert(nvg_heap_round_size(1,0)==-1&&nvg_heap_round_size(0,&r)==-1&&r==7);
 assert(!nvg_heap_round_size(1,&r)&&r==65536&&!nvg_heap_round_size(65536,&r)&&r==65536&&!nvg_heap_round_size(65537,&r)&&r==131072);
 assert(!nvg_heap_round_size(UINT64_MAX-65535,&r)&&r==UINT64_MAX-65535);
 r=7;assert(nvg_heap_round_size(UINT64_MAX-65534,&r)==-1&&nvg_heap_round_size(UINT64_MAX,&r)==-1&&r==7);
 return 0;}
