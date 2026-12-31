// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de acquire (native/pthread_bridge.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/pthread_bridge.c"

int main(void){
    static unsigned char o[40],p[40],q[40];struct entry *e=0,*f=0;int32_t k;
    assert(acquire(0,&e,1)==22);
    assert(acquire(o,&e,0)==22&&!e);
    assert(acquire(o,&e,1)==0&&e&&e->h.refs==1&&e->h.guest==o);
    assert(acquire(o,&f,0)==0&&f==e&&e->h.refs==2);
    k=1;memcpy(p+16,&k,4);e=0;assert(acquire(p,&e,1)==0);
    assert(pthread_mutex_lock(&e->native)==0&&pthread_mutex_lock(&e->native)==0);
    q[0]=1;e=0;assert(acquire(q,&e,1)==22&&!e);
    q[0]=0;k=3;memcpy(q+16,&k,4);assert(acquire(q,&e,1)==22&&!e);
    return 0;
}
