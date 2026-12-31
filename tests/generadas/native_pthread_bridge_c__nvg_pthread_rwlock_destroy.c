// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_pthread_rwlock_destroy (native/pthread_bridge.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/pthread_bridge.c"

static int allff(unsigned char *p){for(int i=0;i<56;i++)if(p[i]!=0xff)return 0;return 1;}
int main(void){
    static unsigned char o[56],p[56],q[56];
    assert(nvg_pthread_rwlock_destroy(0)==22);
    assert(nvg_pthread_rwlock_destroy(p)==0&&allff(p));
    assert(nvg_pthread_rwlock_destroy(p)==22);
    q[55]=1;assert(nvg_pthread_rwlock_destroy(q)==22&&q[0]==0&&q[55]==1);
    assert(nvg_pthread_rwlock_rdlock(o)==0);
    assert(nvg_pthread_rwlock_destroy(o)==16&&o[0]==0);
    assert(nvg_pthread_rwlock_unlock(o)==0);
    struct rw_entry *e=(struct rw_entry*)k_find(&krw,bucket_of(o),o);
    inc(&e->h.refs);assert(nvg_pthread_rwlock_destroy(o)==16);dec(&e->h.refs);
    assert(nvg_pthread_rwlock_destroy(o)==0&&allff(o));
    assert(!k_find(&krw,bucket_of(o),o));assert(krw.free_head);
    return 0;
}
