// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_tls_freeze (native/tls_runtime.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/tls_runtime.c"

int main(void){
    pthread_mutexattr_t a;pthread_mutexattr_init(&a);pthread_mutexattr_settype(&a,PTHREAD_MUTEX_ERRORCHECK);
    pthread_mutex_t plain=lock;
    pthread_mutex_init(&lock,&a);pthread_mutex_lock(&lock);
    assert(nvg_tls_freeze()==EDEADLK&&!frozen);
    pthread_mutex_unlock(&lock);
    static pthread_key_t ks[4096];int n=0;while(n<4096&&!pthread_key_create(&ks[n],0))n++;
    assert(nvg_tls_freeze()==EAGAIN&&!frozen);
    while(n)pthread_key_delete(ks[--n]);
    assert(nvg_tls_freeze()==0&&frozen==1);
    pthread_key_t k=key;
    assert(nvg_tls_freeze()==0&&frozen==1&&key==k);
    assert(pthread_mutex_trylock(&lock)==0);
    return 0;}
