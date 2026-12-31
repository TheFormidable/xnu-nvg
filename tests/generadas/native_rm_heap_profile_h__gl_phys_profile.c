// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de gl_phys_profile (native/rm_heap_profile.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/rm_heap_profile.h"

#define OK(x) assert(gl_phys_profile(&(x))==1)
#define NO(x) assert(gl_phys_profile(&(x))==0)
#define T(stmt,res) do{struct nvg_heap_alloc a=base;stmt;assert(gl_phys_profile(&a)==res);}while(0)
int main(void){
    struct nvg_heap_alloc base={.owner=0x474c0463u,.memory=1,.size=4096,.flags=0xc000u,.attr=1,.attr2=0};
    T((void)0,1);T(a.owner=0x474c0000u,1);T(a.owner=5,0);T(a.memory=0,0);T(a.range_begin=1,0);
    T(a.range_end=UINT64_MAX,1);T(a.range_end=5,0);T(a.size=0,0);
    T(a.size=NVG_WORKER_HEAP_MAX-65536,1);T(a.size=NVG_WORKER_HEAP_MAX-65535,0);
    T(a.alignment=1,0);T(a.width=1,0);T(a.height=1,0);T((a.width=1,a.height=1),1);
    T((a.width=32768,a.height=32768),1);T((a.width=32769,a.height=1),0);T((a.width=1,a.height=32769),0);
    T(a.type=2,1);T(a.type=3,0);T(a.flags=0xc00du,1);T(a.flags=0xc001u,0);T(a.attr=0,0);T(a.attr2=0xffffffffu,0);
    return 0;
}
