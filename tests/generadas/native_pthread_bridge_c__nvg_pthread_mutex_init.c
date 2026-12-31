// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_pthread_mutex_init (native/pthread_bridge.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/pthread_bridge.c"

int main(void){
    unsigned char o[40],z[40];int32_t a,k;
    assert(nvg_pthread_mutex_init(0,0)==22);
    a=3;assert(nvg_pthread_mutex_init(o,&a)==22);a=-1;assert(nvg_pthread_mutex_init(o,&a)==22);
    memset(o,0xaa,40);assert(nvg_pthread_mutex_init(o,0)==0);
    memset(z,0,40);assert(!memcmp(o,z,40));
    assert(nvg_pthread_mutex_init(o,0)==16);
    assert(nvg_pthread_mutex_lock(o)==0);assert(nvg_pthread_mutex_trylock(o)==16);assert(nvg_pthread_mutex_unlock(o)==0);
    for(a=1;a<=2;a++){
        static unsigned char q[3][40];memset(q[a],0xaa,40);assert(nvg_pthread_mutex_init(q[a],&a)==0);
        memcpy(&k,q[a]+16,4);assert(k==a);assert(!memcmp(q[a],z,16));assert(!memcmp(q[a]+20,z,20));
        assert(nvg_pthread_mutex_lock(q[a])==0);assert(nvg_pthread_mutex_trylock(q[a])==(a==1?0:16));
    }
    kmutex.hw=LIMIT;kmutex.free_head=0;memset(z,0x11,40);memcpy(o,z,40);
    static unsigned char n[40];memcpy(n,z,40);assert(nvg_pthread_mutex_init(n,0)==12&&!memcmp(n,z,40));
    return 0;
}
