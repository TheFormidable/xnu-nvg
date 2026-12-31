// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de generic_va_profile (native/rm_heap_profile.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/rm_heap_profile.h"

#define T(stmt,res) do{struct nvg_heap_alloc a=base;stmt;assert(generic_va_profile(&a)==res);}while(0)
#define U(stmt,res) do{struct nvg_heap_alloc a=ab;stmt;assert(generic_va_profile(&a)==res);}while(0)
int main(void){
    struct nvg_heap_alloc base={.flags=0xa0000u,.size=4096},ab={.flags=0xa0100u,.size=0x200000,.alignment=4096};
    uint32_t huge=1u<<20;
    T((void)0,1);T(a.flags=0xa0200u,0);T(a.memory=1,0);T(a.type=1,1);T(a.type=2,1);T(a.type=3,0);T(a.width=1,0);T(a.height=1,0);
    T(a.size=0,0);T(a.size=4097,0);T(a.size=NVG_WORKER_HEAP_MAX-65536,1);T(a.size=NVG_WORKER_HEAP_MAX,0);T(a.alignment=4096,0);
    U((void)0,1);U(a.alignment=512,1);U(a.alignment=256,0);U(a.alignment=0,0);U(a.alignment=0x200000,1);U((a.alignment=0x400000,a.size=0x400000),0);
    U(a.alignment=1536,0);U((a.alignment=65536,a.size=4096),0);U((a.alignment=4096,a.size=8192),1);
    T((a.attr2=huge),0);T((a.attr2=huge,a.attr=3u<<23),1);T((a.attr2=2u<<20,a.attr=3u<<23),1);T((a.attr2=huge,a.attr=2u<<23),0);T((a.attr2=huge,a.attr=1u<<23),0);
    T(a.attr=3u<<23,1);T(a.attr=1u<<23,1);
    T(a.attr=2u<<23,0);T((a.attr=2u<<23,a.size=65536),1);
    U(a.attr=2u<<23,0);U((a.attr=2u<<23,a.alignment=65536),1);U((a.attr=2u<<23,a.alignment=0x10000,a.size=0x20000),1);U((a.attr=2u<<23,a.alignment=32768),0);
    return 0;
}
