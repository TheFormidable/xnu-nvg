/* Restricted Linux x86-64 pthread bridge. Thread IDs are opaque host tokens.
 * No guest TCB access, cancellation, fork recovery, or arbitrary attr layout. */
#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#else
#define _GNU_SOURCE 1
#endif
#include "thread_bridge.h"
#include <pthread.h>
#include <errno.h>
#include <string.h>
#include <unistd.h>
#include <stdio.h>
#include "nvg_note.h"   /* its refusals, in the system's log; its lines on stderr, only when asked for */
#include <sched.h>
_Static_assert(sizeof(pthread_t)==sizeof(uint64_t),"64-bit pthread token required");
#define ATTR_BYTES 56
#define ATTR_MAGIC UINT64_C(0x4e56474154545231)
#define DEFAULT_STACK (8u*1024u*1024u)
static int err(int e){
    switch(e){
        case 0:return 0;
        case EINVAL:return 22;
        case EAGAIN:return 11;
        case ENOMEM:return 12;
        case ESRCH:return 3;
        case EDEADLK:return 35;
        case EPERM:return 1;
        case EBUSY:return 16;
        case ERANGE:return 34;
        case ENOTSUP:return 95;
        default:return 95;
    }
}
static uint64_t token(pthread_t t){uint64_t v;memcpy(&v,&t,8);return v;}
static pthread_t native(uint64_t v){pthread_t t;memcpy(&t,&v,8);return t;}
uint64_t nvg_pthread_self(void){return token(pthread_self());}
/* Valid live guest pthread tokens preserve native identity; no pointer dereference. */
int nvg_pthread_equal(uint64_t a,uint64_t b){return a==b;}
/* Linux names are 16 bytes including NUL. Darwin only renames self.
 * Never treat a Mach affinity tag as a Linux CPU bitmask. */
int nvg_worker_pthread_setname_np(uint64_t thread,const char *name){
    if(!thread)return 3;
    if(!name)return 22;
    if(strnlen(name,16)>=16)return 34;
    int saved=errno,rc;
#ifdef __APPLE__
    if(thread!=nvg_pthread_self())return 95;
    rc=pthread_setname_np(name);
#else
    rc=pthread_setname_np(native(thread),name);
#endif
    errno=saved;return err(rc);
}
int nvg_worker_pthread_setaffinity_np(uint64_t thread,size_t bytes,const void *mask){
    if(!thread)return 3;
    if(!mask||!bytes||bytes>4096||bytes%sizeof(unsigned long))return 22;
    const unsigned char *p=mask;unsigned any=0;
    for(size_t i=0;i<bytes;i++)any|=p[i];
    if(!any)return 22;
#ifdef __APPLE__
    /* Mach THREAD_AFFINITY_POLICY groups threads by cache preference;
     * it cannot implement Linux logical-CPU binding. */
    int saved=errno;
    fprintf(stderr,"NVG_PTHREAD_AFFINITY_UNSUPPORTED strict_cpu_mask_not_available\n");
    errno=saved;return 95;
#else
    int saved=errno,rc=pthread_setaffinity_np(native(thread),bytes,(const cpu_set_t*)mask);
    errno=saved;return err(rc);
#endif
}
int nvg_worker_pthread_getcpuclockid(uint64_t thread,int32_t *clock){
    if(!thread)return 3;
    if(!clock)return 22;
    /* Current nvg_clock_gettime handles only fixed Linux clocks 0..3.
     * A per-target clock cannot be represented by CLOCK_THREAD_CPUTIME_ID
     * (which would incorrectly measure the calling thread).
     * Return a real unsupported-operation error and leave output intact. */
    int saved=errno;
    fprintf(stderr,"NVG_PTHREAD_CPUCLOCK_UNSUPPORTED per_thread_clock_id_not_available\n");
    errno=saved;return 95;
}
static int get_attr(const void *p,size_t *size){
    uint64_t a[7];memcpy(a,p,sizeof(a));
    if(a[0]!=ATTR_MAGIC)return 22;
    if(a[2]>1)return 22;
    for(unsigned i=4;i<7;i++)if(a[i])return 95;   /* a[3]: caller stack (pthread_attr_setstack) */
    *size=(size_t)a[1];return 0;
}
int nvg_pthread_attr_init(void *p){
    if(!p)return 22;
    uint64_t a[7]={ATTR_MAGIC,DEFAULT_STACK,0,0,0,0,0};
    memcpy(p,a,ATTR_BYTES);return 0;
}
int nvg_pthread_attr_destroy(void *p){
    size_t size;if(!p)return 22;
    int rc=get_attr(p,&size);if(rc)return rc;
    memset(p,0,ATTR_BYTES);return 0;
}
int nvg_pthread_attr_setstacksize(void *p,size_t size){
    size_t old;if(!p)return 22;
    int rc=get_attr(p,&old);if(rc)return rc;
    if(size<16384)return 22;
    pthread_attr_t a;rc=pthread_attr_init(&a);if(rc)return err(rc);
    rc=pthread_attr_setstacksize(&a,size);
    pthread_attr_destroy(&a);
    if(rc)return err(rc);
    uint64_t n=size;memcpy((unsigned char*)p+8,&n,8);return 0;
}
/* Stage 146: caller-provided stack, validated by Darwin's own pthread_attr_setstack. */
int nvg_pthread_attr_setstack(void *p,void *addr,size_t size){
    size_t old;if(!p)return 22;
    int rc=get_attr(p,&old);if(rc)return rc;
    if(!addr||size<16384)return 22;
    pthread_attr_t a;rc=pthread_attr_init(&a);if(rc)return err(rc);
    rc=pthread_attr_setstack(&a,addr,size);
    pthread_attr_destroy(&a);
    if(rc)return err(rc);
    uint64_t v[2]={size,(uint64_t)(uintptr_t)addr};
    memcpy((unsigned char*)p+8,&v[0],8);memcpy((unsigned char*)p+24,&v[1],8);return 0;
}
/* NVRTC (LLVM's thread pool) spells out the defaults before pthread_create: SCHED_OTHER, priority 0, inherited or
 * explicit. Those are accepted, since the thread gets exactly that; any other policy or priority is not offered
 * (ENOTSUP 95 / EINVAL 22, glibc's own answers for a policy it does not know and a priority out of range). */
int nvg_pthread_attr_setschedpolicy(void *p,int policy){
    size_t size;if(!p)return 22;
    int rc=get_attr(p,&size);if(rc)return rc;
    return policy==0?0:95;
}
int nvg_pthread_attr_setinheritsched(void *p,int inherit){
    size_t size;if(!p)return 22;
    int rc=get_attr(p,&size);if(rc)return rc;
    return inherit==0||inherit==1?0:22;
}
int nvg_pthread_attr_setschedparam(void *p,const int *param){
    size_t size;if(!p||!param)return 22;
    int rc=get_attr(p,&size);if(rc)return rc;
    return *param==0?0:22;
}
int nvg_pthread_attr_getstacksize(const void *p,size_t *out){
    if(!p||!out)return 22;
    size_t size;int rc=get_attr(p,&size);if(!rc)*out=size;return rc;
}
int nvg_pthread_attr_getdetachstate(const void *p,int *out){
    if(!p||!out)return 22;
    size_t size;int rc=get_attr(p,&size);
    if(!rc){uint64_t state;memcpy(&state,(const unsigned char*)p+16,8);*out=(int)state;}
    return rc;
}
int nvg_pthread_attr_setdetachstate(void *p,int state){
    if(!p||(state!=0&&state!=1))return 22;
    size_t size;int rc=get_attr(p,&size);
    if(!rc){uint64_t v=(unsigned)state;memcpy((unsigned char*)p+16,&v,8);}
    return rc;
}
int nvg_pthread_create(uint64_t *out,const void *attr,void *(*fn)(void *),void *arg){
    if(!out||!fn)return 22;
    size_t size=DEFAULT_STACK;int detached=0;uint64_t stack=0;
    if(attr){int rc=get_attr(attr,&size);if(rc)return rc;rc=nvg_pthread_attr_getdetachstate(attr,&detached);if(rc)return rc;
        memcpy(&stack,(const unsigned char*)attr+24,8);}
    pthread_attr_t a;int rc=pthread_attr_init(&a);if(rc)return err(rc);
    pthread_t t;
    rc=stack?pthread_attr_setstack(&a,(void*)(uintptr_t)stack,size):pthread_attr_setstacksize(&a,size);
    if(!rc&&detached)rc=pthread_attr_setdetachstate(&a,PTHREAD_CREATE_DETACHED);
    if(!rc)rc=pthread_create(&t,&a,fn,arg);
    pthread_attr_destroy(&a);
    if(!rc)*out=token(t);
    return err(rc);
}
int nvg_pthread_join(uint64_t t,void **out){return t?err(pthread_join(native(t),out)):3;}
int nvg_pthread_detach(uint64_t t){return t?err(pthread_detach(native(t))):3;}
/* Native thread termination preserves join value and native TLS destructors.
 * Worker only; no promise of glibc-specific C++ unwind or cleanup ABI. */
_Noreturn void nvg_worker_pthread_exit(void *value){pthread_exit(value);}
int nvg_pthread_key_create(uint32_t *out,void (*fn)(void *)){
    if(!out)return 22;
    pthread_key_t k;int rc=pthread_key_create(&k,fn);if(rc)return err(rc);
    uint64_t v=(uint64_t)k;
    if(v>UINT32_MAX){pthread_key_delete(k);return 11;}
    *out=(uint32_t)v;return 0;
}
int nvg_pthread_key_delete(uint32_t k){return err(pthread_key_delete((pthread_key_t)k));}
int nvg_pthread_setspecific(uint32_t k,const void *p){return err(pthread_setspecific((pthread_key_t)k,p));}
void *nvg_pthread_getspecific(uint32_t k){return pthread_getspecific((pthread_key_t)k);}
static pthread_mutex_t once_lock=PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t once_cv=PTHREAD_COND_INITIALIZER;
static void once_abandoned(void *arg){
    int32_t *p=arg;
    pthread_mutex_lock(&once_lock);
    __atomic_store_n(p,0,__ATOMIC_RELEASE);
    pthread_cond_broadcast(&once_cv);
    pthread_mutex_unlock(&once_lock);
}
int nvg_pthread_once(int32_t *p,void (*fn)(void)){
    if(!p||!fn||((uintptr_t)p%4))return 22;
    int rc=pthread_mutex_lock(&once_lock);if(rc)return err(rc);
    int32_t v;
    while((v=__atomic_load_n(p,__ATOMIC_ACQUIRE))==1){
        rc=pthread_cond_wait(&once_cv,&once_lock);
        if(rc){pthread_mutex_unlock(&once_lock);return err(rc);}
    }
    if(v==2){pthread_mutex_unlock(&once_lock);return 0;}
    if(v!=0){pthread_mutex_unlock(&once_lock);return 22;}
    __atomic_store_n(p,1,__ATOMIC_RELAXED);
    pthread_mutex_unlock(&once_lock);
    pthread_cleanup_push(once_abandoned,p);
    fn();
    pthread_cleanup_pop(0);
    pthread_mutex_lock(&once_lock);
    __atomic_store_n(p,2,__ATOMIC_RELEASE);
    pthread_cond_broadcast(&once_cv);
    pthread_mutex_unlock(&once_lock);return 0;
}
