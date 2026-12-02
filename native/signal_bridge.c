/* Portable, deliberately partial Linux signal ABI. No signal handlers or
 * process-wide disposition changes. No emulation of atomic mask transitions. */
#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#else
#define _POSIX_C_SOURCE 200809L
#endif
#include "signal_bridge.h"
#include <signal.h>
#include <pthread.h>
#include <errno.h>
#include <limits.h>
#include <string.h>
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
    int saved=errno,rc=0;sigset_t before,after;
    if(s&&(how<0||how>2)){rc=22;goto done;}
    if(s&&!representable(s)){rc=95;goto done;}
    rc=current(&before);if(rc)goto done;
    if(s){
        after=before;apply_set(&after,s,how);
        int v=pthread_sigmask(SIG_SETMASK,&after,NULL);
        if(v){rc=err(v);goto done;}
    }
    if(oldset)from_native(&before,oldset);
done:
    errno=saved;return rc;
}
int nvg_sigprocmask(int how,const struct nvg_sigset *s,struct nvg_sigset *oldset){
    int rc=nvg_pthread_sigmask(how,s,oldset);return rc?fail(rc):0;
}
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
    return nvg_guest_poll(fds,n,ms);
}
