// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de rw_timed (native/pthread_bridge.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/pthread_bridge.c"

#include <unistd.h>
#include <time.h>
static unsigned char a[RW_SIZE];static volatile int held;
static void*reader(void*x){assert(!nvg_pthread_rwlock_rdlock(a));held=1;usleep(50000);nvg_pthread_rwlock_unlock(a);return 0;}
int main(void){
    alarm(8);
    int64_t d[2]={0,0};assert(rw_timed(0,d,3)==22);
    assert(rw_timed(a,0,3)==0);                        /* libre: no mira el plazo */
    assert(rw_timed(a,0,3)==0);nvg_pthread_rwlock_unlock(a);
    assert(rw_timed(a,0,4)==22);                       /* ocupado y sin plazo */
    d[1]=-1;assert(rw_timed(a,d,4)==22);d[1]=1000000000;assert(rw_timed(a,d,4)==22);
    d[1]=999999999;assert(rw_timed(a,d,4)==110);d[1]=0;assert(rw_timed(a,d,4)==110);
    struct timespec n,m;clock_gettime(CLOCK_REALTIME,&n);d[0]=n.tv_sec;d[1]=0;assert(rw_timed(a,d,4)==110);
    clock_gettime(CLOCK_REALTIME,&n);long ns=n.tv_nsec+50000000;d[0]=n.tv_sec+ns/1000000000;d[1]=ns%1000000000;
    assert(rw_timed(a,d,4)==110);clock_gettime(CLOCK_REALTIME,&m);
    assert(m.tv_sec>d[0]||(m.tv_sec==d[0]&&m.tv_nsec>=d[1]));
    nvg_pthread_rwlock_unlock(a);
    pthread_t t;pthread_create(&t,0,reader,0);while(!held)usleep(100);
    d[0]=m.tv_sec+5;d[1]=0;assert(rw_timed(a,d,4)==0);pthread_join(t,0);
    nvg_pthread_rwlock_unlock(a);
    return 0;}
