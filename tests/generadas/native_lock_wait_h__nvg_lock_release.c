// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_lock_release (native/lock_wait.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/lock_wait.h"

#include <unistd.h>
#include <errno.h>

static pthread_mutex_t m=PTHREAD_MUTEX_INITIALIZER;static struct nvg_lock_wait w={"t"};
static void rel(const char*fn,uint64_t ago){pthread_mutex_lock(&m);w.holder=fn;w.since=ago?nvg_lock_wait_now()-ago:0;
    assert(nvg_lock_release(&m,&w)==0&&!w.holder&&!w.since);assert(pthread_mutex_trylock(&m)==0);pthread_mutex_unlock(&m);}
int main(void){
    static char names[60][4];for(int i=0;i<60;i++)sprintf(names[i],"%d",i);
    rel("fast",1000);rel(NULL,5000000);rel("nosince",0);assert(!w.holds[0].fn);
    rel(names[0],5000000);assert(w.holds[0].fn==names[0]&&w.holds[0].n==1&&w.holds[0].total_ns>=5000000&&w.holds[0].max_ns==w.holds[0].total_ns);
    rel(names[0],9000000);assert(w.holds[0].n==2&&w.holds[0].max_ns>=9000000&&w.holds[0].total_ns>=14000000&&w.holds[0].max_ns<w.holds[0].total_ns);
    uint64_t mx=w.holds[0].max_ns;rel(names[0],2000000);assert(w.holds[0].max_ns==mx&&!w.holds[1].fn);
    for(int i=1;i<NVG_LOCK_HOLDERS;i++)rel(names[i],2000000);
    for(int i=0;i<NVG_LOCK_HOLDERS;i++)assert(w.holds[i].fn==names[i]);
    rel(names[50],2000000);rel(names[51],2000000);
    assert(w.holds[47].fn==names[47]&&w.holds[47].n==3&&w.holds[46].n==1);
    pthread_mutexattr_t at;pthread_mutexattr_init(&at);pthread_mutexattr_settype(&at,PTHREAD_MUTEX_ERRORCHECK);
    pthread_mutex_t e;pthread_mutex_init(&e,&at);assert(nvg_lock_release(&e,&w)==EPERM);
    return 0;}
