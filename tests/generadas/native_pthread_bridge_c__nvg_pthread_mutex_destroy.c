// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_pthread_mutex_destroy (native/pthread_bridge.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/pthread_bridge.c"

static int32_t kd(unsigned char *p){int32_t k;memcpy(&k,p+16,4);return k;}
int main(void){
    static unsigned char o[40],p[40],q[40];
    assert(nvg_pthread_mutex_destroy(0)==22);
    assert(nvg_pthread_mutex_destroy(p)==0&&kd(p)==-1);
    assert(nvg_pthread_mutex_destroy(p)==22);
    q[0]=1;assert(nvg_pthread_mutex_destroy(q)==22&&kd(q)==0);
    assert(nvg_pthread_mutex_init(o,0)==0);assert(nvg_pthread_mutex_lock(o)==0);
    assert(nvg_pthread_mutex_destroy(o)==16&&kd(o)==0);
    assert(nvg_pthread_mutex_unlock(o)==0);
    struct entry *e=0;assert(acquire(o,&e,0)==0);
    assert(nvg_pthread_mutex_destroy(o)==16&&kd(o)==0);
    dec(&e->h.refs);
    assert(nvg_pthread_mutex_destroy(o)==0&&kd(o)==-1);
    assert(!k_find(&kmutex,bucket_of(o),o));assert(kmutex.free_head);
    assert(nvg_pthread_mutex_lock(o)==22);
    return 0;
}
