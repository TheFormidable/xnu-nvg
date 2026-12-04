/* Linux eventfd(2) semantics of the guest EVENT kind (guest_fd.c). */
#include "guest_events.h"
#include "guest_fd.h"
#include "vfd.h"
#include <assert.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
int *nvg_errno_location(void);
static int op(void *p,uintptr_t *out){(void)p;*out=1;return 0;}
static int caps(void *p,uintptr_t c,uint64_t *out){(void)p;(void)c;*out=7;return 0;}
static void cl(void *p,uintptr_t c){(void)p;(void)c;}
static void set(struct nvg_fdset *s,int i){s->bits[i/64]|=UINT64_C(1)<<(i%64);}
static int bit(struct nvg_fdset *s,int i){return !!(s->bits[i/64]&(UINT64_C(1)<<(i%64)));}
static uint64_t rd(int fd){uint64_t v=0;assert(nvg_guest_read(fd,&v,8)==8);return v;}
static void wr(int fd,uint64_t v){assert(nvg_guest_write(fd,&v,8)==8);}
static int shared_fd;
static void *later_write(void *p){(void)p;struct timespec t={0,50000000};nanosleep(&t,NULL);wr(shared_fd,5);return NULL;}
static void *later_read(void *p){(void)p;struct timespec t={0,50000000};nanosleep(&t,NULL);assert(rd(shared_fd)==UINT64_MAX-1);return NULL;}
int main(void){
    struct nvg_vfd_ops ops={op,caps,cl};assert(!nvg_vfd_init(&ops,NULL));
    int *e=nvg_errno_location();uint64_t v;
    /* flags */
    assert(nvg_guest_eventfd(0,2)<0&&*e==22);
    assert(nvg_guest_eventfd(0,0x40)<0&&*e==22);
    /* libcuda's call: eventfd(0, EFD_CLOEXEC|EFD_NONBLOCK), then F_SETFL O_NONBLOCK */
    int fd=nvg_guest_eventfd(0,0x80800);assert(fd>=3);
    assert(nvg_guest_getfd(fd)==1&&nvg_guest_fcntl(fd,3,0)==(2|0x800));
    assert(nvg_guest_fcntl(fd,4,0x800)==0&&nvg_guest_fcntl(fd,3,0)==(2|0x800));
    /* counter mode */
    assert(nvg_guest_read(fd,&v,8)<0&&*e==11);
    assert(nvg_guest_read(fd,&v,7)<0&&*e==22);
    assert(nvg_guest_write(fd,&v,4)<0&&*e==22);
    v=UINT64_MAX;assert(nvg_guest_write(fd,&v,8)<0&&*e==22);
    struct nvg_pollfd p={fd,1|4,0};
    assert(nvg_guest_poll(&p,1,0)==1&&p.revents==4);              /* writable, not readable */
    wr(fd,1);wr(fd,2);wr(fd,0);
    assert(nvg_guest_poll(&p,1,0)==1&&p.revents==(1|4));
    assert(rd(fd)==3);
    p.events=1;assert(nvg_guest_poll(&p,1,0)==0&&p.revents==0);
    /* overflow: UINT64_MAX-1 is the largest count; full is not writable */
    wr(fd,UINT64_MAX-1);
    v=1;assert(nvg_guest_write(fd,&v,8)<0&&*e==11);
    p.events=1|4;assert(nvg_guest_poll(&p,1,0)==1&&p.revents==1);
    struct nvg_fdset r={0},w={0};set(&r,fd);set(&w,fd);struct nvg_timeval tv={0,0};
    assert(nvg_guest_select(fd+1,&r,&w,NULL,&tv)==1&&bit(&r,fd)&&!bit(&w,fd));
    assert(rd(fd)==UINT64_MAX-1);
    /* dup shares the counter and the open file description's O_NONBLOCK */
    int d=nvg_guest_dup(fd,3,1);assert(d>=3&&d!=fd);
    wr(d,7);assert(rd(fd)==7);
    assert(nvg_guest_fcntl(d,4,0)==0&&nvg_guest_fcntl(fd,3,0)==2);
    /* blocking read waits for a writer on another thread */
    shared_fd=fd;pthread_t t;assert(!pthread_create(&t,NULL,later_write,NULL));
    p.events=1;assert(nvg_guest_poll(&p,1,2000)==1&&p.revents==1);
    assert(rd(d)==5);assert(!pthread_join(t,NULL));
    /* blocking write waits for room */
    wr(fd,UINT64_MAX-1);assert(!pthread_create(&t,NULL,later_read,NULL));
    wr(fd,9);assert(!pthread_join(t,NULL));assert(rd(fd)==9);
    assert(!nvg_guest_close(d));
    /* closing one alias keeps the other usable; the last close frees the counter */
    assert(nvg_guest_fcntl(fd,4,0x800)==0);wr(fd,1);assert(rd(fd)==1);
    assert(!nvg_guest_close(fd));
    assert(nvg_guest_read(fd,&v,8)<0&&*e==9);
    /* semaphore mode, initial value */
    int s=nvg_guest_eventfd(3,1|0x800);assert(s>=3&&nvg_guest_getfd(s)==0);
    assert(rd(s)==1&&rd(s)==1&&rd(s)==1);
    assert(nvg_guest_read(s,&v,8)<0&&*e==11);
    /* never pinned as a host descriptor, never inherited */
    assert(nvg_guest_pin_native(s)<0&&*e==95);
    assert(!nvg_guest_fork_allowed());
    struct nvg_spawn_fd snap[NVG_SPAWN_FD_LIMIT];assert(nvg_guest_spawn_snapshot(snap,0)==95);
    assert(!nvg_guest_setfd(s,1)&&!nvg_guest_spawn_snapshot(snap,0)&&snap[s].virtual_fd&&snap[s].native<0);
    /* dup2 over an eventfd releases it */
    int pp[2];assert(!nvg_guest_pipe2(pp,0));
    assert(nvg_guest_dup2(pp[0],s)==s);int h=nvg_guest_pin_native(s);assert(h>=0&&!close(h));
    assert(!nvg_guest_close(pp[0])&&!nvg_guest_close(pp[1])&&!nvg_guest_close(s));
    /* slots are reused with a new generation */
    for(int i=0;i<200;i++){int x=nvg_guest_eventfd(0,0x80000);assert(x>=3&&!nvg_guest_close(x));}
    assert(nvg_guest_empty());
    puts("GUEST_EVENTFD PASS");
    return 0;
}
