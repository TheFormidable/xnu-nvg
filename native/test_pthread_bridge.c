#include "pthread_bridge.h"
#include <pthread.h>
#include <stdint.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
struct guarded { uint64_t before; unsigned char mutex[40]; uint64_t after; };
static struct guarded g={0x12345678,{0},0xabcdef};
static unsigned counter;
static _Alignas(8) unsigned char rw[56];
static void *try_worker(void *arg){
    (void)arg;assert(nvg_pthread_rwlock_tryrdlock(rw)==16);assert(nvg_pthread_rwlock_trywrlock(rw)==16);
    {struct timespec n;clock_gettime(CLOCK_REALTIME,&n);int64_t d[2]={n.tv_sec,n.tv_nsec+2000000};if(d[1]>=1000000000){d[0]++;d[1]-=1000000000;}
     assert(nvg_pthread_rwlock_timedrdlock(rw,d)==110);assert(nvg_pthread_rwlock_timedwrlock(rw,d)==110);d[1]=-1;assert(nvg_pthread_rwlock_timedwrlock(rw,d)==22);}return NULL;
}
static void *worker(void *p) {
    (void)p;
    for(unsigned i=0;i<20000;i++){
        assert(!nvg_pthread_mutex_lock(g.mutex));
        counter++;
        assert(!nvg_pthread_mutex_unlock(g.mutex));
    }
    return NULL;
}
int main(void) {
    pthread_t t[4];
    for(int i=0;i<4;i++)assert(!pthread_create(&t[i],NULL,worker,NULL));
    for(int i=0;i<4;i++)assert(!pthread_join(t[i],NULL));
    assert(counter==80000);
    assert(g.before==0x12345678&&g.after==0xabcdef);
    assert(!nvg_pthread_mutex_lock(g.mutex));
    assert(nvg_pthread_mutex_trylock(g.mutex)==16);
    assert(nvg_pthread_mutex_destroy(g.mutex)==16);
    assert(!nvg_pthread_mutex_unlock(g.mutex));
    assert(!nvg_pthread_mutex_destroy(g.mutex));
    assert(nvg_pthread_mutex_lock(g.mutex)==22);
    unsigned char attr[4];assert(!nvg_pthread_mutexattr_init(attr));
    assert(nvg_pthread_mutexattr_setprotocol(attr,1)==95);
    assert(!nvg_pthread_mutexattr_setprotocol(attr,0));
    assert(!nvg_pthread_mutexattr_settype(attr,1));
    assert(!nvg_pthread_mutex_init(g.mutex,attr));
    assert(!nvg_pthread_mutex_lock(g.mutex));assert(!nvg_pthread_mutex_lock(g.mutex));
    assert(!nvg_pthread_mutex_unlock(g.mutex));assert(nvg_pthread_mutex_destroy(g.mutex)==16);
    assert(!nvg_pthread_mutex_unlock(g.mutex));assert(!nvg_pthread_mutex_destroy(g.mutex));
    assert(!nvg_pthread_mutexattr_settype(attr,2));
    assert(!nvg_pthread_mutex_init(g.mutex,attr));
    assert(!nvg_pthread_mutex_lock(g.mutex));assert(nvg_pthread_mutex_lock(g.mutex)==35);
    assert(!nvg_pthread_mutex_unlock(g.mutex));assert(nvg_pthread_mutex_unlock(g.mutex)==1);
    assert(!nvg_pthread_mutex_destroy(g.mutex));
    assert(!nvg_pthread_mutexattr_destroy(attr));
    assert(nvg_pthread_mutexattr_settype(attr,0)==22);
    assert(g.before==0x12345678&&g.after==0xabcdef);
    int value=-1;
    assert(!nvg_pthread_mutexattr_init(attr));
    assert(!nvg_pthread_mutexattr_gettype(attr,&value)&&value==0);
    assert(!nvg_pthread_mutexattr_settype(attr,1)&&!nvg_pthread_mutexattr_gettype(attr,&value)&&value==1);
    assert(!nvg_pthread_mutexattr_getprotocol(attr,&value)&&value==0);
    assert(!nvg_pthread_mutexattr_getpshared(attr,&value)&&value==0);
    assert(nvg_pthread_mutexattr_setpshared(attr,1)==95&&!nvg_pthread_mutexattr_setpshared(attr,0));
    assert(!nvg_pthread_mutexattr_destroy(attr));
    assert(!nvg_pthread_condattr_init(attr)&&!nvg_pthread_condattr_setclock(attr,1));
    assert(!nvg_pthread_condattr_getclock(attr,&value)&&value==1);
    assert(!nvg_pthread_condattr_getpshared(attr,&value)&&value==0);
    assert(nvg_pthread_condattr_setpshared(attr,1)==95&&!nvg_pthread_condattr_setpshared(attr,0));
    assert(!nvg_pthread_condattr_destroy(attr));
    assert(!nvg_pthread_rwlock_trywrlock(rw));
    pthread_t trial;assert(!pthread_create(&trial,NULL,try_worker,NULL)&&!pthread_join(trial,NULL));
    assert(!nvg_pthread_rwlock_unlock(rw));
    assert(!nvg_pthread_rwlock_tryrdlock(rw)&&!nvg_pthread_rwlock_unlock(rw));
    assert(!nvg_pthread_rwlock_destroy(rw));
    puts("PTHREAD_DYNAMIC_SYNC_FIXTURE PASS: getters, private-only attributes and try locks");
    puts("PTHREAD_MUTEX_FIXTURE PASS: contention, recursive/errorcheck, lifetime, guest bounds");
}
