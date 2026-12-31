// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de make (native/pthread_bridge.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/pthread_bridge.c"

int main(void){
    static char o[3][40];struct entry *e[3];unsigned b;
    for(int k=0;k<3;k++){
        b=bucket_of(o[k]);e[k]=0;assert(make(o[k],b,k,&e[k])==0&&e[k]);
        assert(e[k]->h.guest==o[k]&&e[k]->h.refs==0&&k_find(&kmutex,b,o[k])==&e[k]->h);
        assert(pthread_mutex_lock(&e[k]->native)==0);
    }
    assert(pthread_mutex_trylock(&e[0]->native)==EBUSY);
    assert(pthread_mutex_trylock(&e[1]->native)==0);
    assert(pthread_mutex_lock(&e[2]->native)==EDEADLK);
    assert(pthread_mutex_trylock(&e[2]->native)==EBUSY);
    kmutex.hw=LIMIT;kmutex.free_head=0;struct entry *x=0;
    assert(make(o[0],0,0,&x)==12&&!x);
    return 0;
}
