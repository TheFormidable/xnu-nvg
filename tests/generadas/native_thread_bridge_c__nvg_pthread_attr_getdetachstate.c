// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_pthread_attr_getdetachstate (native/thread_bridge.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/thread_bridge.c"

int main(void){
    uint64_t a[7],b[7]={0};int s=7;
    nvg_pthread_attr_init(a);
    assert(nvg_pthread_attr_getdetachstate(0,&s)==22);assert(nvg_pthread_attr_getdetachstate(a,0)==22);
    assert(nvg_pthread_attr_getdetachstate(b,&s)==22&&s==7);
    assert(nvg_pthread_attr_getdetachstate(a,&s)==0&&s==0);
    a[2]=1;assert(nvg_pthread_attr_getdetachstate(a,&s)==0&&s==1);
    a[2]=2;assert(nvg_pthread_attr_getdetachstate(a,&s)==22&&s==1);
    return 0;
}
