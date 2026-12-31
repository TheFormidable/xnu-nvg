// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_worker_map_profile (native/rm_root.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/rm_root.h"

#define P nvg_worker_map_profile
int main(void){
    assert(P(0xc70,1)==1);assert(P(0xc70,0)==0);assert(P(0xc71,1)==0);assert(P(4096,1)==0);
    assert(P(0,0)==0);assert(P(4096,0)==1);assert(P(4096,0x8000)==1);assert(P(4096,2)==0);
    assert(P(512,0)==1);assert(P(1024,0)==0);assert(P(4097,0)==0);
    assert(P(NVG_WORKER_HEAP_MAX,0)==1);assert(P(NVG_WORKER_HEAP_MAX+4096,0)==0);
    return 0;
}
