// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de shard_lock (native/pthread_bridge.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/pthread_bridge.c"

int main(void){
    for(uintptr_t a=8;a<4000;a+=8){unsigned b=~0u;pthread_mutex_t*m=shard_lock((void*)a,&b);
        assert(b==bucket_of((void*)a)&&m==&shard_mu[b%SHARDS]&&pthread_mutex_trylock(m)==EBUSY);assert(!pthread_mutex_unlock(m));}
    return 0;}
