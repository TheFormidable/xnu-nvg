// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_pthread_mutexattr_setprotocol (native/pthread_bridge.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/pthread_bridge.c"

int main(void){
    int32_t a;
    assert(nvg_pthread_mutexattr_setprotocol(0,0)==22);
    for(a=0;a<=2;a++){assert(nvg_pthread_mutexattr_setprotocol(&a,0)==0);assert(nvg_pthread_mutexattr_setprotocol(&a,1)==95);
        assert(nvg_pthread_mutexattr_setprotocol(&a,2)==95);assert(nvg_pthread_mutexattr_setprotocol(&a,3)==22);assert(nvg_pthread_mutexattr_setprotocol(&a,-1)==22);}
    a=-1;assert(nvg_pthread_mutexattr_setprotocol(&a,0)==22);
    a=3;assert(nvg_pthread_mutexattr_setprotocol(&a,0)==22);
    return 0;
}
