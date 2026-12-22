#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#else
#define _POSIX_C_SOURCE 200809L
#endif
#include "../pthread_bridge.h"
#include <pthread.h>
#include <stdint.h>
#include <assert.h>
#include <stdio.h>
#include <time.h>
#include <string.h>
struct guard {uint64_t a;unsigned char m[40],c[48],rw[56];uint64_t b;};
static struct guard g={.a=0x1234,.b=0xabcd};
static int ready,done;
static void *waiter(void *arg){
    (void)arg;
    assert(!nvg_pthread_mutex_lock(g.m));
    ready=1;
    assert(!nvg_pthread_cond_broadcast(g.c));
    while(!done)assert(!nvg_pthread_cond_wait(g.c,g.m));
    assert(!nvg_pthread_mutex_unlock(g.m));
    return NULL;
}
static unsigned counter;
static void *writer(void *arg){
    (void)arg;
    for(int i=0;i<10000;i++){
        assert(!nvg_pthread_rwlock_wrlock(g.rw));counter++;
        assert(!nvg_pthread_rwlock_unlock(g.rw));
    }
    return NULL;
}
static void *reader(void *arg){
    (void)arg;unsigned last=0;
    for(int i=0;i<10000;i++){
        assert(!nvg_pthread_rwlock_rdlock(g.rw));assert(counter>=last);last=counter;
        assert(!nvg_pthread_rwlock_unlock(g.rw));
    }
    return NULL;
}
int main(void){
    pthread_t t;
    assert(!nvg_pthread_mutex_lock(g.m));
    assert(!pthread_create(&t,NULL,waiter,NULL));
    while(!ready)assert(!nvg_pthread_cond_wait(g.c,g.m));
    assert(nvg_pthread_cond_destroy(g.c)==16);
    assert(nvg_pthread_mutex_destroy(g.m)==16);
    done=1;assert(!nvg_pthread_cond_signal(g.c));
    assert(!nvg_pthread_mutex_unlock(g.m));assert(!pthread_join(t,NULL));
    assert(!nvg_pthread_cond_destroy(g.c));
    assert(nvg_pthread_cond_signal(g.c)==22);
    for(int clk=0;clk<=1;clk++){
        unsigned char attr[4];assert(!nvg_pthread_condattr_init(attr));
        assert(nvg_pthread_condattr_setclock(attr,2)==22);
        assert(!nvg_pthread_condattr_setclock(attr,clk));
        assert(!nvg_pthread_cond_init(g.c,attr));assert(!nvg_pthread_condattr_destroy(attr));
        struct timespec now;assert(!clock_gettime(clk?CLOCK_MONOTONIC:CLOCK_REALTIME,&now));
        int64_t deadline[]={now.tv_sec,now.tv_nsec+20000000};
        if(deadline[1]>=1000000000){deadline[0]++;deadline[1]-=1000000000;}
        assert(!nvg_pthread_mutex_lock(g.m));
        assert(nvg_pthread_cond_timedwait(g.c,g.m,deadline)==110);
        assert(!nvg_pthread_mutex_unlock(g.m));assert(!nvg_pthread_cond_destroy(g.c));
    }
    assert(!nvg_pthread_mutex_destroy(g.m));
    pthread_t threads[4];
    for(int i=0;i<4;i++)assert(!pthread_create(&threads[i],NULL,i<2?writer:reader,NULL));
    for(int i=0;i<4;i++)assert(!pthread_join(threads[i],NULL));
    assert(counter==20000);
    assert(!nvg_pthread_rwlock_rdlock(g.rw));assert(nvg_pthread_rwlock_destroy(g.rw)==16);
    assert(!nvg_pthread_rwlock_unlock(g.rw));assert(!nvg_pthread_rwlock_destroy(g.rw));
    assert(nvg_pthread_rwlock_rdlock(g.rw)==22);
    assert(!nvg_pthread_rwlock_init(g.rw,NULL));assert(!nvg_pthread_rwlock_destroy(g.rw));
    assert(g.a==0x1234&&g.b==0xabcd);
    puts("PTHREAD_COND_RW_FIXTURE PASS: atomic wait, signal, realtime/monotonic timeout, concurrent read/write, lifetime");
}
