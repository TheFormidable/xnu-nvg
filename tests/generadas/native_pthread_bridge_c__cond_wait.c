// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de cond_wait (native/pthread_bridge.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/pthread_bridge.c"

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
#include <time.h>
int main(void){
    unsigned char c[COND_SIZE]={0},m[GUEST_SIZE]={0},mc[COND_SIZE]={0},bad[GUEST_SIZE]={1};
    assert(nvg_pthread_mutex_lock(m)==0);
    int64_t d[2]={1,0};
    assert(cond_wait(c,m,0,1)==22);d[1]=-1;assert(cond_wait(c,m,d,1)==22);d[1]=1000000000;assert(cond_wait(c,m,d,1)==22);
    assert(!nabs&&!nrel&&!kcond.hw);
    assert(cond_wait(0,m,0,0)==22);
    assert(cond_wait(c,m,0,0)==0);
    struct cond_entry*e=(void*)k_find(&kcond,bucket_of(c),c);struct entry*me=(void*)k_find(&kmutex,bucket_of(m),m);
    assert(e&&me&&e->h.refs==0&&me->h.refs==0);
    cw_rc=EPERM;assert(cond_wait(c,m,0,0)==1&&e->h.refs==0&&me->h.refs==0);cw_rc=0;
    assert(cond_wait(c,bad,0,0)==22&&e->h.refs==0);
    d[0]=123;d[1]=999999999;abs_rc=ETIMEDOUT;assert(cond_wait(c,m,d,1)==110&&nabs==1&&seen.tv_sec==123&&seen.tv_nsec==999999999);
    d[1]=0;assert(cond_wait(c,m,d,1)==110&&nabs==2&&!nrel);assert(e->h.refs==0&&me->h.refs==0);
    assert(cond_make(mc,bucket_of(mc),1,&e)==0);memset(mc,0,sizeof mc);
    struct timespec n;clock_gettime(CLOCK_MONOTONIC,&n);
    d[0]=n.tv_sec+100;d[1]=0;rel_rc=ETIMEDOUT;assert(cond_wait(mc,m,d,1)==110&&nrel==1&&nabs==2);
    assert(seen.tv_sec>=98&&seen.tv_sec<=99&&seen.tv_nsec>=0&&seen.tv_nsec<1000000000);
    clock_gettime(CLOCK_MONOTONIC,&n);d[0]=n.tv_sec+50;d[1]=999999999;rel_rc=0;assert(cond_wait(mc,m,d,1)==0);
    assert((seen.tv_sec==50||seen.tv_sec==49)&&seen.tv_nsec>=0&&seen.tv_nsec<1000000000);
    clock_gettime(CLOCK_MONOTONIC,&n);d[0]=n.tv_sec-5;d[1]=999999999;assert(cond_wait(mc,m,d,1)==0&&seen.tv_sec==0&&seen.tv_nsec==0&&nrel==3);
    d[0]=0;assert(cond_wait(mc,m,d,1)==0&&seen.tv_sec==0&&seen.tv_nsec==0);
    return 0;}
