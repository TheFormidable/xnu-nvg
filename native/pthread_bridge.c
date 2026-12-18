/* Restricted process-private Linux mutex bridge. No direct futex or guest inline atomic support. */
#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#else
#define _POSIX_C_SOURCE 200809L
#endif
#include "pthread_bridge.h"
#include <pthread.h>
#include <stdint.h>
#include <string.h>
#include <errno.h>
#include <time.h>
#define LIMIT 65536   /* Linux sets no number of mutexes, conditions or rwlocks; loops stop at the high-water marks */
#define GUEST_SIZE 40
#define KIND_OFFSET 16
struct entry { void *guest; pthread_mutex_t native; unsigned refs,held; };
static struct entry table[LIMIT];
static unsigned table_hw,conds_hw,rws_hw;
/* the first free slot of a table, its high-water mark grown when the free slot is past it */
#define TAKE(tab,hw,e) do{for(unsigned i_=0;i_<(hw);i_++)if(!(tab)[i_].guest){(e)=&(tab)[i_];break;}if(!(e)&&(hw)<LIMIT)(e)=&(tab)[(hw)++];}while(0)
static pthread_mutex_t registry=PTHREAD_MUTEX_INITIALIZER;
static int linux_error(int e) {
    switch(e) {
        case 0:return 0;
        case EINVAL:return 22;
        case EBUSY:return 16;
        case EPERM:return 1;
        case EAGAIN:return 11;
        case ENOMEM:return 12;
        case EDEADLK:return 35;
        case ETIMEDOUT:return 110;
        case ENOTSUP:return 95;
        default:return 95;
    }
}
static int attr_get(const void *p) {
    int32_t v=-1;
    if(p)memcpy(&v,p,4);
    return v;
}
static void attr_put(void *p,int32_t v) { memcpy(p,&v,4); }
int nvg_pthread_mutexattr_init(void *p){if(!p)return 22;attr_put(p,0);return 0;}
int nvg_pthread_mutexattr_destroy(void *p){if(!p||attr_get(p)<0||attr_get(p)>2)return 22;attr_put(p,-1);return 0;}
int nvg_pthread_mutexattr_settype(void *p,int v){if(!p||attr_get(p)<0||attr_get(p)>2||v<0||v>2)return 22;attr_put(p,v);return 0;}
int nvg_pthread_mutexattr_setprotocol(void *p,int v){
    if(!p||attr_get(p)<0||attr_get(p)>2||v<0||v>2)return 22;
    return v==0?0:95;
}
int nvg_pthread_mutexattr_gettype(const void *p,int *out){
    int k=attr_get(p);if(!out||k<0||k>2)return 22;*out=k;return 0;
}
int nvg_pthread_mutexattr_getprotocol(const void *p,int *out){
    int k=attr_get(p);if(!out||k<0||k>2)return 22;*out=0;return 0;
}
static int private_attr(const void *p,int max,int *out){
    int k=attr_get(p);if(!out||k<0||k>max)return 22;*out=0;return 0;
}
static int set_private(const void *p,int max,int value){
    int k=attr_get(p);if(k<0||k>max||value<0||value>1)return 22;
    return value?95:0;
}
int nvg_pthread_mutexattr_getpshared(const void *p,int *out){return private_attr(p,2,out);}
int nvg_pthread_mutexattr_setpshared(void *p,int value){return set_private(p,2,value);}
static struct entry *find(void *p) {
    for(unsigned i=0;i<table_hw;i++)if(table[i].guest==p)return &table[i];
    return NULL;
}
static int kind_static(void *p) {
    unsigned char expected[GUEST_SIZE]={0};
    int32_t k;memcpy(&k,(unsigned char*)p+KIND_OFFSET,4);
    if(k<0||k>2)return -1;
    memcpy(expected+KIND_OFFSET,&k,4);
    return memcmp(expected,p,GUEST_SIZE)==0?k:-1;
}
static int make(void *p,int kind,struct entry **out) {
    struct entry *e=NULL;
    TAKE(table,table_hw,e);
    if(!e)return 12;
    pthread_mutexattr_t a;int rc=pthread_mutexattr_init(&a);
    if(rc)return linux_error(rc);
    int type=kind==1?PTHREAD_MUTEX_RECURSIVE:PTHREAD_MUTEX_ERRORCHECK;
    /* Normal mutex valid-use semantics coincide; error checking rejects undefined misuse. */
    rc=pthread_mutexattr_settype(&a,type);
    if(!rc)rc=pthread_mutex_init(&e->native,&a);
    pthread_mutexattr_destroy(&a);
    if(rc)return linux_error(rc);
    e->guest=p;e->refs=0;e->held=0;*out=e;return 0;
}
int nvg_pthread_mutex_init(void *p,const void *attr) {
    if(!p)return 22;
    int k=attr?attr_get(attr):0;
    if(k<0||k>2)return 22;
    pthread_mutex_lock(&registry);
    struct entry *e=NULL;int rc=find(p)?16:make(p,k,&e);
    if(!rc){memset(p,0,GUEST_SIZE);attr_put((unsigned char*)p+KIND_OFFSET,k);}
    pthread_mutex_unlock(&registry);return rc;
}
static int acquire(void *p,struct entry **out,int lazy) {
    if(!p)return 22;
    pthread_mutex_lock(&registry);
    struct entry *e=find(p);int rc=0;
    if(!e){int k=lazy?kind_static(p):-1;rc=k<0?22:make(p,k,&e);}
    if(!rc){e->refs++;*out=e;}
    pthread_mutex_unlock(&registry);return rc;
}
static int operation(void *p,int op) {
    struct entry *e;int rc=acquire(p,&e,op!=2);
    if(rc)return rc;
    rc=op==0?pthread_mutex_lock(&e->native):op==1?pthread_mutex_trylock(&e->native):pthread_mutex_unlock(&e->native);
    pthread_mutex_lock(&registry);
    if(!rc){
        if(op==2){if(e->held)e->held--;}
        else e->held++;
    }
    e->refs--;
    pthread_mutex_unlock(&registry);
    return linux_error(rc);
}
int nvg_pthread_mutex_lock(void *p){return operation(p,0);}
int nvg_pthread_mutex_trylock(void *p){return operation(p,1);}
int nvg_pthread_mutex_unlock(void *p){return operation(p,2);}
int nvg_pthread_mutex_destroy(void *p) {
    if(!p)return 22;
    pthread_mutex_lock(&registry);
    struct entry *e=find(p);int rc=0;
    if(!e){if(kind_static(p)<0)rc=22;}
    else if(e->refs||e->held)rc=16;
    else {rc=linux_error(pthread_mutex_destroy(&e->native));if(!rc)e->guest=NULL;}
    if(!rc)attr_put((unsigned char*)p+KIND_OFFSET,-1);
    pthread_mutex_unlock(&registry);return rc;
}

/* Native cond/rw objects are never stored inside Linux objects. Registry refs
 * pin entries across blocking native calls. Valid POSIX ownership is required. */
#define COND_SIZE 48
#define RW_SIZE 56
struct cond_entry { void *guest; pthread_cond_t native; unsigned refs; int clock; };
struct rw_entry { void *guest; pthread_rwlock_t native; unsigned refs,held; };
static struct cond_entry conds[LIMIT];
static struct rw_entry rws[LIMIT];
static int zero_object(const void *p,size_t n) {
    const unsigned char *b=p;
    for(size_t i=0;i<n;i++)if(b[i])return 0;
    return 1;
}
int nvg_pthread_condattr_init(void *p){if(!p)return 22;attr_put(p,0);return 0;}
int nvg_pthread_condattr_destroy(void *p){if(!p||attr_get(p)<0||attr_get(p)>1)return 22;attr_put(p,-1);return 0;}
int nvg_pthread_condattr_setclock(void *p,int v){
    if(!p||attr_get(p)<0||attr_get(p)>1||v<0||v>1)return 22;
    attr_put(p,v);return 0;
}
int nvg_pthread_condattr_getclock(const void *p,int *out){
    int k=attr_get(p);if(!out||k<0||k>1)return 22;*out=k;return 0;
}
int nvg_pthread_condattr_getpshared(const void *p,int *out){return private_attr(p,1,out);}
int nvg_pthread_condattr_setpshared(void *p,int value){return set_private(p,1,value);}
static struct cond_entry *cond_find(void *p){
    for(unsigned i=0;i<conds_hw;i++)if(conds[i].guest==p)return &conds[i];
    return NULL;
}
static int cond_make(void *p,int clk,struct cond_entry **out){
    struct cond_entry *e=NULL;
    TAKE(conds,conds_hw,e);
    if(!e)return 12;
    pthread_condattr_t a;
    int rc=pthread_condattr_init(&a);if(rc)return linux_error(rc);
#ifndef __APPLE__
    rc=pthread_condattr_setclock(&a,clk?CLOCK_MONOTONIC:CLOCK_REALTIME);
#endif
    if(!rc)rc=pthread_cond_init(&e->native,&a);
    pthread_condattr_destroy(&a);
    if(rc)return linux_error(rc);
    e->guest=p;e->refs=0;e->clock=clk;*out=e;return 0;
}
int nvg_pthread_cond_init(void *p,const void *attr){
    if(!p)return 22;
    int clk=attr?attr_get(attr):0;if(clk<0||clk>1)return 22;
    pthread_mutex_lock(&registry);
    struct cond_entry *e=NULL;
    int rc=cond_find(p)?16:cond_make(p,clk,&e);
    if(!rc)memset(p,0,COND_SIZE);
    pthread_mutex_unlock(&registry);return rc;
}
static int cond_acquire(void *p,struct cond_entry **out){
    if(!p)return 22;
    pthread_mutex_lock(&registry);
    struct cond_entry *e=cond_find(p);
    int rc=e?0:zero_object(p,COND_SIZE)?cond_make(p,0,&e):22;
    if(!rc){e->refs++;*out=e;}
    pthread_mutex_unlock(&registry);return rc;
}
static void cond_release(struct cond_entry *e){
    pthread_mutex_lock(&registry);e->refs--;pthread_mutex_unlock(&registry);
}
int nvg_pthread_cond_destroy(void *p){
    if(!p)return 22;
    pthread_mutex_lock(&registry);
    struct cond_entry *e=cond_find(p);int rc=0;
    if(!e){if(!zero_object(p,COND_SIZE))rc=22;}
    else if(e->refs)rc=16;
    else {rc=linux_error(pthread_cond_destroy(&e->native));if(!rc)e->guest=NULL;}
    if(!rc)memset(p,0xff,COND_SIZE);
    pthread_mutex_unlock(&registry);return rc;
}
static int cond_notify(void *p,int all){
    struct cond_entry *e;int rc=cond_acquire(p,&e);if(rc)return rc;
    rc=all?pthread_cond_broadcast(&e->native):pthread_cond_signal(&e->native);
    cond_release(e);return linux_error(rc);
}
int nvg_pthread_cond_signal(void *p){return cond_notify(p,0);}
int nvg_pthread_cond_broadcast(void *p){return cond_notify(p,1);}
static int cond_wait(void *p,void *mutex,const int64_t *deadline,int timed){
    struct timespec ts={0,0};
    if(timed){
        if(!deadline)return 22;
        int64_t v[2];memcpy(v,deadline,sizeof(v));
        if(v[1]<0||v[1]>=1000000000)return 22;
        ts.tv_sec=(time_t)v[0];ts.tv_nsec=(long)v[1];
        if((int64_t)ts.tv_sec!=v[0])return 22;
    }
    struct cond_entry *e;int rc=cond_acquire(p,&e);if(rc)return rc;
    struct entry *m;rc=acquire(mutex,&m,0);
    if(rc){cond_release(e);return rc;}
    /* Keep logical ownership and the mutex registry reference throughout the
     * native atomic unlock/wait/relock. Cancellation is not supported. */
    if(!timed)rc=pthread_cond_wait(&e->native,&m->native);
    else {
#ifdef __APPLE__
        if(e->clock){
            struct timespec now,delta={0,0};
            if(clock_gettime(CLOCK_MONOTONIC,&now))rc=errno;
            else {
                if(ts.tv_sec>now.tv_sec||(ts.tv_sec==now.tv_sec&&ts.tv_nsec>now.tv_nsec)){
                    delta.tv_sec=ts.tv_sec-now.tv_sec;delta.tv_nsec=ts.tv_nsec-now.tv_nsec;
                    if(delta.tv_nsec<0){delta.tv_sec--;delta.tv_nsec+=1000000000;}
                }
                rc=pthread_cond_timedwait_relative_np(&e->native,&m->native,&delta);
            }
        } else
#endif
        rc=pthread_cond_timedwait(&e->native,&m->native,&ts);
    }
    pthread_mutex_lock(&registry);m->refs--;e->refs--;pthread_mutex_unlock(&registry);
    return linux_error(rc);
}
int nvg_pthread_cond_wait(void *p,void *mutex){return cond_wait(p,mutex,NULL,0);}
int nvg_pthread_cond_timedwait(void *p,void *mutex,const int64_t *deadline){return cond_wait(p,mutex,deadline,1);}

static struct rw_entry *rw_find(void *p){
    for(unsigned i=0;i<rws_hw;i++)if(rws[i].guest==p)return &rws[i];
    return NULL;
}
static int rw_make(void *p,struct rw_entry **out){
    struct rw_entry *e=NULL;
    TAKE(rws,rws_hw,e);
    if(!e)return 12;
    int rc=pthread_rwlock_init(&e->native,NULL);if(rc)return linux_error(rc);
    e->guest=p;e->refs=0;e->held=0;*out=e;return 0;
}
int nvg_pthread_rwlock_init(void *p,const void *attr){
    if(!p)return 22;
    if(attr){   /* only glibc's default private attribute (8 zero bytes, pthread_rwlockattr_init) */
        static const unsigned char zero[8];if(memcmp(attr,zero,8))return 95;
    }
    pthread_mutex_lock(&registry);
    struct rw_entry *e=NULL;int rc=rw_find(p)?16:rw_make(p,&e);
    if(!rc)memset(p,0,RW_SIZE);
    pthread_mutex_unlock(&registry);return rc;
}
static int rw_op(void *p,int op){
    if(!p)return 22;
    pthread_mutex_lock(&registry);
    struct rw_entry *e=rw_find(p);
    int rc=e?0:(op!=2&&zero_object(p,RW_SIZE))?rw_make(p,&e):22;
    if(!rc&&op==2&&!e->held)rc=1;
    if(!rc)e->refs++;
    pthread_mutex_unlock(&registry);
    if(rc)return rc;
    rc=op==0?pthread_rwlock_rdlock(&e->native):op==1?pthread_rwlock_wrlock(&e->native):op==3?pthread_rwlock_tryrdlock(&e->native):op==4?pthread_rwlock_trywrlock(&e->native):pthread_rwlock_unlock(&e->native);
    pthread_mutex_lock(&registry);
    if(!rc){if(op==2)e->held--;else e->held++;}
    e->refs--;pthread_mutex_unlock(&registry);return linux_error(rc);
}
int nvg_pthread_rwlock_rdlock(void *p){return rw_op(p,0);}
int nvg_pthread_rwlock_wrlock(void *p){return rw_op(p,1);}
int nvg_pthread_rwlock_unlock(void *p){return rw_op(p,2);}
int nvg_pthread_rwlock_tryrdlock(void *p){return rw_op(p,3);}
int nvg_pthread_rwlock_trywrlock(void *p){return rw_op(p,4);}
/* pthread_rwlock_timedrdlock / timedwrlock (the CUDA runtime): Darwin has neither, so the lock is tried until the
 * absolute CLOCK_REALTIME deadline passes (ETIMEDOUT, 110), 200 us apart. Same deadline checks as glibc. */
static int rw_timed(void *p,const int64_t *deadline,int op){
    if(!p)return 22;
    for(;;){
        int rc=rw_op(p,op);
        if(rc!=16)return rc;
        if(!deadline||deadline[1]<0||deadline[1]>=1000000000)return 22;
        struct timespec now;if(clock_gettime(CLOCK_REALTIME,&now))return 22;
        if(now.tv_sec>deadline[0]||(now.tv_sec==deadline[0]&&now.tv_nsec>=deadline[1]))return 110;
        struct timespec nap={0,200000};nanosleep(&nap,NULL);
    }
}
int nvg_pthread_rwlock_timedrdlock(void *p,const int64_t *deadline){return rw_timed(p,deadline,3);}
int nvg_pthread_rwlock_timedwrlock(void *p,const int64_t *deadline){return rw_timed(p,deadline,4);}
int nvg_pthread_rwlock_destroy(void *p){
    if(!p)return 22;
    pthread_mutex_lock(&registry);
    struct rw_entry *e=rw_find(p);int rc=0;
    if(!e){if(!zero_object(p,RW_SIZE))rc=22;}
    else if(e->held||e->refs)rc=16;
    else {rc=linux_error(pthread_rwlock_destroy(&e->native));if(!rc)e->guest=NULL;}
    if(!rc)memset(p,0xff,RW_SIZE);
    pthread_mutex_unlock(&registry);return rc;
}
