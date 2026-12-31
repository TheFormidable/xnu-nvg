// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_pthread_cond_init (native/pthread_bridge.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/pthread_bridge.c"

static struct cond_entry *ent(void *p){return (struct cond_entry*)k_find(&kcond,bucket_of(p),p);}
int main(void){
    static unsigned char o[48],p[48],n[48],z[48];int32_t a;
    assert(nvg_pthread_cond_init(0,0)==22);
    a=2;assert(nvg_pthread_cond_init(o,&a)==22);a=-1;assert(nvg_pthread_cond_init(o,&a)==22&&!ent(o));
    memset(o,0xaa,48);assert(nvg_pthread_cond_init(o,0)==0&&!memcmp(o,z,48)&&ent(o)->h.clock==0);
    assert(nvg_pthread_cond_init(o,0)==16);
    a=1;assert(nvg_pthread_cond_init(p,&a)==0&&ent(p)->h.clock==1);
    kcond.hw=LIMIT;kcond.free_head=0;memset(n,3,48);assert(nvg_pthread_cond_init(n,0)==12&&n[0]==3&&n[47]==3);
    return 0;
}
