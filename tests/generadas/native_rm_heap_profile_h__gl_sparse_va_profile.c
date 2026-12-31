// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de gl_sparse_va_profile (native/rm_heap_profile.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/rm_heap_profile.h"

static struct nvg_heap_alloc tex(void){struct nvg_heap_alloc a={0};a.flags=0x408c100;a.attr=0x1022004;a.attr2=4;a.alignment=65536;a.owner=0x474c0000;a.memory=1;a.size=65536;return a;}
static struct nvg_heap_alloc buf(void){struct nvg_heap_alloc a=tex();a.flags=0x40ac10d;a.attr=0x1002000;a.range_begin=0x4000000;a.range_end=0xdfffffffffull;return a;}
#define NO(f,x) do{struct nvg_heap_alloc a=f();x;assert(!gl_sparse_va_profile(&a));}while(0)
int main(void){
    struct nvg_heap_alloc t=tex(),b=buf();assert(gl_sparse_va_profile(&t));assert(gl_sparse_va_profile(&b));
    t.size=NVG_WORKER_SPARSE_VA_MAX&~65535ull;assert(gl_sparse_va_profile(&t));
    NO(tex,a.flags=1);NO(tex,a.attr=1);NO(tex,a.range_begin=1);NO(tex,a.range_end=1);
    NO(buf,a.flags=1);NO(buf,a.attr=1);NO(buf,a.range_begin=0);NO(buf,a.range_end=0);
    NO(tex,a.attr2=0);NO(tex,a.type=1);NO(tex,a.alignment=0);NO(tex,a.owner=0x474c0463);NO(tex,a.memory=0);
    NO(tex,a.size=0);NO(tex,a.size=4096);NO(tex,a.size=(NVG_WORKER_SPARSE_VA_MAX&~65535ull)+65536);
    return 0;
}
