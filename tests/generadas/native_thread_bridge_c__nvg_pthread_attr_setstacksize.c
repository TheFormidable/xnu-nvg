// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_pthread_attr_setstacksize (native/thread_bridge.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/thread_bridge.c"

int main(void){
    uint64_t a[7],b[7]={0};
    assert(nvg_pthread_attr_setstacksize(0,65536)==22);
    assert(nvg_pthread_attr_setstacksize(b,65536)==22&&b[1]==0);
    nvg_pthread_attr_init(a);
    assert(nvg_pthread_attr_setstacksize(a,16383)==22&&a[1]==DEFAULT_STACK);
    assert(nvg_pthread_attr_setstacksize(a,1<<20)==0&&a[1]==1<<20&&a[0]==ATTR_MAGIC&&a[2]==0);
    assert(nvg_pthread_attr_setstacksize(a,16384)==0&&a[1]==16384);
    assert(nvg_pthread_attr_setstacksize(a,(1<<20)+1)==22&&a[1]==16384);
    a[5]=1;assert(nvg_pthread_attr_setstacksize(a,1<<20)==95);
    return 0;
}
