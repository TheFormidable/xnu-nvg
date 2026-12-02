#include "guest_fd.h"
#include "vfd.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static unsigned opened,closed,queries,mode;
int *nvg_errno_location(void);
static int op(void *p,uintptr_t *c){(void)p;*c=19;opened++;return 0;}
static int caps(void *p,uintptr_t c,uint64_t *v){(void)p;assert(c==19);*v=7;return 0;}
static void cl(void *p,uintptr_t c){(void)p;assert(c==19);closed++;}
static int query(void *p,uintptr_t c,struct nvg_rm_version *v){
    (void)p;assert(c==19&&v->cmd==50&&v->reply==0&&!v->version[0]);queries++;
    v->reply=1;
    if(mode==1){memset(v->version,'x',64);return 0;}
    strcpy(v->version,"fixture-version");
    return mode==2?5:0;
}
int main(void){
    struct nvg_vfd_ops ops={op,caps,cl};
    assert(!nvg_vfd_init_version(&ops,NULL,query));
    int fd=nvg_guest_open("/dev/nvidiactl",2,0);assert(fd>=3);
    int alias=nvg_guest_dup(fd,3,1);assert(alias>=3&&alias!=fd);
    int *e=nvg_errno_location();
    struct {uint64_t before;struct nvg_rm_version v;uint64_t after;} g={.before=123,.v={.cmd=50},.after=456};
    assert(nvg_guest_ioctl_abi(fd,NVG_IOCTL_CHECK_VERSION^UINT64_C(0x10000))==-1&&*e==25&&!queries);
    assert(nvg_guest_ioctl_abi(fd,NVG_IOCTL_CHECK_VERSION,(struct nvg_rm_version*)NULL)==-1&&*e==14&&!queries);
    g.v.cmd=0;assert(nvg_guest_ioctl_abi(fd,NVG_IOCTL_CHECK_VERSION,&g.v)==-1&&*e==95&&!queries);
    g.v.cmd=50;assert(!nvg_guest_ioctl_abi(fd,NVG_IOCTL_CHECK_VERSION,&g.v));
    assert(g.v.reply==1&&!strcmp(g.v.version,"fixture-version")&&g.before==123&&g.after==456&&queries==1);
    assert(!nvg_guest_close(fd)&&!closed);
    assert(nvg_guest_ioctl_abi(fd,NVG_IOCTL_CHECK_VERSION,&g.v)==-1&&*e==9&&queries==1);
    struct nvg_rm_version before=g.v;
    mode=1;assert(nvg_guest_ioctl_abi(alias,NVG_IOCTL_CHECK_VERSION,&g.v)==-1&&*e==5&&!memcmp(&g.v,&before,sizeof(before)));
    mode=2;assert(nvg_guest_ioctl_abi(alias,NVG_IOCTL_CHECK_VERSION,&g.v)==-1&&*e==5&&!memcmp(&g.v,&before,sizeof(before)));
    int pipefd[2];assert(!nvg_guest_pipe2(pipefd,0));
    assert(nvg_guest_ioctl_abi(pipefd[0],NVG_IOCTL_CHECK_VERSION,&g.v)==-1&&*e==25&&queries==3);
    assert(!nvg_guest_close(pipefd[0])&&!nvg_guest_close(pipefd[1]));
    assert(!nvg_guest_close(alias)&&opened==1&&closed==1);
    assert(!nvg_vfd_shutdown()&&nvg_guest_empty());
    assert(!nvg_vfd_init(&ops,NULL));fd=nvg_guest_open("/dev/nvidiactl",2,0);assert(fd>=3);
    assert(nvg_guest_ioctl_abi(fd,NVG_IOCTL_CHECK_VERSION,&g.v)==-1&&*e==95&&queries==3);
    assert(!nvg_guest_close(fd)&&!nvg_vfd_shutdown()&&nvg_guest_empty());
    puts("RM_VERSION_IOCTL_FIXTURE PASS: exact request, typed payload, alias lifetime, refusal and unchanged failure output");
}
