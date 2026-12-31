// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_worker_pthread_setaffinity_np (native/thread_bridge.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/thread_bridge.c"

int main(void){
    static unsigned long m[600];
    assert(nvg_worker_pthread_setaffinity_np(0,8,m)==3);
    assert(nvg_worker_pthread_setaffinity_np(1,8,0)==22);
    assert(nvg_worker_pthread_setaffinity_np(1,0,m)==22);
    m[0]=1;
    assert(nvg_worker_pthread_setaffinity_np(1,7,m)==22);
    assert(nvg_worker_pthread_setaffinity_np(1,4104,m)==22);
    errno=77;assert(nvg_worker_pthread_setaffinity_np(1,8,m)==95&&errno==77);
    assert(nvg_worker_pthread_setaffinity_np(1,4096,m)==95);
    m[0]=0;assert(nvg_worker_pthread_setaffinity_np(1,16,m)==22);
    m[1]=1;assert(nvg_worker_pthread_setaffinity_np(1,16,m)==95);assert(nvg_worker_pthread_setaffinity_np(1,8,m)==22);
    return 0;
}
