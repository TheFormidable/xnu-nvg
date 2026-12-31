// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_lock_timed_at (native/lock_wait.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/lock_wait.h"

#include <unistd.h>
#include <errno.h>

static pthread_mutex_t m=PTHREAD_MUTEX_INITIALIZER;static struct nvg_lock_wait w={"t"};
static atomic_int held;
static void*hold(void*us){pthread_mutex_lock(&m);held=1;usleep((useconds_t)(uintptr_t)us);held=0;pthread_mutex_unlock(&m);return 0;}
#include <unistd.h>
static uint64_t contend(int us){pthread_t t;held=0;pthread_create(&t,0,hold,(void*)(uintptr_t)us);while(!held)usleep(100);
    uint64_t t0=atomic_load(&w.total_ns),a=nvg_lock_wait_now();assert(nvg_lock_timed_at(&m,&w,"two")==0);uint64_t b=nvg_lock_wait_now();
    assert(w.holder&&!strcmp(w.holder,"two")&&w.since>=a&&w.since<=b);
    assert(pthread_mutex_trylock(&m)!=0);pthread_mutex_unlock(&m);pthread_join(t,0);
    uint64_t d=atomic_load(&w.total_ns)-t0;assert(d<=b-a);return d;}
int main(void){
    uint64_t a=nvg_lock_wait_now();assert(nvg_lock_timed_at(&m,&w,"one")==0);
    assert(!strcmp(w.holder,"one")&&w.since>=a&&w.since<=nvg_lock_wait_now());
    assert(w.waits==0&&w.total_ns==0&&w.max_ns==0);pthread_mutex_unlock(&m);
    uint64_t d1=contend(60000);assert(w.waits==1&&d1>20000000&&w.max_ns==d1);
    uint64_t d2=contend(5000);assert(w.waits==2&&w.max_ns==d1&&d2<d1);
    uint64_t d3=contend(150000);assert(w.waits==3&&w.max_ns==d3&&w.total_ns==d1+d2+d3);
    pthread_mutexattr_t at;pthread_mutexattr_init(&at);pthread_mutexattr_settype(&at,PTHREAD_MUTEX_ERRORCHECK);
    pthread_mutex_t e;pthread_mutex_init(&e,&at);pthread_mutex_lock(&e);
    assert(nvg_lock_timed_at(&e,&w,"x")==EDEADLK);
    return 0;}
