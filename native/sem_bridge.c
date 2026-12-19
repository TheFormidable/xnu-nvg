/* Process-private Linux x86-64 semaphore adapter.
 * Not async-signal-safe; no shared-memory/futex or named semaphore support. */
#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#else
#define _POSIX_C_SOURCE 200809L
#endif
#include "sem_bridge.h"
#include <pthread.h>
#include <errno.h>
#include <limits.h>
#include <string.h>
#include <time.h>
#include <stdint.h>
#define LIMIT 65536   /* Linux sets no number of semaphores */
#define GUEST_SIZE 32
#define BUCKETS 65536
int *nvg_errno_location(void);
/* found by the guest address's hash (chains of indices + 1), free entries on a list: no scan of the table (PA1) */
struct entry {void *guest;pthread_cond_t cond;unsigned count,waiters;uint32_t next;};
static struct entry entries[LIMIT];
static unsigned entries_hw;
static uint32_t heads[BUCKETS],free_head;
static pthread_mutex_t lock=PTHREAD_MUTEX_INITIALIZER;
static unsigned bucket_of(const void *p){
    uint64_t x=(uint64_t)(uintptr_t)p>>3;x^=x>>29;x*=0xbf58476d1ce4e5b9ull;x^=x>>32;
    return (unsigned)(x&(BUCKETS-1));
}
static uint32_t index_of(const struct entry *e){return (uint32_t)(e-entries);}
static void unlink_entry(struct entry *e){
    uint32_t want=index_of(e)+1;
    for(uint32_t *at=&heads[bucket_of(e->guest)];*at;at=&entries[*at-1].next)if(*at==want){*at=e->next;break;}
    e->guest=NULL;e->next=free_head;free_head=want;
}
static int fail(int e){*nvg_errno_location()=e;return -1;}
static int err(int e){
    switch(e){case EINVAL:return 22;case EBUSY:return 16;case EAGAIN:return 11;
        case ENOMEM:return 12;case EINTR:return 4;case ETIMEDOUT:return 110;
        case EPERM:return 1;case ENOTSUP:return 95;default:return 5;}
}
static struct entry *find(void *p){
    if(p)for(uint32_t i=heads[bucket_of(p)];i;i=entries[i-1].next)if(entries[i-1].guest==p)return &entries[i-1];
    return NULL;
}
int nvg_sem_init(void *p,int shared,unsigned value){
    if(!p||value>INT_MAX)return fail(22);
    if(shared)return fail(95);
    pthread_mutex_lock(&lock);
    int rc=0;struct entry *e=NULL;
    if(find(p))rc=16;
    else{
        if(free_head){e=&entries[free_head-1];free_head=e->next;}
        else if(entries_hw<LIMIT)e=&entries[entries_hw++];
        if(!e)rc=12;
        else{
            int v=pthread_cond_init(&e->cond,NULL);rc=v?err(v):0;
            if(rc){e->guest=NULL;e->next=free_head;free_head=index_of(e)+1;}
            else{
                const unsigned b=bucket_of(p);
                e->guest=p;e->count=value;e->waiters=0;e->next=heads[b];heads[b]=index_of(e)+1;
                /* Guest bytes are opaque, not a glibc futex representation. */
                memset(p,0,GUEST_SIZE);
            }
        }
    }
    pthread_mutex_unlock(&lock);return rc?fail(rc):0;
}
int nvg_sem_destroy(void *p){
    pthread_mutex_lock(&lock);struct entry *e=find(p);int rc=0;
    if(!e)rc=22;
    else if(e->waiters)rc=16;
    else{
        int v=pthread_cond_destroy(&e->cond);
        if(v)rc=err(v);
        else{unlink_entry(e);e->count=0;memset(p,0,GUEST_SIZE);}
    }
    pthread_mutex_unlock(&lock);return rc?fail(rc):0;
}
int nvg_sem_post(void *p){
    pthread_mutex_lock(&lock);struct entry *e=find(p);int rc=0;
    if(!e)rc=22;
    else if(e->count==INT_MAX)rc=75;
    else{
        e->count++;
        if(e->waiters){int v=pthread_cond_signal(&e->cond);if(v){e->count--;rc=err(v);}}
    }
    pthread_mutex_unlock(&lock);return rc?fail(rc):0;
}
int nvg_sem_getvalue(void *p,int *out){
    if(!out)return fail(22);
    pthread_mutex_lock(&lock);struct entry *e=find(p);
    if(e)*out=(int)e->count;
    pthread_mutex_unlock(&lock);return e?0:fail(22);
}
int nvg_sem_waiters(void *p){
    pthread_mutex_lock(&lock);struct entry *e=find(p);int n=e?(int)e->waiters:-1;
    pthread_mutex_unlock(&lock);return n;
}
/* Deferred cancellation reacquires the condition mutex before cleanup.
 * If a canceled waiter consumed a wakeup, notify another eligible waiter. */
static void canceled(void *p){
    struct entry *e=p;
    e->waiters--;
    if(e->count&&e->waiters)pthread_cond_signal(&e->cond);
    pthread_mutex_unlock(&lock);
}
static int block_on(struct entry *e,int mode,const struct timespec *deadline);
static int wait_common(void *p,int mode,const struct nvg_sem_timespec *deadline){
    if(mode!=1)pthread_testcancel();
    pthread_mutex_lock(&lock);struct entry *e=find(p);
    if(!e){pthread_mutex_unlock(&lock);return fail(22);}
    if(e->count){e->count--;pthread_mutex_unlock(&lock);return 0;}
    if(mode==1){pthread_mutex_unlock(&lock);return fail(11);}
    struct timespec native={0};
    if(mode==2){
        if(!deadline||deadline->nsec<0||deadline->nsec>=1000000000){
            pthread_mutex_unlock(&lock);return fail(22);
        }
        if(deadline->sec<0){pthread_mutex_unlock(&lock);return fail(110);}
        native.tv_sec=(time_t)deadline->sec;native.tv_nsec=(long)deadline->nsec;
    }
    return block_on(e,mode,&native);
}
/* the blocking part, apart from wait_common: pthread_cleanup_push may be a setjmp, and keeping the caller's
 * arguments out of this frame keeps them out of -Wclobbered's reach */
static int block_on(struct entry *e,int mode,const struct timespec *deadline){
    struct timespec native=*deadline;
    volatile int rc=0;
    e->waiters++;
    pthread_cleanup_push(canceled,e);
    while(!e->count){
        int v=mode==2?pthread_cond_timedwait(&e->cond,&lock,&native):pthread_cond_wait(&e->cond,&lock);
        if(v){rc=err(v);break;}
    }
    if(!rc)e->count--;
    e->waiters--;
    if(e->count&&e->waiters)pthread_cond_signal(&e->cond);
    pthread_cleanup_pop(0);
    pthread_mutex_unlock(&lock);return rc?fail(rc):0;
}
int nvg_sem_wait(void *p){return wait_common(p,0,NULL);}
int nvg_sem_trywait(void *p){return wait_common(p,1,NULL);}
int nvg_sem_timedwait(void *p,const struct nvg_sem_timespec *t){return wait_common(p,2,t);}
