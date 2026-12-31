// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de cond_acquire (native/pthread_bridge.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/pthread_bridge.c"

int main(void){
    static unsigned char o[48],q[48];struct cond_entry *e=0,*f=0;
    assert(cond_acquire(0,&e)==22);
    assert(cond_acquire(o,&e)==0&&e&&e->h.refs==1&&e->h.guest==o&&e->h.clock==0);
    assert(cond_acquire(o,&f)==0&&f==e&&e->h.refs==2);
    q[47]=1;f=0;assert(cond_acquire(q,&f)==22&&!f);
    q[47]=0;q[0]=1;assert(cond_acquire(q,&f)==22&&!f);
    q[0]=0;kcond.hw=LIMIT;kcond.free_head=0;assert(cond_acquire(q,&f)==12&&!f);
    return 0;
}
