// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_pthread_once (native/thread_bridge.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/thread_bridge.c"

#include <signal.h>
static int n,inside;static void f(void){n++;}
static int32_t g;static void *w;
static void slow(void){__atomic_store_n(&inside,1,__ATOMIC_SEQ_CST);usleep(100000);n++;}
static void *th(void *a){assert(nvg_pthread_once(&g,slow)==0);return a;}
static void ex(void){pthread_exit(0);}
static int32_t ab;static void *th2(void *a){nvg_pthread_once(&ab,ex);return a;}
int main(void){
    alarm(5);
    int32_t c=0;static union{int32_t a[2];char b[8];}u;
    assert(nvg_pthread_once(0,f)==22);assert(nvg_pthread_once(&c,0)==22);
    assert(nvg_pthread_once((int32_t*)(u.b+1),f)==22&&nvg_pthread_once((int32_t*)(u.b+2),f)==22&&!n);
    assert(nvg_pthread_once(&c,f)==0&&c==2&&n==1);
    assert(nvg_pthread_once(&c,f)==0&&n==1);
    c=3;assert(nvg_pthread_once(&c,f)==22&&c==3&&n==1);
    c=-1;assert(nvg_pthread_once(&c,f)==22&&n==1);
    n=0;pthread_t t;pthread_create(&t,0,th,0);while(!__atomic_load_n(&inside,__ATOMIC_SEQ_CST))usleep(100);
    assert(nvg_pthread_once(&g,slow)==0);assert(n==1&&g==2);pthread_join(t,0);
    pthread_create(&t,0,th2,0);pthread_join(t,0);assert(ab==0);
    n=0;assert(nvg_pthread_once(&ab,f)==0&&n==1&&ab==2);
    return 0;
}
