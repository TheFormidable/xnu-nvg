#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#else
#define _GNU_SOURCE 1
#endif
#include "../guest_fd.h"
#include "../vfd.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>
#include <pthread.h>
#include <errno.h>
#if defined(__GLIBC__)
#include <gnu/libc-version.h>
#endif
int *nvg_errno_location(void);
int nvg_worker_fork(void);
const char *nvg_worker_gnu_get_libc_version(void);
#ifdef __APPLE__
static int open_control(void *ctx,uintptr_t *out){(void)ctx;*out=1;return 0;}
static int caps(void *ctx,uintptr_t cookie,uint64_t *out){(void)ctx;(void)cookie;*out=1;return 0;}
static void close_control(void *ctx,uintptr_t cookie){(void)ctx;(void)cookie;}
static void *noop(void *ctx){return ctx;}
#endif
int main(void){
    int *ge=nvg_errno_location();*ge=77;errno=EBUSY;
    const char *id=nvg_worker_gnu_get_libc_version();
    assert(id&&id==nvg_worker_gnu_get_libc_version()&&*ge==77&&errno==EBUSY);
#ifdef __GLIBC__
    assert(!strcmp(id,gnu_get_libc_version()));
#else
    assert(!strcmp(id,"0.0-xnu-nvg"));
#endif
    puts("WORKER_GLIBC_IDENTITY_FIXTURE PASS: stable identity, no invented glibc release");
#ifdef __APPLE__
    assert(pthread_main_np()&&!pthread_is_threaded_np());
    int p[2];assert(!nvg_guest_pipe2(p,0x80000));
    volatile int cow=123;*ge=77;errno=EBUSY;
    int pid=nvg_worker_fork();assert(pid>=0&&*ge==77&&errno==EBUSY);
    if(!pid){
        cow=456;
        if(nvg_guest_close(p[0])||nvg_guest_write(p[1],"child",5)!=5)_exit(71);
        _exit(cow==456?37:72);
    }
    assert(cow==123&&!nvg_guest_close(p[1]));
    char buf[6]={0};assert(nvg_guest_read(p[0],buf,5)==5&&!strcmp(buf,"child"));
    assert(!nvg_guest_close(p[0]));
    int st=0;assert(waitpid(pid,&st,0)==pid&&WIFEXITED(st)&&WEXITSTATUS(st)==37);
    struct nvg_vfd_ops ops={open_control,caps,close_control};
    assert(!nvg_vfd_init(&ops,NULL));
    assert(nvg_worker_fork()==-1&&*ge==95);
    assert(!nvg_vfd_shutdown());
    assert(nvg_worker_fork()==-1&&*ge==95);
    pthread_t th;assert(!pthread_create(&th,NULL,noop,NULL)&&!pthread_join(th,NULL));
    assert(nvg_worker_fork()==-1&&*ge==11);
    assert(nvg_guest_empty());
    puts("WORKER_FORK_NATIVE_FIXTURE PASS: real parent/child PID, COW, guest pipe, backend/thread refusal");
#else
    assert(nvg_worker_fork()==-1&&*ge==95);
    puts("WORKER_FORK_POLICY_FIXTURE PASS: unsupported host refusal");
#endif
    return 0;
}
