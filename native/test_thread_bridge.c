#include "thread_bridge.h"
#include <pthread.h>
#include <assert.h>
#include <stdio.h>
#include <stdint.h>
#include <stdatomic.h>
static int32_t once=0;
static int count;
static uint32_t key;
static atomic_int destructors;
static void init(void){count=42;}
static void destroy(void *p){assert(p);atomic_fetch_add(&destructors,1);}
static void *worker(void *p){
    assert(!nvg_pthread_once(&once,init));assert(count==42);
    assert(nvg_pthread_getspecific(key)==NULL);
    assert(!nvg_pthread_setspecific(key,p));assert(nvg_pthread_getspecific(key)==p);
    assert(nvg_pthread_self()!=0);return p;
}
static pthread_mutex_t lock=PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cv=PTHREAD_COND_INITIALIZER;
static int detached_done;
static void *detached(void *p){
    (void)p;
    pthread_mutex_lock(&lock);detached_done=1;pthread_cond_signal(&cv);pthread_mutex_unlock(&lock);
    return NULL;
}
int main(void){
    struct {uint64_t a;unsigned char attr[56];uint64_t b;} g={.a=1,.b=2};
    assert(!nvg_pthread_attr_init(g.attr));
    assert(nvg_pthread_attr_setstacksize(g.attr,1)==22);
    assert(!nvg_pthread_attr_setstacksize(g.attr,2*1024*1024));
    assert(!nvg_pthread_key_create(&key,destroy));
    int values[8]={0};uint64_t ids[8];
    for(int i=0;i<8;i++)assert(!nvg_pthread_create(&ids[i],g.attr,worker,&values[i]));
    for(int i=0;i<8;i++){void *out=NULL;assert(!nvg_pthread_join(ids[i],&out));assert(out==&values[i]);}
    assert(count==42&&once==2&&atomic_load(&destructors)==8);
    assert(!nvg_pthread_key_delete(key));
    assert(!nvg_pthread_attr_destroy(g.attr));
    assert(nvg_pthread_attr_setstacksize(g.attr,2*1024*1024)==22);
    assert(g.a==1&&g.b==2);
    uint64_t id;pthread_mutex_lock(&lock);
    assert(!nvg_pthread_create(&id,NULL,detached,NULL));assert(!nvg_pthread_detach(id));
    while(!detached_done)pthread_cond_wait(&cv,&lock);
    pthread_mutex_unlock(&lock);
    puts("PTHREAD_THREAD_FIXTURE PASS: creation, join, detach, once, TLS keys, stack attributes");
}
