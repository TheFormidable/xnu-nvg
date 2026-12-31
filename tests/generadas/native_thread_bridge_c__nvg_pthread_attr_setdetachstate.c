// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_pthread_attr_setdetachstate (native/thread_bridge.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/thread_bridge.c"

int main(void){
    uint64_t a[7],b[7]={0};
    nvg_pthread_attr_init(a);
    assert(nvg_pthread_attr_setdetachstate(0,0)==22);
    assert(nvg_pthread_attr_setdetachstate(a,2)==22&&a[2]==0);assert(nvg_pthread_attr_setdetachstate(a,-1)==22&&a[2]==0);
    assert(nvg_pthread_attr_setdetachstate(a,1)==0&&a[2]==1&&a[1]==DEFAULT_STACK&&a[3]==0);
    assert(nvg_pthread_attr_setdetachstate(a,0)==0&&a[2]==0);
    assert(nvg_pthread_attr_setdetachstate(b,1)==22&&b[2]==0);
    return 0;
}
