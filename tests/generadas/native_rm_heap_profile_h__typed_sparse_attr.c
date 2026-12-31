// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de typed_sparse_attr (native/rm_heap_profile.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/rm_heap_profile.h"

int main(void){
    assert(typed_sparse_attr(2,0x1022004));assert(typed_sparse_attr(1,0x1160004));
    assert(typed_sparse_attr(2,0x1020004));assert(typed_sparse_attr(2,0x9020034));
    assert(typed_sparse_attr(1,0x1160014));
    assert(!typed_sparse_attr(0,0x1022004)&&!typed_sparse_attr(3,0x1022004));
    uint32_t bad[]={8,0x100,0x200,0x400,0x800,1u<<14,1u<<22};
    for(int i=0;i<7;i++)assert(!typed_sparse_attr(2,0x1022004|bad[i]));
    for(uint32_t aa=0;aa<16;aa++)assert(typed_sparse_attr(2,0x1020004|(aa<<4))==(aa==0||aa==1||aa==2||aa==3||aa==5));
    assert(!typed_sparse_attr(2,0x1021004)&&!typed_sparse_attr(2,0x1023004));
    assert(!typed_sparse_attr(2,0x1010004)&&!typed_sparse_attr(2,0x1030004));
    assert(!typed_sparse_attr(2,0x1060004)&&!typed_sparse_attr(2,0x10a0004));
    assert(typed_sparse_attr(1,0x1060004));
    assert(!typed_sparse_attr(2,0x11020004));
    assert(!typed_sparse_attr(2,0x820004));
    assert(!typed_sparse_attr(2,0x1820004));
    assert(!typed_sparse_attr(2,0x21020004));
    assert(typed_sparse_attr(2,0x02020004|(1u<<29)));
    assert(typed_sparse_attr(2,0x02020004|(2u<<29)));
    assert(typed_sparse_attr(2,0xa2020004));
    assert(!typed_sparse_attr(2,0x02020004));
    assert(!typed_sparse_attr(2,0x02020004|(3u<<29)));
    assert(!typed_sparse_attr(1,0xa2020004));
    assert(!typed_sparse_attr(2,0xa2020014));
    assert(!typed_sparse_attr(2,0xa2022004));
    assert(!typed_sparse_attr(2,0xa3820004));
    assert(!typed_sparse_attr(2,0xa4020004));
    return 0;
}
