#include "pthread_bridge.h"
#include <pthread.h>
#include <stdint.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>
struct guarded { uint64_t before; unsigned char mutex[40]; uint64_t after; };
static struct guarded g={0x12345678,{0},0xabcdef};
static unsigned counter;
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
    puts("PTHREAD_MUTEX_FIXTURE PASS: contention, recursive/errorcheck, lifetime, guest bounds");
}
