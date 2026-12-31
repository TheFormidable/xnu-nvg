// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_pthread_condattr_setclock (native/pthread_bridge.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/pthread_bridge.c"

int main(void){
    int32_t a;
    assert(nvg_pthread_condattr_setclock(0,0)==22);
    a=0;assert(nvg_pthread_condattr_setclock(&a,1)==0&&a==1);
    assert(nvg_pthread_condattr_setclock(&a,0)==0&&a==0);
    assert(nvg_pthread_condattr_setclock(&a,2)==22&&a==0);
    assert(nvg_pthread_condattr_setclock(&a,-1)==22&&a==0);
    a=2;assert(nvg_pthread_condattr_setclock(&a,0)==22&&a==2);
    a=-1;assert(nvg_pthread_condattr_setclock(&a,0)==22&&a==-1);
    return 0;
}
