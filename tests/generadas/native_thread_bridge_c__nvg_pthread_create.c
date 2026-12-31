// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_pthread_create (native/thread_bridge.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/thread_bridge.c"

#include <sys/mman.h>
static char *m;static size_t got;static int on_mine;static volatile int ran;
static void *fn(void *a){int x;got=pthread_get_stacksize_np(pthread_self());on_mine=m&&(char*)&x>=m&&(char*)&x<m+(1<<20);__atomic_store_n(&ran,1,__ATOMIC_SEQ_CST);return a;}
int main(void){
    uint64_t t=0,a[7];void *r=0;size_t n=1<<20;
    assert(nvg_pthread_create(0,0,fn,0)==22);assert(nvg_pthread_create(&t,0,0,0)==22);
    assert(nvg_pthread_create(&t,0,fn,&t)==0&&t);assert(!nvg_pthread_join(t,&r)&&r==&t&&got>=DEFAULT_STACK);
    nvg_pthread_attr_init(a);nvg_pthread_attr_setstacksize(a,2*n);
    assert(nvg_pthread_create(&t,a,fn,0)==0);assert(!nvg_pthread_join(t,&r)&&got>=2*n&&got<4*n);
    m=mmap(0,n,PROT_READ|PROT_WRITE,MAP_ANON|MAP_PRIVATE,-1,0);
    nvg_pthread_attr_init(a);assert(!nvg_pthread_attr_setstack(a,m,n));
    assert(nvg_pthread_create(&t,a,fn,0)==0);assert(!nvg_pthread_join(t,&r)&&on_mine);
    nvg_pthread_attr_init(a);nvg_pthread_attr_setdetachstate(a,1);ran=0;
    assert(nvg_pthread_create(&t,a,fn,0)==0);assert(nvg_pthread_join(t,&r)!=0);
    while(!__atomic_load_n(&ran,__ATOMIC_SEQ_CST))usleep(100);
    uint64_t bad[7]={0};assert(nvg_pthread_create(&t,bad,fn,0)==22);
    return 0;
}
