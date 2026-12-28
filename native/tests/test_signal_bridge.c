#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#else
#define _POSIX_C_SOURCE 200809L
#endif
#include "../signal_bridge.h"
#include "../guest_fd.h"
#include <assert.h>
#include <stdio.h>
#include <signal.h>
#include <pthread.h>
#include <errno.h>
#include <string.h>
#include <unistd.h>
int *nvg_errno_location(void);
static volatile sig_atomic_t seen;
static void handler(int sig){seen=sig;}
static void *worker(void *arg){
    (void)arg;struct nvg_sigset s;
    assert(!nvg_pthread_sigmask(0,NULL,&s)&&nvg_sigismember(&s,10)==1);
    assert(!nvg_sigemptyset(&s)&&!nvg_sigaddset(&s,10));
    assert(!nvg_pthread_sigmask(1,&s,NULL));return NULL;
}
int main(void){
    struct {uint64_t a;struct nvg_sigset s;uint64_t b;} g={.a=123,.b=456};
    struct nvg_sigset original,now,one;
    int *e=nvg_errno_location();*e=77;errno=EBUSY;
    assert(!nvg_sigemptyset(&g.s)&&g.a==123&&g.b==456);
    assert(!nvg_sigfillset(&g.s)&&nvg_sigismember(&g.s,64)==1);
    assert(nvg_sigaddset(&g.s,32)==-1&&*e==22);
    assert(!nvg_sigdelset(&g.s,64)&&nvg_sigismember(&g.s,64)==0);
    assert(!nvg_pthread_sigmask(0,NULL,&original));
    /* Signals the host lacks are held in the guest mask and round-trip. */
    assert(!nvg_pthread_sigmask(2,&g.s,NULL)&&*e==22);
    assert(!nvg_pthread_sigmask(2,&original,&now)&&nvg_sigismember(&now,40)==1&&nvg_sigismember(&now,10)==1);
    assert(!nvg_pthread_sigmask(0,NULL,&now)&&!memcmp(&original,&now,sizeof(now)));
    assert(!nvg_sigemptyset(&one)&&!nvg_sigaddset(&one,10));
    assert(!nvg_sigprocmask(0,&one,NULL));
    sigset_t native;assert(!pthread_sigmask(SIG_BLOCK,NULL,&native)&&sigismember(&native,SIGUSR1)==1);
    pthread_t t;assert(!pthread_create(&t,NULL,worker,NULL)&&!pthread_join(t,NULL));
    assert(!nvg_pthread_sigmask(0,NULL,&now)&&nvg_sigismember(&now,10)==1);
    int p[2];assert(!nvg_guest_pipe2(p,0));
    struct nvg_pollfd f={p[0],1,99};
    struct nvg_poll_timespec zero={0,0},shortwait={0,1000001},bad={0,1000000000};
    *e=77;assert(nvg_guest_ppoll(&f,1,&zero,&now)==0&&f.revents==0&&*e==77);
    assert(nvg_guest_ppoll(&f,1,&shortwait,NULL)==0&&shortwait.nsec==1000001);
    struct nvg_sigset changed=now;assert(!nvg_sigdelset(&changed,10));
    assert(nvg_guest_ppoll(&f,1,&zero,&changed)==-1&&*e==95);
    assert(nvg_guest_ppoll(&f,1,&bad,NULL)==-1&&*e==22);
    assert(nvg_guest_write(p[1],"x",1)==1);
    assert(nvg_guest_ppoll(&f,1,&shortwait,&now)==1&&(f.revents&1));
    assert(!nvg_guest_close(p[0])&&!nvg_guest_close(p[1]));
    assert(!nvg_pthread_sigmask(2,&original,NULL));
    assert(!nvg_pthread_sigmask(0,NULL,&now)&&!memcmp(&original,&now,sizeof(now)));
    assert(nvg_guest_empty());
    struct nvg_sigaction before,act={.handler=(uintptr_t)handler,.flags=0x10000000},current;
    assert(!nvg_worker_sigaction(10,NULL,&before));
    assert(!nvg_worker_sigaction(10,&act,&current)&&current.handler==before.handler);
    assert(!nvg_worker_sigaction(10,NULL,&current)&&current.handler==(uintptr_t)handler);
    assert(!nvg_worker_kill((int)getpid(),10)&&seen==10);
    assert(nvg_worker_signal(10,1)==(uintptr_t)handler);
    assert(!nvg_worker_kill((int)getpid(),10)&&seen==10);
    assert(nvg_worker_kill(0,10)==-1&&*e==95);
    assert(nvg_worker_sigaction(9,&act,NULL)==-1&&*e==22);
    act.flags=4;assert(nvg_worker_sigaction(10,&act,NULL)==-1&&*e==95);
    assert(!nvg_worker_sigaction(10,&before,NULL));
    puts("WORKER_SIGNAL_FIXTURE PASS: translated callback, dispositions, self kill and unsupported flags");
    puts("SIGNAL_PPOLL_FIXTURE PASS: Linux signal sets, thread masks, poll timeout, readiness and atomic-mask refusal");
}
