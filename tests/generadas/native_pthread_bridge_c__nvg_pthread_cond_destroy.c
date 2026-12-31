// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_pthread_cond_destroy (native/pthread_bridge.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/pthread_bridge.c"

static int allff(unsigned char *p){for(int i=0;i<48;i++)if(p[i]!=0xff)return 0;return 1;}
int main(void){
    static unsigned char o[48],p[48],q[48];
    assert(nvg_pthread_cond_destroy(0)==22);
    assert(nvg_pthread_cond_destroy(p)==0&&allff(p));
    assert(nvg_pthread_cond_destroy(p)==22);
    q[3]=1;assert(nvg_pthread_cond_destroy(q)==22&&q[0]==0&&q[3]==1);
    struct cond_entry *e=0;assert(cond_acquire(o,&e)==0);
    assert(nvg_pthread_cond_destroy(o)==16&&o[0]==0);
    cond_release(e);
    assert(nvg_pthread_cond_destroy(o)==0&&allff(o));
    assert(!k_find(&kcond,bucket_of(o),o));assert(kcond.free_head);
    return 0;
}
