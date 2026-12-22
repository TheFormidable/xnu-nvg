#include "../guest_events.h"
#include "../guest_fd.h"
#include "../vfd.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
int *nvg_errno_location(void);
static int op(void *p,uintptr_t *out){(void)p;*out=1;return 0;}
static int caps(void *p,uintptr_t c,uint64_t *out){(void)p;(void)c;*out=7;return 0;}
static void cl(void *p,uintptr_t c){(void)p;(void)c;}
static void set(struct nvg_fdset *s,int i){s->bits[i/64]|=UINT64_C(1)<<(i%64);}
static int bit(struct nvg_fdset *s,int i){return !!(s->bits[i/64]&(UINT64_C(1)<<(i%64)));}
int main(void){
    struct nvg_vfd_ops ops={op,caps,cl};assert(!nvg_vfd_init(&ops,NULL));
    int *e=nvg_errno_location(),s[2],p[2];
    assert(nvg_guest_socket(2,1,0)<0&&*e==97);
    int single=nvg_guest_socket(1,1,0);assert(single>=3&&!nvg_guest_close(single));
    assert(!nvg_guest_socketpair(1,1|0x800|0x80000,0,s));
    assert(nvg_guest_getfd(s[0])==1&&nvg_guest_fcntl(s[0],3,0)&0x800);
    assert(!nvg_guest_pipe2(p,0));
    char b[8]={0};assert(nvg_guest_recv(s[0],b,1,0)<0&&*e==11);
    struct nvg_pollfd f[4]={{s[0],1,0},{p[0],1,0},{-1,1,99},{1023,1,0}};
    *e=77;assert(nvg_guest_poll(f,4,100)==1&&f[3].revents==32&&f[2].revents==0&&*e==77);
    assert(nvg_guest_poll(f,2,0)==0);
    assert(nvg_guest_send(s[1],"abc",3,0x4000)==3);
    assert(nvg_guest_write(p[1],"x",1)==1);
    assert(nvg_guest_poll(f,2,100)==2&&(f[0].revents&1)&&(f[1].revents&1));
    struct nvg_fdset rd={0},wr={0};set(&rd,s[0]);set(&rd,p[0]);set(&wr,s[1]);
    int n=s[1]>p[0]?s[1]+1:p[0]+1;
    struct nvg_timeval tv={0,100000};
    assert(nvg_guest_select(n,&rd,&wr,NULL,&tv)==3&&bit(&rd,s[0])&&bit(&rd,p[0])&&bit(&wr,s[1]));
    assert(nvg_guest_recv(s[0],b,3,2)==3&&!memcmp(b,"abc",3));
    assert(nvg_guest_recv(s[0],b,3,0)==3&&!memcmp(b,"abc",3));
    assert(nvg_guest_read(p[0],b,1)==1&&b[0]=='x');
    memset(&rd,0,sizeof(rd));set(&rd,s[0]);tv=(struct nvg_timeval){0,1000};
    assert(nvg_guest_select(s[0]+1,&rd,NULL,NULL,&tv)==0&&!bit(&rd,s[0]));
    int ctl=nvg_guest_open_control("/dev/nvidiactl",2);assert(ctl>=3);
    struct nvg_pollfd control={ctl,1,99};
    assert(nvg_guest_poll(&control,1,0)<0&&*e==95&&control.revents==99);
    memset(&rd,0,sizeof(rd));set(&rd,ctl);tv=(struct nvg_timeval){0,0};
    assert(nvg_guest_select(ctl+1,&rd,NULL,NULL,&tv)<0&&*e==95&&bit(&rd,ctl));
    assert(nvg_guest_close(ctl)==0);
    assert(!nvg_guest_shutdown(s[1],1));
    assert(nvg_guest_recv(s[0],b,1,0)==0);
    assert(!nvg_guest_close(s[0])&&!nvg_guest_close(s[1]));
    assert(!nvg_guest_close(p[0])&&!nvg_guest_close(p[1]));
    assert(nvg_guest_empty()&&!nvg_vfd_shutdown());
    puts("GUEST_EVENT_FIXTURE PASS: UNIX socketpair, send/recv, poll, select, EOF, timeout and control refusal");
}
