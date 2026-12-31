// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de rw_op (native/pthread_bridge.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/pthread_bridge.c"

#include <unistd.h>
static unsigned char a[RW_SIZE];static int res[2];
static void*other(void*x){res[0]=rw_op(a,3);res[1]=rw_op(a,4);return 0;}
static void busy(void){pthread_t t;pthread_create(&t,0,other,0);pthread_join(t,0);assert(res[0]==16&&res[1]==16);}

#include <dlfcn.h>
static int ai,ci,ri,sig,bro,rel_rc,abs_rc,nrel,nabs,sig_rc,cw_rc;static struct timespec seen;
int pthread_condattr_init(pthread_condattr_t*a){if(ai)return ai;int(*f)(pthread_condattr_t*)=dlsym(RTLD_NEXT,"pthread_condattr_init");return f(a);}
int pthread_cond_init(pthread_cond_t*c,const pthread_condattr_t*a){if(ci)return ci;int(*f)(pthread_cond_t*,const pthread_condattr_t*)=dlsym(RTLD_NEXT,"pthread_cond_init");return f(c,a);}
int pthread_rwlock_init(pthread_rwlock_t*c,const pthread_rwlockattr_t*a){if(ri)return ri;int(*f)(pthread_rwlock_t*,const pthread_rwlockattr_t*)=dlsym(RTLD_NEXT,"pthread_rwlock_init");return f(c,a);}
int pthread_cond_signal(pthread_cond_t*c){sig++;return sig_rc;}
int pthread_cond_broadcast(pthread_cond_t*c){bro++;return sig_rc;}
int pthread_cond_wait(pthread_cond_t*c,pthread_mutex_t*m){assert(pthread_mutex_trylock(m)==EBUSY);return cw_rc;}
int pthread_cond_timedwait(pthread_cond_t*c,pthread_mutex_t*m,const struct timespec*t){nabs++;seen=*t;return abs_rc;}
int pthread_cond_timedwait_relative_np(pthread_cond_t*c,pthread_mutex_t*m,const struct timespec*t){nrel++;seen=*t;return rel_rc;}
int main(void){
    alarm(8);
    unsigned char z[RW_SIZE]={0},bad[RW_SIZE]={0};bad[RW_SIZE-1]=1;
    assert(rw_op(0,0)==22&&rw_op(bad,0)==22&&rw_op(z,2)==22&&!krw.hw);
    assert(rw_op(a,0)==0);struct rw_entry*e=(void*)k_find(&krw,bucket_of(a),a);assert(e&&e->h.held==1&&!e->h.refs);
    assert(rw_op(a,3)==0&&e->h.held==2);
    assert(rw_op(a,4)==16&&e->h.held==2&&!e->h.refs);
    assert(rw_op(a,2)==0&&e->h.held==1);assert(rw_op(a,2)==0&&e->h.held==0);
    assert(rw_op(a,2)==1&&!e->h.refs);
    assert(rw_op(a,1)==0&&e->h.held==1);busy();assert(e->h.held==1&&!e->h.refs);
    assert(rw_op(a,2)==0);assert(rw_op(a,4)==0&&e->h.held==1);assert(rw_op(a,2)==0&&!e->h.held);
    ri=ENOMEM;assert(rw_op(z,1)==12);
    return 0;}
