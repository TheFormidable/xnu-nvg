// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_pthread_attr_setstack (native/thread_bridge.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/thread_bridge.c"

#include <sys/mman.h>
int main(void){
    uint64_t a[7],b[7]={0};size_t n=1<<20;
    char *m=mmap(0,n,PROT_READ|PROT_WRITE,MAP_ANON|MAP_PRIVATE,-1,0);assert(m!=MAP_FAILED);
    assert(nvg_pthread_attr_setstack(0,m,n)==22);
    assert(nvg_pthread_attr_setstack(b,m,n)==22&&b[3]==0);
    nvg_pthread_attr_init(a);
    assert(nvg_pthread_attr_setstack(a,0,n)==22);
    assert(nvg_pthread_attr_setstack(a,m,16383)==22);
    assert(nvg_pthread_attr_setstack(a,m+1,n)==22&&a[3]==0&&a[1]==DEFAULT_STACK);
    assert(nvg_pthread_attr_setstack(a,m,n)==0&&a[1]==n&&a[3]==(uintptr_t)m&&a[0]==ATTR_MAGIC&&a[2]==0);
    assert(nvg_pthread_attr_setstack(a,m,16384)==0&&a[1]==16384);
    a[6]=1;assert(nvg_pthread_attr_setstack(a,m,n)==95);
    return 0;
}
