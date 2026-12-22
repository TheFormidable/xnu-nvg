#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#else
#define _POSIX_C_SOURCE 200809L
#endif
#include "../sem_bridge.h"
#include <pthread.h>
#include <assert.h>
#include <stdio.h>
#include <limits.h>
#include <time.h>
#include <string.h>
#include <stdint.h>
int *nvg_errno_location(void);
struct guarded {uint64_t before;_Alignas(8) unsigned char sem[32];uint64_t after;};
static struct guarded g={.before=123,.after=456};
static void *waiter(void *p){assert(!nvg_sem_wait(p));return NULL;}
static void await_waiters(int n){
    struct timespec nap={0,1000000};
    for(int i=0;i<5000;i++){
        if(nvg_sem_waiters(g.sem)==n)return;
        nanosleep(&nap,NULL);
    }
    assert(!"waiters did not enter");
}
int main(void){
    int *e=nvg_errno_location(),count=-1;
    memset(g.sem,0xa5,sizeof(g.sem));
    assert(nvg_sem_init(g.sem,1,0)==-1&&*e==95);
    assert(nvg_sem_init(g.sem,0,UINT_MAX)==-1&&*e==22);
    assert(!nvg_sem_init(g.sem,0,2)&&g.before==123&&g.after==456);
    assert(nvg_sem_init(g.sem,0,0)==-1&&*e==16);
    *e=77;assert(!nvg_sem_getvalue(g.sem,&count)&&count==2&&*e==77);
    assert(!nvg_sem_trywait(g.sem)&&!nvg_sem_wait(g.sem));
    assert(nvg_sem_trywait(g.sem)==-1&&*e==11);
    struct nvg_sem_timespec invalid={0,1000000000},past={0,0};
    assert(nvg_sem_timedwait(g.sem,&invalid)==-1&&*e==22);
    assert(nvg_sem_timedwait(g.sem,&past)==-1&&*e==110);
    pthread_t th[4];
    for(int i=0;i<4;i++)assert(!pthread_create(&th[i],NULL,waiter,g.sem));
    await_waiters(4);
    assert(nvg_sem_destroy(g.sem)==-1&&*e==16);
    assert(!nvg_sem_getvalue(g.sem,&count)&&count==0);
    for(int i=0;i<4;i++)assert(!nvg_sem_post(g.sem));
    for(int i=0;i<4;i++)assert(!pthread_join(th[i],NULL));
    assert(!nvg_sem_getvalue(g.sem,&count)&&count==0);
    assert(!pthread_create(&th[0],NULL,waiter,g.sem));
    await_waiters(1);
    assert(!pthread_cancel(th[0]));
    void *result=NULL;assert(!pthread_join(th[0],&result)&&result==PTHREAD_CANCELED);
    assert(nvg_sem_waiters(g.sem)==0);
    assert(!nvg_sem_post(g.sem)&&!nvg_sem_timedwait(g.sem,&invalid));
    assert(!nvg_sem_destroy(g.sem));
    assert(nvg_sem_post(g.sem)==-1&&*e==22);
    assert(!nvg_sem_init(g.sem,0,INT_MAX));
    assert(nvg_sem_post(g.sem)==-1&&*e==75);
    assert(!nvg_sem_trywait(g.sem)&&!nvg_sem_post(g.sem));
    assert(!nvg_sem_destroy(g.sem)&&g.before==123&&g.after==456);
    {   /* free entries are reused (more cycles than the table holds) and many live ones are each found */
        static _Alignas(8) unsigned char many[2048][32];
        for(unsigned i=0;i<3*65536;i++){assert(!nvg_sem_init(many[0],0,1));assert(!nvg_sem_trywait(many[0]));assert(!nvg_sem_destroy(many[0]));}
        for(unsigned i=0;i<2048;i++)assert(!nvg_sem_init(many[i],0,i));
        for(unsigned i=0;i<2048;i++){int v=-1;assert(!nvg_sem_getvalue(many[i],&v)&&v==(int)i);assert(!nvg_sem_destroy(many[i]));}
    }
    puts("SEMAPHORE_ABI_FIXTURE PASS: slot reuse, 2048 live, 32-byte bounds, counter, concurrent waiters, timeout, cancellation and overflow");
}
