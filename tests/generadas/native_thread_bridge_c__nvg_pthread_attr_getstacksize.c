// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_pthread_attr_getstacksize (native/thread_bridge.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/thread_bridge.c"

int main(void){
    uint64_t a[7],b[7]={0};size_t s=7;
    nvg_pthread_attr_init(a);
    assert(nvg_pthread_attr_getstacksize(0,&s)==22);assert(nvg_pthread_attr_getstacksize(a,0)==22);
    assert(nvg_pthread_attr_getstacksize(b,&s)==22&&s==7);
    assert(nvg_pthread_attr_getstacksize(a,&s)==0&&s==DEFAULT_STACK);
    a[1]=12345;assert(nvg_pthread_attr_getstacksize(a,&s)==0&&s==12345);
    return 0;
}
