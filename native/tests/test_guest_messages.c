#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#else
#define _POSIX_C_SOURCE 200809L
#endif
#include "../guest_events.h"
#include "../guest_fd.h"
#include "../vfd.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
int *nvg_errno_location(void);
static int op(void *p,uintptr_t *out){(void)p;*out=1;return 0;}
static int caps(void *p,uintptr_t c,uint64_t *out){(void)p;(void)c;*out=7;return 0;}
static void cl(void *p,uintptr_t c){(void)p;(void)c;}
int main(void){
    struct nvg_vfd_ops ops={op,caps,cl};assert(!nvg_vfd_init(&ops,NULL));
    int *e=nvg_errno_location();
    char temp[]="/tmp/nvg-msg-XXXXXX";assert(mkdtemp(temp));
    char path[90];snprintf(path,sizeof(path),"%s/s",temp);
    uint8_t addr[110]={1,0};memcpy(addr+2,path,strlen(path)+1);
    uint32_t len=(uint32_t)(strlen(path)+3);
    int server=nvg_guest_socket(1,1,0),client=nvg_guest_socket(1,1,0);
    assert(server>=3&&client>=3);
    int one=1;assert(!nvg_guest_setsockopt(server,1,2,&one,4));
    assert(nvg_guest_setsockopt(server,1,999,&one,4)<0&&*e==92);
    uint8_t autobind[2]={1,0};assert(nvg_guest_bind(server,autobind,2)<0&&*e==22);   /* Linux autobind: not offered */
    assert(!nvg_guest_bind(server,addr,len)&&!nvg_guest_listen(server,2));
    assert(!nvg_guest_connect(client,addr,len));
    uint8_t peer[110]={0};uint32_t peerlen=sizeof(peer);
    int accepted=nvg_guest_accept(server,peer,&peerlen);assert(accepted>=3&&peer[0]==1&&peerlen>=2);
    int pipes[2];assert(!nvg_guest_pipe2(pipes,0));
    uint8_t control[24]={0},received[24]={0};
    struct nvg_cmsghdr ch={20,1,1};memcpy(control,&ch,16);memcpy(control+16,&pipes[0],4);
    char a[]="ab",b[]="cd",output[5]={0};
    struct nvg_iovec sendiov[2]={{a,2},{b,2}},recviov[2]={{output,1},{output+1,3}};
    struct nvg_msghdr send={.iov=sendiov,.iovlen=2,.control=control,.controllen=24};
    struct nvg_msghdr recv={.iov=recviov,.iovlen=2,.control=received,.controllen=24};
    assert(nvg_guest_sendmsg(client,&send,0x4000)==4);
    assert(nvg_guest_recvmsg(accepted,&recv,0x40000000|0x100)==4);
    assert(!strcmp(output,"abcd")&&recv.controllen==24&&recv.flags==0);
    memcpy(&ch,received,16);assert(ch.length==20&&ch.level==1&&ch.type==1);
    int imported;memcpy(&imported,received+16,4);
    assert(imported>=3&&imported!=pipes[0]&&nvg_guest_getfd(imported)==1);
    assert(!nvg_guest_close(pipes[0]));
    assert(nvg_guest_write(pipes[1],"z",1)==1&&nvg_guest_read(imported,output,1)==1&&output[0]=='z');
    memcpy(control+16,&imported,4);
    assert(nvg_guest_sendmsg(client,&send,0x4000)==4);
    recv.controllen=0;recv.control=NULL;
    assert(nvg_guest_recvmsg(accepted,&recv,0x100)==4&&(recv.flags&8)&&recv.controllen==0);
    int ctl=nvg_guest_open_control("/dev/nvidiactl",2);assert(ctl>=3);
    memcpy(control+16,&ctl,4);
    assert(nvg_guest_sendmsg(client,&send,0x4000)<0&&*e==95);
    assert(!nvg_guest_close(ctl));
    assert(!nvg_guest_close(imported)&&!nvg_guest_close(pipes[1]));
    assert(!nvg_guest_close(client)&&!nvg_guest_close(accepted)&&!nvg_guest_close(server));
    assert(!unlink(path)&&!rmdir(temp));
    assert(nvg_guest_empty()&&!nvg_vfd_shutdown());
    puts("GUEST_MESSAGE_FIXTURE PASS: UNIX bind/connect/accept, iovec, SCM_RIGHTS translation, truncation and device refusal");
}
