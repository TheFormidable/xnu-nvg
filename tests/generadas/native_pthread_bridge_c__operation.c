// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de operation (native/pthread_bridge.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/pthread_bridge.c"

static struct entry *ent(void *p){return (struct entry*)k_find(&kmutex,bucket_of(p),p);}
int main(void){
    static unsigned char o[40],p[40],q[40];int32_t k=2;
    assert(operation(0,0)==22);
    assert(operation(o,2)==22&&!ent(o));
    assert(operation(o,0)==0&&ent(o)->h.held==1&&ent(o)->h.refs==0);
    assert(operation(o,1)==16&&ent(o)->h.held==1&&ent(o)->h.refs==0);
    assert(operation(o,2)==0&&ent(o)->h.held==0&&ent(o)->h.refs==0);
    assert(operation(o,1)==0&&ent(o)->h.held==1);
    assert(operation(o,2)==0);
    memcpy(p+16,&k,4);
    assert(operation(p,1)==0);assert(operation(p,0)==35);
    assert(operation(p,2)==0);assert(operation(p,2)==1&&ent(p)->h.held==0&&ent(p)->h.refs==0);
    q[0]=1;assert(operation(q,0)==22);
    return 0;
}
