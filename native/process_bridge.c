/* These non-returning functions are EXCLUSIVELY for an independently
 * launched guest worker process, never the embedding application.
 * The resolver does not expose them in either default RW profile.
 * Caller must stop other guest threads before orderly termination. */
#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#else
#define _POSIX_C_SOURCE 200809L
#endif
#include <stdlib.h>
#include <signal.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <errno.h>
#include <sys/resource.h>
#include "system_bridge.h"
#include "link_bridge.h"
int nvg_guest_fflush(FILE *);
static atomic_flag exiting=ATOMIC_FLAG_INIT;
_Noreturn void nvg_worker_exit(int status){
    if(!atomic_flag_test_and_set_explicit(&exiting,memory_order_acq_rel)){
        nvg___cxa_finalize(NULL);
        (void)nvg_guest_fflush(NULL);
    }
    /* Never execute host atexit handlers. OS reclaims process resources. */
    _Exit(status);
}
_Noreturn void nvg_worker__exit(int status){_Exit(status);}
_Noreturn void nvg_worker_abort(void){
    /* Modern glibc abort does not flush stdio. Darwin's abort may flush
     * native FILE streams, including guest-owned FILEs. Do not invoke it.
     * No guest signal handlers are supported yet. Reset disposition and
     * unblock SIGABRT in this disposable worker, then terminate by signal. */
    struct sigaction sa={0};
    sa.sa_handler=SIG_DFL;
    sigset_t set;
    if(sigemptyset(&sa.sa_mask)==0 && sigemptyset(&set)==0 &&
       sigaddset(&set,SIGABRT)==0 &&
       sigaction(SIGABRT,&sa,NULL)==0 &&
       pthread_sigmask(SIG_UNBLOCK,&set,NULL)==0)
        (void)raise(SIGABRT);
    /* Defensive nonreturn if the OS refuses delivery. No flushing. */
    _Exit(128+SIGABRT);
}

/* Worker-only resource limits. Never change hard limits. Native resource
 * numbers differ; Linux infinity is UINT64_MAX. */
int *nvg_errno_location(void);
static int limit_fail(int e){*nvg_errno_location()=e;return -1;}
static int limit_errno(int e){
    switch(e){case EPERM:return 1;case EACCES:return 13;case EINVAL:return 22;case EFAULT:return 14;case ENOMEM:return 12;default:return 5;}
}
int nvg_worker_setrlimit(int resource,const struct nvg_rlimit *g){
    if(!g)return limit_fail(14);
    int native;
    switch(resource){
        case 0:native=RLIMIT_CPU;break;case 1:native=RLIMIT_FSIZE;break;
        case 2:native=RLIMIT_DATA;break;case 3:native=RLIMIT_STACK;break;
        case 4:native=RLIMIT_CORE;break;case 5:native=RLIMIT_RSS;break;
        case 6:native=RLIMIT_NPROC;break;case 7:native=RLIMIT_NOFILE;break;
        case 8:native=RLIMIT_MEMLOCK;break;case 9:native=RLIMIT_AS;break;
        default:return limit_fail(95);
    }
    struct rlimit old;
    int saved=errno,rc=getrlimit(native,&old),e=errno;errno=saved;
    if(rc)return limit_fail(limit_errno(e));
    uint64_t hard=old.rlim_max==RLIM_INFINITY?UINT64_MAX:(uint64_t)old.rlim_max;
    if(g->max!=hard)return limit_fail(95);
    if(g->cur>hard)return limit_fail(22);
    rlim_t soft=g->cur==UINT64_MAX?RLIM_INFINITY:(rlim_t)g->cur;
    if(g->cur!=UINT64_MAX&&((uint64_t)soft!=g->cur||soft==RLIM_INFINITY))return limit_fail(75);
    struct rlimit next={soft,old.rlim_max};
    saved=errno;rc=setrlimit(native,&next);e=errno;errno=saved;
    return rc?limit_fail(limit_errno(e)):0;
}
