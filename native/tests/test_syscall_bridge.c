#include <pthread.h>
#include "../guest_fd.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <unistd.h>
#include <string.h>
#include <errno.h>
long nvg_worker_syscall(long,...);
unsigned nvg_worker_syscall_unknown_count(void);
int *nvg_errno_location(void);
static void *tid_thread(void *p){long *o=p;o[0]=nvg_worker_syscall(186);o[1]=nvg_worker_syscall(186);return NULL;}
int main(void){
    int *e=nvg_errno_location();*e=77;errno=EBUSY;
    assert(nvg_worker_syscall(39)==getpid()&&*e==77&&errno==EBUSY);
    assert(nvg_worker_syscall(102)==getuid());
    int p[2];assert(!nvg_guest_pipe2(p,0));
    char input[]="abi",out[4]={0};
    assert(nvg_worker_syscall(1,(unsigned long)p[1],(unsigned long)input,3UL)==3);
    assert(nvg_worker_syscall(0,(unsigned long)p[0],(unsigned long)out,3UL)==3&&!strcmp(input,out));
    assert(!nvg_worker_syscall(3,(unsigned long)p[0])&&!nvg_worker_syscall(3,(unsigned long)p[1]));
    assert(nvg_worker_syscall(3,9999UL)==-1&&*e==9);
    struct {uint64_t a;int64_t sec,nsec;uint64_t b;} tm={.a=123,.b=456};
    assert(!nvg_worker_syscall(228,1UL,(unsigned long)&tm.sec)&&tm.sec>=0&&tm.nsec>=0&&tm.nsec<1000000000&&tm.a==123&&tm.b==456);
    assert(nvg_worker_syscall(999999)==-1&&*e==38&&nvg_worker_syscall_unknown_count()==1);
    /* gettid: the main thread is the pid; another thread has its own, stable, different id */
    assert(nvg_worker_syscall(186)==getpid()&&nvg_worker_syscall(186)==getpid());
    pthread_t th;long other[2]={0,0};
    assert(!pthread_create(&th,NULL,tid_thread,other)&&!pthread_join(th,NULL));
    assert(other[0]>0&&other[0]==other[1]&&other[0]!=getpid());
    assert(nvg_worker_syscall_unknown_count()==1);
    assert(nvg_guest_empty());
    puts("WORKER_SYSCALL_FIXTURE PASS: explicit x86-64 dispatch, guest descriptors, clock, gettid and ENOSYS");
}
