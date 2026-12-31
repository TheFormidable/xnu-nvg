// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de cond_make (native/pthread_bridge.c), escrita por Claude */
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
    int o;struct cond_entry*e=0;
    ai=ENOMEM;assert(cond_make(&o,3,1,&e)==12&&!e&&!k_find(&kcond,3,&o)&&kcond.free_head==1);
    ai=0;ci=EAGAIN;assert(cond_make(&o,3,1,&e)==11&&!e&&!k_find(&kcond,3,&o)&&kcond.free_head==1);
    ci=0;assert(cond_make(&o,3,1,&e)==0&&e==&conds[0]&&e->h.clock==1&&(void*)k_find(&kcond,3,&o)==e&&e->h.refs==0);
    assert(cond_make(&o+1,3,0,&e)==0&&e==&conds[1]&&e->h.clock==0);
    kcond.hw=LIMIT;assert(cond_make(&o+2,3,0,&e)==12);
    return 0;}
