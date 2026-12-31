// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_worker_pthread_setname_np (native/thread_bridge.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/thread_bridge.c"

static void *nop(void *a){return a;}
int main(void){
    uint64_t me=nvg_pthread_self();char n[32];
    assert(nvg_worker_pthread_setname_np(0,"a")==3);assert(nvg_worker_pthread_setname_np(me,0)==22);
    assert(nvg_worker_pthread_setname_np(me,"0123456789abcdef")==34);
    errno=77;assert(nvg_worker_pthread_setname_np(me,"0123456789abcde")==0&&errno==77);
    assert(!pthread_getname_np(pthread_self(),n,sizeof n)&&!strcmp(n,"0123456789abcde"));
    pthread_t t;assert(!pthread_create(&t,0,nop,0));
    assert(nvg_worker_pthread_setname_np(token(t),"x")==95);pthread_join(t,0);
    return 0;
}
