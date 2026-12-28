/* Portable, deliberately partial Linux signal ABI. No signal handlers or
 * process-wide disposition changes. No emulation of atomic mask transitions. */
#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#else
#define _POSIX_C_SOURCE 200809L
#define _DEFAULT_SOURCE 1   /* SA_ONSTACK, SA_NOCLDWAIT (XSI) under -std=c11 */
#endif
#include "signal_bridge.h"
#include <signal.h>
#include <pthread.h>
#include <errno.h>
#include <limits.h>
#include <string.h>
#include <stdatomic.h>
#include <unistd.h>
int *nvg_errno_location(void);
static int fail(int e){*nvg_errno_location()=e;return -1;}
static int err(int e){
    switch(e){case EINVAL:return 22;case EPERM:return 1;case EAGAIN:return 11;
        case EINTR:return 4;case ENOMEM:return 12;case EFAULT:return 14;
        default:return 5;}
}
/* x86 Linux numbering, not native signal numbers. No RT signals or
 * STKFLT/PWR. The two glibc reserved signals 32/33 are not public. */
static const int host_signal[32]={
    [1]=SIGHUP,[2]=SIGINT,[3]=SIGQUIT,[4]=SIGILL,[5]=SIGTRAP,[6]=SIGABRT,
    [7]=SIGBUS,[8]=SIGFPE,[9]=SIGKILL,[10]=SIGUSR1,[11]=SIGSEGV,
    [12]=SIGUSR2,[13]=SIGPIPE,[14]=SIGALRM,[15]=SIGTERM,
    [17]=SIGCHLD,[18]=SIGCONT,[19]=SIGSTOP,[20]=SIGTSTP,[21]=SIGTTIN,
    [22]=SIGTTOU,[23]=SIGURG,[24]=SIGXCPU,[25]=SIGXFSZ,[26]=SIGVTALRM,
    [27]=SIGPROF,[28]=SIGWINCH,[29]=SIGIO,[31]=SIGSYS
};
static uint64_t bit(int s){return UINT64_C(1)<<(s-1);}
static int valid(int s){return s>=1&&s<=64&&s!=32&&s!=33;}
int nvg_sigemptyset(struct nvg_sigset *s){if(!s)return fail(14);memset(s,0,sizeof(*s));return 0;}
int nvg_sigfillset(struct nvg_sigset *s){
    if(nvg_sigemptyset(s))return -1;
    s->bits[0]=UINT64_MAX&~(bit(32)|bit(33));return 0;
}
int nvg_sigaddset(struct nvg_sigset *s,int n){
    if(!s)return fail(14);
    if(!valid(n))return fail(22);
    s->bits[0]|=bit(n);return 0;
}
int nvg_sigdelset(struct nvg_sigset *s,int n){
    if(!s)return fail(14);
    if(!valid(n))return fail(22);
    s->bits[0]&=~bit(n);return 0;
}
int nvg_sigismember(const struct nvg_sigset *s,int n){
    if(!s)return fail(14);
    if(!valid(n))return fail(22);
    return !!(s->bits[0]&bit(n));
}
static int representable(const struct nvg_sigset *s){
    uint64_t allowed=0;
    for(int i=1;i<32;i++)if(host_signal[i])allowed|=bit(i);
    return !(s->bits[0]&~allowed);
}
static void from_native(const sigset_t *native,struct nvg_sigset *g){
    memset(g,0,sizeof(*g));
    for(int i=1;i<32;i++)if(host_signal[i]&&sigismember(native,host_signal[i])==1)g->bits[0]|=bit(i);
}
static int current(sigset_t *s){int rc=pthread_sigmask(SIG_BLOCK,NULL,s);return rc?err(rc):0;}
static void apply_set(sigset_t *n,const struct nvg_sigset *g,int how){
    for(int i=1;i<32;i++)if(host_signal[i]&&i!=9&&i!=19){
        int present=!!(g->bits[0]&bit(i));
        if(present&&how!=1)sigaddset(n,host_signal[i]);
        else if((present&&how==1)||(!present&&how==2))sigdelset(n,host_signal[i]);
    }
}
int nvg_pthread_sigmask(int how,const struct nvg_sigset *s,struct nvg_sigset *oldset){
    /* pthread-style positive Linux errno, no guest errno mutation. */
    /* Linux signals without a host counterpart (realtime, STKFLT, PWR) are never
     * delivered here, so blocking them holds by itself; the guest mask keeps them
     * per thread. NVVM fills the whole set around every close(). */
    static _Thread_local uint64_t absent_blocked;
    int saved=errno,rc=0;sigset_t before,after;uint64_t allowed=0,held=absent_blocked,ask=0;
    if(s&&(how<0||how>2)){rc=22;goto done;}
    for(int i=1;i<32;i++)if(host_signal[i])allowed|=bit(i);
    if(s)ask=s->bits[0]&~allowed&~(bit(32)|bit(33));
    rc=current(&before);if(rc)goto done;
    if(s){
        after=before;apply_set(&after,s,how);
        int v=pthread_sigmask(SIG_SETMASK,&after,NULL);
        if(v){rc=err(v);goto done;}
        absent_blocked=how==0?held|ask:how==1?held&~ask:ask;
    }
    if(oldset){from_native(&before,oldset);oldset->bits[0]|=held;}
done:
    errno=saved;return rc;
}
int nvg_sigprocmask(int how,const struct nvg_sigset *s,struct nvg_sigset *oldset){
    int rc=nvg_pthread_sigmask(how,s,oldset);return rc?fail(rc):0;
}
extern _Thread_local const void *nvg_guest_poll_caller;   /* guest_events.c, NVG_EVENT_TRACE */
int nvg_guest_ppoll(struct nvg_pollfd *fds,size_t n,const struct nvg_poll_timespec *t,const struct nvg_sigset *mask){
    /* A mask change followed by poll is not atomic. Reject rather than race.
     * Only no mask / no effective mask change, rounded-up millisecond timeout. */
    int ms=-1;
    if(t){
        if(t->sec<0||t->nsec<0||t->nsec>=1000000000)return fail(22);
        if(t->sec>INT_MAX/1000)return fail(75);
        int64_t value=t->sec*1000+(t->nsec+999999)/1000000;
        if(value>INT_MAX)return fail(75);
        ms=(int)value;
    }
    if(mask){
        if(!representable(mask))return fail(95);
        sigset_t now;int saved=errno,rc=current(&now);errno=saved;
        if(rc)return fail(rc);
        struct nvg_sigset guest;from_native(&now,&guest);
        uint64_t requested=mask->bits[0]&~(bit(9)|bit(19));
        if(requested!=guest.bits[0])return fail(95);
    }
    nvg_guest_poll_caller=__builtin_return_address(0);
    return nvg_guest_poll(fds,n,ms);   /* clears nvg_guest_poll_caller */
}

/* Disposable worker only. One-argument handlers, Linux signal numbering.
 * No SA_SIGINFO, custom restorer, alternate-stack or RT signal ABI. */
_Static_assert(ATOMIC_POINTER_LOCK_FREE==2,"signal handlers need lock-free publication");
static _Atomic(uintptr_t) handlers[32];
static pthread_mutex_t disposition_lock=PTHREAD_MUTEX_INITIALIZER;
static void worker_trampoline(int n){
    for(int i=1;i<32;i++)if(host_signal[i]==n){
        uintptr_t p=atomic_load_explicit(&handlers[i],memory_order_acquire);
        if(p>1&&p!=UINTPTR_MAX)((void (*)(int))p)(i);
        return;
    }
}
static int host_flags(uint32_t flags,int *out){
    const uint32_t supported=0x00000001u|0x00000002u|0x10000000u|0x40000000u;
    if(flags&~supported)return 95;
    int f=0;
    if(flags&1)f|=SA_NOCLDSTOP;
    if(flags&2)f|=SA_NOCLDWAIT;
    if(flags&0x10000000u)f|=SA_RESTART;
    if(flags&0x40000000u)f|=SA_NODEFER;
    *out=f;return 0;
}
static int guest_action(int sig,const struct sigaction *native,struct nvg_sigaction *out){
    if(native->sa_flags&SA_SIGINFO)return 95;
    struct nvg_sigaction g={0};
    if(native->sa_handler==SIG_DFL)g.handler=0;
    else if(native->sa_handler==SIG_IGN)g.handler=1;
    else if(native->sa_handler==worker_trampoline){
        g.handler=atomic_load_explicit(&handlers[sig],memory_order_acquire);
        if(g.handler<=1||g.handler==UINTPTR_MAX)return 95;
    }else return 95; /* no native callbacks returned to the guest */
    if(native->sa_flags&(SA_ONSTACK|SA_RESETHAND))return 95;
    if(native->sa_flags&SA_NOCLDSTOP)g.flags|=1;
    if(native->sa_flags&SA_NOCLDWAIT)g.flags|=2;
    if(native->sa_flags&SA_RESTART)g.flags|=0x10000000u;
    if(native->sa_flags&SA_NODEFER)g.flags|=0x40000000u;
    from_native(&native->sa_mask,&g.mask);*out=g;return 0;
}
int nvg_worker_sigaction(int sig,const struct nvg_sigaction *act,struct nvg_sigaction *old){
    if(sig<=0||sig>=32||!host_signal[sig]||(act&&(sig==9||sig==19)))return fail(22);
    struct sigaction next={0},before;
    if(act){
        if(act->handler==UINTPTR_MAX||act->restorer||!representable(&act->mask))return fail(95);
        int rc=host_flags((uint32_t)act->flags,&next.sa_flags);if(rc)return fail(rc);
        if(sigemptyset(&next.sa_mask))return fail(err(errno));
        apply_set(&next.sa_mask,&act->mask,0);
        next.sa_handler=act->handler==0?SIG_DFL:act->handler==1?SIG_IGN:worker_trampoline;
    }
    int saved=errno,rc=0;struct nvg_sigaction previous;
    pthread_mutex_lock(&disposition_lock);
    if(sigaction(host_signal[sig],NULL,&before))rc=err(errno);
    else if((rc=guest_action(sig,&before,&previous))==0&&act){
        uintptr_t prior=atomic_load_explicit(&handlers[sig],memory_order_relaxed);
        /* Keep the prior callback live when replacing it with DFL/IGN.
         * Only explicit guest callbacks are published for the trampoline. */
        if(act->handler>1)atomic_store_explicit(&handlers[sig],act->handler,memory_order_release);
        if(sigaction(host_signal[sig],&next,NULL)){
            rc=err(errno);atomic_store_explicit(&handlers[sig],prior,memory_order_release);
        }
    }
    if(!rc&&old)*old=previous;
    pthread_mutex_unlock(&disposition_lock);errno=saved;
    return rc?fail(rc):0;
}
uintptr_t nvg_worker_signal(int sig,uintptr_t handler){
    struct nvg_sigaction a={.handler=handler,.flags=0x10000000},old;
    if(nvg_worker_sigaction(sig,&a,&old))return UINTPTR_MAX;
    return old.handler;
}
int nvg_worker_kill(int pid,int sig){
    /* No process-group or arbitrary external PID operations. */
    if(pid!=(int)getpid())return fail(95);
    if(sig<0||sig>=32||(sig&&!host_signal[sig]))return fail(22);
    int saved=errno,rc=kill((pid_t)pid,sig?host_signal[sig]:0),e=errno;errno=saved;
    return rc?fail(err(e)):0;
}
