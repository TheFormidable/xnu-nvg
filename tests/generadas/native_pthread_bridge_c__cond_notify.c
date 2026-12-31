// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de cond_notify (native/pthread_bridge.c), escrita por Claude */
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
int main(void){
    unsigned char c[COND_SIZE]={0};
    assert(cond_notify(0,0)==22&&cond_notify(0,1)==22);
    assert(cond_notify(c,0)==0&&sig==1&&bro==0);assert(cond_notify(c,1)==0&&sig==1&&bro==1);
    struct cond_entry*e=(void*)k_find(&kcond,bucket_of(c),c);assert(e&&e->h.refs==0&&kcond.hw==1);
    sig_rc=EINVAL;assert(cond_notify(c,0)==22&&e->h.refs==0);sig_rc=EBUSY;assert(cond_notify(c,1)==16);
    unsigned char bad[COND_SIZE]={1};assert(cond_notify(bad,0)==22&&sig==2&&bro==2);
    return 0;}
