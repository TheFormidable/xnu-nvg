/* These non-returning functions are EXCLUSIVELY for an independently
 * launched guest worker process, never the embedding application.
 * The resolver does not expose them in either default RW profile.
 * Caller must stop other guest threads before orderly termination. */
#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#else
#define _GNU_SOURCE 1
#endif
#include <stdlib.h>
#include <signal.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <errno.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>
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

/* Worker-only child reaping. No process creation or external PID
 * control. Translate flags and wait status, not native bit patterns. */
static int linux_signal(int s){
    switch(s){
        case SIGHUP:return 1;case SIGINT:return 2;case SIGQUIT:return 3;
        case SIGILL:return 4;case SIGTRAP:return 5;case SIGABRT:return 6;
        case SIGBUS:return 7;case SIGFPE:return 8;case SIGKILL:return 9;
        case SIGUSR1:return 10;case SIGSEGV:return 11;case SIGUSR2:return 12;
        case SIGPIPE:return 13;case SIGALRM:return 14;case SIGTERM:return 15;
        case SIGCHLD:return 17;case SIGCONT:return 18;case SIGSTOP:return 19;
        case SIGTSTP:return 20;case SIGTTIN:return 21;case SIGTTOU:return 22;
        case SIGURG:return 23;case SIGXCPU:return 24;case SIGXFSZ:return 25;
        case SIGVTALRM:return 26;case SIGPROF:return 27;case SIGWINCH:return 28;
        case SIGIO:return 29;case SIGSYS:return 31;default:return 0;
    }
}
static int translate_wait_status(int native,int *out){
    if(WIFEXITED(native))*out=WEXITSTATUS(native)<<8;
    else if(WIFCONTINUED(native))*out=0xffff;
    else if(WIFSTOPPED(native)){
        int sig=linux_signal(WSTOPSIG(native));if(!sig)return 95;
        *out=(sig<<8)|0x7f;
    }else if(WIFSIGNALED(native)){
        int sig=linux_signal(WTERMSIG(native));if(!sig)return 95;
        *out=sig;
#ifdef WCOREDUMP
        if(WCOREDUMP(native))*out|=0x80;
#endif
    }else return 95;
    return 0;
}
int nvg_worker_wait4(int pid,int *status,int options,struct nvg_rusage *out){
    if(options&~11)return limit_fail(95);
    int native=0;
    if(options&1)native|=WNOHANG;
    if(options&2)native|=WUNTRACED;
    if(options&8)native|=WCONTINUED;
    int st=0;
    struct rusage u={0};
    int saved=errno;
    pid_t child=wait4((pid_t)pid,&st,native,out?&u:NULL);
    int e=errno;errno=saved;
    if(child<0){
        if(e==ECHILD)return limit_fail(10);
        if(e==EINTR)return limit_fail(4);
        if(e==ESRCH)return limit_fail(3);
        return limit_fail(limit_errno(e));
    }
    if(!child)return 0;
    int translated=0,rc=translate_wait_status(st,&translated);
    if(rc)return limit_fail(rc);
    if(out){
        struct nvg_rusage g={u.ru_utime.tv_sec,u.ru_utime.tv_usec,u.ru_stime.tv_sec,u.ru_stime.tv_usec,
            u.ru_maxrss,u.ru_ixrss,u.ru_idrss,u.ru_isrss,u.ru_minflt,u.ru_majflt,u.ru_nswap,
            u.ru_inblock,u.ru_oublock,u.ru_msgsnd,u.ru_msgrcv,u.ru_nsignals,u.ru_nvcsw,u.ru_nivcsw};
#ifdef __APPLE__
        g.maxrss/=1024;
#endif
        *out=g;
    }
    if(status)*status=translated;
    return (int)child;
}
int nvg_worker_waitpid(int pid,int *status,int options){return nvg_worker_wait4(pid,status,options,NULL);}
int nvg_worker_wait(int *status){return nvg_worker_wait4(-1,status,0,NULL);}

/* Isolated worker only; no arbitrary PID or host embedding changes. */
unsigned nvg_worker_alarm(unsigned seconds){int saved=errno;unsigned old=alarm(seconds);errno=saved;return old;}
int nvg_worker_raise(int sig){
    int native=0;
    for(int i=1;i<NSIG;i++)if(linux_signal(i)==sig&&sig>0){native=i;break;}
    if(!native)return limit_fail(22);
    int saved=errno,rc=raise(native),e=errno;errno=saved;
    return rc?limit_fail(limit_errno(e?e:rc)):0;
}
int nvg_worker_setsid(void){
    int saved=errno;pid_t r=setsid();int e=errno;errno=saved;
    return r<0?limit_fail(limit_errno(e)):(int)r;
}
