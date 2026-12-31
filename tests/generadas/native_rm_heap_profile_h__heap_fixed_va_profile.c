// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de heap_fixed_va_profile (native/rm_heap_profile.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/rm_heap_profile.h"

#define T(stmt,res) do{struct nvg_heap_alloc a=base;stmt;assert(heap_fixed_va_profile(&a)==res);}while(0)
int main(void){
    struct nvg_heap_alloc base={.flags=0xa0110u,.attr=0x1002000u,.attr2=4,.alignment=65536,.size=65536,.offset=0xe000000000ull};
    T((void)0,1);assert(base.flags==0xa0110u&&base.offset);
    T(a.flags=0xa0100u,0);T(a.flags=0x20110u,0);T(a.offset=0,0);T(a.size=0,0);T(a.memory=1,0);
    /* kind 1 and kind 3 requests are not VA profiles */
    T((a.flags=0xc0010u|0x400du,a.attr=0,a.alignment=0,a.memory=1,a.owner=0x474c0000u),0);
    T((a.flags=0x40ac11du,a.owner=0x474c0000u,a.memory=1,a.attr=0x1000000u),0);
    {struct nvg_heap_alloc a=base;heap_fixed_va_profile(&a);assert(a.flags==base.flags&&a.offset==base.offset);}
    return 0;
}
