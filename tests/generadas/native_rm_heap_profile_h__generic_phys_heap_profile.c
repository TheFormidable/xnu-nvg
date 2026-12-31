// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de generic_phys_heap_profile (native/rm_heap_profile.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/rm_heap_profile.h"

#define T(stmt,res) do{struct nvg_heap_alloc a=base;stmt;assert(generic_phys_heap_profile(&a)==res);}while(0)
int main(void){
    struct nvg_heap_alloc base={.flags=0x4000u,.memory=1,.size=10};
    T((void)0,1);T(a.flags=0,0);T(a.flags|=0x80000u,0);T(a.flags|=0x20000u,0);T(a.flags|=0x4000000u,0);T(a.flags|=0x10u,0);
    T(a.memory=0,0);T(a.type=6,1);T(a.type=1,0);T(a.size=0,0);T(a.size=NVG_WORKER_HEAP_MAX-65536,1);T(a.size=NVG_WORKER_HEAP_MAX-65535,0);
    T(a.range_begin=1,0);T(a.range_end=UINT64_MAX,1);T(a.range_end=1,0);T(a.width=1,0);T(a.height=1,0);
    return 0;
}
