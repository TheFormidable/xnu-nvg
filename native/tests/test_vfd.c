#include "../vfd.h"
#include <assert.h>
#include <stdio.h>
#include <pthread.h>
struct state {unsigned opens,closes,queries;int error;};
static int op(void *p,uintptr_t *out){
    struct state *s=p;if(s->error)return s->error;
    *out=++s->opens;return 0;
}
static int caps(void *p,uintptr_t cookie,uint64_t *out){
    struct state *s=p;assert(cookie);s->queries++;
    if(s->error)return s->error;
    *out=7;return 0;
}
static void cl(void *p,uintptr_t cookie){struct state *s=p;assert(cookie);s->closes++;}
static void *worker(void *p){
    nvg_vfd root=*(nvg_vfd*)p;
    for(int i=0;i<1000;i++){
        nvg_vfd copy;uint64_t v;
        assert(!nvg_vfd_dup(root,&copy));
        assert(!nvg_vfd_caps(copy,&v)&&v==7);
        assert(!nvg_vfd_close(copy));
    }return NULL;
}
int main(void){
    struct state s={0};struct nvg_vfd_ops ops={op,caps,cl};
    nvg_vfd a=0,b=0;uint64_t v=99;
    assert(nvg_vfd_open("/dev/nvidiactl",2,&a)==19);
    assert(!nvg_vfd_init(&ops,&s));
    assert(nvg_vfd_init(&ops,&s)==16);
    assert(nvg_vfd_open("/dev/nvidia0",2,&a)==19);
    assert(nvg_vfd_open("/dev/nvidiactl",0,&a)==22);
    s.error=13;assert(nvg_vfd_open("/dev/nvidiactl",2,&a)==13&&a==0);
    s.error=0;assert(!nvg_vfd_open("/dev/nvidiactl",0x80002,&a));
    assert(!nvg_vfd_dup(a,&b)&&a!=b);
    assert(!nvg_vfd_close(a)&&s.closes==0);
    assert(nvg_vfd_caps(a,&v)==9&&v==99);
    s.error=5;assert(nvg_vfd_caps(b,&v)==5&&v==99);s.error=0;
    pthread_t th[4];
    for(int i=0;i<4;i++)assert(!pthread_create(&th[i],NULL,worker,&b));
    for(int i=0;i<4;i++)assert(!pthread_join(th[i],NULL));
    assert(s.opens==1&&s.closes==0&&s.queries==4001);
    nvg_vfd aliases[127];
    for(int i=0;i<127;i++)assert(!nvg_vfd_dup(b,&aliases[i]));
    assert(!nvg_vfd_dup(b,&a)&&!nvg_vfd_close(a));   /* no cap of 128: the table grows */
    assert(nvg_vfd_shutdown()==16);
    for(int i=0;i<127;i++)assert(!nvg_vfd_close(aliases[i]));
    assert(!nvg_vfd_close(b)&&s.closes==1);
    assert(nvg_vfd_close(b)==9);
    assert(!nvg_vfd_shutdown());
    assert(!nvg_vfd_init(&ops,&s));
    assert(!nvg_vfd_open("/dev/nvidiactl",2,&a)&&a!=b);
    assert(nvg_vfd_caps(b,&v)==9);
    assert(!nvg_vfd_close(a)&&s.closes==2);
    assert(!nvg_vfd_shutdown());
    puts("VFD_FIXTURE PASS: aliases, stale tokens, capacity, errors, 4000 concurrent queries and final close");
}
