// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de gl_attr_ok (native/rm_heap_profile.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/rm_heap_profile.h"

int main(void){
    assert(gl_attr_ok(1)&&gl_attr_ok(6));
    assert(!gl_attr_ok(0)&&!gl_attr_ok(7));
    assert(!gl_attr_ok(1|0x100)&&!gl_attr_ok(1|0x200)&&!gl_attr_ok(1|8));
    assert(gl_attr_ok(1|(6u<<4))&&!gl_attr_ok(1|(7u<<4)));
    assert(gl_attr_ok(1|(2u<<10))&&!gl_attr_ok(1|(3u<<10)));
    assert(!gl_attr_ok(1|(1u<<14)));
    assert(gl_attr_ok(1|(2u<<16))&&!gl_attr_ok(1|(3u<<16)));
    assert(gl_attr_ok(1|(1u<<25))&&!gl_attr_ok(1|(2u<<25))&&!gl_attr_ok(1|(3u<<25)));
    for(uint32_t c=0;c<8;c++)assert(gl_attr_ok(1|(c<<29))==(c<=2||c==5));
    return 0;
}
