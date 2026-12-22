#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#else
#define _GNU_SOURCE 1
#endif
#include "../thread_bridge.h"
#include <pthread.h>
#include <assert.h>
#include <stdio.h>
#include <stdint.h>
#include <stdatomic.h>
#include <errno.h>
#include <string.h>
#include <sched.h>
static int32_t once=0;
static int count;
static uint32_t key;
static atomic_int destructors;
static uint64_t main_id;
static int exit_value;
static int32_t retry_once;
static void abandoned_init(void){nvg_worker_pthread_exit(&exit_value);}
static void *exit_worker(void *p){
    assert(!nvg_pthread_setspecific(key,p));
    nvg_worker_pthread_exit(p);
}
static void *abandon_worker(void *p){
    (void)p; (void)nvg_pthread_once(&retry_once,abandoned_init);
    assert(0);return NULL;
}
static int retry_count;
static void retry_init(void){retry_count++;}
static void init(void){count=42;}
static void destroy(void *p){assert(p);atomic_fetch_add(&destructors,1);}
static void *worker(void *p){
    assert(!nvg_pthread_once(&once,init));assert(count==42);
    assert(nvg_pthread_getspecific(key)==NULL);
    assert(!nvg_pthread_setspecific(key,p));assert(nvg_pthread_getspecific(key)==p);
    uint64_t me=nvg_pthread_self();assert(me&&nvg_pthread_equal(me,me)&&!nvg_pthread_equal(me,main_id));return p;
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
    main_id=nvg_pthread_self();assert(nvg_pthread_equal(main_id,nvg_pthread_self()));
    struct {uint64_t a;unsigned char attr[56];uint64_t b;} g={.a=1,.b=2};
    assert(!nvg_pthread_attr_init(g.attr));
    assert(nvg_pthread_attr_setstacksize(g.attr,1)==22);
    assert(!nvg_pthread_attr_setstacksize(g.attr,2*1024*1024));
    size_t stack=0;int state=-1;
    assert(!nvg_pthread_attr_getstacksize(g.attr,&stack)&&stack==2*1024*1024);
    assert(!nvg_pthread_attr_getdetachstate(g.attr,&state)&&state==0);
    assert(nvg_pthread_attr_setdetachstate(g.attr,2)==22);
    assert(!nvg_pthread_key_create(&key,destroy));
    int values[8]={0};uint64_t ids[8];
    for(int i=0;i<8;i++)assert(!nvg_pthread_create(&ids[i],g.attr,worker,&values[i]));
    for(int i=0;i<8;i++){void *out=NULL;assert(!nvg_pthread_join(ids[i],&out));assert(out==&values[i]);}
    assert(count==42&&once==2&&atomic_load(&destructors)==8);
    uint64_t exit_id;void *result=NULL;
    assert(!nvg_pthread_create(&exit_id,g.attr,exit_worker,&exit_value));
    assert(!nvg_pthread_join(exit_id,&result)&&result==&exit_value);
    assert(atomic_load(&destructors)==9);
    assert(!nvg_pthread_create(&exit_id,g.attr,abandon_worker,NULL));
    result=NULL;assert(!nvg_pthread_join(exit_id,&result)&&result==&exit_value);
    assert(retry_once==0);
    assert(!nvg_pthread_once(&retry_once,retry_init)&&retry_once==2&&retry_count==1);
    puts("WORKER_PTHREAD_EXIT_FIXTURE PASS: join value, TLS destructor, abandoned once retry");
    assert(!nvg_pthread_key_delete(key));
    assert(!nvg_pthread_attr_destroy(g.attr));
    assert(nvg_pthread_attr_setstacksize(g.attr,2*1024*1024)==22);
    assert(g.a==1&&g.b==2);
    uint64_t id;pthread_mutex_lock(&lock);
    assert(!nvg_pthread_create(&id,NULL,detached,NULL));assert(!nvg_pthread_detach(id));
    while(!detached_done)pthread_cond_wait(&cv,&lock);
    pthread_mutex_unlock(&lock);
    assert(!nvg_pthread_attr_init(g.attr));
    assert(!nvg_pthread_attr_setdetachstate(g.attr,1));
    assert(!nvg_pthread_attr_getdetachstate(g.attr,&state)&&state==1);
    pthread_mutex_lock(&lock);detached_done=0;
    assert(!nvg_pthread_create(&id,g.attr,detached,NULL));
    while(!detached_done)pthread_cond_wait(&cv,&lock);
    pthread_mutex_unlock(&lock);
    assert(!nvg_pthread_attr_destroy(g.attr)&&g.a==1&&g.b==2);
    char name[64]={0};
    errno=EBUSY;
    assert(!nvg_worker_pthread_setname_np(main_id,"nvg-thread"));
    assert(errno==EBUSY&&!pthread_getname_np(pthread_self(),name,sizeof(name))&&!strcmp(name,"nvg-thread"));
    assert(nvg_worker_pthread_setname_np(main_id,"1234567890123456")==34);
    assert(nvg_worker_pthread_setname_np(0,"nvg")==3);
    int32_t clock=12345;
    assert(nvg_worker_pthread_getcpuclockid(main_id,&clock)==95&&clock==12345);
    assert(nvg_worker_pthread_getcpuclockid(main_id,NULL)==22);
    unsigned long empty=0,mask=1;
    assert(nvg_worker_pthread_setaffinity_np(main_id,sizeof(empty),&empty)==22);
    assert(nvg_worker_pthread_setaffinity_np(main_id,0,&mask)==22);
#ifdef __APPLE__
    assert(nvg_worker_pthread_setaffinity_np(main_id,sizeof(mask),&mask)==95);
#else
    cpu_set_t native_mask;
    assert(!pthread_getaffinity_np(pthread_self(),sizeof(native_mask),&native_mask));
    assert(!nvg_worker_pthread_setaffinity_np(main_id,sizeof(native_mask),&native_mask));
#endif
    puts("WORKER_PTHREAD_PLATFORM_FIXTURE PASS: native self name, clock refusal and CPU mask policy");
    puts("PTHREAD_DYNAMIC_THREAD_FIXTURE PASS: equal tokens, attribute getters and detached creation");
    puts("PTHREAD_THREAD_FIXTURE PASS: creation, join, detach, once, TLS keys, stack attributes");
}
