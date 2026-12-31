// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de cuda_notifier_profile (native/rm_heap_profile.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/rm_heap_profile.h"

static struct nvg_heap_alloc ok(void){struct nvg_heap_alloc a={0};a.type=13;a.flags=0xc001;a.attr=0x3a000000;a.memory=1;a.size=4096;return a;}
#define NO(x) do{struct nvg_heap_alloc a=ok();x;assert(!cuda_notifier_profile(&a));}while(0)
int main(void){
    struct nvg_heap_alloc g=ok();assert(cuda_notifier_profile(&g));
    g.size=65536;assert(cuda_notifier_profile(&g));
    NO(a.type=0);NO(a.flags=1);NO(a.attr=0);NO(a.attr2=4);NO(a.alignment=4096);NO(a.memory=0);NO(a.size=0);
    NO(a.size=4097);NO(a.size=65536+4096);NO(a.range_begin=1);NO(a.range_end=1);
    return 0;
}
