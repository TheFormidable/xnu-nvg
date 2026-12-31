// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de heap_extra_profile (native/rm_heap_profile.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/rm_heap_profile.h"

static int h(struct nvg_heap_alloc a){return heap_extra_profile(&a);}
#define A(...) ((struct nvg_heap_alloc){__VA_ARGS__})
int main(void){
    /* each family alone: type/flags keep the generic profiles out */
    assert(h(A(.type=3,.owner=0x474c0000u,.memory=1,.size=4096,.flags=0x400du,.attr2=4))==1);
    assert(h(A(.type=1,.owner=0x474c0463u,.memory=1,.size=4096,.flags=0xc000u,.attr=1))==1);
    assert(h(A(.type=3,.flags=0x1c101u,.attr=0x18000000u,.alignment=0x200000,.memory=1,.size=0x200000))==1);
    assert(h(A(.type=3,.flags=0xc001u,.attr=0x5a000000u,.memory=1,.size=4096))==1);
    assert(h(A(.type=13,.flags=0xc001u,.attr=0x3a000000u,.memory=1,.size=4096))==1);
    assert(h(A(.flags=0x408c100u,.attr=0x1022004u,.attr2=4,.alignment=65536,.owner=0x474c0000u,.memory=1,.size=65536))==3);
    struct nvg_heap_alloc s=A(.flags=0x40ac10du,.owner=0x474c0000u,.memory=1,.attr=0x9000000u,.attr2=4,.alignment=65536,.size=NVG_WORKER_SPARSE_VA_MAX);
    assert(h(s)==3);s.size+=65536;assert(h(s)==0);s.size=65536;s.owner=1;assert(h(s)==0);
    assert(h(A(.type=3,.flags=0xa0100u,.attr=0xaa800000u,.attr2=9,.alignment=512,.size=4096))==2);
    assert(h(A(.type=3,.flags=0xa0100u,.attr=0xaa800000u,.attr2=9,.alignment=65536,.size=4096))==2);
    assert(h(A(.type=3,.flags=0x1234u,.memory=1,.size=4096))==0);
    return 0;
}
