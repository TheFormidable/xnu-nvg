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
#define LIMIT 4096
#define GUEST_SIZE 40
#define KIND_OFFSET 16
struct entry { void *guest; pthread_mutex_t native; unsigned refs,held; };
static struct entry table[LIMIT];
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
static struct entry *find(void *p) {
    for(unsigned i=0;i<LIMIT;i++)if(table[i].guest==p)return &table[i];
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
    for(unsigned i=0;i<LIMIT;i++)if(!table[i].guest){e=&table[i];break;}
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
