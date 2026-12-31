// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de gl_va_profile (native/rm_heap_profile.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/rm_heap_profile.h"

#define T(stmt,res) do{struct nvg_heap_alloc a=base;stmt;assert(gl_va_profile(&a)==res);}while(0)
int main(void){
    struct nvg_heap_alloc base={.flags=0xa0000u,.size=4096,.attr=1};
    T((void)0,1);T(a.memory=1,0);T(a.type=1,0);T(a.flags=0xa0100u,0);T(a.alignment=4096,0);T(a.width=1,0);T(a.height=1,0);
    T(a.size=0,0);T(a.size=4097,0);T(a.size=NVG_WORKER_HEAP_MAX-65536,1);T(a.size=NVG_WORKER_HEAP_MAX,0);
    T(a.attr=0,0);T(a.attr2=0xffffffffu,0);
    uint32_t huge=1u<<20,pg=3u<<23;
    assert(gl_attr2_ok(huge)&&gl_attr_ok(1|pg));
    T((a.attr2=huge,a.attr=1|pg,a.size=0x200000),1);
    T((a.attr2=huge,a.attr=1|pg,a.size=0x400000),1);
    T((a.attr2=huge,a.attr=1|pg,a.size=0x1000),0);
    T((a.attr2=huge,a.attr=1|pg,a.size=0x300000),0);
    T((a.attr2=huge,a.size=0x200000),0);
    T((a.attr2=huge,a.attr=1|(2u<<23),a.size=0x200000),0);
    T((a.attr2=huge,a.attr=1|(1u<<23),a.size=0x200000),0);
    return 0;
}
